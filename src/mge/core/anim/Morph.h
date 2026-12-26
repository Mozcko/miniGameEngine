#pragma once

// Morph targets (blend shapes, #368, headless): per-vertex deltas blended by weights, weight animation
// channels (glTF "weights" path) and the MorphWeights component games drive from code or clips.

#include <mge/core/anim/AnimationClip.h>
#include <mge/core/ecs/Entity.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

namespace mge {

    class Animator;
    class Registry;

    // Targets blended per draw on the GPU (the ones with the largest |weight|)
    inline constexpr int kMaxMorphTargetsPerDraw = 8;

    // One target of a mesh: deltas added to the base vertices, weighted (empty = that attribute is not
    // moved). Same vertex order as the mesh.
    struct MorphTarget {
        std::vector<glm::vec3> positions;
        std::vector<glm::vec3> normals;
        std::vector<glm::vec3> tangents; // Loaded for completeness; the renderer derives tangents itself
    };

    // CPU reference (and fallback): position/normal += Σ weight × delta; normals are re-normalised
    void applyMorphTargets(std::vector<glm::vec3>& positions, std::vector<glm::vec3>& normals,
                           const std::vector<MorphTarget>& targets, const std::vector<float>& weights);

    // The up to kMaxMorphTargetsPerDraw targets with the largest |weight| (zero weights skipped), by
    // descending |weight|. Returns how many were written to indices/values.
    int selectMorphTargets(const std::vector<float>& weights, std::uint32_t* indices, float* values,
                           int maxTargets = kMaxMorphTargetsPerDraw);

    // Animated weights of one node's mesh (glTF "weights" channel). values: per key `targetCount` weights
    // (CubicSpline: in-tangents, values, out-tangents, each `targetCount` long, per key)
    struct MorphChannel {
        int node = -1; // Who the weights belong to (the glTF node; MorphWeights::node)
        int targetCount = 0;
        AnimationInterpolation interpolation = AnimationInterpolation::Linear;
        std::vector<float> times;
        std::vector<float> values;
    };

    struct MorphClip {
        std::string name;
        float duration = 0.0f;
        std::vector<MorphChannel> channels;

        const MorphChannel* find(int node) const;
    };

    // Weights at clip time t (clamped to the keys); writes min(targetCount, weights.size()) entries
    void sampleMorphChannel(const MorphChannel& channel, float t, std::vector<float>& weights);
    // Samples clip's channel for `node` at an absolute time (wrapped when looping). false = no channel
    bool sampleMorphClip(const MorphClip& clip, int node, float time, bool loop, std::vector<float>& weights);

    // ECS component: the current weight of each target of the entity's mesh. `names` come from the asset
    // (glTF mesh extras.targetNames), `node` keys the animation channels. Games write `weights` directly or
    // with setMorphWeight; clips overwrite the animated ones each frame.
    struct MorphWeights {
        std::vector<std::string> names;
        std::vector<float> weights;
        int node = -1;

        // What an AnimationOverlay covers now, to put it back (Overlay.h)
        struct Overlaid {
            int index = 0;
            float below = 0.0f;
            float shown = 0.0f;
        };
        std::vector<Overlaid> overlaid{};

        int find(std::string_view name) const; // -1 if unknown
    };

    // Sets one weight by target name. false when the entity has no MorphWeights or no such target.
    bool setMorphWeight(Registry& registry, Entity entity, std::string_view name, float value);

    // Morph weights from an Animator's base layer: its current state's `clip` (into `clips`) at the state's
    // time, cross-faded with the previous state while transitioning. Blend-space states use their first
    // clip. false = nothing animated this node.
    bool evaluateMorphAnimator(const Animator& animator, const std::vector<MorphClip>& clips, int node,
                               std::vector<float>& weights);

} // namespace mge
