#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/Json.h>
#include <mge/core/Sequence.h>
#include <mge/core/Tween.h>
#include <mge/core/dialogue/Dialogue.h>
#include <mge/core/ecs/Entity.h>
#include <mge/core/math/Easing.h>
#include <mge/narrative/ShotCamera.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace mge {
    class Registry;
}

namespace mge::narrative {

    // Colour grading target of a shot. Same fields as mge::ColorGrade (mge_graphics); mge_narrative is
    // headless, so the game copies it over: `post.settings().grade = {g.contrast, g.saturation, …}`.
    struct ShotGrade {
        float contrast = 1.0f;
        float saturation = 1.0f;
        float temperature = 0.0f;
        float tint = 0.0f;
        glm::vec3 lift{0.0f};
        glm::vec3 gamma{1.0f};
        glm::vec3 gain{1.0f};
        bool operator==(const ShotGrade& o) const;
    };
    ShotGrade mixGrades(const ShotGrade& a, const ShotGrade& b, float t);

    // A light the shot wants (the game maps names onto its light entities)
    struct LightCue {
        std::string name;
        glm::vec3 color{1.0f};
        float intensity = 1.0f;
    };

    struct ShotDef {
        glm::vec3 position{0.0f};
        glm::vec3 target{0.0f, 0.0f, -1.0f};
        std::string subject;                // It follows the face of somebody (JSON: a name as "target")
        std::optional<ShotFraming> framing; // From where people are, instead of all that (JSON: "frame")
        float fovY = 0.7853982f;            // Radians (JSON: "fov" in degrees)
        float roll = 0.0f;                  // Radians (JSON: degrees), clockwise
        float duration = 0.0f;              // Transition seconds for <<shot>>; 0 = cut
        ease::Ease ease = ease::Ease::InOutSine;
        float letterbox = 0.0f;     // Target aspect of the visible band (2.39 = scope); 0 = no bars
        std::string grade;          // Grade preset name (empty = keep)
        float gradeSeconds = -1.0f; // < 0 = the shot's duration
        std::vector<LightCue> lights;
        // While it lasts (#547)
        ShotMove move;
        CameraNoise handheld; // Seed 0: another one for each shot
        std::optional<ShotFocus> focus;
    };

    // A timeline step: a director verb and its arguments, the same as a Yarn command
    using TimelineStep = DialogueCommand;

    // Shot manifest (`*.shots.json`, format "mge-shots", schema docs/schemas/shots.schema.json, #413)
    struct ShotManifest {
        std::map<std::string, ShotDef, std::less<>> shots;
        std::map<std::string, ShotGrade, std::less<>> grades;
        std::map<std::string, std::vector<TimelineStep>, std::less<>> timelines;
    };
    // Parses and checks references (grades of shots, shots and verbs of timelines). On error returns nothing
    // and appends "path: message" lines to `errors` (if given).
    std::optional<ShotManifest> parseShotManifest(const json::Value& value,
                                                  std::vector<std::string>* errors = nullptr);
    // The JSON Schema of the format (`mge validate --print-schema shots`)
    json::Value shotManifestSchema();
    // Verbs the director handles: shot, cut, grade, wait, sfx, voice, timeline, letterbox, light,
    // focus, shake
    bool isDirectorVerb(const std::string& verb);

    // Shot manifest as an asset (hot reload through AssetManager, #362)
    struct ShotManifestAsset {
        json::Value data;
    };
    void registerShotManifestLoader(AssetManager& assets);

    // What the game does on its side (sound, voice, lights, unknown verbs)
    struct DirectorEvent {
        enum class Type : std::uint8_t {
            Sfx,
            Voice,
            Light,
            Command // A verb the director doesn't know (from a timeline)
        };
        Type type = Type::Command;
        std::string id; // Sfx/voice id, light name, or the command name
        LightCue light; // Light
        DialogueCommand command;
    };

    // The current framing, blended (#413)
    struct ShotState {
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        float fovY = 0.7853982f;
        float letterbox = 0.0f; // Target aspect (0 = none); see letterboxBars
        ShotGrade grade;
        ShotLens lens;    // What is in focus; ShotLook.h has it and the grade for a PostProcess
        std::string shot; // Name of the last shot asked for
    };
    ShotState mixShots(const ShotState& a, const ShotState& b, float t);
    // The framing of a shot by itself, `seconds` after it started; its grade is only a name
    // (manifest.grades). Without those it shows, it is where `position` and `target` say
    ShotState shotState(const ShotDef& def, const std::string& name = {}, float seconds = 0.0f,
                        const ShotSubjects& subjects = {});
    void sway(ShotState& state, const CameraSway& sway); // Moves its camera, in its own axes
    // Height of each bar as a fraction of the screen for a letterbox aspect on a screen aspect (0 when wider)
    float letterboxBars(float letterboxAspect, float screenAspect);

