#include <mge/narrative/DialogueStage.h>

#include <mge/core/Log.h>
#include <mge/core/anim/Face.h>
#include <mge/core/ecs/Registry.h>

#include <cmath>
#include <cstdlib>

namespace mge::narrative {

    namespace {
        constexpr std::string_view kEmotionTag = "emotion:";

        float intensityOf(const std::string& text) {
            char* end = nullptr;
            const float value = std::strtof(text.c_str(), &end);
            if (end != text.c_str() && *end == '\0' && std::isfinite(value)) return value;
            MGE_LOG_WARN("Narrative", "\"", text, "\" isn't the intensity of an emotion");
            return 1.0f;
        }
    } // namespace

    Entity DialogueStage::actor(std::string_view name) const {
        const auto found = m_actors.find(name);
        return found == m_actors.end() ? kNullEntity : found->second;
    }

    void DialogueStage::feel(Registry& registry, std::string_view name, std::string_view emotion,
                             float intensity) {
        const Entity entity = actor(name);
        if (Face* face = registry.valid(entity) ? registry.tryGet<Face>(entity) : nullptr)
            face->feel(emotion, intensity);
        else
            MGE_LOG_WARN("Narrative", "\"", name, "\" has no face to feel \"", emotion, "\"");
    }

    void DialogueStage::update(Registry& registry, const DialogueRunner& runner) {
        if (!runner.running() || runner.step() != DialogueRunner::Step::Line) return;
        if (&runner == m_runner && runner.stepCount() == m_said) return;
        m_runner = &runner;
        m_said = runner.stepCount();

        const DialogueLine& line = runner.line();
        for (const std::string& tag : line.tags) {
            if (tag.compare(0, kEmotionTag.size(), kEmotionTag) != 0) continue;
            const std::string what = tag.substr(kEmotionTag.size());
            const std::size_t colon = what.find(':');
            feel(registry, line.speaker, std::string_view(what).substr(0, colon),
                 colon == std::string::npos ? 1.0f : intensityOf(what.substr(colon + 1)));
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
        if (command.name != "emotion") return false;
        if (command.args.size() < 2) {
            MGE_LOG_WARN("Narrative", "<<emotion>> needs who and what: <<emotion Ana angry 0.6>>");
            return true;
        }
        feel(registry, command.args[0], command.args[1],
             command.args.size() > 2 ? intensityOf(command.args[2]) : 1.0f);
        return true;
    }

} // namespace mge::narrative
