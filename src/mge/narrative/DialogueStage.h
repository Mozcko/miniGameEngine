#pragma once

#include <mge/core/anim/LipSync.h>
#include <mge/core/anim/Staging.h>
#include <mge/core/dialogue/Dialogue.h>
#include <mge/core/ecs/Entity.h>
#include <mge/narrative/ShotCamera.h>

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
    //     <<walk Ana door>>                          // Those with a Staging (#546), to a mark of `place`,
    //     <<walk Ben Ana run>>                       // or to a metre from somebody; also with which gait
    //     <<turn Ana Ben>>                           // To a mark or to somebody
    //     <<stand Ana>>                              // From where she sits
    //     <<place Ben bench>>                        // At once
    //     <<wait Ana>>                               // Until she's there; without a name, all of them
    //     Ana: Come in. #walk:door                   // Or while they talk; also #turn:Ben and #stand
    //
    // Those who have an Attention look at whoever speaks, who looks at the one who spoke before.
    // An emotion stays until the next one. Mouths follow the text, or the voice if the game has it.
    //
    //     DialogueStage stage;
    //     stage.bind("Ana", ana);                    // The root of a character: its Face, LipSync,
    //     Attention...
    //     ... each frame, also when it has ended, before updateStaging, updateAttention, updateFaces,
    //         updateBodyGestures and updateLipSync:
    //     while (runner.step() is a command && !stage.waiting(registry)) {
    //         stage.handleCommand(registry, runner.command());
    //         if (!stage.waiting(registry)) runner.advance();
    //     }
    //     stage.update(registry, runner);
    class DialogueStage {
    public:
        std::string language = "en"; // Of the texts, for the mouths: "en" or "es"
        // What its recorded voice says (`mge lipsync`). Null: from the text
        std::function<std::shared_ptr<const VisemeTrack>(const DialogueLine&)> voice;

        std::shared_ptr<const StageSet> place; // The marks, and where one can walk

        void bind(const std::string& name, Entity entity) { m_actors[name] = entity; }
        Entity actor(std::string_view name) const; // kNullEntity: not bound
        // For the shots of a ShotDirector or a DialogueCamera (#547). As long as this and the registry are
        // there
        ShotSubjects subjects(Registry& registry) const;

        // Does what the line of now says, once. The others stop talking
        void update(Registry& registry, const DialogueRunner& runner);
        // false: not one of these (emotion, gesture, look, walk, turn, stand, place, wait). `skipped`: only
        // for how it ends, as the events that a cutscene has skipped
        bool handleCommand(Registry& registry, const DialogueCommand& command, bool skipped = false);
        // For a <<wait>>: don't advance the dialogue yet
        bool waiting(Registry& registry);

    private:
        // An "emotion", a "gesture" or a "look"
        void act(Registry& registry, std::string_view kind, std::string_view name, std::string_view what,
                 float weight) const;

        void move(Registry& registry, std::string_view kind, std::string_view name, std::string_view to,
                  std::string_view gait, bool skipped) const;

        void lookAtSpeaker(Registry& registry, Entity speaker);
        void lookAway(Registry& registry);

        std::map<std::string, Entity, std::less<>> m_actors;
        Entity m_speaker = kNullEntity, m_before = kNullEntity; // The two that spoke last
        bool m_looking = false;
        const DialogueRunner* m_runner = nullptr; // Only to know if it's another one
        std::uint64_t m_said = 0;
        std::string m_awaited; // Whom one waits for. Empty: all
        bool m_waits = false;
    };

} // namespace mge::narrative
