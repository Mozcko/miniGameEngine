#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/Json.h>
#include <mge/core/anim/LipSync.h>
#include <mge/core/math/Easing.h>
#include <mge/narrative/QuickTime.h>
#include <mge/narrative/ShotDirector.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Cutscenes as data (#541): sections with tracks for the camera, what actors play and where they are, faces,
// lines, sounds and events. `*.cutscene.json`, format "mge-cutscene", schema
// docs/schemas/cutscene.schema.json.
//
//     {"format": "mge-cutscene", "shots": {"wide": {...}, "ana": {...}}, "sections": {
//         "main": {"tracks": [
//             {"type": "camera", "keys": [{"time": 0, "shot": "wide", "blend": 1}, {"time": 3, "shot":
//             "ana"}]},
//             {"type": "animation", "actor": "Ana", "clips": [{"time": 0, "clip": "sit", "in": 0.3}]},
//             {"type": "line", "cues": [{"time": 1, "speaker": "Ana", "text": "You came.", "voice":
//             "ana_1"}]},                                                      // And her mouth says it
//             {"type": "emotion", "actor": "Ana", "keys": [{"time": 1, "emotion": "happy", "intensity":
//             0.6}]},
//             {"type": "dialogue", "cues": [{"time": 4, "node": "Answer"}]}],   // Waits for the choice
//             "next": "goodbye"},
//         "angry": {...}, "goodbye": {...}}}
//
// CutscenePlayer plays it. A file with a single section can have its "tracks" at the top: section "main".
namespace mge::narrative {

    // `ease` is that of the way from the key before
    struct CutsceneCurveKey {
        float time = 0.0f;
        float value = 0.0f;
        ease::Ease ease = ease::Ease::InOutSine;
    };

    struct CutsceneCameraKey {
        float time = 0.0f;
        // The name; of one that is written here, a name of its own. "speaker", unless there is a shot with
        // that name: from here on, while a dialogue goes on, whoever speaks (DialogueCamera)
        std::string shot;
        float blend = 0.0f; // Seconds from what the camera had before; 0: a cut
        ease::Ease ease = ease::Ease::InOutSine;
    };

    // What is in focus from here on (#547), instead of what the shots say
    struct CutsceneFocus {
        float time = 0.0f;
        ShotFocus focus; // `on` can also be "shot": what they say, again
        float fadeIn = 0.0f;
        ease::Ease ease = ease::Ease::InOutSine;
    };

    struct CutsceneShake {
        float time = 0.0f;
        float strength = 0.5f; // 1: an explosion near by
        float seconds = 0.6f;
    };

    // What the key doesn't say is as in the one before; as when the section started, for the first one
    struct CutsceneTransformKey {
        float time = 0.0f;
        std::optional<glm::vec3> position;
        std::optional<glm::quat> rotation; // JSON: degrees [x, y, z], turned in the order z, x, y
        std::optional<glm::vec3> scale;
        ease::Ease ease = ease::Ease::Linear;
    };

    struct CutsceneClip {
        float time = 0.0f;
        std::string clip;
        float duration = 0.0f; // 0: until the next one of the track has faded in, or the end of the section
        float fadeIn = 0.25f;
        float fadeOut = 0.0f;
        float speed = 1.0f;
        float offset = 0.0f; // Seconds of the clip that are skipped
        float weight = 1.0f;
        bool loop = false;
        std::string joint; // Only this joint and those below
    };

    // What an actor with a Face feels from here on (#543)
    struct CutsceneEmotion {
        float time = 0.0f;
        std::string emotion; // Of its FaceRig; empty or "none": no emotion
        float intensity = 1.0f;
        float fadeIn = 0.35f;
    };

    // A gesture that an actor with BodyGestures knows (#544)
    struct CutsceneGesture {
        float time = 0.0f;
        std::string name;
        float weight = 1.0f;
    };

    // Where an actor with an Attention looks from here on (#545), also in the sections that follow
    struct CutsceneLook {
        float time = 0.0f;
        std::string target; // An actor, or "camera". Empty or "none": wherever the animation looks
        std::optional<glm::vec3> position{}; // From the target, in its axes; without one, in the world
        float weight = 1.0f;
        float fadeIn = 0.5f; // Of the head. The eyes get there before

        bool none() const { return (target.empty() || target == "none") && !position; }
    };

    // What an actor with a Staging does from here on (#546), also in the sections that follow: it goes to a
    // mark of the Stage, or to somebody, turns, stands up from where it sits, or is already somewhere
    struct CutsceneStaging {
        enum class Act : std::uint8_t {
            Walk,
            Turn,
            Stand,
            Place // At once
        };
        float time = 0.0f;
        Act act = Act::Walk;
        std::string to; // A mark or an actor
        std::optional<glm::vec3> position{};
        std::optional<float> facing{}; // Degrees: 0 looks along +Z, 90 along +X
        std::string gait = "walk";
        float seconds = 0.0f;  // To be there after this time. 0: as long as it takes
        float distance = 1.0f; // To an actor: how far from it one stops
    };

