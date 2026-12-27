#include <mge/narrative/QuickTime.h>

#include <mge/core/Log.h>
#include <mge/narrative/NarrativeReader.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace mge::narrative {

    namespace {
        constexpr float kRetrySeconds = 0.5f;
        constexpr float kAutomaticSeconds = 0.6f; // To see what it was
        constexpr float kNoLimit = 1.0e9f;
        constexpr float kStickPushed = 0.6f;

        struct Direction {
            const char* name;
            const char* action;
            glm::vec2 way;
            Key arrow;
            Key letter;
            GamepadButton button;
        };
        constexpr std::array<Direction, 4> kDirections = {{
            {"left", "QteLeft", {-1.0f, 0.0f}, Key::Left, Key::A, GamepadButton::DpadLeft},
            {"right", "QteRight", {1.0f, 0.0f}, Key::Right, Key::D, GamepadButton::DpadRight},
            {"up", "QteUp", {0.0f, -1.0f}, Key::Up, Key::W, GamepadButton::DpadUp},
            {"down", "QteDown", {0.0f, 1.0f}, Key::Down, Key::S, GamepadButton::DpadDown},
        }};
    } // namespace

    glm::vec2 QteStep::direction() const {
        for (const Direction& known : kDirections)
            if (action == known.action) return known.way;
        return glm::vec2(0.0f);
    }

    const QteDef* QuickTime::find(std::string_view name) const {
        const auto found = m_defs.find(name);
        return found == m_defs.end() ? nullptr : &found->second;
    }

    bool QuickTime::start(std::string_view name) {
        const QteDef* def = find(name);
        if (!def) {
            MGE_LOG_WARN("Narrative", "unknown quick time event \"", name, "\"");
            return false;
        }
        start(*def, std::string(name));
        return true;
    }

    void QuickTime::start(QteDef def, std::string name) {
        m_def = std::move(def);
        m_name = std::move(name);
        m_left = std::max(m_def.retries, 0);
        m_attempt = 1;
        m_since = 0.0f;
        m_command = 0;
        m_touch = {};
        ++m_started;
        begin(0);
    }

    void QuickTime::cancel() {
        m_prompt.cancel();
        m_state = State::Idle;
    }

    void QuickTime::begin(std::size_t step) {
        m_step = step;
        m_elapsed = 0.0f;
        if (step >= m_def.steps.size()) {
            m_step = m_def.steps.empty() ? 0 : m_def.steps.size() - 1;
            m_state = State::Won;
            m_since = 0.0f;
            return;
        }
        m_state = State::Doing;
        m_now = m_def.steps[step];
        m_automatic = settings.automatic;
        m_timed = settings.time > 0.0f && !m_automatic;
        m_now.seconds *= std::max(settings.time, 0.0f);
        if (m_now.kind == PromptKind::Mash) {
            const float less = std::max(settings.mash, 0.0f);
            m_now.count = std::max(int(std::lround(float(m_now.count) * less)), 1);
            m_now.drain *= less;
            if (settings.holdInsteadOfMash) {
                m_now.kind = PromptKind::Hold;
                m_now.hold = std::min(m_now.hold, 0.5f * m_now.seconds);
                if (!m_timed) m_now.hold = m_def.steps[step].hold;
            }
        }
        if (m_now.kind == PromptKind::Hold && settings.pressInsteadOfHold) m_now.kind = PromptKind::Press;
        if (m_now.kind == PromptKind::Hold) // Little time isn't too little
            m_now.seconds = std::max(m_now.seconds, m_now.hold + 0.5f);

        ActionPromptDesc desc;
        desc.id = m_now.action;
        desc.kind = m_now.kind;
        desc.windowSeconds = m_timed ? m_now.seconds : kNoLimit;
        desc.holdSeconds = m_now.hold;
        desc.mashCount = m_now.count;
        desc.mashDecay = m_now.drain;
        m_prompt.start(desc);
    }

    void QuickTime::fail() {
        m_elapsed = 0.0f;
        m_prompt.cancel();
        m_state = m_left > 0 ? State::Again : State::Lost;
        m_since = 0.0f;
        --m_left;
    }

    const QteStep* QuickTime::step() const {
        return m_state == State::Doing ? &m_now : nullptr;
    }

    float QuickTime::timeLeft() const {
        if (m_state != State::Doing) return 0.0f;
        if (!m_timed) return 1.0f;
        return std::clamp(1.0f - m_elapsed / std::max(m_now.seconds, 1.0e-4f), 0.0f, 1.0f);
    }

    void QuickTime::bindDirections(ActionMap& actions) {
        for (const Direction& direction : kDirections) {
            actions.bind(direction.action, direction.arrow);
            actions.bind(direction.action, direction.letter);
            actions.bind(direction.action, direction.button);
        }
    }

    QteInput QuickTime::read(const ActionMap& actions, const InputState& input) {
        glm::vec2 stick(0.0f); // The one that is pushed the most
        for (std::size_t pad = 0; pad < InputState::kMaxGamepads; ++pad) {
            if (!input.isGamepadConnected(pad)) continue;
            const glm::vec2 now(input.gamepadAxis(GamepadAxis::LeftX, pad),
                                input.gamepadAxis(GamepadAxis::LeftY, pad));
            if (glm::dot(now, now) > glm::dot(stick, stick)) stick = now;
        }
        std::uint8_t pushed = 0;
        for (std::size_t i = 0; i < kDirections.size(); ++i)
            if (glm::dot(stick, kDirections[i].way) > kStickPushed) pushed |= std::uint8_t(1u << i);
        const std::uint8_t before = std::exchange(m_stick, pushed);
        const auto stickOf = [](const std::string& action, std::uint8_t sticks) {
            for (std::size_t i = 0; i < kDirections.size(); ++i)
                if (action == kDirections[i].action) return (sticks >> i & 1u) != 0;
            return false;
        };
        const auto wentDown = [&](const std::string& action) {
            return actions.wasPressed(input, action) || (stickOf(action, pushed) && !stickOf(action, before));
        };

        QteInput out;
        if (m_state != State::Doing) return out;
        out.pressed = wentDown(m_now.action);
        out.down = actions.isDown(input, m_now.action) || stickOf(m_now.action, pushed);
        if (!m_def.strict || out.pressed) return out;
        const auto others = [&](const QteDef& def) {
            return std::any_of(def.steps.begin(), def.steps.end(), [&](const QteStep& step) {
                return step.action != m_now.action && wentDown(step.action);
            });
        };
        out.wrong = others(m_def) || std::any_of(m_defs.begin(), m_defs.end(),
                                                 [&](const auto& entry) { return others(entry.second); });
        for (const Direction& direction : kDirections)
            out.wrong = out.wrong || (m_now.action != direction.action && wentDown(direction.action));
        return out;
    }

    void QuickTime::touch(bool pressed, bool down) {
        m_touch.pressed = m_touch.pressed || pressed;
        m_touch.down = down;
    }

    PromptOutcome QuickTime::update(float dt, const QteInput& input) {
        dt = std::max(dt, 0.0f);
        const QteInput finger = std::exchange(m_touch, {});
        if (over()) m_since += dt;
        if (!active()) return PromptOutcome::None;
        m_elapsed += dt;
        if (m_state == State::Again) {
            if (m_elapsed < kRetrySeconds) return PromptOutcome::None;
            ++m_attempt;
            begin(0);
            return PromptOutcome::Started;
        }

        PromptOutcome outcome = PromptOutcome::None;
        if (m_automatic) {
            const float seconds = std::min(kAutomaticSeconds, m_def.steps[m_step].seconds);
            outcome = m_elapsed >= seconds ? PromptOutcome::Success : PromptOutcome::None;
        } else if (input.wrong && !input.pressed && !finger.pressed) {
            outcome = PromptOutcome::Failed;
        } else {
            outcome = m_prompt.update(dt, {input.pressed || finger.pressed, input.down || finger.down});
        }
        if (outcome == PromptOutcome::Success) {
            m_prompt.cancel();
            begin(m_step + 1);
            return over() ? PromptOutcome::Success : PromptOutcome::Started;
        }
        if (outcome != PromptOutcome::Failed) return PromptOutcome::None;
        fail();
        return over() ? PromptOutcome::Failed : PromptOutcome::Retry;
    }

    // ---- In a dialogue ----

    void answerQteCommand(DialogueRunner& runner, bool won) {
        const DialogueCommand& command = runner.command();
        runner.set("qte", won);
        if (!command.args.empty()) runner.set("qte_" + command.args[0], won);
    }

    bool runQteCommand(QuickTime& quick, DialogueRunner& runner) {
        if (!runner.running() || runner.step() != DialogueRunner::Step::Command ||
            runner.command().name != "qte")
            return false;
        const std::vector<std::string>& args = runner.command().args;
        const std::uint64_t now = runner.stepCount() + 1; // 0: none
        if (quick.m_command != now) {
            if (!quick.start(args.empty() ? std::string_view() : std::string_view(args[0]))) {
                answerQteCommand(runner, true); // The story doesn't end here for that
                runner.advance();
                return true;
            }
            quick.m_command = now;
        }
        if (quick.active()) return true;
        answerQteCommand(runner, quick.won());
        quick.m_command = 0;
        runner.advance();
        return true;
    }

    // ---- In a file ----

    namespace narrative_detail {
        namespace {
            const char* const kStepMembers[] = {"press", "hold",  "mash",  "push",
                                                "for",   "count", "drain", "seconds"};
            const char* const kDefMembers[] = {"steps", "retries", "strict", "text", "at"};

            template <std::size_t N> bool isOneOf(const std::string& name, const char* const (&names)[N]) {
                return std::any_of(std::begin(names), std::end(names),
                                   [&](const char* known) { return name == known; });
            }

            QteStep readStep(Reader& r, const json::Value& v, const std::string& path) {
                QteStep step;
                int kinds = 0;
                const auto kind = [&](const char* name, PromptKind is) {
                    if (v[name].isNull()) return;
                    ++kinds;
                    step.kind = is;
                    step.action = v[name].asString();
                    if (step.action.empty()) r.error(path + "/" + name, "expected the name of an action");
                };
                kind("press", PromptKind::Press);
                kind("hold", PromptKind::Hold);
                kind("mash", PromptKind::Mash);
                kind("push", PromptKind::Press);
                if (kinds != 1) r.error(path, "it needs one of \"press\", \"hold\", \"mash\" or \"push\"");
                if (!v["push"].isNull()) {
                    const auto found =
                        std::find_if(kDirections.begin(), kDirections.end(),
                                     [&](const Direction& known) { return step.action == known.name; });
                    if (found != kDirections.end())
                        step.action = found->action;
                    else
                        r.error(path + "/push", "expected \"left\", \"right\", \"up\" or \"down\"");
                }
                const auto positive = [&](const char* name, float& out) {
                    if (v[name].isNull()) return;
                    const float value = float(v[name].asNumber());
                    if (v[name].isNumber() && std::isfinite(value) && value > 0.0f)
                        out = value;
                    else
                        r.error(path + "/" + name, "expected a number above 0");
                };
                positive("for", step.hold);
                step.seconds = step.kind == PromptKind::Hold   ? step.hold + 1.5f
                               : step.kind == PromptKind::Mash ? 4.0f
                                                               : step.seconds;
                positive("seconds", step.seconds);
                float count = float(step.count);
                positive("count", count);
                step.count = std::max(int(std::min(count, 1000.0f)), 1);
                if (v["drain"].isNumber() && v["drain"].asNumber() == 0.0)
                    step.drain = 0.0f;
                else
                    positive("drain", step.drain);
                if (step.kind == PromptKind::Hold && step.hold >= step.seconds)
                    r.error(path + "/seconds", "it has to be more than what it's held \"for\"");
                return step;
            }
        } // namespace

        QteDef readQte(Reader& r, const json::Value& v, const std::string& path) {
            QteDef def;
            if (!v.isObject()) {
                r.error(path, "expected an object");
                return def;
            }
            const bool several = v.contains("steps");
            for (const auto& [name, unused] : v.asObject()) {
                (void)unused;
                if (!isOneOf(name, kDefMembers) && (several || !isOneOf(name, kStepMembers)))
                    r.error(path + "/" + name, "unknown member");
            }
            if (several) {
                const json::Value& steps = v["steps"];
                if (!steps.isArray() || steps.size() == 0) r.error(path + "/steps", "expected a list");
                for (std::size_t i = 0; i < steps.size(); ++i) {
                    const std::string here = path + "/steps/" + std::to_string(i);
                    for (const auto& [name, unused] : steps[i].asObject()) {
                        (void)unused;
                        if (!isOneOf(name, kStepMembers)) r.error(here + "/" + name, "unknown member");
                    }
                    def.steps.push_back(readStep(r, steps[i], here));
                }
            } else {
                def.steps.push_back(readStep(r, v, path));
            }
            if (const json::Value& retries = v["retries"]; !retries.isNull()) {
                def.retries = int(std::clamp(retries.asNumber(-1.0), -1.0, 1000.0));
                if (def.retries < 0) r.error(path + "/retries", "expected how many, 0 or more");
            }
            if (!v["strict"].isNull() && !v["strict"].isBool())
                r.error(path + "/strict", "expected true or false");
            def.strict = v["strict"].asBool(false);
            if (!v["text"].isNull() && !v["text"].isString()) r.error(path + "/text", "expected a text");
            def.text = v.string("text");
            if (const json::Value& at = v["at"]; !at.isNull()) {
                if (at.isArray() && at.size() == 2 && at[0].isNumber() && at[1].isNumber())
                    def.at = {float(at[0].asNumber()), float(at[1].asNumber())};
                else
                    r.error(path + "/at", "expected [x, y], from 0 to 1");
            }
            return def;
        }

        json::Value qteSchema() {
            using Object = json::Value::Object;
            using Array = json::Value::Array;
            const Object text{{"type", "string"}}, positive{{"type", "number"}, {"exclusiveMinimum", 0}};
            Array directions;
            for (const Direction& direction : kDirections) directions.push_back(direction.name);
            const Object step{{"press", text},
                              {"hold", text},
                              {"mash", text},
                              {"push", Object{{"type", "string"}, {"enum", directions}}},
                              {"for", positive},
                              {"count", Object{{"type", "integer"}, {"minimum", 1}}},
                              {"drain", Object{{"type", "number"}, {"minimum", 0}}},
                              {"seconds", positive}};
            Object members = step;
            members["steps"] = Object{
                {"type", "array"},
                {"minItems", 1},
                {"items", Object{{"type", "object"}, {"additionalProperties", false}, {"properties", step}}}};
            members["retries"] = Object{{"type", "integer"}, {"minimum", 0}};
            members["strict"] = Object{{"type", "boolean"}};
            members["text"] = text;
            members["at"] = Object{
                {"type", "array"}, {"items", Object{{"type", "number"}}}, {"minItems", 2}, {"maxItems", 2}};
            return Object{{"type", "object"}, {"additionalProperties", false}, {"properties", members}};
        }
    } // namespace narrative_detail

} // namespace mge::narrative
