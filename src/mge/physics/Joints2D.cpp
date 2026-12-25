#include <mge/physics/Joints2D.h>

#include <mge/core/Log.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>

namespace mge {

    namespace {

        constexpr float kPi = 3.14159265f;
        // As in 3D (Joints.cpp)
        constexpr float kJointFrequency = 60.0f;
        constexpr float kJointDamping = 2.0f;
        constexpr float kNearLimit = 0.01f;
        constexpr std::uint32_t kNoBody = 0xFFFFFFFFu;

        std::uint32_t indexOf(const std::vector<Joints2D::Frame>& frames, Entity entity) {
            const auto found =
                std::lower_bound(frames.begin(), frames.end(), entity, [](const auto& frame, Entity e) {
                    return frame.entity.index != e.index ? frame.entity.index < e.index
                                                         : frame.entity.generation < e.generation;
                });
            return found != frames.end() && found->entity == entity
                       ? static_cast<std::uint32_t>(found - frames.begin())
                       : kNoBody;
        }

    } // namespace

    // --- Making them ---

    JointId Joints2D::make(Registry& registry, Joint joint, const JointCommon& desc, const glm::vec2& anchorA,
                           const glm::vec2& anchorB) {
        const auto isBody = [&](Entity entity) {
            const Collider2D* collider = registry.tryGet<Collider2D>(entity);
            return collider && collider->enabled && !collider->isTrigger &&
                   registry.tryGet<Transform>(entity);
        };
        if (joint.a == joint.b || !isBody(joint.a) || (joint.b != kNullEntity && !isBody(joint.b))) {
            MGE_LOG_WARN("Physics",
                         "a joint needs two different entities with a solid Collider2D and a Transform");
            return {};
        }
        const auto angleIn = [&](Entity entity) {
            const glm::quat& q = registry.get<Transform>(entity).rotation;
            return registry.get<Collider2D>(entity).rotates ? 2.0f * std::atan2(q.z, q.w) : 0.0f;
        };
        const auto hold = [&](Entity entity, const glm::vec2& anchor) {
            return rotated2D(anchor - glm::vec2(registry.get<Transform>(entity).position), -angleIn(entity));
        };
        joint.id = m_lastId++;
        joint.breakForce = desc.breakForce;
        joint.collideConnected = desc.collideConnected;
        joint.anchorA = hold(joint.a, anchorA);
        joint.reference = angleIn(joint.a);
        m_disturbed.push_back(joint.a);
        if (joint.b != kNullEntity) {
            joint.anchorB = hold(joint.b, anchorB);
            joint.reference -= angleIn(joint.b);
            m_disturbed.push_back(joint.b);
        } else {
            joint.anchorB = anchorB;
        }
        m_joints.push_back(joint);
        return JointId{joint.id};
    }

    JointId Joints2D::add(Registry& registry, Entity a, Entity b, const RevoluteJoint2DDesc& desc) {
        Joint joint;
        joint.kind = Kind::Revolute;
        joint.a = a;
        joint.b = b;
        joint.low = std::min(desc.minAngle, desc.maxAngle);
        joint.high = std::max(desc.minAngle, desc.maxAngle);
        joint.limited = joint.high - joint.low < 2.0f * kPi - 1e-3f;
        joint.motor = desc.motor;
        joint.motorSpeed = desc.motorSpeed;
        joint.maxMotor = desc.maxMotorTorque;
        return make(registry, joint, desc, desc.anchor, desc.anchor);
    }

    JointId Joints2D::add(Registry& registry, Entity a, Entity b, const DistanceJoint2DDesc& desc) {
        const float distance = glm::length(desc.anchorA - desc.anchorB);
        Joint joint;
        joint.kind = Kind::Distance;
        joint.a = a;
        joint.b = b;
        joint.low = desc.minDistance < 0.0f ? distance : desc.minDistance;
        joint.high = std::max(desc.maxDistance < 0.0f ? distance : desc.maxDistance, joint.low);
        joint.frequency = desc.frequency;
        joint.damping = std::max(desc.damping, 0.0f);
        return make(registry, joint, desc, desc.anchorA, desc.anchorB);
    }