    struct CutsceneCue {
        enum class Type : std::uint8_t {
            Sound,    // id
            Line,     // speaker, text, id (localization), voice, duration
            Dialogue, // id: the node. The cutscene waits for its end, unless `hold` is false
            Qte,      // id: which one, `rate`, and the sections where it goes. It ends before the section
            Event     // id, args
        };
        Type type = Type::Event;
        float time = 0.0f;
        std::string id;
        std::string speaker;
        std::string text;
        std::string voice;
        float duration = 0.0f;
        std::vector<std::string> args;
        bool hold = true;
        float rate = 1.0f; // Of the cutscene until the QTE is over: 0.25 is slow motion, 0 waits for it
        std::string success, fail; // Sections. Empty: it goes on
    };

    struct CutsceneSection {
        struct AnimationTrack {
            std::string actor;
            std::vector<CutsceneClip> clips;
        };
        struct TransformTrack {
            std::string actor;
            std::vector<CutsceneTransformKey> keys;
        };
        struct MorphTrack {
            std::string actor;
            std::string target;
            std::vector<CutsceneCurveKey> keys;
        };
        // For the LipSync of the actor (#542). Speakers without a track of their own have one from their
        // lines
        struct VisemeCue {
            float time = 0.0f;
            std::shared_ptr<const VisemeTrack> track;
        };
        struct SpeechTrack {
            std::string actor;
            std::vector<VisemeCue> cues;
            bool fromLines = false;
        };
        struct EmotionTrack {
            std::string actor;
            std::vector<CutsceneEmotion> keys;
        };
        struct GestureTrack {
            std::string actor;
            std::vector<CutsceneGesture> cues;
        };
        struct LookTrack {
            std::string actor;
            std::vector<CutsceneLook> keys;
        };
        struct StagingTrack {
            std::string actor;
            std::vector<CutsceneStaging> keys;
        };
        float duration = 0.0f; // From its tracks, if the file doesn't say it
        std::string next;      // Empty: the cutscene ends
        // By time
        std::vector<CutsceneCameraKey> camera;
        std::vector<CutsceneFocus> focus;
        std::vector<CutsceneShake> shakes;
        std::vector<CutsceneCue> cues;
        std::vector<AnimationTrack> animations;
        std::vector<TransformTrack> transforms;
        std::vector<MorphTrack> morphs;
        std::vector<SpeechTrack> visemes;
        std::vector<EmotionTrack> emotions; // One for each actor
        std::vector<GestureTrack> gestures;
        std::vector<LookTrack> looks;       // One for each actor
        std::vector<StagingTrack> stagings; // One for each actor, and it can't have a transform, too
        std::map<std::string, std::vector<CutsceneCurveKey>, std::less<>> values;
    };

    struct Cutscene {
        ShotManifest shots; // Without timelines
        std::map<std::string, CutsceneSection, std::less<>> sections;
        std::map<std::string, QteDef, std::less<>> qtes; // Also for the <<qte name>> of its dialogues
        std::string start;                               // "main", or what the file says
        std::string language;  // Of what is said, for the mouths: "en" (also if it's empty) or "es"
        float blendOut = 0.0f; // Seconds at the end in which the camera goes back to the game

        const CutsceneSection* find(std::string_view section) const;
        std::vector<std::string>
        actors() const; // Those of its tracks and shots, and who they look at, sorted
    };

    float sampleCurve(const std::vector<CutsceneCurveKey>& keys, float time);

    // For the files that it names, such as "shots": "office.shots.json" for several cutscenes, or those of
    // visemes: their JSON. Without it, they are an error
    using CutsceneFileReader = std::function<std::optional<json::Value>(const std::string& path)>;
    // On error returns nothing and appends "path: message" lines to `errors` (if given)
    std::optional<Cutscene> parseCutscene(const json::Value& value,
                                          std::vector<std::string>* errors = nullptr,
                                          const CutsceneFileReader& readFile = {});
    json::Value cutsceneSchema(); // `mge validate --print-schema cutscene`

    // From a file, also in packs, with the one of its shots, which is relative to it. Nothing, and a log, if
    // it can't be read
    std::optional<Cutscene> loadCutscene(const std::string& path);
    // assets.load<Cutscene>("cutscenes/intro.cutscene.json"); players follow its hot reload
    void registerCutsceneLoader(AssetManager& assets);

} // namespace mge::narrative
