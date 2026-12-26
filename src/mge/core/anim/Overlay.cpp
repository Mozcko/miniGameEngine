#include <mge/core/anim/Overlay.h>

#include <mge/core/anim/ScratchPose.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cstddef>
#include <utility>

namespace mge {

    namespace {
        template <typename T> void insertBySource(std::vector<T>& list, T item) {
            const auto at =
                std::upper_bound(list.begin(), list.end(), item.source,
                                 [](OverlaySource source, const T& other) { return source < other.source; });
            list.insert(at, std::move(item));
        }

        template <typename T> void removeSource(std::vector<T>& list, OverlaySource source) {
            list.erase(std::remove_if(list.begin(), list.end(),
                                      [source](const T& item) { return item.source == source; }),
                       list.end());
        }

        bool isBelow(const Skeleton& skeleton, int joint, int top) {
            for (int steps = 0; joint >= 0 && steps < skeleton.jointCount(); ++steps) {
                if (joint == top) return true;
                joint = skeleton.joint(joint).parent;
            }
            return false;
        }

        // From the axes of a parent to those of the character, at rest
        glm::quat restRotation(const Skeleton& skeleton, int joint) {
            glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
            for (int steps = 0; joint >= 0 && steps < skeleton.jointCount(); ++steps) {
                rotation = skeleton.joint(joint).rest.rotation * rotation;
                joint = skeleton.joint(joint).parent;
            }
            return glm::normalize(glm::quat_cast(glm::mat3(skeleton.rootTransform)) * rotation);
        }
    } // namespace

    glm::quat turnFromDegrees(const glm::vec3& degrees) {
        const glm::vec3 r = glm::radians(degrees);
        return glm::angleAxis(r.y, glm::vec3(0, 1, 0)) * glm::angleAxis(r.x, glm::vec3(1, 0, 0)) *
               glm::angleAxis(r.z, glm::vec3(0, 0, 1));
    }

    void AnimationOverlay::play(ClipPlay clip) {
        insertBySource(clips, std::move(clip));
    }

    void AnimationOverlay::set(MorphPlay morph) {
        for (MorphPlay& other : morphs)
            if (other.source == morph.source && other.target == morph.target) {
                other = std::move(morph);
                return;
            }
        insertBySource(morphs, std::move(morph));
    }

    void AnimationOverlay::turn(JointTurn joint) {
        for (JointTurn& other : turns)
            if (other.source == joint.source && other.joint == joint.joint) {
                other = std::move(joint);
                return;
            }
        insertBySource(turns, std::move(joint));
    }

    void AnimationOverlay::set(std::string_view target, float value, float weight, OverlaySource source) {
        for (MorphPlay& other : morphs)
            if (other.source == source && other.target == target) {
                other.value = value;
                other.weight = weight;
                return;
            }
        insertBySource(morphs, {std::string(target), value, weight, source});
    }

    void AnimationOverlay::turn(std::string_view joint, const glm::quat& by, float weight,
                                OverlaySource source, bool character) {
        for (JointTurn& other : turns)
            if (other.source == source && other.joint == joint) {
                other.turn = by;
                other.weight = weight;
                other.character = character;
                return;
            }
        insertBySource(turns, {std::string(joint), by, weight, source, character});
    }

    void AnimationOverlay::addTurn(std::string_view joint, const glm::quat& by, float weight,
                                   OverlaySource source, bool character) {
        const glm::quat still(1.0f, 0.0f, 0.0f, 0.0f);
        for (JointTurn& other : turns)
            if (other.source == source && other.joint == joint && other.character == character) {
                other.turn = glm::slerp(still, by, std::min(weight, 1.0f)) *
                             glm::slerp(still, other.turn, std::min(other.weight, 1.0f));
                other.weight = 1.0f;
                return;
            }
        insertBySource(turns, {std::string(joint), by, weight, source, character});
    }

    void AnimationOverlay::clear(OverlaySource source) {
        removeSource(clips, source);
        removeSource(morphs, source);
        removeSource(turns, source);
    }

