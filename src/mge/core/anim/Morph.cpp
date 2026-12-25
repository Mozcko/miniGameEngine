#include <mge/core/anim/Morph.h>

#include <mge/core/ScratchVector.h>

#include <mge/core/anim/Animator.h>
#include <mge/core/ecs/Registry.h>

#include <algorithm>
#include <cmath>

namespace mge {

    void applyMorphTargets(std::vector<glm::vec3>& positions, std::vector<glm::vec3>& normals,
                           const std::vector<MorphTarget>& targets, const std::vector<float>& weights) {
        const std::size_t count = std::min(targets.size(), weights.size());
        for (std::size_t t = 0; t < count; ++t) {
            const float w = weights[t];
            if (w == 0.0f) continue;
            const MorphTarget& target = targets[t];
            const std::size_t np = std::min(positions.size(), target.positions.size());
            for (std::size_t v = 0; v < np; ++v) positions[v] += w * target.positions[v];
            const std::size_t nn = std::min(normals.size(), target.normals.size());
            for (std::size_t v = 0; v < nn; ++v) normals[v] += w * target.normals[v];
        }
        for (glm::vec3& n : normals) {
            const float len = glm::length(n);
            if (len > 1e-8f) n /= len;
        }
    }

    int selectMorphTargets(const std::vector<float>& weights, std::uint32_t* indices, float* values,
                           int maxTargets) {
        int count = 0;
        for (std::size_t i = 0; i < weights.size(); ++i) {
            const float w = weights[i];
            if (w == 0.0f) continue;
            // Insertion into the list sorted by descending |weight|; ties keep the lower index first
            int at = count;
            while (at > 0 && std::abs(values[at - 1]) < std::abs(w)) --at;
            if (at >= maxTargets) continue;
            const int last = std::min(count, maxTargets - 1);
            for (int k = last; k > at; --k) {
                indices[k] = indices[k - 1];
                values[k] = values[k - 1];
            }
            indices[at] = static_cast<std::uint32_t>(i);
            values[at] = w;
            count = std::min(count + 1, maxTargets);
        }
        return count;
    }

    const MorphChannel* MorphClip::find(int node) const {
        for (const MorphChannel& c : channels)
            if (c.node == node) return &c;
        return nullptr;
    }

    void sampleMorphChannel(const MorphChannel& c, float t, std::vector<float>& weights) {
        const std::size_t keys = c.times.size();
        const auto n = static_cast<std::size_t>(std::max(c.targetCount, 0));
        const bool cubic = c.interpolation == AnimationInterpolation::CubicSpline;
        const std::size_t stride = cubic ? n * 3 : n; // Floats per key
        if (keys == 0 || n == 0 || c.values.size() < keys * stride) return;
        const std::size_t out = std::min(n, weights.size());
        const std::size_t valueOffset = cubic ? n : 0; // Inside a key: in-tangents, values, out-tangents
        const auto keyValue = [&](std::size_t key, std::size_t target) {
            return c.values[key * stride + valueOffset + target];
        };
        if (t <= c.times.front() || keys == 1) {
            for (std::size_t i = 0; i < out; ++i) weights[i] = keyValue(0, i);
            return;
        }
        if (t >= c.times.back()) {
            for (std::size_t i = 0; i < out; ++i) weights[i] = keyValue(keys - 1, i);
            return;
        }
        const std::size_t k1 =
            static_cast<std::size_t>(std::upper_bound(c.times.begin(), c.times.end(), t) - c.times.begin());
        const std::size_t k0 = k1 - 1;
        const float t0 = c.times[k0];
        const float dt = c.times[k1] - t0;
        const float u = dt > 0.0f ? (t - t0) / dt : 0.0f;
        for (std::size_t i = 0; i < out; ++i) {
            const float a = keyValue(k0, i);
            const float b = keyValue(k1, i);
            switch (c.interpolation) {
            case AnimationInterpolation::Step: weights[i] = a; break;
            case AnimationInterpolation::Linear: weights[i] = a + (b - a) * u; break;
            case AnimationInterpolation::CubicSpline: {
                // Hermite with the glTF tangents scaled by the key interval
                const float outTangent = c.values[k0 * stride + 2 * n + i] * dt;
                const float inTangent = c.values[k1 * stride + i] * dt;
                const float u2 = u * u, u3 = u2 * u;
                weights[i] = (2 * u3 - 3 * u2 + 1) * a + (u3 - 2 * u2 + u) * outTangent +
                             (-2 * u3 + 3 * u2) * b + (u3 - u2) * inTangent;
                break;
            }
            }
        }
    }

    bool sampleMorphClip(const MorphClip& clip, int node, float time, bool loop,
                         std::vector<float>& weights) {
        const MorphChannel* channel = clip.find(node);
        if (!channel) return false;
        float t = time;
        if (clip.duration > 0.0f) {
            if (loop) {
                t = std::fmod(time, clip.duration);
                if (t < 0.0f) t += clip.duration;
            } else {
                t = std::clamp(time, 0.0f, clip.duration);
            }
        }
        sampleMorphChannel(*channel, t, weights);
        return true;
    }

    int MorphWeights::find(std::string_view name) const {
        for (std::size_t i = 0; i < names.size(); ++i)
            if (names[i] == name) return static_cast<int>(i);
        return -1;
    }

    bool setMorphWeight(Registry& registry, Entity entity, std::string_view name, float value) {
        MorphWeights* morph = registry.tryGet<MorphWeights>(entity);
        if (!morph) return false;
        const int index = morph->find(name);
        if (index < 0) return false;
        if (morph->weights.size() <= static_cast<std::size_t>(index))
            morph->weights.resize(static_cast<std::size_t>(index) + 1, 0.0f);
        morph->weights[static_cast<std::size_t>(index)] = value;
        return true;
    }

    namespace {
        int stateClip(const AnimatorState& state) {
            if (state.clip >= 0) return state.clip;
            if (!state.blendSpace2D.empty()) return state.blendSpace2D.points.front().clip;
            if (!state.blendSpace.empty()) return state.blendSpace.points.front().second;
            return -1;
        }

        bool sampleState(const std::vector<MorphClip>& clips, const AnimatorState& state, float time,
                         int node, std::vector<float>& weights) {
            const int clip = stateClip(state);
            if (clip < 0 || static_cast<std::size_t>(clip) >= clips.size()) return false;
            return sampleMorphClip(clips[static_cast<std::size_t>(clip)], node, time, state.loop, weights);
        }
    } // namespace

    bool evaluateMorphAnimator(const Animator& animator, const std::vector<MorphClip>& clips, int node,
                               std::vector<float>& weights) {
        if (!animator.valid() || animator.layerCount() == 0) return false;
        const AnimatorLayerState& layer = animator.layer(0);
        const AnimatorLayer& desc = animator.controller().layers.front();
        if (layer.state < 0 || static_cast<std::size_t>(layer.state) >= desc.states.size()) return false;
        const bool current =
            sampleState(clips, desc.states[static_cast<std::size_t>(layer.state)], layer.time, node, weights);
        if (!layer.inTransition() || static_cast<std::size_t>(layer.previousState) >= desc.states.size())
            return current;
        ScratchVector<float> scratchFrom;
        std::vector<float>& from = *scratchFrom;
        from = weights;
        if (!sampleState(clips, desc.states[static_cast<std::size_t>(layer.previousState)],
                         layer.previousTime, node, from))
            return current;
        const float w = layer.weight();
        for (std::size_t i = 0; i < weights.size() && i < from.size(); ++i)
            weights[i] = from[i] + (weights[i] - from[i]) * w;
        return true;
    }

} // namespace mge
