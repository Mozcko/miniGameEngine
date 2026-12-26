#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/Json.h>
#include <mge/core/anim/LipSync.h>
#include <mge/core/anim/Overlay.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

// Faces that act (#543): emotions that blend into each other, eyes that blink and never stay quite still.
//
//     Face& face = registry.add<Face>(character);
//     face.rig = FaceRig::arkit();                    // Or FaceRig::load("people/ana.face.json")
//     face.feel("angry", 0.8f);                       // From what it feels now, in 0.35 s
//     updateFaces(registry, dt);                      // Each frame, before updateSkinnedModels
//
// It writes into the AnimationOverlay of the character. What each one does goes over the ones before, target
// by target: the animation, emotions, the mouth that speaks (LipSync), blinks and eyes. So an angry mouth
// still says every word, and squinting eyes still blink.
namespace mge {

    class Registry;
    class World;

    // What an emotion does to a face when it is all there
    struct Emotion {
        struct Target { // A morph target
            std::string name;
            float value = 1.0f;
        };
        struct Turn { // A joint. Degrees around the axes of the character: x nods, y turns, z tilts
            std::string joint;
            glm::vec3 degrees{0.0f};
        };
        std::vector<Target> targets;
        std::vector<Turn> turns;
    };

    // What there is in the face of a model. `*.face.json`:
    // {"format": "mge-face",
    //  "emotions": {"angry": {"targets": {"browDown": 1, "frown": 0.6}, "turns": {"head": [8, 0, 0]}}},
    //  "visemes": {"jawOpen": {"aa": 0.8, "O": 0.5}},          // Or "arkit", or "oculus"
    //  "jaw": {"joint": "jaw", "degrees": 18, "axis": [1, 0, 0]},
    //  "blink": ["blink_l", "blink_r"], "eyes": ["eye_l", "eye_r"],
    //  "look": {"left": ["look_l"], "right": ["look_r"], "up": ["look_u"], "down": ["look_d"], "degrees":
    //  30}}
    struct FaceRig {
        std::map<std::string, Emotion, std::less<>> emotions;
        VisemeSet visemes;              // For LipSync::shapes
        std::vector<std::string> blink; // Targets that close the eyes
        std::vector<std::string> eyes;  // Joints that turn
        struct Look {                   // Targets that move the eyes, of faces without joints for them
            std::vector<std::string> left, right, up, down; // Of the character
            float degrees = 30.0f;                          // What they turn at 1
        };
        Look look;

        static FaceRig arkit(); // happy, sad, angry, afraid, surprised, disgusted
        // That one if the model has its targets; otherwise only the visemes that it has
        static FaceRig forTargets(const std::vector<std::string>& targets);

        json::Value toJson() const;
        // On error returns nothing and says why
        static std::optional<FaceRig> parse(std::string_view text, std::string* error = nullptr);
        // Relative to the asset root, also in packs. Nothing, and a log, if it can't be read
        static std::optional<FaceRig> load(const std::string& path);
    };
    void registerFaceLoader(AssetManager& assets); // assets.load<FaceRig>("people/ana.face.json")

    // Several emotions at once, on the way from one to another. What is missing for 1 is the face without any
    struct EmotionWeight {
        std::string emotion;
        float weight = 0.0f;
    };
    using EmotionMix = std::vector<EmotionWeight>;
    // From a mix (t = 0) to a single one at this intensity (t = 1); empty: to none
    EmotionMix blendEmotions(const EmotionMix& from, std::string_view emotion, float intensity, float t);

    // ECS component, on the root of a character. Its overlay is added if it has none
    class Face {
    public:
        FaceRig rig;

        // Seconds between blinks, more or less, and how long one takes. 0: none
        float blinkEvery = 3.8f;
        float blinkSeconds = 0.17f;
        // Eyes jump a little from one point to another. 0: they are still
        float glanceEvery = 1.1f;
        float glanceDegrees = 2.5f;
        glm::vec2 gaze{0.0f};   // Where they look: degrees to the left of the character, and up
        std::uint32_t seed = 0; // Of the blinks and glances; 0: one that depends on the entity

        // Empty, "none" or "neutral": no emotion. false, a log, and no change: the rig
        // doesn't have it
        bool feel(std::string_view emotion, float intensity = 1.0f, float seconds = 0.35f);
        bool knows(std::string_view emotion) const; // Also that of no emotion
        void relax(float seconds = 0.5f) { feel({}, 0.0f, seconds); }
        void blink(); // Now

        // Somebody else says what it feels, each frame: a cutscene. Until feel() or release()
        void hold(EmotionMix mix);
        void release(float seconds = 0.35f); // Back to what it felt
        bool held() const { return m_held; }

        void update(float dt);
        const EmotionMix& mix() const { return m_mix; }
        float lids() const { return m_lids; }            // 1: closed
        const glm::vec2& eyes() const { return m_eyes; } // The gaze with its glances

    private:
        void fadeTo(std::string_view emotion, float intensity, float seconds);

        std::string m_emotion;
        float m_intensity = 0.0f;
        EmotionMix m_mix, m_from;
        float m_fade = 1.0f; // How much of the way from m_from
        float m_fadeSeconds = 0.0f;
        bool m_held = false;

        double m_time = 0.0;
        double m_blinkAt = -10.0; // The one that was asked for
        float m_lids = 0.0f;
        glm::vec2 m_eyes{0.0f};
    };

    void applyFace(const FaceRig& rig, const EmotionMix& mix, float lids, const glm::vec2& eyes,
                   AnimationOverlay& overlay);
    void updateFaces(Registry& registry, float dt);
    void addFaceSystem(World& world); // In the Update phase

} // namespace mge
