#pragma once

#include <mge/jolt/JoltWorld.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <memory>

#include <vector>

// Catapult (#222): a throwing arm on a motorised hinge, a stone in its cup and a tower of crates downrange –
// all Jolt bodies and joints. Headless (tested in tests/examples/test_catapult.cpp); CatapultApp draws it.
namespace catapult {

    struct Part {
        mge::BodyId body;
        glm::vec3 size{1.0f}; // Box size, or (diameter, …) for the stone
        glm::vec4 color{1.0f};
        bool sphere = false;
    };

    class Scene {
    public:
        static constexpr float kStep = 1.0f / 60.0f;

        Scene();
        void reset(); // Rebuilds everything (R)
        void fire();  // Starts the arm's motor
        void step();  // One fixed step
        bool fired() const { return m_fired; }

        mge::JoltWorld& physics() { return *m_physics; }
        const std::vector<Part>& parts() const { return m_parts; }
        mge::BodyId stone() const { return m_stone; }
        mge::BodyId arm() const { return m_arm; }
        float armAngle() const;
        int cratesKnocked() const; // Crates moved more than 0.5 m from where they started
        int crateCount() const { return int(m_crateStart.size()); }
        float stoneRange() const; // Horizontal distance from the pivot

    private:
        mge::BodyId add(const mge::BodyDesc& desc, const glm::vec3& position, const glm::vec4& color,
                        const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f));

        std::unique_ptr<mge::JoltWorld> m_physics;
        std::vector<Part> m_parts;
        std::vector<std::pair<mge::BodyId, glm::vec3>> m_crateStart;
        mge::BodyId m_arm, m_stone;
        mge::JointId m_hinge;
        bool m_fired = false;
        int m_fireSteps = 0;
    };

} // namespace catapult
