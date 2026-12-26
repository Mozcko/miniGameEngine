#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/Json.h>
#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Overlay.h>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

// Gestures (#544): short movements over whatever a character is doing. It nods while it sits, walks or talks.
//
//     BodyGestures& gestures = registry.add<BodyGestures>(character);
//     gestures.library = GestureLibrary::basic("head", "shoulder_l", "shoulder_r");  // nod, shake, tilt,
//     shrug gestures.library.gestures["point"] = BodyGesture::fromClip("point", "chest");  // A clip of the
//     model gestures.library.useClips(model.skins[0].clips); gestures.play("nod");
//     updateBodyGestures(registry, dt);               // Each frame, before updateSkinnedModels
namespace mge {

    class Registry;
    class World;

    struct BodyGesture {
        // A clip of the model, by name...
        std::string clip;
        std::string joint; // Only this joint and those below; empty: all that the clip moves
        LayerBlend blend = LayerBlend::Additive;
        float speed = 1.0f; // Of the clip

        // ... or joints that turn, or both. In degrees around the axes of the character: x nods, y turns,
        // z tilts
        struct Key {
            float time = 0.0f;
            glm::vec3 degrees{0.0f};
        };
        struct Turn {
            std::string joint;
            std::vector<Key> keys; // By time; before the first one and after the last one, as they are
        };
        std::vector<Turn> turns;

        float weight = 1.0f;
        float fadeIn = 0.15f;
        float fadeOut = 0.25f;
        float seconds = 0.0f; // How long it takes. 0: until the last key; for clips, see useClips()

        static BodyGesture fromClip(std::string clip, std::string joint = {},
                                    LayerBlend blend = LayerBlend::Additive);
        float duration() const;
    };

    // What a character knows. `*.gestures.json`:
    // {"format": "mge-gestures", "gestures": {
    //   "nod":   {"turns": {"head": [[0, [0, 0, 0]], [0.2, [12, 0, 0]], [0.5, [0, 0, 0]]]}},
    //   "point": {"clip": "point", "joint": "chest", "blend": "additive", "in": 0.2, "out": 0.3}}}
    // "blend": "replace", "additive" or "additiveFromRest". Also "seconds", "speed" and "weight"
    struct GestureLibrary {
        std::map<std::string, BodyGesture, std::less<>> gestures;

        // Without clips, for any skeleton: nod, shake and tilt for the head, shrug for the shoulders. Those
        // of the joints that are empty are left out
        static GestureLibrary basic(const std::string& head, const std::string& shoulderLeft = {},
                                    const std::string& shoulderRight = {});
        // How long the gestures of clips take, for those that don't say it
        void useClips(const std::vector<AnimationClip>& clips);
        const BodyGesture* find(std::string_view name) const; // Null: unknown

        json::Value toJson() const;
        // On error returns nothing and says why
        static std::optional<GestureLibrary> parse(std::string_view text, std::string* error = nullptr);
        // Relative to the asset root, also in packs. Nothing, and a log, if it can't be read
        static std::optional<GestureLibrary> load(const std::string& path);
    };
    void registerBodyGestureLoader(
        AssetManager& assets); // assets.load<GestureLibrary>("people/ana.gestures.json")

    // ECS component, on the root of a character. Its overlay is added if it has none
    class BodyGestures {
    public:
        GestureLibrary library;

        // Several can play at once; one that is already playing starts again. `from`: seconds of it that have
        // passed. false, and a log: it isn't in the set, or nobody knows how long it takes
        bool play(std::string_view name, float weight = 1.0f, float from = 0.0f);
        void stop(std::string_view name = {}); // It fades out; empty: all of them
        bool playing(std::string_view name = {}) const;

        void update(float dt);
        void apply(AnimationOverlay& overlay) const; // With the source Gesture

    private:
        struct Playing {
            std::string name;
            float weight = 1.0f;
            float time = 0.0f;
            float stopped = -1.0f; // When it was told to stop
        };
        std::vector<Playing> m_playing;
    };

    // One moment of a gesture, `time` seconds after it started
    void applyGesture(const BodyGesture& gesture, float time, float weight, AnimationOverlay& overlay,
                      OverlaySource source = OverlaySource::Gesture);
    void updateBodyGestures(Registry& registry, float dt);
    void addBodyGestureSystem(World& world); // In the Update phase

} // namespace mge
