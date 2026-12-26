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
    } // namespace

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
            rotation = glm::normalize(glm::slerp(rest, turn.turn, std::min(turn.weight, 1.0f)) * rotation);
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
