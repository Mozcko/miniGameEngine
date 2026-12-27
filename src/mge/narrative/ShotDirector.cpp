#include <mge/narrative/ShotDirector.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/narrative/NarrativeReader.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace mge::narrative {

    namespace {
        constexpr std::array<const char*, std::size_t(ease::Ease::Count)> kEaseNames = {
            "linear",  "inQuad",    "outQuad",   "inOutQuad",  "inCubic",  "outCubic",  "inOutCubic",
            "inSine",  "outSine",   "inOutSine", "inExpo",     "outExpo",  "inOutExpo", "inBack",
            "outBack", "inOutBack", "inElastic", "outElastic", "inBounce", "outBounce", "inOutBounce"};
        constexpr std::array<const char*, 9> kVerbs = {"shot",  "cut",      "grade",     "wait", "sfx",
                                                       "voice", "timeline", "letterbox", "light"};

        glm::quat lookAt(const glm::vec3& eye, const glm::vec3& target) {
            glm::vec3 forward = target - eye;
            if (glm::dot(forward, forward) < 1e-12f) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            forward = glm::normalize(forward);
            glm::vec3 up(0.0f, 1.0f, 0.0f);
            if (std::abs(glm::dot(forward, up)) > 0.999f) up = glm::vec3(0.0f, 0.0f, -1.0f);
            return glm::quatLookAtRH(forward, up);
        }

        std::optional<ease::Ease> easeByName(const std::string& name) {
            for (std::size_t i = 0; i < kEaseNames.size(); ++i)
                if (name == kEaseNames[i]) return ease::Ease(i);
            return std::nullopt;
        }

        ShotGrade readGrade(narrative_detail::Reader& r, const json::Value& v, const std::string& path) {
            ShotGrade g;
            if (!v.isObject()) {
                r.error(path, "expected an object");
                return g;
            }
            g.contrast = r.number(v, "contrast", path, g.contrast);
            g.saturation = r.number(v, "saturation", path, g.saturation);
            g.temperature = r.number(v, "temperature", path, g.temperature);
            g.tint = r.number(v, "tint", path, g.tint);
            g.lift = r.vec3(v["lift"], path + "/lift", g.lift);
            g.gamma = r.vec3(v["gamma"], path + "/gamma", g.gamma);
            g.gain = r.vec3(v["gain"], path + "/gain", g.gain);
            return g;
        }

        // The height of the bars on a 16:9 reference, so that "none" ↔ "scope" eases smoothly
        float mixLetterbox(float from, float to, float t) {
            const float ref = 16.0f / 9.0f;
            const float a = letterboxBars(from, ref), b = letterboxBars(to, ref);
            const float bars = a + (b - a) * t;
            return bars > 0.0f ? ref / (1.0f - 2.0f * bars) : 0.0f;
        }

        std::string argText(const json::Value& v) {
            if (v.isString()) return v.asString();
            if (v.isNumber()) {
                std::string s = json::write(v);
                return s;
            }
            return json::write(v);
        }

        float parseSeconds(const std::vector<std::string>& args, std::size_t index, float fallback) {
            if (index >= args.size()) return fallback;
            char* end = nullptr;
            const float value = std::strtof(args[index].c_str(), &end);
            return end && end != args[index].c_str() ? value : fallback;
        }
    } // namespace

    namespace narrative_detail {
        void Reader::error(const std::string& path, const std::string& message) {
            ok = false;
            if (errors) errors->push_back(path + ": " + message);
        }

        glm::vec3 Reader::vec3(const json::Value& v, const std::string& path, glm::vec3 fallback) {
            if (v.isNull()) return fallback;
            if (!v.isArray() || v.size() != 3 || !v[0].isNumber() || !v[1].isNumber() || !v[2].isNumber()) {
                error(path, "expected [x, y, z]");
                return fallback;
            }
            return glm::vec3(float(v[0].asNumber()), float(v[1].asNumber()), float(v[2].asNumber()));
        }

        float Reader::number(const json::Value& object, const char* key, const std::string& path,
                             float fallback) {
            const json::Value& v = object[key];
            if (v.isNull()) return fallback;
            if (!v.isNumber()) {
                error(path + "/" + key, "expected a number");
                return fallback;
            }
            return float(v.asNumber());
        }

        ease::Ease Reader::ease(const json::Value& object, const std::string& path, ease::Ease fallback) {
            if (!object["ease"].isString()) return fallback;
            const std::string& name = object["ease"].asString();
            if (const std::optional<ease::Ease> found = easeByName(name)) return *found;
            error(path + "/ease", "unknown curve \"" + name + "\"");
            return fallback;
        }

        ShotDef readShot(Reader& r, const json::Value& v, const std::string& path, const ShotManifest& m) {
            ShotDef def;
            if (!v.isObject()) {
                r.error(path, "expected an object");
                return def;
            }
            def.position = r.vec3(v["position"], path + "/position", def.position);
            def.target = r.vec3(v["target"], path + "/target", def.target);
            def.fovY = glm::radians(r.number(v, "fov", path, glm::degrees(def.fovY)));
            def.duration = std::max(r.number(v, "duration", path, def.duration), 0.0f);
            def.letterbox = std::max(r.number(v, "letterbox", path, def.letterbox), 0.0f);
            def.gradeSeconds = r.number(v, "gradeSeconds", path, def.gradeSeconds);
            def.ease = r.ease(v, path, def.ease);
            def.grade = v.string("grade");
            if (!def.grade.empty() && !m.grades.count(def.grade))
                r.error(path + "/grade", "unknown grade \"" + def.grade + "\"");
            const json::Value& lights = v["lights"];
            for (std::size_t i = 0; i < lights.size(); ++i) {
                const std::string lp = path + "/lights/" + std::to_string(i);
                LightCue cue;
                cue.name = lights[i].string("name");
                if (cue.name.empty()) r.error(lp + "/name", "missing light name");
                cue.color = r.vec3(lights[i]["color"], lp + "/color", cue.color);
                cue.intensity = r.number(lights[i], "intensity", lp, cue.intensity);
                def.lights.push_back(cue);
            }
            return def;
        }

        void readShots(Reader& r, const json::Value& value, ShotManifest& m) {
            if (value["grades"].isObject())
                for (const auto& [name, grade] : value["grades"].asObject())
                    m.grades[name] = readGrade(r, grade, "/grades/" + name);
            if (value["shots"].isObject())
                for (const auto& [name, v] : value["shots"].asObject())
                    m.shots[name] = readShot(r, v, "/shots/" + name, m);
        }

        json::Value vec3Schema() {
            return json::Value::Object{{"type", "array"},
                                       {"items", json::Value::Object{{"type", "number"}}},
                                       {"minItems", 3},
                                       {"maxItems", 3}};
        }

        json::Value easeSchema() {
            return json::Value::Object{{"type", "string"},
                                       {"enum", json::Value::Array(kEaseNames.begin(), kEaseNames.end())}};
        }

        json::Value gradeSchema() {
            using Object = json::Value::Object;
            const auto number = [] { return json::Value(Object{{"type", "number"}}); };
            const json::Value vec3 = vec3Schema();
            Object grade{{"type", "object"},
                         {"additionalProperties", false},
                         {"properties", Object{{"contrast", number()},
                                               {"saturation", number()},
                                               {"temperature", number()},
                                               {"tint", number()},
                                               {"lift", vec3},
                                               {"gamma", vec3},
                                               {"gain", vec3}}}};
            return grade;
        }

        json::Value shotSchema() {
            using Object = json::Value::Object;
            using Array = json::Value::Array;
            const auto number = [] { return json::Value(Object{{"type", "number"}}); };
            const json::Value vec3 = vec3Schema();
            Object light{
                {"type", "object"},
                {"required", Array{"name"}},
                {"additionalProperties", false},
                {"properties",
                 Object{{"name", Object{{"type", "string"}}}, {"color", vec3}, {"intensity", number()}}}};
            Object shot{
                {"type", "object"},
                {"additionalProperties", false},
                {"properties", Object{{"position", vec3},
                                      {"target", vec3},
                                      {"fov", Object{{"type", "number"},
                                                     {"description", "Vertical field of view in degrees"}}},
                                      {"duration", number()},
                                      {"ease", easeSchema()},
                                      {"letterbox", number()},
                                      {"grade", Object{{"type", "string"}}},
                                      {"gradeSeconds", number()},
                                      {"lights", Object{{"type", "array"}, {"items", json::Value(light)}}}}}};
            return shot;
        }
    } // namespace narrative_detail

    using narrative_detail::Reader;

    bool ShotGrade::operator==(const ShotGrade& o) const {
        return contrast == o.contrast && saturation == o.saturation && temperature == o.temperature &&
               tint == o.tint && lift == o.lift && gamma == o.gamma && gain == o.gain;
    }

    ShotGrade mixGrades(const ShotGrade& a, const ShotGrade& b, float t) {
        ShotGrade g;
        g.contrast = a.contrast + (b.contrast - a.contrast) * t;
        g.saturation = a.saturation + (b.saturation - a.saturation) * t;
        g.temperature = a.temperature + (b.temperature - a.temperature) * t;
        g.tint = a.tint + (b.tint - a.tint) * t;
        g.lift = glm::mix(a.lift, b.lift, t);
        g.gamma = glm::mix(a.gamma, b.gamma, t);
        g.gain = glm::mix(a.gain, b.gain, t);
        return g;
    }

    float letterboxBars(float letterboxAspect, float screenAspect) {
        if (letterboxAspect <= 0.0f || screenAspect <= 0.0f || letterboxAspect <= screenAspect) return 0.0f;
        return 0.5f * (1.0f - screenAspect / letterboxAspect);
    }

    ShotState mixShots(const ShotState& a, const ShotState& b, float t) {
        if (t <= 0.0f) return a;
        if (t >= 1.0f) return b;
        ShotState s = b;
        s.position = glm::mix(a.position, b.position, t);
        s.rotation = glm::slerp(a.rotation, b.rotation, t);
        s.fovY = a.fovY + (b.fovY - a.fovY) * t;
        s.grade = mixGrades(a.grade, b.grade, t);
        s.letterbox = mixLetterbox(a.letterbox, b.letterbox, t);
        return s;
    }

    ShotState shotState(const ShotDef& def, const std::string& name) {
        ShotState s;
        s.position = def.position;
        s.rotation = lookAt(def.position, def.target);
        s.fovY = def.fovY;
        s.letterbox = def.letterbox;
        s.shot = name;
        return s;
    }

    bool isDirectorVerb(const std::string& verb) {
        return std::find_if(kVerbs.begin(), kVerbs.end(), [&](const char* v) { return verb == v; }) !=
               kVerbs.end();
    }

    std::optional<ShotManifest> parseShotManifest(const json::Value& value,
                                                  std::vector<std::string>* errors) {
        Reader r{errors};
        ShotManifest m;
        if (!value.isObject() || value.string("format") != "mge-shots") {
            r.error("", "not a shot manifest (\"format\": \"mge-shots\")");
            return std::nullopt;
        }
        if (value.integer("version", 1) != 1) r.error("/version", "unsupported version");
        narrative_detail::readShots(r, value, m);
        if (value["timelines"].isObject()) {
            for (const auto& [name, steps] : value["timelines"].asObject()) {
                const std::string path = "/timelines/" + name;
                std::vector<TimelineStep> list;
                for (std::size_t i = 0; i < steps.size(); ++i) {
                    const json::Value& step = steps[i];
                    const std::string sp = path + "/" + std::to_string(i);
                    if (!step.isArray() || step.size() == 0 || !step[0].isString()) {
                        r.error(sp, "expected [\"verb\", args...]");
                        continue;
                    }
                    TimelineStep t;
                    t.name = step[0].asString();
                    for (std::size_t a = 1; a < step.size(); ++a) t.args.push_back(argText(step[a]));
                    if ((t.name == "shot" || t.name == "cut") &&
                        (t.args.empty() || !m.shots.count(t.args[0])))
                        r.error(sp, "unknown shot \"" + (t.args.empty() ? std::string() : t.args[0]) + "\"");
                    if (t.name == "timeline") r.error(sp, "nested timelines are not supported");
                    if (t.name == "grade" && (t.args.empty() || !m.grades.count(t.args[0])))
                        r.error(sp, "unknown grade \"" + (t.args.empty() ? std::string() : t.args[0]) + "\"");
                    list.push_back(std::move(t));
                }
                m.timelines[name] = std::move(list);
            }
        }
        if (!r.ok) return std::nullopt;
        return m;
    }

    json::Value shotManifestSchema() {
        using Object = json::Value::Object;
        using Array = json::Value::Array;
        const json::Value grade = narrative_detail::gradeSchema();
        const json::Value shot = narrative_detail::shotSchema();
        Object step{
            {"type", "array"}, {"minItems", 1}, {"items", Object{{"type", Array{"string", "number"}}}}};
        Object schema{
            {"$schema", "https://json-schema.org/draft/2020-12/schema"},
            {"$id", "https://github.com/Mozcko/miniGameEngine/blob/main/docs/schemas/shots.schema.json"},
            {"title", "mge shot manifest"},
            {"description",
             "Shots, grade presets and timelines for narrative::ShotDirector (#413). Generated by "
             "`mge validate --print-schema shots`."},
            {"type", "object"},
            {"required", Array{"format"}},
            {"additionalProperties", false},
            {"properties",
             Object{{"format", Object{{"const", "mge-shots"}}},
                    {"version", Object{{"const", 1}}},
                    {"grades", Object{{"type", "object"}, {"additionalProperties", json::Value(grade)}}},
                    {"shots", Object{{"type", "object"}, {"additionalProperties", json::Value(shot)}}},
                    {"timelines", Object{{"type", "object"},
                                         {"additionalProperties",
                                          Object{{"type", "array"}, {"items", json::Value(step)}}}}}}}};
        return schema;
    }

    void registerShotManifestLoader(AssetManager& assets) {
        AssetLoader<ShotManifestAsset> loader;
        loader.read = [](const std::filesystem::path& path) -> std::optional<ShotManifestAsset> {
            std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
            if (!bytes) return std::nullopt;
            json::ParseResult parsed =
                json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
            if (!parsed) {
                MGE_LOG_WARN("Narrative", path.string(), ": ", parsed.error);
                return std::nullopt;
            }
            return ShotManifestAsset{std::move(*parsed.value)};
        };
        assets.registerLoader(std::move(loader));
    }

    // ---- ShotDirector ----

    void ShotDirector::setManifest(ShotManifest manifest) {
        m_manifest = std::move(manifest);
        // Live edits: re-aim at the current shot's new values (blend from where the camera is now)
        if (auto it = m_manifest.shots.find(m_state.shot); it != m_manifest.shots.end()) {
            ShotDef def = it->second;
            def.duration = std::min(def.duration, 0.25f);
            startShot(def, m_state.shot, def.duration <= 0.0f);
        }
    }

    bool ShotDirector::refresh() {
        if (!m_asset.ready() || m_asset.version() == m_appliedVersion) return false;
        m_appliedVersion = m_asset.version();
        std::vector<std::string> errors;
        std::optional<ShotManifest> parsed = parseShotManifest(m_asset->data, &errors);
        if (!parsed) {
            for (const std::string& e : errors) MGE_LOG_WARN("Narrative", "shot manifest ", e);
            return false; // Keep the previous manifest
        }
        setManifest(std::move(*parsed));
        return true;
    }

    void ShotDirector::startShot(const ShotDef& def, const std::string& name, bool cut) {
        m_state.shot = name;
        m_toShot = def;
        m_toRotation = lookAt(def.position, def.target);
        const float duration = cut ? 0.0f : def.duration;
        if (duration <= 0.0f) {
            m_state.position = def.position;
            m_state.rotation = m_toRotation;
            m_state.fovY = def.fovY;
            m_cameraActive = false;
        } else {
            m_from = m_state;
            m_camera = Tween<float>(0.0f, 1.0f, duration, def.ease);
            m_cameraActive = true;
        }
        startLetterbox(def.letterbox, duration);
        if (!def.grade.empty())
            if (auto g = m_manifest.grades.find(def.grade); g != m_manifest.grades.end())
                startGrade(g->second, def.gradeSeconds >= 0.0f ? def.gradeSeconds : duration);
        for (const LightCue& cue : def.lights) {
            DirectorEvent e;
            e.type = DirectorEvent::Type::Light;
            e.id = cue.name;
            e.light = cue;
            m_events.push_back(std::move(e));
        }
    }

    void ShotDirector::startGrade(const ShotGrade& target, float seconds) {
        if (seconds <= 0.0f) {
            m_state.grade = target;
            m_gradeActive = false;
            return;
        }
        m_gradeFrom = m_state.grade;
        m_gradeTo = target;
        m_grade = Tween<float>(0.0f, 1.0f, seconds, ease::Ease::InOutSine);
        m_gradeActive = true;
    }

    void ShotDirector::startLetterbox(float aspect, float seconds) {
        if (seconds <= 0.0f || m_state.letterbox == aspect) {
            m_state.letterbox = aspect;
            m_letterboxActive = false;
            return;
        }
        // Blend in "bar size" space: from no bars, start at a very wide aspect
        m_letterboxFrom = m_state.letterbox;
        m_letterboxTo = aspect;
        m_letterbox = Tween<float>(0.0f, 1.0f, seconds, ease::Ease::InOutSine);
        m_letterboxActive = true;
    }

    bool ShotDirector::shot(const std::string& name) {
        auto it = m_manifest.shots.find(name);
        if (it == m_manifest.shots.end()) {
            MGE_LOG_WARN("Narrative", "unknown shot \"", name, "\"");
            return false;
        }
        startShot(it->second, name, false);
        return true;
    }

    bool ShotDirector::cut(const std::string& name) {
        auto it = m_manifest.shots.find(name);
        if (it == m_manifest.shots.end()) {
            MGE_LOG_WARN("Narrative", "unknown shot \"", name, "\"");
            return false;
        }
        startShot(it->second, name, true);
        return true;
    }

    bool ShotDirector::grade(const std::string& preset, float seconds) {
        auto it = m_manifest.grades.find(preset);
        if (it == m_manifest.grades.end()) {
            MGE_LOG_WARN("Narrative", "unknown grade \"", preset, "\"");
            return false;
        }
        startGrade(it->second, seconds);
        return true;
    }

    void ShotDirector::wait(float seconds) {
        m_waitLeft = std::max(m_waitLeft, std::max(seconds, 0.0f));
    }

    bool ShotDirector::playTimeline(const std::string& name) {
        auto it = m_manifest.timelines.find(name);
        if (it == m_manifest.timelines.end()) {
            MGE_LOG_WARN("Narrative", "unknown timeline \"", name, "\"");
            return false;
        }
        Sequence sequence;
        for (const TimelineStep& step : it->second) {
            if (step.name == "wait") {
                sequence.wait(parseSeconds(step.args, 0, 0.0f));
            } else if (step.name != "timeline") { // Rejected by the parser; a timeline can't restart itself
                sequence.call([this, step] {
                    if (!handleCommand(step)) {
                        DirectorEvent e;
                        e.type = DirectorEvent::Type::Command;
                        e.id = step.name;
                        e.command = step;
                        m_events.push_back(std::move(e));
                    }
                });
            }
        }
        m_timeline = std::move(sequence);
        m_timeline->update(0.0f); // Steps before the first wait happen now
        return true;
    }

    void ShotDirector::stopTimeline() {
        m_timeline.reset();
    }

    bool ShotDirector::handleCommand(const DialogueCommand& command) {
        const std::string& verb = command.name;
        const std::string first = command.args.empty() ? std::string() : command.args[0];
        if (verb == "shot") {
            shot(first);
        } else if (verb == "cut") {
            cut(first);
        } else if (verb == "grade") {
            grade(first, parseSeconds(command.args, 1, 0.0f));
        } else if (verb == "wait") {
            wait(parseSeconds(command.args, 0, 0.0f));
        } else if (verb == "timeline") {
            playTimeline(first);
        } else if (verb == "letterbox") {
            startLetterbox(parseSeconds(command.args, 0, 0.0f), parseSeconds(command.args, 1, 0.0f));
        } else if (verb != "sfx" && verb != "voice" && verb != "light") {
            return false;
        } else {
            DirectorEvent e;
            e.type = verb == "sfx"
                         ? DirectorEvent::Type::Sfx
                         : (verb == "voice" ? DirectorEvent::Type::Voice : DirectorEvent::Type::Light);
            e.id = first;
            e.light.name = first;
            e.command = command;
            m_events.push_back(std::move(e));
        }
        return true;
    }

    void ShotDirector::update(float dt) {
        refresh();
        if (m_cameraActive) {
            m_cameraActive = m_camera.update(dt);
            const float t = m_camera.value();
            m_state.position = glm::mix(m_from.position, m_toShot.position, t);
            m_state.rotation = glm::slerp(m_from.rotation, m_toRotation, t);
            m_state.fovY = m_from.fovY + (m_toShot.fovY - m_from.fovY) * t;
        }
        if (m_gradeActive) {
            m_gradeActive = m_grade.update(dt);
            m_state.grade = mixGrades(m_gradeFrom, m_gradeTo, m_grade.value());
        }
        if (m_letterboxActive) {
            m_letterboxActive = m_letterbox.update(dt);
            m_state.letterbox = m_letterboxActive
                                    ? mixLetterbox(m_letterboxFrom, m_letterboxTo, m_letterbox.value())
                                    : m_letterboxTo;
        }
        if (m_waitLeft > 0.0f) m_waitLeft = std::max(0.0f, m_waitLeft - dt);
        if (m_timeline && !m_timeline->update(dt)) m_timeline.reset();
    }

    void ShotDirector::apply(Registry& registry, Entity camera) const {
        if (!registry.valid(camera)) return;
        if (Transform* t = registry.tryGet<Transform>(camera)) {
            t->position = m_state.position;
            t->rotation = m_state.rotation;
        }
        if (Camera* c = registry.tryGet<Camera>(camera)) c->fovY = m_state.fovY;
    }

    std::vector<DirectorEvent> ShotDirector::takeEvents() {
        std::vector<DirectorEvent> out;
        out.swap(m_events);
        return out;
    }

} // namespace mge::narrative
