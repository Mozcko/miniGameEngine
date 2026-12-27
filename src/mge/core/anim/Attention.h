#pragma once

#include <mge/core/anim/Skeleton.h>
#include <mge/core/ecs/Entity.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

// Where characters look (#545): at who speaks, at the door that has just opened, at the player. The eyes go
// first, then the head, and the back a little; as far as each one turns, and without losing what the
// animation does with them.
//
//     Attention& eyes = registry.add<Attention>(ana, Attention::forSkeleton(skeleton));
//     eyes.look("speaker", ben, attention::kSpeaker);     // Until forget("speaker")
//     eyes.look("noise", glm::vec3(4, 1, 0), attention::kHotspot);
//     updateAttention(registry, dt);  // Each frame, before updateFaces and updateSkinnedModels, which turns
//                                     // the joints with applyAttention
//
// Of its targets, it looks at the one with the highest priority that it can see without turning around.
namespace mge {

    class Registry;
    class World;

    namespace attention { // Priorities; any number in between is good, too
        inline constexpr float kIdle = 0.0f;
        inline constexpr float kHotspot = 1.0f;  // What the player can use, a noise
        inline constexpr float kSpeaker = 2.0f;  // narrative::DialogueStage: who is talking
        inline constexpr float kDirected = 3.0f; // The commands of a dialogue
    } // namespace attention

    struct AttentionTarget {
        std::string name;            // Who wants it: each one has one target
        Entity entity = kNullEntity; // What moves; when it isn't there anymore, nobody looks at it
        // In the world, or from the entity, in its axes. Without one: the eyes of the entity, if it has an
        // Attention, or its origin
        std::optional<glm::vec3> point{};
        float priority = 0.0f; // Of two that are the same: the last one that was new
        float weight = 1.0f;   // 0.5: only halfway there
    };

    // A direction, from the eyes of a character, in its own axes
    struct Gaze {
        glm::vec2 degrees{0.0f}; // To its left, and up
        float distance = 5.0f;
        float weight = 0.0f; // 0: wherever the animation looks
    };
    // From one (t = 0) to another; from or to none, without going through the front
    Gaze mixGaze(const Gaze& from, const Gaze& to, float t);

    // ECS component, on the root of a character. It looks along +Z, with y up, in its rest pose
    class Attention {
    public:
        struct Part {
            std::string joint;
            float share = 1.0f;    // Of what is left to turn, against the shares of those after it
            glm::vec2 limit{0.0f}; // Degrees to the sides, and up or down, from where the animation has it
        };
        std::vector<Part> parts;           // From the back up; the last one is the head
        std::vector<std::string> eyes;     // Joints; faces with targets for it (FaceRig::look) need none
        glm::vec2 eyesLimit{32.0f, 22.0f}; // From the front of the head
        glm::vec3 from{0.0f, 1.6f, 0.0f};  // Its eyes, from its origin: where others look at, too

        glm::vec2 reach{105.0f, 70.0f}; // Beyond, it doesn't look: it would have to turn around
        float headSeconds = 0.6f;       // To get there, more or less
        float eyesSeconds = 0.18f;
        float strength = 1.0f; // Of all of it

        // The head (empty: the joint whose name ends in "head"), up to three joints below it, but not the
        // hips, and the eyes, if there are any. Without a head it has no parts, and only its Face looks
        static Attention forSkeleton(const Skeleton& skeleton, std::string_view head = {});

        // Adds it, or changes the one with that name. Each frame, too, if it's a point that moves
        void look(AttentionTarget target);
        void look(std::string_view name, Entity entity, float priority = 0.0f, float weight = 1.0f);
        void look(std::string_view name, const glm::vec3& point, float priority = 0.0f, float weight = 1.0f);
        void forget(std::string_view name = {}); // Empty: all of them
        const std::vector<AttentionTarget>& targets() const { return m_targets; }
        const AttentionTarget* target() const; // The one of now. Null: none

        // Somebody else says where, each frame: a cutscene. Until release(), which goes back slowly
        void hold(const Gaze& head, const Gaze& eyes);
        void release() { m_held = false; }
        bool held() const { return m_held; }

        // Where they look now, and the same as points in the world
        const Gaze& headGaze() const { return m_head; }
        const Gaze& eyesGaze() const { return m_eyes; }
        const glm::vec3& headPoint() const { return m_headPoint; }
        const glm::vec3& eyesPoint() const { return m_eyesPoint; }

        void update(Registry& registry, Entity self, float dt); // updateAttention does it for all

    private:
        struct Speed {
            glm::vec2 degrees{0.0f};
            float distance = 0.0f;
            float weight = 0.0f;
        };
        static void follow(Gaze& gaze, Speed& speed, const Gaze& to, float seconds, float dt);

        std::vector<AttentionTarget> m_targets;
        std::string m_current; // Empty: none
        bool m_held = false;
        bool m_faced = false; // It has moved the gaze of the Face
        Gaze m_head, m_eyes;
        Speed m_headSpeed, m_eyesSpeed;
        glm::vec3 m_headPoint{0.0f}, m_eyesPoint{0.0f};
    };

    // Where its eyes are now, from its origin and in its axes: `from`, and lower while it sits (Staging).
    // Without an Attention, those of a person
    glm::vec3 eyesOf(Registry& registry, Entity entity);

    // How `self` would have to look to see it. Weight 0: the target isn't there
    Gaze gazeAt(Registry& registry, Entity self, const AttentionTarget& target);

    void updateAttention(Registry& registry, float dt);
    void addAttentionSystem(World& world); // In the Update phase

    // That of the entity, or of the nearest one above it that has one. Null: none
    const Attention* findAttention(Registry& registry, Entity entity);
    // Turns the joints of a pose, on top of its animation. modelToWorld: of the skeleton
    void applyAttention(const Attention& attention, const Skeleton& skeleton, Pose& pose,
                        const glm::mat4& modelToWorld);

} // namespace mge
