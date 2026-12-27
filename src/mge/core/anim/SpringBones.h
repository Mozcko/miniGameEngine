#pragma once

#include <mge/core/anim/Skeleton.h>
#include <mge/core/ecs/Entity.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

// What hangs from a character and moves by itself (#550): hair, tails, ears, skirts. Its joints follow the
// animation as if they were on springs, late and swinging, with gravity, wind and the shape of the body.
//
//     SpringBones& springs = registry.add<SpringBones>(ana);            // On the root of the character
//     springs.chains.push_back({"hair_1"});                             // That joint and all those below it
//     springs.colliders.push_back(SpringCollider::between(skeleton, "neck", "head", 0.1f));
//
// updateSkinnedModels does the rest, after the animation and before skinning. The same steps of time give
// the same movement. The pose of the skeleton in its file is how it hangs when nothing moves.
namespace mge {

    class Registry;

    struct SpringChain {
        std::string joint{};      // And all those below it
        float stiffness = 2.0f;   // Swings per second: less is softer, and comes later
        float damping = 0.35f;    // 0: it goes on swinging; 1: it goes back without that
        float gravity = 1.0f;     // Of 9.81 m/s². What it takes to tilt a head and see the hair hang down
        float air = 0.6f;         // How much it is held back when the character runs, and moved by the wind
        float radius = 0.02f;     // Against the colliders, in units of the model
        float maxDegrees = 80.0f; // Of each joint, from where the animation has it
    };

    // A part of the body that they don't go through: a sphere, or a capsule from a to b
    struct SpringCollider {
        std::string joint{}; // It moves with it; empty: with the model
        glm::vec3 a{0.0f};   // In the axes of the joint
        glm::vec3 b{0.0f};   // The same as a: a sphere
        float radius = 0.1f; // In units of the model

        // From a joint to another, as they are in the rest pose. Without them: a sphere of the model
        static SpringCollider between(const Skeleton& skeleton, std::string_view from, std::string_view to,
                                      float radius);
    };

    // ECS component, on an entity with a skinned model or above it, such as the root of the character
    struct SpringBones {
        std::vector<SpringChain> chains;
        std::vector<SpringCollider> colliders;
        glm::vec3 wind{0.0f};     // Metres per second, in the world
        float strength = 1.0f;    // 0: what the animation says
        float carryBeyond = 1.0f; // Metres in one update: it was put there, it didn't walk. They go along
        std::uint32_t resets = 0; // Another number: they start again from the animation, as after a cut
        void reset() { ++resets; }

        void setChain(SpringChain chain); // Adds it, or changes the one of that joint
        // A chain like `like` for each of the highest joints whose names have this in them, in upper or lower
        // case: "hair" finds hair_l_1 and hair_r_1, and not hair_l_2, that is below. Returns how many
        int addChains(const Skeleton& skeleton, std::string_view name, const SpringChain& like = {});
    };

    // How the joints of one model are moving. SkinnedModelComponent has it
    class SpringState {
    public:
        void clear() { m_bones.clear(); }

    private:
        friend void applySprings(const SpringBones& springs, const Skeleton& skeleton, Pose& pose,
                                 const glm::mat4& modelToWorld, float dt, SpringState& state);
        struct Bone { // In the world
            glm::vec3 tail{0.0f}, velocity{0.0f};
            glm::vec3 head{0.0f};   // Where its joint was
            glm::vec3 anchor{0.0f}; // What the first of a chain hangs from
            glm::quat anchorRotation{1.0f, 0.0f, 0.0f, 0.0f};
            glm::vec3 restDown{0.0f}; // In its axes, in the rest pose
            bool moves = false;       // In a chain, in the last update
        };
        std::vector<Bone> m_bones; // One for each joint; empty: they start from the animation
        glm::mat4 m_model{1.0f};
        std::uint32_t m_resets = 0;
    };

    // Moves the joints of the chains on top of the animation in `pose`. dt = 0: they stay as they are. In
    // steps of at most 1/60 s, so it doesn't matter much how often it's called
    void applySprings(const SpringBones& springs, const Skeleton& skeleton, Pose& pose,
                      const glm::mat4& modelToWorld, float dt, SpringState& state);

    // Those of the entity, or of the nearest one above it that has them. Null: none
    const SpringBones* findSprings(Registry& registry, Entity entity);

} // namespace mge