    JointId Joints2D::add(Registry& registry, Entity a, Entity b, const WeldJoint2DDesc& desc) {
        Joint joint;
        joint.kind = Kind::Weld;
        joint.a = a;
        joint.b = b;
        // Between the two, so that neither has the longer lever
        glm::vec2 anchor(0.0f);
        if (const Transform* transform = registry.tryGet<Transform>(a)) {
            anchor = transform->position;
        }
        const RigidBody2D* other = b != kNullEntity ? registry.tryGet<RigidBody2D>(b) : nullptr;
        if (other && other->mass > 0.0f && registry.tryGet<Transform>(b)) {
            anchor = (anchor + glm::vec2(registry.get<Transform>(b).position)) * 0.5f;
        }
        return make(registry, joint, desc, anchor, anchor);
    }

    const Joints2D::Joint* Joints2D::find(JointId id) const {
        const auto found =
            std::lower_bound(m_joints.begin(), m_joints.end(), id.value,
                             [](const Joint& joint, std::uint32_t value) { return joint.id < value; });
        return found != m_joints.end() && found->id == id.value ? &*found : nullptr;
    }

    Joints2D::Joint* Joints2D::find(JointId id) {
        return const_cast<Joint*>(static_cast<const Joints2D*>(this)->find(id));
    }

    void Joints2D::remove(JointId id) {
        if (const Joint* joint = find(id)) {
            m_disturbed.push_back(joint->a);
            m_disturbed.push_back(joint->b);
            m_joints.erase(m_joints.begin() + (joint - m_joints.data()));
        }
    }

    void Joints2D::setMotor(JointId id, bool enabled, float motorSpeed) {
        Joint* joint = find(id);
        if (!joint || joint->kind != Kind::Revolute ||
            (joint->motor == enabled && joint->motorSpeed == motorSpeed)) {
            return;
        }
        joint->motor = enabled;
        joint->motorSpeed = motorSpeed;
        joint->motorImpulse = enabled ? joint->motorImpulse : 0.0f;
        m_disturbed.push_back(joint->a);
        m_disturbed.push_back(joint->b);
    }

    float Joints2D::angle(JointId id) const {
        const Joint* joint = find(id);
        return joint && joint->kind == Kind::Revolute ? joint->position : 0.0f;
    }

    // --- The bodies of a step ---

    void Joints2D::begin(const std::vector<Frame>& frames, std::vector<std::uint32_t>& disturbed) {
        m_broken.clear();
        m_links.clear();
        m_separated.clear();
        const auto world = static_cast<std::uint32_t>(frames.size());
        const auto gone = [&](const Joint& joint) {
            if (indexOf(frames, joint.a) != kNoBody &&
                (joint.b == kNullEntity || indexOf(frames, joint.b) != kNoBody)) {
                return false;
            }
            m_disturbed.push_back(joint.a);
            m_disturbed.push_back(joint.b);
            return true;
        };
        m_joints.erase(std::remove_if(m_joints.begin(), m_joints.end(), gone), m_joints.end());

        for (std::uint32_t i = 0; i < m_joints.size(); ++i) {
            const Joint& joint = m_joints[i];
            Link link;
            link.a = indexOf(frames, joint.a);
            link.b = joint.b == kNullEntity ? world : indexOf(frames, joint.b);
            link.joint = i;
            m_links.push_back(link);
            if (!joint.collideConnected && link.b != world) {
                m_separated.emplace_back(std::min(link.a, link.b), std::max(link.a, link.b));
            }
        }
        std::sort(m_separated.begin(), m_separated.end());

        disturbed.clear();
        for (const Entity entity : m_disturbed) {
            const std::uint32_t index = indexOf(frames, entity);
            if (index != kNoBody) {
                disturbed.push_back(index);
            }
        }
        m_disturbed.clear();
    }