    // Drives camera framing, letterbox, grading and timelines from data (#413). Headless and deterministic:
    // step it with dt. Yarn commands go through handleCommand; while blocking() (a <<wait>>), hold the
    // dialogue — frames keep running, nothing sleeps.
    //
    //     ShotDirector director(assets.load<ShotManifestAsset>("cinematics/office.shots.json"));
    //     ... each frame: director.update(dt); director.apply(registry, camera);
    //     if (step == Step::Command && director.handleCommand(runner.command())) step = Step::None;
    //     if (!director.blocking()) step = runner.advance();
    class ShotDirector {
    public:
        ShotDirector() = default;
        explicit ShotDirector(Handle<ShotManifestAsset> manifest) : m_asset(std::move(manifest)) {}

        void setManifest(ShotManifest manifest);
        const ShotManifest& manifest() const { return m_manifest; }
        // Picks up a reloaded asset (also done by update); true when a new manifest was applied
        bool refresh();
        std::uint32_t manifestVersion() const { return m_appliedVersion; }

        // Where those that the shots name are, such as DialogueStage::subjects(registry)
        void setSubjects(ShotSubjects subjects) { m_subjects = std::move(subjects); }

        // Verbs: shot/cut name, grade preset [seconds], wait seconds, sfx id, voice line_id, timeline name,
        // letterbox aspect [seconds], light name, focus name|metres|target|none [seconds],
        // shake strength [seconds]. Returns false for other commands (left to the game).
        bool handleCommand(const DialogueCommand& command);
        bool shot(const std::string& name);
        bool cut(const std::string& name);
        bool grade(const std::string& preset, float seconds = 0.0f);
        bool playTimeline(const std::string& name);
        void stopTimeline();
        void focus(const ShotFocus& on, float seconds = 0.0f); // Until the next shot
        void shake(float strength, float seconds = 0.6f);      // 1: an explosion near by
        void wait(float seconds);

        void update(float dt);
        // Writes position/rotation into the camera's Transform and fovY into its Camera (when present)
        void apply(Registry& registry, Entity camera) const;

        const ShotState& state() const { return m_state; }
        bool blocking() const { return m_waitLeft > 0.0f || timelinePlaying(); }
        bool timelinePlaying() const { return m_timeline && !m_timeline->finished(); }
        bool transitioning() const { return m_cameraActive; }
        // Events since the last call
        std::vector<DirectorEvent> takeEvents();

    private:
        void startShot(const ShotDef& def, const std::string& name, bool cut);
        void startGrade(const ShotGrade& target, float seconds);
        void startLetterbox(float aspect, float seconds);

        ShotState viewOf(const ShotDef& def, const std::string& name, float seconds) const;
        void moveCamera(float dt);

        ShotSubjects m_subjects;
        Handle<ShotManifestAsset> m_asset;
        std::uint32_t m_appliedVersion = 0;
        ShotManifest m_manifest;
        ShotState m_state;
        ShotState m_from;
        ShotDef m_toShot, m_fromShot;
        std::string m_fromName;
        bool m_hasShot = false, m_fromMoves = false;  // It goes on while it blends: not m_from
        float m_seconds = 0.0f, m_fromSeconds = 0.0f; // Since they started
        ShotLens m_lensFrom;
        Tween<float> m_focusing;
        bool m_focusActive = false;
        float m_shake = 0.0f, m_shakeSeconds = 0.0f, m_sinceShake = 0.0f;
        std::uint32_t m_shakes = 0;
        Tween<float> m_camera;
        bool m_cameraActive = false;
        bool m_gradeActive = false;
        bool m_letterboxActive = false;
        ShotGrade m_gradeFrom, m_gradeTo;
        Tween<float> m_grade;
        float m_letterboxFrom = 0.0f, m_letterboxTo = 0.0f;
        Tween<float> m_letterbox;
        float m_waitLeft = 0.0f;
        std::optional<Sequence> m_timeline;
        std::vector<DirectorEvent> m_events;
    };

} // namespace mge::narrative
