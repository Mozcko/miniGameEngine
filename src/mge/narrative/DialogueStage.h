#pragma once

#include <mge/core/anim/LipSync.h>
#include <mge/core/dialogue/Dialogue.h>
#include <mge/core/ecs/Entity.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace mge {
    class Registry;
}

namespace mge::narrative {

    // The characters of a dialogue act what it says (#543). In the script:
    //
    //     Ana: You are late. #emotion:angry
    //     Ben: I know... #emotion:sad:0.6            // How much, from 0 to 1
    //     Ana: Well. #emotion:none
    //     Ana: Are you coming? #gesture:nod          // Those of its BodyGestures (#544); also with how much
    //     <<emotion Ben happy 0.5>>                  // Somebody who isn't speaking; also "none"
    //     <<gesture Ben shrug>>
    //     Ben: Did you hear that? #look:door         // Of an Attention (#545), until the dialogue ends or
    //     <<look Ana Ben>>                           // "none". The names are those of bind()
    //
    // Those who have an Attention look at whoever speaks, who looks at the one who spoke before.
    // An emotion stays until the next one. Mouths follow the text, or the voice if the game has it.
    //
    //     DialogueStage stage;
    //     stage.bind("Ana", ana);                    // The root of a character: its Face, LipSync,
    //     Attention...
    //     ... each frame, also when it has ended, before updateAttention, updateFaces, updateBodyGestures
    //         and updateLipSync:
    //     while (runner.step() is a command) { stage.handleCommand(registry, runner.command()); ... }
    //     stage.update(registry, runner);
    class DialogueStage {
    public:
        std::string language = "en"; // Of the texts, for the mouths: "en" or "es"
        // What its recorded voice says (`mge lipsync`). Null: from the text
        std::function<std::shared_ptr<const VisemeTrack>(const DialogueLine&)> voice;

        void bind(const std::string& name, Entity entity) { m_actors[name] = entity; }
        Entity actor(std::string_view name) const; // kNullEntity: not bound

        // Does what the line of now says, once. The others stop talking
        void update(Registry& registry, const DialogueRunner& runner);
        // false: not one of these (emotion, gesture, look)
        bool handleCommand(Registry& registry, const DialogueCommand& command);

    private:
        // An "emotion", a "gesture" or a "look"
        void act(Registry& registry, std::string_view kind, std::string_view name, std::string_view what,
                 float weight) const;

        void lookAtSpeaker(Registry& registry, Entity speaker);
        void lookAway(Registry& registry);

        std::map<std::string, Entity, std::less<>> m_actors;
        Entity m_speaker = kNullEntity, m_before = kNullEntity; // The two that spoke last
        bool m_looking = false;
        const DialogueRunner* m_runner = nullptr; // Only to know if it's another one
        std::uint64_t m_said = 0;
    };

} // namespace mge::narrative
