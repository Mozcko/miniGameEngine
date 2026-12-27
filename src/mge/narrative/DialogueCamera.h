#pragma once

#include <mge/core/dialogue/Dialogue.h>
#include <mge/narrative/ShotCamera.h>
#include <mge/narrative/ShotDirector.h>

#include <cstdint>
#include <string>

namespace mge::narrative {

    // The camera of a conversation by itself (#547), with the rules of films: it cuts to whoever speaks, over
    // the shoulder of the other one, and never crosses the line between them. Who goes on speaking gets
    // closer; a quick answer doesn't cut at once; and while the player chooses, it shows who has to answer.
    //
    //     DialogueCamera camera;
    //     camera.player = "Ana";
    //     ... each frame:
    //     const ShotSubjects who = stage.subjects(registry);           // Of a DialogueStage
    //     camera.update(runner, who, view.position, dt);               // Where the camera is
    //     if (camera.shot()) view = camera.view(who);
    //
    // A line can say its own size: `Ana: No. #shot:close`, also wide, two, medium and over. In a cutscene it
    // is the shot "speaker", in the keys of its camera.
    class DialogueCamera {
    public:
        std::string player;    // Whom the options are of. Empty: it stays as it is
        bool opening = true;   // The first line of a conversation shows both of them
        float shortest = 1.2f; // Seconds of a shot, at least
        int closer = 3;        // The line in a row from which on a face fills the picture; 0: never
        float handheld = 0.4f; // See CameraNoise::handheld
        float drift = 0.12f;   // Metres that it goes closer, slowly
        float blur = 7.0f;     // Pixels, of what isn't whoever speaks; 0: all is sharp
        float scale = 1.0f;    // ShotFraming::scale

        // true: it has cut to another shot
        bool update(const DialogueRunner& runner, const ShotSubjects& subjects, const glm::vec3& camera,
                    float dt);
        void reset(); // Another conversation, from the start

        const ShotDef* shot() const { return m_cuts > 0 ? &m_shot : nullptr; } // Null: nobody has spoken yet
        float seconds() const { return m_seconds; }                            // Since it started
        const std::string& subject() const { return m_framing.of; }
        ShotState view(const ShotSubjects& subjects) const;

    private:
        void listen(const DialogueRunner& runner, const ShotSubjects& subjects);
        void cut(const ShotSubjects& subjects, const glm::vec3& camera);

        ShotFraming m_wanted, m_framing;
        ShotDef m_shot;
        std::string m_speaker, m_other; // The two that spoke last
        std::uint64_t m_heard = 0;
        int m_lines = 0; // In a row, of the same one
        std::uint32_t m_cuts = 0;
        float m_seconds = 0.0f;
    };

} // namespace mge::narrative