    void Joints2D::prepare(const std::vector<Frame>& frames, const std::vector<SolverBody2D>& moving,
                           float h) {
        m_h = h;
        const auto still = [&](const Link& link) {
            return moving[link.a].inverseMass <= 0.0f && moving[link.b].inverseMass <= 0.0f;
        };
        m_links.erase(std::remove_if(m_links.begin(), m_links.end(), still), m_links.end());
        for (Link& link : m_links) {
            Joint& joint = m_joints[link.joint];
            joint.pull = 0.0f;
            const Frame& a = frames[link.a];
            link.offsetA = a.position + rotated2D(joint.anchorA, a.angle) - a.center;
            link.angle = a.angle - joint.reference;
            if (joint.b == kNullEntity) {
                link.offsetB = glm::vec2(0.0f);
                link.between = a.center - joint.anchorB;
            } else {
                const Frame& b = frames[link.b];
                link.offsetB = b.position + rotated2D(joint.anchorB, b.angle) - b.center;
                link.between = a.center - b.center;
                link.angle -= b.angle;
            }
            // From the middle of the limits, so that both can be near half a turn
            const float middle = joint.limited ? (joint.low + joint.high) * 0.5f : 0.0f;
            link.angle = middle + wrapped2D(link.angle - middle);
        }
    }

    // --- Solving ---

    Joints2D::Placed Joints2D::placed(const Link& link, const SolverBody2D& a, const SolverBody2D& b) {
        Placed at;
        at.offsetA = link.offsetA + a.drift(link.offsetA);
        at.offsetB = link.offsetB + b.drift(link.offsetB);
        at.apart = link.between + (a.moved - b.moved) + (at.offsetA - at.offsetB);
        at.angle = link.angle + a.turned - b.turned;
        return at;
    }

    Joints2D::Row Joints2D::distanceRow(const Placed& at) {
        const float length = glm::length(at.apart);
        const glm::vec2 axis = length > 1e-6f ? at.apart / length : glm::vec2(0.0f, 1.0f);
        return {axis, cross2D(at.offsetA, axis), cross2D(at.offsetB, axis)};
    }

    glm::mat2 Joints2D::pointInverseMass(const Placed& at, const SolverBody2D& a, const SolverBody2D& b) {
        const float m = a.inverseMass + b.inverseMass;
        const glm::vec2& p = at.offsetA;
        const glm::vec2& q = at.offsetB;
        const float mixed = -a.inverseInertia * p.x * p.y - b.inverseInertia * q.x * q.y;
        return glm::mat2(m + a.inverseInertia * p.y * p.y + b.inverseInertia * q.y * q.y, mixed, mixed,
                         m + a.inverseInertia * p.x * p.x + b.inverseInertia * q.x * q.x);
    }

    float Joints2D::speed(const Row& row, const SolverBody2D& a, const SolverBody2D& b) {
        return glm::dot(row.axis, a.velocity - b.velocity) + row.turnA * a.spin - row.turnB * b.spin;
    }

    float Joints2D::inverseMass(const Row& row, const SolverBody2D& a, const SolverBody2D& b) {
        return glm::dot(row.axis, row.axis) * (a.inverseMass + b.inverseMass) +
               row.turnA * row.turnA * a.inverseInertia + row.turnB * row.turnB * b.inverseInertia;
    }

    void Joints2D::push(const Row& row, float impulse, SolverBody2D& a, SolverBody2D& b) {
        a.velocity += row.axis * (impulse * a.inverseMass);
        b.velocity -= row.axis * (impulse * b.inverseMass);
        a.spin += row.turnA * impulse * a.inverseInertia;
        b.spin -= row.turnB * impulse * b.inverseInertia;
    }

    void Joints2D::solveLimit(float& impulse, const Row& row, float towards, float room, const Softness& soft,
                              SolverBody2D& a, SolverBody2D& b, bool pushOut) const {
        const float inverse = inverseMass(row, a, b);
        if (inverse <= 0.0f) {
            return;
        }
        float bias = 0.0f;
        float massScale = 1.0f;
        float impulseScale = 0.0f;
        if (room > 0.0f) {
            bias = room / m_h; // May get there, but not past it
        } else if (pushOut) {
            bias = soft.biasRate * room;
            massScale = soft.massScale;
            impulseScale = soft.impulseScale;
        }
        const float total = std::max(impulse * (1.0f - impulseScale) -
                                         (towards * speed(row, a, b) + bias) * massScale / inverse,
                                     0.0f);
        push(row, towards * (total - impulse), a, b);
        impulse = total;
    }

