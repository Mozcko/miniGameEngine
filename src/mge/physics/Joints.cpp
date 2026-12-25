#include <mge/physics/Joints.h>

#include <mge/core/Log.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace mge {

    namespace {

        constexpr float kPi = 3.14159265f;
        // Stiffness (Hz) and damping (1 = critical) with which bodies that came apart are brought together
        constexpr float kJointFrequency = 60.0f;
        constexpr float kJointDamping = 2.0f;
        // A motor this near its limit has got there (rad or m)
        constexpr float kNearLimit = 0.01f;
        // Two points this far apart (m) hold the axis of a hinge between them
        constexpr float kFarApart = 0.05f;
        // The twist of a cone means nothing for bodies that point in opposite directions
        constexpr float kMinTwist = 0.05f;

        bool precedes(Entity a, Entity b) {
            return a.index != b.index ? a.index < b.index : a.generation < b.generation;
        }

        // Index of an entity in bodies sorted by it, or bodies.size(). `hint` is where it was the last time.
        template <typename Entry>
        std::uint32_t indexOf(const std::vector<Entry>& bodies, Entity entity, std::uint32_t hint) {
            if (hint < bodies.size() && bodies[hint].entity == entity) {
                return hint;
            }
            const auto found =
                std::lower_bound(bodies.begin(), bodies.end(), entity,
                                 [](const Entry& entry, Entity e) { return precedes(entry.entity, e); });
            const bool same = found != bodies.end() && found->entity == entity;
            return static_cast<std::uint32_t>((same ? found : bodies.end()) - bodies.begin());
        }

        template <typename Entry> bool isFixed(const Entry& entry) {
            return entry.asleep || entry.body->inverseMass() <= 0.0f;
        }

        glm::vec3 anyPerpendicular(const glm::vec3& n) {
            const glm::vec3 other =
                std::abs(n.x) < 0.57f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
            return glm::normalize(glm::cross(n, other));
        }

        // The same angle, between -pi and pi
        float wrapped(float angle) {
            return angle - 2.0f * kPi * std::floor(angle / (2.0f * kPi) + 0.5f);
        }

        // Inverse mass of the point of a body at `offset` from its center, in every direction
        glm::mat3 pointInverseMass(const SolverBody& body, const glm::vec3& offset) {
            const glm::mat3 cross(0.0f, offset.z, -offset.y, -offset.z, 0.0f, offset.x, offset.y, -offset.x,
                                  0.0f);
            return glm::mat3(body.inverseMass) - cross * body.inverseInertia * cross;
        }

        // 0 if neither of the bodies turns
        glm::mat3 turnMassOf(const SolverBody& a, const SolverBody& b) {
            const glm::mat3 inverse = a.inverseInertia + b.inverseInertia;
            return glm::determinant(inverse) > 0.0f ? glm::inverse(inverse) : glm::mat3(0.0f);
        }

        void turn(const glm::vec3& impulse, SolverBody& a, SolverBody& b) {
            a.angularVelocity += a.inverseInertia * impulse;
            b.angularVelocity -= b.inverseInertia * impulse;
        }

    } // namespace

    // --- Making them ---

    Joints::Joint* Joints::make(Registry& registry, Entity a, Entity b, const JointCommon& desc, Kind kind) {
        const auto isBody = [&](Entity entity) {
            return registry.tryGet<RigidBody>(entity) && registry.tryGet<Transform>(entity);
        };
        if (a == b || !isBody(a) || (b != kNullEntity && !isBody(b))) {
            MGE_LOG_WARN("Physics", "a joint needs two different entities with a RigidBody and a Transform");
            return nullptr;
        }
        Joint joint;
        joint.id = m_lastId;
        joint.kind = kind;
        joint.a = a;
        joint.b = b;
        joint.breakForce = desc.breakForce;
        joint.collideConnected = desc.collideConnected;
        m_joints.push_back(joint);
        return &m_joints.back();
    }

    JointId Joints::place(Registry& registry, Joint& joint, const glm::vec3& anchorA,
                          const glm::vec3& anchorB, const glm::vec3& axis) {
        const float length = glm::length(axis);
        if (!(length > 1e-6f)) {
            MGE_LOG_WARN("Physics", "the axis of a joint can't be zero");
            m_joints.pop_back();
            return {};
        }
        const glm::vec3 z = axis / length;
        const glm::vec3 x = anyPerpendicular(z);
        const glm::quat axes = glm::normalize(glm::quat_cast(glm::mat3(x, glm::cross(z, x), z)));
        const auto hold = [&](Entity entity, const glm::vec3& place, glm::vec3& anchor, glm::quat& local) {
            const Transform& transform = registry.get<Transform>(entity);
            const glm::quat toLocal = registry.get<RigidBody>(entity).oriented()
                                          ? glm::conjugate(glm::normalize(transform.rotation))
                                          : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            anchor = toLocal * (place - transform.position);
            local = toLocal * axes;
        };
        hold(joint.a, anchorA, joint.anchorA, joint.axesA);
        m_disturbed.push_back(joint.a);
        if (joint.b != kNullEntity) {
            hold(joint.b, anchorB, joint.anchorB, joint.axesB);
            m_disturbed.push_back(joint.b);
        } else {
            joint.anchorB = anchorB;
            joint.axesB = axes;
        }
        ++m_lastId;
        m_changed = true;
        return JointId{joint.id};
    }

    JointId Joints::add(Registry& registry, Entity a, Entity b, const FixedJointDesc& desc) {
        Joint* joint = make(registry, a, b, desc, Kind::Fixed);
        if (!joint) {
            return {};
        }
        // Between the two, so that neither has the longer lever
        glm::vec3 anchor = registry.get<Transform>(a).position;
        if (b != kNullEntity && registry.get<RigidBody>(b).inverseMass() > 0.0f) {
            anchor = (anchor + registry.get<Transform>(b).position) * 0.5f;
        }
        return place(registry, *joint, anchor, anchor, glm::vec3(0.0f, 0.0f, 1.0f));
    }

    JointId Joints::add(Registry& registry, Entity a, Entity b, const HingeJointDesc& desc) {
        Joint* joint = make(registry, a, b, desc, Kind::Hinge);
        if (!joint) {
            return {};
        }
        joint->low = std::min(desc.minAngle, desc.maxAngle);
        joint->high = std::max(desc.minAngle, desc.maxAngle);
        joint->limited = joint->high - joint->low < 2.0f * kPi - 1e-3f;
        joint->motor = desc.motor;
        joint->motorSpeed = desc.motorSpeed;
        joint->maxMotor = desc.maxMotorTorque;
        return place(registry, *joint, desc.anchor, desc.anchor, desc.axis);
    }

    JointId Joints::add(Registry& registry, Entity a, Entity b, const SliderJointDesc& desc) {
        Joint* joint = make(registry, a, b, desc, Kind::Slider);
        if (!joint) {
            return {};
        }
        joint->low = std::min(desc.minDistance, desc.maxDistance);
        joint->high = std::max(desc.minDistance, desc.maxDistance);
        joint->limited = true;
        joint->motor = desc.motor;
        joint->motorSpeed = desc.motorSpeed;
        joint->maxMotor = desc.maxMotorForce;
        return place(registry, *joint, desc.anchor, desc.anchor, desc.axis);
    }

    JointId Joints::add(Registry& registry, Entity a, Entity b, const BallJointDesc& desc) {
        Joint* joint = make(registry, a, b, desc, Kind::Ball);
        return joint ? place(registry, *joint, desc.anchor, desc.anchor, glm::vec3(0.0f, 0.0f, 1.0f))
                     : JointId{};
    }

    JointId Joints::add(Registry& registry, Entity a, Entity b, const ConeJointDesc& desc) {
        Joint* joint = make(registry, a, b, desc, Kind::Cone);
        if (!joint) {
            return {};
        }
        joint->cone = std::max(desc.coneAngle, 0.0f);
        joint->low = std::min(desc.twistMin, desc.twistMax);
        joint->high = std::max(desc.twistMin, desc.twistMax);
        joint->limited = joint->high - joint->low < 2.0f * kPi - 1e-3f;
        return place(registry, *joint, desc.anchor, desc.anchor, desc.twistAxis);
    }

    JointId Joints::add(Registry& registry, Entity a, Entity b, const DistanceJointDesc& desc) {
        Joint* joint = make(registry, a, b, desc, Kind::Distance);
        if (!joint) {
            return {};
        }
        const float distance = glm::length(desc.anchorA - desc.anchorB);
        joint->low = desc.minDistance < 0.0f ? distance : desc.minDistance;
        joint->high = std::max(desc.maxDistance < 0.0f ? distance : desc.maxDistance, joint->low);
        joint->frequency = desc.frequency;
        joint->damping = std::max(desc.damping, 0.0f);
        return place(registry, *joint, desc.anchorA, desc.anchorB, glm::vec3(0.0f, 0.0f, 1.0f));
    }

    const Joints::Joint* Joints::find(JointId id) const {
        const auto found =
            std::lower_bound(m_joints.begin(), m_joints.end(), id.value,
                             [](const Joint& joint, std::uint32_t value) { return joint.id < value; });
        return found != m_joints.end() && found->id == id.value ? &*found : nullptr;
    }

    Joints::Joint* Joints::find(JointId id) {
        return const_cast<Joint*>(static_cast<const Joints*>(this)->find(id));
    }

    void Joints::remove(JointId id) {
        if (const Joint* joint = find(id)) {
            m_disturbed.push_back(joint->a);
            m_disturbed.push_back(joint->b);
            m_joints.erase(m_joints.begin() + (joint - m_joints.data()));
            m_changed = true;
        }
    }

    void Joints::setMotor(JointId id, bool enabled, float speed) {
        Joint* joint = find(id);
        if (!joint || (joint->kind != Kind::Hinge && joint->kind != Kind::Slider) ||
            (joint->motor == enabled && joint->motorSpeed == speed)) {
            return;
        }
        joint->motor = enabled;
        joint->motorSpeed = speed;
        joint->motorImpulse = enabled ? joint->motorImpulse : 0.0f;
        m_disturbed.push_back(joint->a);
        m_disturbed.push_back(joint->b);
    }

    void Joints::shiftOrigin(const glm::vec3& shift) {
        for (Joint& joint : m_joints) {
            if (joint.b == kNullEntity) {
                joint.anchorB -= shift;
            }
        }
    }

    float Joints::hingeAngle(JointId id) const {
        const Joint* joint = find(id);
        return joint && joint->kind == Kind::Hinge ? joint->position : 0.0f;
    }

    float Joints::sliderPosition(JointId id) const {
        const Joint* joint = find(id);
        return joint && joint->kind == Kind::Slider ? joint->position : 0.0f;
    }

    // --- The bodies of a step ---

    void Joints::begin(std::vector<PhysicsWorld::BodyEntry>& bodies) {
        m_broken.clear();
        const auto count = static_cast<std::uint32_t>(bodies.size());
        const auto gone = [&](Joint& joint) {
            joint.indexA = indexOf(bodies, joint.a, joint.indexA);
            joint.indexB = joint.b == kNullEntity ? count : indexOf(bodies, joint.b, joint.indexB);
            if (joint.indexA < count && (joint.b == kNullEntity || joint.indexB < count)) {
                return false;
            }
            m_disturbed.push_back(joint.a);
            m_disturbed.push_back(joint.b);
            m_changed = true;
            return true;
        };
        m_joints.erase(std::remove_if(m_joints.begin(), m_joints.end(), gone), m_joints.end());
        if (m_changed) {
            findRedundant();
            m_changed = false;
        }

        for (const Entity entity : m_disturbed) {
            const std::uint32_t index = indexOf(bodies, entity, count);
            if (index < count) {
                bodies[index].body->wake();
            }
        }
        m_disturbed.clear();
    }

    void Joints::findRedundant() {
        std::vector<std::uint32_t> byPair(m_joints.size());
        for (std::uint32_t i = 0; i < byPair.size(); ++i) {
            byPair[i] = i;
        }
        const auto pairOf = [&](std::uint32_t i) {
            const Joint& joint = m_joints[i];
            return precedes(joint.b, joint.a) ? std::make_pair(joint.b, joint.a)
                                              : std::make_pair(joint.a, joint.b);
        };
        std::sort(byPair.begin(), byPair.end(), [&](std::uint32_t x, std::uint32_t y) {
            const auto pairX = pairOf(x);
            const auto pairY = pairOf(y);
            if (pairX.first != pairY.first) {
                return precedes(pairX.first, pairY.first);
            }
            return pairX.second != pairY.second ? precedes(pairX.second, pairY.second) : x < y;
        });
        for (std::size_t i = 0; i < byPair.size(); ++i) {
            Joint& hinge = m_joints[byPair[i]];
            if (hinge.kind != Kind::Hinge) {
                continue;
            }
            const glm::vec3 axis = hinge.axesA * glm::vec3(0.0f, 0.0f, 1.0f);
            const auto supports = [&](std::size_t k) {
                const Joint& other = m_joints[byPair[k]];
                if (k == i || other.kind == Kind::Slider || other.kind == Kind::Distance) {
                    return false;
                }
                const glm::vec3 between =
                    (other.a == hinge.a ? other.anchorA : other.anchorB) - hinge.anchorA;
                const float along = glm::dot(between, axis);
                return std::abs(along) > kFarApart &&
                       glm::length(between - axis * along) < 0.1f * std::abs(along);
            };
            bool leans = false;
            for (std::size_t k = i; !leans && k-- > 0 && pairOf(byPair[k]) == pairOf(byPair[i]);) {
                leans = supports(k);
            }
            for (std::size_t k = i + 1; !leans && k < byPair.size() && pairOf(byPair[k]) == pairOf(byPair[i]);
                 ++k) {
                leans = supports(k);
            }
            hinge.leansOnOther = leans;
        }
    }

    void Joints::separate(const std::vector<PhysicsWorld::BodyEntry>& bodies,
                          std::vector<std::pair<std::uint32_t, std::uint32_t>>& pairs) {
        m_separated.clear();
        for (Joint& joint : m_joints) {
            if (joint.collideConnected || joint.b == kNullEntity) {
                continue;
            }
            joint.indexA = indexOf(bodies, joint.a, joint.indexA);
            joint.indexB = indexOf(bodies, joint.b, joint.indexB);
            m_separated.emplace_back(std::min(joint.indexA, joint.indexB),
                                     std::max(joint.indexA, joint.indexB));
        }
        if (m_separated.empty()) {
            return;
        }
        std::sort(m_separated.begin(), m_separated.end());
        const auto joined = [&](const auto& pair) {
            return std::binary_search(m_separated.begin(), m_separated.end(), pair);
        };
        pairs.erase(std::remove_if(pairs.begin(), pairs.end(), joined), pairs.end());
    }

    void Joints::prepare(std::vector<PhysicsWorld::BodyEntry>& bodies, const std::vector<SolverBody>& moving,
                         float h) {
        m_h = h;
        m_links.clear();
        m_active.clear();
        m_between.clear();
        const auto world = static_cast<std::uint32_t>(bodies.size());
        for (std::uint32_t i = 0; i < m_joints.size(); ++i) {
            Joint& joint = m_joints[i];
            const bool toWorld = joint.b == kNullEntity;
            joint.indexA = indexOf(bodies, joint.a, joint.indexA);
            joint.indexB = toWorld ? world : indexOf(bodies, joint.b, joint.indexB);
            joint.pull = 0.0f;
            // The missing ones sleep
            if (joint.indexA == world || (!toWorld && joint.indexB == world) ||
                (moving[joint.indexA].inverseMass <= 0.0f && moving[joint.indexB].inverseMass <= 0.0f)) {
                continue;
            }
            m_links.push_back({joint.indexA, joint.indexB, false});
            m_active.push_back(i);
            m_between.push_back(bodies[joint.indexA].transform->position -
                                (toWorld ? joint.anchorB : bodies[joint.indexB].transform->position));
            bodies[joint.indexA].solved = true;
            if (!toWorld) {
                bodies[joint.indexB].solved = true;
            }
        }
    }

    // --- Solving ---

    Joints::Placed Joints::placed(const Joint& joint, const SolverBody& a, const SolverBody& b,
                                  std::size_t link) const {
        Placed at;
        at.offsetA = a.rotation * joint.anchorA;
        at.offsetB = joint.b == kNullEntity ? glm::vec3(0.0f) : b.rotation * joint.anchorB;
        at.apart = m_between[link] + (a.moved - b.moved) + (at.offsetA - at.offsetB);
        const glm::quat axesB = b.rotation * joint.axesB;
        at.axes = glm::mat3_cast(axesB);
        at.relative = glm::conjugate(axesB) * (a.rotation * joint.axesA);
        if (at.relative.w < 0.0f) {
            at.relative = -at.relative;
        }
        return at;
    }

    // Along a direction that B carries with it
    Joints::Row Joints::slideRow(const Placed& at, const glm::vec3& axis) {
        return {axis, glm::cross(at.offsetA, axis), glm::cross(at.offsetB + at.apart, axis)};
    }

    float Joints::twist(const glm::quat& relative) {
        return wrapped(2.0f * std::atan2(relative.z, relative.w));
    }

    // What the turn of the bodies does to the twist, which isn't only what they turn around its axis
    Joints::Row Joints::twistRow(const Placed& at) {
        const glm::quat& q = at.relative;
        const float size = std::max(q.w * q.w + q.z * q.z, kMinTwist);
        return turnRow(at.axes *
                       glm::vec3((q.z * q.x + q.w * q.y) / size, (q.z * q.y - q.w * q.x) / size, 1.0f));
    }

    Joints::Row Joints::distanceRow(const Placed& at) {
        const float length = glm::length(at.apart);
        const glm::vec3 axis = length > 1e-6f ? at.apart / length : at.axes[1];
        return {axis, glm::cross(at.offsetA, axis), glm::cross(at.offsetB, axis)};
    }

    // Away from the middle of the cone
    Joints::Row Joints::swingRow(const Placed& at) {
        const glm::vec3 axis = at.relative * glm::vec3(0.0f, 0.0f, 1.0f); // Of A, as seen from B
        const float length = std::sqrt(axis.x * axis.x + axis.y * axis.y);
        return turnRow(length > 1e-6f ? at.axes * glm::vec3(-axis.y / length, axis.x / length, 0.0f)
                                      : at.axes[0]);
    }

    float Joints::speed(const Row& row, const SolverBody& a, const SolverBody& b) {
        return glm::dot(row.axis, a.velocity - b.velocity) + glm::dot(row.turnA, a.angularVelocity) -
               glm::dot(row.turnB, b.angularVelocity);
    }

    float Joints::inverseMass(const Row& x, const Row& y, const SolverBody& a, const SolverBody& b) {
        return glm::dot(x.axis, y.axis) * (a.inverseMass + b.inverseMass) +
               glm::dot(x.turnA, a.inverseInertia * y.turnA) + glm::dot(x.turnB, b.inverseInertia * y.turnB);
    }

    void Joints::push(const Row& row, float impulse, SolverBody& a, SolverBody& b) {
        a.velocity += row.axis * (impulse * a.inverseMass);
        b.velocity -= row.axis * (impulse * b.inverseMass);
        a.angularVelocity += a.inverseInertia * (row.turnA * impulse);
        b.angularVelocity -= b.inverseInertia * (row.turnB * impulse);
    }

    void Joints::pushPoint(const Placed& at, const glm::vec3& impulse, SolverBody& a, SolverBody& b) {
        a.velocity += impulse * a.inverseMass;
        b.velocity -= impulse * b.inverseMass;
        a.angularVelocity += a.inverseInertia * glm::cross(at.offsetA, impulse);
        b.angularVelocity -= b.inverseInertia * glm::cross(at.offsetB, impulse);
    }

    Joints::Row Joints::holdingPoint(const Row& row, const Placed& at, const glm::mat3& pointMass,
                                     const SolverBody& a, const SolverBody& b, glm::vec3& reaction) {
        const glm::vec3 moves = row.axis * (a.inverseMass + b.inverseMass) +
                                glm::cross(a.inverseInertia * row.turnA, at.offsetA) +
                                glm::cross(b.inverseInertia * row.turnB, at.offsetB);
        reaction = -(pointMass * moves);
        return {row.axis + reaction, row.turnA + glm::cross(at.offsetA, reaction),
                row.turnB + glm::cross(at.offsetB, reaction)};
    }

    Joints::Row Joints::holdingTurn(const Row& row, const glm::mat3& turnMass, const SolverBody& a,
                                    const SolverBody& b, glm::vec3& reaction) {
        reaction = -(turnMass * (a.inverseInertia * row.turnA + b.inverseInertia * row.turnB));
        return {row.axis, row.turnA + reaction, row.turnB + reaction};
    }

    void Joints::solveLimit(float& impulse, const Row& row, float towards, float room, const Softness& soft,
                            SolverBody& a, SolverBody& b, bool pushOut) const {
        const float inverse = inverseMass(row, row, a, b);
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

    // Motor and limits of a hinge or a slider, and the limits of a twist
    float Joints::solveAxis(Joint& joint, const Row& row, float position, const Softness& soft, SolverBody& a,
                            SolverBody& b, bool pushOut) const {
        const float before = joint.motorImpulse + joint.lowImpulse - joint.highImpulse;
        if (joint.motor) {
            // It only helps to get to a limit. Pushing against one with all it has would go through it.
            float target = joint.motorSpeed;
            joint.atLimit = false;
            if (joint.limited && target != 0.0f) {
                const float towards = target > 0.0f ? 1.0f : -1.0f;
                const float room = target > 0.0f ? joint.high - position : position - joint.low;
                const float fastest = room > 0.0f ? room / m_h : pushOut ? room * soft.biasRate : 0.0f;
                target = towards * std::min(std::abs(target), fastest);
                joint.atLimit = room < kNearLimit;
            }
            const float inverse = inverseMass(row, row, a, b);
            const float most = joint.maxMotor * m_h;
            const float wanted =
                inverse > 0.0f ? joint.motorImpulse + (target - speed(row, a, b)) / inverse : 0.0f;
            const float total = std::clamp(wanted, -most, most);
            push(row, total - joint.motorImpulse, a, b);
            joint.motorImpulse = total;
        }
        if (joint.limited) {
            solveLimit(joint.lowImpulse, row, 1.0f, position - joint.low, soft, a, b, pushOut);
            solveLimit(joint.highImpulse, row, -1.0f, joint.high - position, soft, a, b, pushOut);
        }
        return joint.motorImpulse + joint.lowImpulse - joint.highImpulse - before;
    }

    glm::vec2 Joints::solveTwo(glm::vec3& impulse, const Row& first, const Row& second,
                               const glm::vec2& error, const Softness& soft, SolverBody& a, SolverBody& b) {
        const float k11 = inverseMass(first, first, a, b);
        const float k22 = inverseMass(second, second, a, b);
        const float k12 = inverseMass(first, second, a, b);
        const float determinant = k11 * k22 - k12 * k12;
        if (!(determinant > 0.0f)) {
            return glm::vec2(0.0f);
        }
        const float x = speed(first, a, b) + soft.biasRate * error.x;
        const float y = speed(second, a, b) + soft.biasRate * error.y;
        const float scale = soft.massScale / determinant;
        const float along = -(k22 * x - k12 * y) * scale - impulse.x * soft.impulseScale;
        const float across = -(k11 * y - k12 * x) * scale - impulse.y * soft.impulseScale;
        push(first, along, a, b);
        push(second, across, a, b);
        impulse.x += along;
        impulse.y += across;
        return {along, across};
    }

    void Joints::solveTurn(glm::vec3& impulse, const Placed& at, const glm::mat3& turnMass,
                           const Softness& soft, SolverBody& a, SolverBody& b) {
        const glm::vec3 error = at.axes * (glm::vec3(at.relative.x, at.relative.y, at.relative.z) * 2.0f);
        const glm::vec3 change =
            turnMass * (a.angularVelocity - b.angularVelocity + error * soft.biasRate) * -soft.massScale -
            impulse * soft.impulseScale;
        turn(change, a, b);
        impulse += change;
    }

    void Joints::solvePoint(glm::vec3& impulse, const Placed& at, const glm::mat3& pointMass,
                            const Softness& soft, SolverBody& a, SolverBody& b) {
        const glm::vec3 velocity = a.velocity + glm::cross(a.angularVelocity, at.offsetA) - b.velocity -
                                   glm::cross(b.angularVelocity, at.offsetB);
        const glm::vec3 change =
            pointMass * (velocity + at.apart * soft.biasRate) * -soft.massScale - impulse * soft.impulseScale;
        pushPoint(at, change, a, b);
        impulse += change;
    }

    void Joints::solveWeld(Joint& joint, const Placed& at, const glm::mat3& turnMass, const Softness& soft,
                           SolverBody& a, SolverBody& b) {
        std::array<Row, 3> rows;
        glm::mat3 reactions(0.0f);
        for (int i = 0; i < 3; ++i) {
            glm::vec3 axis(0.0f);
            axis[i] = 1.0f;
            const Row row{axis, glm::cross(at.offsetA, axis), glm::cross(at.offsetB, axis)};
            rows[static_cast<std::size_t>(i)] = holdingTurn(row, turnMass, a, b, reactions[i]);
        }
        glm::mat3 inverse(0.0f);
        glm::vec3 velocity(0.0f);
        for (int i = 0; i < 3; ++i) {
            const Row& row = rows[static_cast<std::size_t>(i)];
            velocity[i] = speed(row, a, b);
            for (int j = 0; j <= i; ++j) {
                inverse[i][j] = inverse[j][i] = inverseMass(row, rows[static_cast<std::size_t>(j)], a, b);
            }
        }
        const glm::vec3 change =
            glm::inverse(inverse) * (velocity + at.apart * soft.biasRate) * -soft.massScale -
            joint.linear * soft.impulseScale;
        pushPoint(at, change, a, b);
        turn(reactions * change, a, b);
        joint.linear += change;
        joint.angular += reactions * change;
    }

    void Joints::solveDistance(Joint& joint, const Placed& at, const Softness& soft, SolverBody& a,
                               SolverBody& b, bool pushOut) const {
        const Row row = distanceRow(at);
        const float distance = glm::length(at.apart);
        const bool spring = joint.frequency > 0.0f;
        // A spring is as soft as it was asked to be, also when nothing is pushed out
        const Softness how = spring    ? Softness::of(joint.frequency, joint.damping, m_h)
                             : pushOut ? soft
                                       : Softness{};
        if (joint.high - joint.low <= 1e-6f) {
            const float inverse = inverseMass(row, row, a, b);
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

    void Joints::warmStart(std::vector<SolverBody>& moving) {
        for (std::size_t i = 0; i < m_active.size(); ++i) {
            const Joint& joint = m_joints[m_active[i]];
            SolverBody& a = moving[m_links[i].a];
            SolverBody& b = moving[m_links[i].b];
            const Placed at = placed(joint, a, b, i);
            const float along = joint.motorImpulse + joint.lowImpulse - joint.highImpulse;
            switch (joint.kind) {
            case Kind::Fixed:
                turn(joint.angular, a, b);
                pushPoint(at, joint.linear, a, b);
                break;
            case Kind::Hinge:
                turn(at.axes * glm::vec3(joint.angular.x, joint.angular.y, along), a, b);
                pushPoint(at, joint.linear, a, b);
                break;
            case Kind::Slider:
                turn(joint.angular, a, b);
                push(slideRow(at, at.axes * glm::vec3(joint.linear.x, joint.linear.y, along)), 1.0f, a, b);
                break;
            case Kind::Cone:
                push(twistRow(at), along, a, b);
                push(swingRow(at), -joint.swingImpulse, a, b);
                pushPoint(at, joint.linear, a, b);
                break;
            case Kind::Ball: pushPoint(at, joint.linear, a, b); break;
            case Kind::Distance: push(distanceRow(at), joint.linear.x + along, a, b); break;
            }
        }
    }

    void Joints::solve(std::vector<SolverBody>& moving, bool pushOut) {
        const Softness soft = Softness::of(std::min(kJointFrequency, 0.25f / m_h), kJointDamping, m_h);
        const Softness hold = pushOut ? soft : Softness{};
        for (std::size_t i = 0; i < m_active.size(); ++i) {
            Joint& joint = m_joints[m_active[i]];
            SolverBody& a = moving[m_links[i].a];
            SolverBody& b = moving[m_links[i].b];
            const Placed at = placed(joint, a, b, i);
            const bool byTurn = joint.kind == Kind::Fixed || joint.kind == Kind::Slider;
            // What the other rows of the joint hold: its turn, or its point
            const glm::mat3 mass =
                joint.kind == Kind::Distance ? glm::mat3(0.0f)
                : byTurn ? turnMassOf(a, b)
                         : glm::inverse(pointInverseMass(a, at.offsetA) + pointInverseMass(b, at.offsetB));
            glm::vec3& held = byTurn ? joint.angular : joint.linear;
            const auto holding = [&](const Row& row, glm::vec3& reaction) {
                return byTurn ? holdingTurn(row, mass, a, b, reaction)
                              : holdingPoint(row, at, mass, a, b, reaction);
            };
            const auto solveAlong = [&](const Row& row, float position) {
                glm::vec3 reaction;
                const Row whole = holding(row, reaction);
                held += reaction * solveAxis(joint, whole, position, soft, a, b, pushOut);
            };
            const auto solveAcross = [&](glm::vec3& impulse, const Row& first, const Row& second,
                                         const glm::vec2& error) {
                glm::vec3 reactionX;
                glm::vec3 reactionY;
                const Row wholeX = holding(first, reactionX);
                const Row wholeY = holding(second, reactionY);
                const glm::vec2 change = solveTwo(impulse, wholeX, wholeY, error, hold, a, b);
                held += reactionX * change.x + reactionY * change.y;
            };
            // From the middle of the limits, so that both can be near half a turn
            const auto angle = [&] {
                const float middle = joint.limited ? (joint.low + joint.high) * 0.5f : 0.0f;
                return middle + wrapped(twist(at.relative) - middle);
            };
            const glm::vec3 axis = at.relative * glm::vec3(0.0f, 0.0f, 1.0f); // Of A, as seen from B
            switch (joint.kind) {
            case Kind::Fixed:
                solveTurn(joint.angular, at, mass, hold, a, b);
                solveWeld(joint, at, mass, hold, a, b);
                break;
            case Kind::Hinge:
                solveAlong(turnRow(at.axes[2]), angle());
                if (joint.leansOnOther) {
                    joint.angular = glm::vec3(0.0f);
                } else {
                    solveAcross(joint.angular, turnRow(at.axes[0]), turnRow(at.axes[1]), {-axis.y, axis.x});
                }
                solvePoint(joint.linear, at, mass, hold, a, b);
                break;
            case Kind::Slider: {
                const glm::vec3 apart = at.apart * at.axes;
                solveAlong(slideRow(at, at.axes[2]), apart.z);
                solveTurn(joint.angular, at, mass, hold, a, b);
                solveAcross(joint.linear, slideRow(at, at.axes[0]), slideRow(at, at.axes[1]),
                            {apart.x, apart.y});
                break;
            }
            case Kind::Cone: {
                solveAlong(twistRow(at), angle());
                glm::vec3 reaction;
                const Row swing = holding(swingRow(at), reaction);
                const float before = joint.swingImpulse;
                const float room = joint.cone - std::acos(std::clamp(axis.z, -1.0f, 1.0f));
                solveLimit(joint.swingImpulse, swing, -1.0f, room, soft, a, b, pushOut);
                joint.linear += reaction * (before - joint.swingImpulse);
                solvePoint(joint.linear, at, mass, hold, a, b);
                break;
            }
            case Kind::Ball: solvePoint(joint.linear, at, mass, hold, a, b); break;
            case Kind::Distance: solveDistance(joint, at, soft, a, b, pushOut); break;
            }
        }
    }

    void Joints::measure() {
        for (const std::uint32_t i : m_active) {
            Joint& joint = m_joints[i];
            if (joint.breakForce > 0.0f) {
                const bool turns = joint.kind == Kind::Hinge || joint.kind == Kind::Cone;
                const float along = turns ? 0.0f : joint.lowImpulse - joint.highImpulse;
                const float across = glm::length(joint.linear);
                joint.pull += std::sqrt(across * across + along * along);
            }
        }
    }

    void Joints::finish(const std::vector<SolverBody>& moving, int substeps) {
        bool anyBroken = false;
        for (std::size_t i = 0; i < m_active.size(); ++i) {
            Joint& joint = m_joints[m_active[i]];
            const Placed at = placed(joint, moving[m_links[i].a], moving[m_links[i].b], i);
            if (joint.kind == Kind::Hinge) {
                joint.position = twist(at.relative);
            } else if (joint.kind == Kind::Slider) {
                joint.position = glm::dot(at.apart, at.axes[2]);
            }
            m_links[i].turning = joint.motor && joint.motorSpeed != 0.0f && !joint.atLimit &&
                                 std::abs(joint.motorImpulse) < 0.99f * joint.maxMotor * m_h;
            if (joint.breakForce > 0.0f &&
                joint.pull > joint.breakForce * m_h * static_cast<float>(substeps)) {
                m_broken.push_back(JointId{joint.id});
                m_disturbed.push_back(joint.a);
                m_disturbed.push_back(joint.b);
                anyBroken = true;
            }
        }
        if (anyBroken) {
            const auto broke = [&](const Joint& joint) {
                return std::find(m_broken.begin(), m_broken.end(), JointId{joint.id}) != m_broken.end();
            };
            m_joints.erase(std::remove_if(m_joints.begin(), m_joints.end(), broke), m_joints.end());
            m_changed = true;
        }
    }

} // namespace mge
