#pragma once

#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Animator.h>
#include <mge/core/anim/Morph.h>
#include <mge/core/anim/Skeleton.h>
#include <mge/core/ecs/Entity.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <glm/gtc/quaternion.hpp>

// What plays over the animation that a character already has (#541): a cutscene that takes it over, a
// gesture, a face. The Animator, or whatever moves it, goes on below, so it comes back as soon as this fades
// out.
//
//     AnimationOverlay& over = registry.add<AnimationOverlay>(character);
//     over.play({"wave", time, false, weight});      // Each frame, after over.clear()
//
// It can be on the root of the character: updateSkinnedModels looks for it from each mesh up. Several systems
// can use one: each clears and adds only what is of its own source.
namespace mge {

    class Registry;

    // Who put it there; also the order in which they are applied. On a face, the later ones win: a mouth that
    // speaks over an emotion, a blink over both (#543)
    enum class OverlaySource : std::uint8_t {
        Game,
        Staging, // Walking to a mark, sitting (#546)
        Cutscene,
        Gesture,
        Emotion,
        Speech,
        Eyes
    };

    struct ClipPlay {
        std::string clip; // By name, in the clips of the model
        float time = 0.0f;
        bool loop = false; // Otherwise it stays on its last frame
        float weight = 1.0f;
        std::string joint{}; // Only this joint and those below; empty: all that the clip moves
        OverlaySource source = OverlaySource::Game;
        LayerBlend blend = LayerBlend::Replace;
        // This joint doesn't go along the ground with the clip, because the Transform does. Not for the
        // additive ones
        std::string root{};
    };

    struct MorphPlay {
        std::string target;
        float value = 0.0f;
        float weight = 1.0f; // 1: instead of what was there
        OverlaySource source = OverlaySource::Game;
    };

    // Turns a joint a little more than it is: a jaw, an eye
    struct JointTurn {
        std::string joint;
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f}; // In the space of its parent, after its own rotation
        float weight = 1.0f;
        OverlaySource source = OverlaySource::Game;
        // The axes of `turn` are those of the character in its rest pose (y up, z forwards), however its
        // bones were made, and not those of the parent
        bool character = false;
    };

    // ECS component
    struct AnimationOverlay {
        std::vector<ClipPlay> clips; // In the order in which they are applied
        std::vector<MorphPlay> morphs;
        std::vector<JointTurn> turns; // After the clips

        void play(ClipPlay clip); // After those of its source and the ones before
        // Instead of what its source has already set for that target or joint
        void set(MorphPlay morph);
        void turn(JointTurn joint);
        // The same each frame, without copying a name that is there already
        void set(std::string_view target, float value, float weight, OverlaySource source);
        void turn(std::string_view joint, const glm::quat& by, float weight, OverlaySource source,
                  bool character = false);
        // Together with what its source has set for that joint since clear()
        void addTurn(std::string_view joint, const glm::quat& by, float weight, OverlaySource source,
                     bool character = false);
        void clear(OverlaySource source = OverlaySource::Game);
        bool empty() const { return clips.empty() && morphs.empty() && turns.empty(); }
    };

    // Around the axes of the character: x nods, y turns, z tilts
    glm::quat turnFromDegrees(const glm::vec3& degrees);

    // That of the entity, or of the nearest one above it that has one. Null: none
    const AnimationOverlay* findOverlay(Registry& registry, Entity entity);

    // Over `pose`. Clips that aren't in the list are skipped
    void applyOverlay(const AnimationOverlay& overlay, const Skeleton& skeleton,
                      const std::vector<AnimationClip>& clips, Pose& pose);
    // Over the weights. They remember what was below: restoreMorphs() before the next frame puts it back,
    // except where something else has written since
    void applyOverlay(const AnimationOverlay& overlay, MorphWeights& morph);
    void restoreMorphs(MorphWeights& morph);

} // namespace mge
