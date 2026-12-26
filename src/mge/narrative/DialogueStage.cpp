#include <mge/narrative/DialogueStage.h>

#include <mge/core/Log.h>
#include <mge/core/anim/Face.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/ecs/Registry.h>

#include <cmath>
#include <cstdlib>

namespace mge::narrative {

    namespace {
        bool isKind(std::string_view name) {
            return name == "emotion" || name == "gesture";
        }

        float weightOf(const std::string& text) {
            char* end = nullptr;
            const float value = std::strtof(text.c_str(), &end);
            if (end != text.c_str() && *end == '\0' && std::isfinite(value)) return value;
            MGE_LOG_WARN("Narrative", "\"", text, "\" isn't how much of an emotion or a gesture");
            return 1.0f;
        }
    } // namespace

    Entity DialogueStage::actor(std::string_view name) const {
        const auto found = m_actors.find(name);
        return found == m_actors.end() ? kNullEntity : found->second;
    }

    void DialogueStage::act(Registry& registry, std::string_view kind, std::string_view name,
                            std::string_view what, float weight) const {
        const Entity entity = actor(name);
        const bool there = registry.valid(entity);
        Face* face = there && kind == "emotion" ? registry.tryGet<Face>(entity) : nullptr;
        BodyGestures* gestures = there && kind == "gesture" ? registry.tryGet<BodyGestures>(entity) : nullptr;
        if (face)
            face->feel(what, weight);
        else if (gestures)
            gestures->play(what, weight);
        else
            MGE_LOG_WARN("Narrative", "\"", name, "\" can't do the ", kind, " \"", what, "\"");
    }

    void DialogueStage::update(Registry& registry, const DialogueRunner& runner) {
        if (!runner.running() || runner.step() != DialogueRunner::Step::Line) return;
        if (&runner == m_runner && runner.stepCount() == m_said) return;
        m_runner = &runner;
        m_said = runner.stepCount();

        const DialogueLine& line = runner.line();
        for (const std::string& tag : line.tags) { // kind:what or kind:what:weight
            const std::size_t first = tag.find(':');
            const std::string_view kind = std::string_view(tag).substr(0, first);
            if (first == std::string::npos || !isKind(kind)) continue;
            const std::string what = tag.substr(first + 1);
            const std::size_t second = what.find(':');
            act(registry, kind, line.speaker, std::string_view(what).substr(0, second),
                second == std::string::npos ? 1.0f : weightOf(what.substr(second + 1)));
        }

        const Entity speaker = actor(line.speaker);
        for (const auto& bound : m_actors) {
            LipSync* lips = registry.valid(bound.second) ? registry.tryGet<LipSync>(bound.second) : nullptr;
            if (!lips) continue;
            if (bound.second != speaker) {
                lips->stop();
                continue;
            }
            const std::shared_ptr<const VisemeTrack> track = voice ? voice(line) : nullptr;
            if (track)
                lips->speak(track);
            else
                lips->speak(visemesFromText(line.text, 0.0f, language));
        }
    }

    bool DialogueStage::handleCommand(Registry& registry, const DialogueCommand& command) {
        if (!isKind(command.name)) return false;
        if (command.args.size() < 2) {
            MGE_LOG_WARN("Narrative", "<<", command.name,
                         ">> needs who and what, as in <<emotion Ana angry 0.6>>");
            return true;
        }
        act(registry, command.name, command.args[0], command.args[1],
            command.args.size() > 2 ? weightOf(command.args[2]) : 1.0f);
        return true;
    }

} // namespace mge::narrative
