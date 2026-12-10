#include "Catapult.h"

#include <glm/gtc/quaternion.hpp>

#include <cmath>

namespace catapult {

    namespace {
        constexpr glm::vec3 kPivot{0.0f, 2.2f, 0.0f};
        constexpr float kArmLength = 5.0f;   // The stone end is at −x
        constexpr float kRestAngle = 0.55f;  // Radians around +z: the stone end down
        constexpr float kStopAngle = -0.85f; // Where the arm hits its stop and the stone flies
    } // namespace

    Scene::Scene() {
        reset();
    }

    mge::BodyId Scene::add(const mge::BodyDesc& desc, const glm::vec3& position, const glm::vec4& color,
                           const glm::quat& rotation) {
        const mge::BodyId body = m_physics->addBody(desc, position, rotation);
        Part part;
        part.body = body;
        part.color = color;
        part.sphere = desc.shape == mge::ShapeType::Sphere;
        part.size = part.sphere ? glm::vec3(desc.radius * 2.0f) : desc.halfExtents * 2.0f;
        m_parts.push_back(part);
        return body;
    }

    void Scene::reset() {
        mge::JoltSettings settings;
        settings.collisionSteps = 2;
        m_physics = std::make_unique<mge::JoltWorld>(settings);
        m_parts.clear();
        m_crateStart.clear();
        m_fired = false;
        m_fireSteps = 0;
        using mge::BodyDesc;
        using mge::MotionType;

        add(BodyDesc::box({120.0f, 1.0f, 40.0f}, MotionType::Static), {20.0f, -0.5f, 0.0f},
            {0.35f, 0.5f, 0.3f, 1});
        // Frame: two posts holding the axle
        for (float z : {-0.6f, 0.6f})
            add(BodyDesc::box({0.3f, 2.2f, 0.2f}, MotionType::Static), {0.0f, 1.1f, z},
                {0.45f, 0.3f, 0.18f, 1});

        // Arm, rotated to its rest angle around the pivot; a lip at the stone end keeps the stone in the cup
        const glm::quat rest = glm::angleAxis(kRestAngle, glm::vec3(0, 0, 1));
        BodyDesc armDesc = BodyDesc::box({kArmLength, 0.2f, 0.5f});
        armDesc.mass = 120.0f;
        m_arm = add(armDesc, kPivot, {0.6f, 0.4f, 0.22f, 1}, rest);
        const glm::vec3 tip = kPivot + rest * glm::vec3(-kArmLength * 0.5f + 0.1f, 0.25f, 0.0f);
        BodyDesc lipDesc = BodyDesc::box({0.2f, 0.4f, 0.5f});
        lipDesc.mass = 5.0f;
        const mge::BodyId lip = add(lipDesc, tip, {0.5f, 0.33f, 0.2f, 1}, rest);
        mge::FixedJointDesc weld;
        m_physics->addFixedJoint(lip, m_arm, weld);

        mge::HingeJointDesc hinge;
        hinge.anchor = kPivot;
        hinge.axis = {0.0f, 0.0f, 1.0f};
        // Limits relative to the arm's angle at creation (0 = rest)
        hinge.minAngle = kStopAngle - kRestAngle;
        hinge.maxAngle = 0.02f;
        hinge.maxMotorTorque = 60000.0f;
        m_hinge = m_physics->addHingeJoint(m_arm, {}, hinge);

        // The stone, resting in the cup against the lip
        BodyDesc stoneDesc = BodyDesc::sphere(0.25f);
        stoneDesc.mass = 80.0f;
        stoneDesc.continuous = true;
        stoneDesc.friction = 0.8f;
        m_stone = add(stoneDesc, kPivot + rest * glm::vec3(-kArmLength * 0.5f + 0.5f, 0.36f, 0.0f),
                      {0.55f, 0.55f, 0.58f, 1});

        // A tower of crates 28 m downrange
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 3; ++x) {
                BodyDesc crate = BodyDesc::box({0.9f, 0.9f, 0.9f});
                crate.mass = 20.0f;
                const glm::vec3 p(27.0f + float(x) * 0.95f, 0.45f + float(y) * 0.92f, 0.0f);
                const mge::BodyId id = add(crate, p, {0.75f, 0.55f + 0.05f * float((x + y) % 2), 0.3f, 1});
                m_crateStart.emplace_back(id, p);
            }
    }

    void Scene::fire() {
        if (m_fired) return;
        m_fired = true;
        m_physics->setMotor(m_hinge, true, -7.8f); // Clockwise: the stone end swings up and over
    }

    void Scene::step() {
        m_physics->step(kStep);
        // Once the arm hit its stop, the motor lets go
        if (m_fired && ++m_fireSteps == 90) m_physics->setMotor(m_hinge, false, 0.0f);
    }

    float Scene::armAngle() const {
        return m_physics->hingeAngle(m_hinge) + kRestAngle;
    }

    int Scene::cratesKnocked() const {
        int knocked = 0;
        for (const auto& [id, start] : m_crateStart)
            if (glm::distance(m_physics->position(id), start) > 0.5f) ++knocked;
        return knocked;
    }

    float Scene::stoneRange() const {
        const glm::vec3 p = m_physics->position(m_stone);
        return p.x - kPivot.x;
    }

} // namespace catapult