    const AnimationOverlay* findOverlay(Registry& registry, Entity entity) {
        if (registry.count<AnimationOverlay>() == 0) return nullptr;
        for (int steps = 0; steps < 256 && registry.valid(entity); ++steps) { // Cycles
            if (const AnimationOverlay* overlay = registry.tryGet<AnimationOverlay>(entity)) return overlay;
            const Parent* parent = registry.tryGet<Parent>(entity);
            if (!parent) break;
            entity = parent->entity;
        }
        return nullptr;
    }

    void applyOverlay(const AnimationOverlay& overlay, const Skeleton& skeleton,
                      const std::vector<AnimationClip>& clips, Pose& pose) {
        for (const ClipPlay& play : overlay.clips) {
            if (play.weight <= 0.0f) continue;
            const auto clip = std::find_if(clips.begin(), clips.end(),
                                           [&](const AnimationClip& c) { return c.name == play.clip; });
            if (clip == clips.end()) continue;
            const int top = play.joint.empty() ? -1 : skeleton.find(play.joint);
            if (top < 0 && !play.joint.empty()) continue;
            anim_detail::ScratchPose over;
            over->local = pose.local; // What the clip doesn't move stays as it is
            samplePose(*clip, play.time, play.loop, *over);
            if (play.blend != LayerBlend::Replace) {
                anim_detail::ScratchPose reference;
                if (play.blend == LayerBlend::Additive) {
                    reference->local = pose.local;
                    samplePose(*clip, 0.0f, false, *reference);
                } else {
                    // Joints that the clip doesn't move are as in `pose`, and there they have no difference
                    skeleton.restPose(*reference);
                    skeleton.restPose(*over);
                    samplePose(*clip, play.time, play.loop, *over);
                }
                subtractPose(*over, *reference, *over);
                ScratchVector<float> mask;
                mask->assign(pose.local.size(), 1.0f);
                for (std::size_t j = 0; j < pose.local.size() && top >= 0; ++j)
                    if (!isBelow(skeleton, static_cast<int>(j), top)) (*mask)[j] = 0.0f;
                addPose(pose, *over, play.weight, *mask);
                continue;
            }
            for (std::size_t j = 0; j < pose.local.size(); ++j)
                if (top < 0 || isBelow(skeleton, static_cast<int>(j), top))
                    anim_detail::blendTransform(pose.local[j], over->local[j], play.weight);
        }
        for (const JointTurn& turn : overlay.turns) {
            const int joint = skeleton.find(turn.joint);
            if (joint < 0 || static_cast<std::size_t>(joint) >= pose.local.size() || turn.weight <= 0.0f)
                continue;
            glm::quat& rotation = pose.local[static_cast<std::size_t>(joint)].rotation;
            const glm::quat rest(1.0f, 0.0f, 0.0f, 0.0f);
            glm::quat by = glm::slerp(rest, turn.turn, std::min(turn.weight, 1.0f));
            if (turn.character) {
                const glm::quat parent = restRotation(skeleton, skeleton.joint(joint).parent);
                by = glm::conjugate(parent) * by * parent;
            }
            rotation = glm::normalize(by * rotation);
        }
    }

    void applyOverlay(const AnimationOverlay& overlay, MorphWeights& morph) {
        for (const MorphPlay& play : overlay.morphs) {
            const int index = morph.find(play.target);
            if (index < 0 || static_cast<std::size_t>(index) >= morph.weights.size() || play.weight <= 0.0f)
                continue;
            float& weight = morph.weights[static_cast<std::size_t>(index)];
            auto kept = std::find_if(morph.overlaid.begin(), morph.overlaid.end(),
                                     [&](const MorphWeights::Overlaid& o) { return o.index == index; });
            if (kept == morph.overlaid.end())
                kept = morph.overlaid.insert(morph.overlaid.end(), {index, weight, weight});
            weight += (play.value - weight) * std::min(play.weight, 1.0f);
            kept->shown = weight;
        }
    }

    void restoreMorphs(MorphWeights& morph) {
        for (const MorphWeights::Overlaid& o : morph.overlaid) {
            const auto index = static_cast<std::size_t>(o.index);
            if (index < morph.weights.size() && morph.weights[index] == o.shown)
                morph.weights[index] = o.below;
        }
        morph.overlaid.clear();
    }

} // namespace mge