    void Joints2D::solveRevolute(Joint& joint, const Placed& at, const Softness& soft, SolverBody2D& a,
                                 SolverBody2D& b, bool pushOut) const {
        const glm::mat2 pointMass = glm::inverse(pointInverseMass(at, a, b));
        if (joint.motor || joint.limited) {
            // A turn with the reaction of the point, so that solving one doesn't undo the other
            const glm::vec2 reaction = -(
                pointMass * (spin2D(at.offsetA) * a.inverseInertia + spin2D(at.offsetB) * b.inverseInertia));
            const Row row{reaction, 1.0f + cross2D(at.offsetA, reaction),
                          1.0f + cross2D(at.offsetB, reaction)};
            const float before = joint.motorImpulse + joint.lowImpulse - joint.highImpulse;
            if (joint.motor) {
                // It only helps to get to a limit. Pushing against one with all it has would go through it.
                float target = joint.motorSpeed;
                joint.atLimit = false;
                if (joint.limited && target != 0.0f) {
                    const float towards = target > 0.0f ? 1.0f : -1.0f;
                    const float room = target > 0.0f ? joint.high - at.angle : at.angle - joint.low;
                    const float fastest = room > 0.0f ? room / m_h : pushOut ? room * soft.biasRate : 0.0f;
                    target = towards * std::min(std::abs(target), fastest);
                    joint.atLimit = room < kNearLimit;
                }
                const float inverse = inverseMass(row, a, b);
                const float most = joint.maxMotor * m_h;
                const float wanted =
                    inverse > 0.0f ? joint.motorImpulse + (target - speed(row, a, b)) / inverse : 0.0f;
                const float total = std::clamp(wanted, -most, most);
                push(row, total - joint.motorImpulse, a, b);
                joint.motorImpulse = total;
            }
            if (joint.limited) {
                solveLimit(joint.lowImpulse, row, 1.0f, at.angle - joint.low, soft, a, b, pushOut);
                solveLimit(joint.highImpulse, row, -1.0f, joint.high - at.angle, soft, a, b, pushOut);
            }
            joint.linear += reaction * (joint.motorImpulse + joint.lowImpulse - joint.highImpulse - before);
        }
        const Softness hold = pushOut ? soft : Softness{};
        const glm::vec2 velocity =
            a.velocity + spin2D(at.offsetA) * a.spin - b.velocity - spin2D(at.offsetB) * b.spin;
        const glm::vec2 change = pointMass * (velocity + at.apart * hold.biasRate) * -hold.massScale -
                                 joint.linear * hold.impulseScale;
        push({change, cross2D(at.offsetA, change), cross2D(at.offsetB, change)}, 1.0f, a, b);
        joint.linear += change;
    }

    void Joints2D::solveWeld(Joint& joint, const Placed& at, const Softness& soft, SolverBody2D& a,
                             SolverBody2D& b) {
        const glm::mat2 point = pointInverseMass(at, a, b);
        const glm::vec2 mixed = spin2D(at.offsetA) * a.inverseInertia + spin2D(at.offsetB) * b.inverseInertia;
        const float turns = a.inverseInertia + b.inverseInertia;
        const glm::mat3 inverse(point[0][0], point[0][1], mixed.x, point[1][0], point[1][1], mixed.y, mixed.x,
                                mixed.y, turns > 0.0f ? turns : 1.0f);
        const glm::vec2 velocity =
            a.velocity + spin2D(at.offsetA) * a.spin - b.velocity - spin2D(at.offsetB) * b.spin;
        const glm::vec3 wrong(velocity + at.apart * soft.biasRate,
                              turns > 0.0f ? a.spin - b.spin + at.angle * soft.biasRate : 0.0f);
        const glm::vec3 change = glm::inverse(inverse) * wrong * -soft.massScale -
                                 glm::vec3(joint.linear, joint.angular) * soft.impulseScale;
        const glm::vec2 linear(change);
        push({linear, cross2D(at.offsetA, linear) + change.z, cross2D(at.offsetB, linear) + change.z}, 1.0f,
             a, b);
        joint.linear += linear;
        joint.angular += change.z;
    }

