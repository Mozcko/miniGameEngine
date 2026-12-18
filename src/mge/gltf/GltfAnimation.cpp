#include <mge/gltf/GltfAnimation.h>

#include <mge/core/Log.h>

#include <algorithm>

namespace mge {

    namespace {
        std::vector<int> nodeParents(const GltfModel& model) {
            std::vector<int> parents(model.nodes.size(), -1);
            for (std::size_t n = 0; n < model.nodes.size(); ++n)
                for (int child : model.nodes[n].children)
                    if (child >= 0 && std::size_t(child) < parents.size())
                        parents[std::size_t(child)] = int(n);
            return parents;
        }

        bool validSkin(const GltfModel& model, int skinIndex) {
            if (skinIndex < 0 || std::size_t(skinIndex) >= model.skins.size()) {
                MGE_LOG_ERROR("Gltf", "Skin index ", skinIndex, " out of range (", model.skins.size(),
                              " skins)");
                return false;
            }
            return true;
        }

        // node index → joint index of the skin (-1 = not a joint)
        std::vector<int> jointOfNode(const GltfModel& model, const GltfSkin& skin) {
            std::vector<int> joint(model.nodes.size(), -1);
            for (std::size_t j = 0; j < skin.joints.size(); ++j) {
                const int node = skin.joints[j];
                if (node >= 0 && std::size_t(node) < joint.size()) joint[std::size_t(node)] = int(j);
            }
            return joint;
        }
    } // namespace

    std::optional<Skeleton> buildSkeleton(const GltfModel& model, int skinIndex) {
        if (!validSkin(model, skinIndex)) return std::nullopt;
        const GltfSkin& skin = model.skins[std::size_t(skinIndex)];
        if (skin.joints.empty()) {
            MGE_LOG_ERROR("Gltf", "Skin ", skinIndex, " has no joints");
            return std::nullopt;
        }
        const std::vector<int> parents = nodeParents(model);
        const std::vector<int> joint = jointOfNode(model, skin);

        std::vector<Joint> joints(skin.joints.size());
        int armature = -1; // Non-joint node above the first root joint
        for (std::size_t j = 0; j < skin.joints.size(); ++j) {
            const int node = skin.joints[j];
            if (node < 0 || std::size_t(node) >= model.nodes.size()) {
                MGE_LOG_ERROR("Gltf", "Skin ", skinIndex, ": joint ", j, " is not a node");
                return std::nullopt;
            }
            Joint& out = joints[j];
            out.name = model.nodes[std::size_t(node)].name;
            out.rest = model.nodes[std::size_t(node)].transform;
            out.inverseBind =
                j < skin.inverseBindMatrices.size() ? skin.inverseBindMatrices[j] : glm::mat4(1.0f);
            // Closest ancestor that is a joint (skins may skip intermediate nodes)
            int ancestor = parents[std::size_t(node)];
            int steps = 0;
            while (ancestor >= 0 && joint[std::size_t(ancestor)] < 0 && steps++ < int(model.nodes.size()))
                ancestor = parents[std::size_t(ancestor)];
            out.parent = ancestor >= 0 ? joint[std::size_t(ancestor)] : -1;
            if (out.parent < 0 && armature < 0) armature = parents[std::size_t(node)];
        }
        Skeleton skeleton(std::move(joints));
        if (armature >= 0) {
            const std::vector<glm::mat4> world = model.computeWorldTransforms();
            if (std::size_t(armature) < world.size()) skeleton.rootTransform = world[std::size_t(armature)];
        }
        return skeleton;
    }

    AnimationClip buildAnimationClip(const GltfModel& model, int animationIndex, int skinIndex) {
        AnimationClip clip;
        if (animationIndex < 0 || std::size_t(animationIndex) >= model.animations.size()) {
            MGE_LOG_ERROR("Gltf", "Animation index ", animationIndex, " out of range");
            return clip;
        }
        if (!validSkin(model, skinIndex)) return clip;
        const GltfAnimation& anim = model.animations[std::size_t(animationIndex)];
        const std::vector<int> joint = jointOfNode(model, model.skins[std::size_t(skinIndex)]);
        clip.name = anim.name;
        for (const GltfAnimationChannel& src : anim.channels) {
            if (src.node < 0 || std::size_t(src.node) >= joint.size() || joint[std::size_t(src.node)] < 0)
                continue;
            AnimationChannel out;
            out.joint = joint[std::size_t(src.node)];
            switch (src.path) {
            case GltfAnimationPath::Translation: out.path = AnimationPath::Translation; break;
            case GltfAnimationPath::Rotation: out.path = AnimationPath::Rotation; break;
            case GltfAnimationPath::Scale: out.path = AnimationPath::Scale; break;
            case GltfAnimationPath::Weights: continue;
            }
            switch (src.interpolation) {
            case GltfInterpolation::Step: out.interpolation = AnimationInterpolation::Step; break;
            case GltfInterpolation::Linear: out.interpolation = AnimationInterpolation::Linear; break;
            case GltfInterpolation::CubicSpline:
                out.interpolation = AnimationInterpolation::CubicSpline;
                break;
            }
            out.times = src.times;
            out.values = src.values;
            clip.channels.push_back(std::move(out));
        }
        clip.computeDuration();
        return clip;
    }

    std::vector<AnimationClip> buildAnimationClips(const GltfModel& model, int skinIndex) {
        std::vector<AnimationClip> clips;
        clips.reserve(model.animations.size());
        for (std::size_t i = 0; i < model.animations.size(); ++i)
            clips.push_back(buildAnimationClip(model, int(i), skinIndex));
        return clips;
    }

    MorphClip buildMorphClip(const GltfModel& model, int animationIndex) {
        MorphClip clip;
        if (animationIndex < 0 || std::size_t(animationIndex) >= model.animations.size()) {
            MGE_LOG_ERROR("Gltf", "Animation index ", animationIndex, " out of range");
            return clip;
        }
        const GltfAnimation& anim = model.animations[std::size_t(animationIndex)];
        clip.name = anim.name;
        for (const GltfAnimationChannel& src : anim.channels) {
            if (src.path != GltfAnimationPath::Weights || src.times.empty()) continue;
            MorphChannel out;
            out.node = src.node;
            switch (src.interpolation) {
            case GltfInterpolation::Step: out.interpolation = AnimationInterpolation::Step; break;
            case GltfInterpolation::Linear: out.interpolation = AnimationInterpolation::Linear; break;
            case GltfInterpolation::CubicSpline:
                out.interpolation = AnimationInterpolation::CubicSpline;
                break;
            }
            const std::size_t perKey = out.interpolation == AnimationInterpolation::CubicSpline ? 3 : 1;
            const std::size_t elements = src.values.size();
            if (elements == 0 || elements % (src.times.size() * perKey) != 0) {
                MGE_LOG_WARN("Gltf", "Animation ", animationIndex,
                             ": weights output does not match its keys");
                continue;
            }
            out.targetCount = static_cast<int>(elements / (src.times.size() * perKey));
            out.times = src.times;
            out.values.reserve(elements);
            for (const glm::vec4& v : src.values) out.values.push_back(v.x);
            clip.duration = std::max(clip.duration, out.times.back());
            clip.channels.push_back(std::move(out));
        }
        return clip;
    }

    std::vector<MorphClip> buildMorphClips(const GltfModel& model) {
        std::vector<MorphClip> clips;
        clips.reserve(model.animations.size());
        for (std::size_t i = 0; i < model.animations.size(); ++i)
            clips.push_back(buildMorphClip(model, int(i)));
        return clips;
    }

} // namespace mge