    void Joints2D::solveDistance(Joint& joint, const Placed& at, const Softness& soft, SolverBody2D& a,
                                 SolverBody2D& b, bool pushOut) const {
        const Row row = distanceRow(at);
        const float distance = glm::length(at.apart);
        const bool spring = joint.frequency > 0.0f;
        const Softness how = spring    ? Softness::of(joint.frequency, joint.damping, m_h)
                             : pushOut ? soft
                                       : Softness{};
        if (joint.high - joint.low <= 1e-6f) {
            const float inverse = inverseMass(row, a, b);
            const float change =
                inverse > 0.0f
                    ? -(speed(row, a, b) + how.biasRate * (distance - joint.low)) * how.massScale / inverse -
                          joint.linear.x * how.impulseScale
                    : 0.0f;
            push(row, change, a, b);
            joint.linear.x += change;
            return;
        }
        const auto limit = [&](float& impulse, float towards, float room) {
            if (spring && room > 0.0f) {
                push(row, -towards * impulse, a, b);
                impulse = 0.0f;
            } else {
                solveLimit(impulse, row, towards, room, how, a, b, pushOut || spring);
            }
        };
        if (joint.low > 0.0f) {
            limit(joint.lowImpulse, 1.0f, distance - joint.low);
        }
        limit(joint.highImpulse, -1.0f, joint.high - distance);
    }

    void Joints2D::warmStart(std::vector<SolverBody2D>& moving) {
        for (const Link& link : m_links) {
            const Joint& joint = m_joints[link.joint];
            SolverBody2D& a = moving[link.a];
            SolverBody2D& b = moving[link.b];
            const Placed at = placed(link, a, b);
            const float along = joint.motorImpulse + joint.lowImpulse - joint.highImpulse;
            if (joint.kind == Kind::Distance) {
                push(distanceRow(at), joint.linear.x + along, a, b);
            } else {
                const float turn = joint.angular + along;
                push({joint.linear, cross2D(at.offsetA, joint.linear) + turn,
                      cross2D(at.offsetB, joint.linear) + turn},
                     1.0f, a, b);
            }
        }
    }

    void Joints2D::solve(std::vector<SolverBody2D>& moving, bool pushOut) {
        const Softness soft = Softness::of(std::min(kJointFrequency, 0.25f / m_h), kJointDamping, m_h);
        for (const Link& link : m_links) {
            Joint& joint = m_joints[link.joint];
            SolverBody2D& a = moving[link.a];
            SolverBody2D& b = moving[link.b];
            const Placed at = placed(link, a, b);
            switch (joint.kind) {
            case Kind::Revolute: solveRevolute(joint, at, soft, a, b, pushOut); break;
            case Kind::Distance: solveDistance(joint, at, soft, a, b, pushOut); break;
            case Kind::Weld: solveWeld(joint, at, pushOut ? soft : Softness{}, a, b); break;
            }
        }
    }

    void Joints2D::measure() {
        for (const Link& link : m_links) {
            Joint& joint = m_joints[link.joint];
            if (joint.breakForce > 0.0f) {
                const float along =
                    joint.kind == Kind::Distance ? joint.lowImpulse - joint.highImpulse : 0.0f;
                joint.pull += std::sqrt(glm::dot(joint.linear, joint.linear) + along * along);
            }
        }
    }

    void Joints2D::finish(const std::vector<SolverBody2D>& moving, int substeps) {
        for (Link& link : m_links) {
            Joint& joint = m_joints[link.joint];
            joint.position = wrapped2D(link.angle + moving[link.a].turned - moving[link.b].turned);
            link.turning = joint.motor && joint.motorSpeed != 0.0f && !joint.atLimit &&
                           std::abs(joint.motorImpulse) < 0.99f * joint.maxMotor * m_h;
            if (joint.breakForce > 0.0f &&
                joint.pull > joint.breakForce * m_h * static_cast<float>(substeps)) {
                m_broken.push_back(JointId{joint.id});
                m_disturbed.push_back(joint.a);
                m_disturbed.push_back(joint.b);
            }
        }
        if (!m_broken.empty()) {
            const auto broke = [&](const Joint& joint) {
                return std::find(m_broken.begin(), m_broken.end(), JointId{joint.id}) != m_broken.end();
            };
            m_joints.erase(std::remove_if(m_joints.begin(), m_joints.end(), broke), m_joints.end());
        }
    }

} // namespace mge
