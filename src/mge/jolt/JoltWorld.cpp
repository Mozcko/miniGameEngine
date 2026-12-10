#include <mge/jolt/JoltWorld.h>

#include <mge/core/Log.h>

// Jolt must be included first (Jolt.h), and only here: the public headers never expose it
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/GroupFilter.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

namespace mge {

    namespace {
        // ---- Process-wide Jolt registration (refcounted: several worlds may exist) ----
        std::mutex registerMutex;
        int registerCount = 0;

        void acquireJolt() {
            std::lock_guard<std::mutex> lock(registerMutex);
            if (registerCount++ == 0) {
                JPH::RegisterDefaultAllocator();
                JPH::Factory::sInstance = new JPH::Factory();
                JPH::RegisterTypes();
            }
        }

        void releaseJolt() {
            std::lock_guard<std::mutex> lock(registerMutex);
            if (--registerCount == 0) {
                JPH::UnregisterTypes();
                delete JPH::Factory::sInstance;
                JPH::Factory::sInstance = nullptr;
            }
        }

        // ---- Layers: static vs moving ----
        constexpr JPH::ObjectLayer kLayerStatic = 0;
        constexpr JPH::ObjectLayer kLayerMoving = 1;
        constexpr JPH::BroadPhaseLayer kBroadStatic(0);
        constexpr JPH::BroadPhaseLayer kBroadMoving(1);

        class BroadPhaseLayers final : public JPH::BroadPhaseLayerInterface {
        public:
            JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
            JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
                return layer == kLayerStatic ? kBroadStatic : kBroadMoving;
            }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
            const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
                return layer == kBroadStatic ? "Static" : "Moving";
            }
#endif
        };

        class ObjectVsBroadPhase final : public JPH::ObjectVsBroadPhaseLayerFilter {
        public:
            bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer broad) const override {
                return layer == kLayerMoving || broad == kBroadMoving;
            }
        };

        class ObjectPairs final : public JPH::ObjectLayerPairFilter {
        public:
            bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
                return a == kLayerMoving || b == kLayerMoving;
            }
        };

        JPH::Vec3 toJ(const glm::vec3& v) {
            return {v.x, v.y, v.z};
        }
        JPH::RVec3 toJR(const glm::vec3& v) {
            return {v.x, v.y, v.z};
        }
        JPH::Quat toJ(const glm::quat& q) {
            return JPH::Quat(q.x, q.y, q.z, q.w).Normalized();
        }
        glm::vec3 toG(JPH::Vec3Arg v) {
            return {v.GetX(), v.GetY(), v.GetZ()};
        }
#ifdef JPH_DOUBLE_PRECISION
        glm::vec3 toG(JPH::RVec3Arg v) {
            return {float(v.GetX()), float(v.GetY()), float(v.GetZ())};
        }
#endif
        glm::quat toG(JPH::QuatArg q) {
            return glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ());
        }

        JPH::EMotionType toJ(MotionType m) {
            switch (m) {
            case MotionType::Static: return JPH::EMotionType::Static;
            case MotionType::Kinematic: return JPH::EMotionType::Kinematic;
            case MotionType::Dynamic: break;
            }
            return JPH::EMotionType::Dynamic;
        }

        // A normal perpendicular to `axis`
        JPH::Vec3 perpendicular(JPH::Vec3Arg axis) {
            return axis.GetNormalizedPerpendicular();
        }

        // Bodies in the same non-zero group don't collide
        class SameGroupFilter final : public JPH::GroupFilter {
        public:
            bool CanCollide(const JPH::CollisionGroup& a, const JPH::CollisionGroup& b) const override {
                return a.GetGroupID() == JPH::CollisionGroup::cInvalidGroup ||
                       a.GetGroupID() != b.GetGroupID();
            }
        };

        enum class JointKind : std::uint8_t {
            Fixed,
            Hinge,
            Slider,
            Ball,
            Cone,
            Distance
        };

        struct JointEntry {
            JPH::Ref<JPH::TwoBodyConstraint> constraint;
            JointKind kind = JointKind::Fixed;
            float breakForce = 0.0f;
            JPH::BodyID a, b;
        };

        class ContactRecorder final : public JPH::ContactListener {
        public:
            void OnContactAdded(const JPH::Body& b1, const JPH::Body& b2,
                                const JPH::ContactManifold& manifold, JPH::ContactSettings&) override {
                ContactEvent e;
                e.a.value = b1.GetID().GetIndexAndSequenceNumber();
                e.b.value = b2.GetID().GetIndexAndSequenceNumber();
                const JPH::RVec3 p = manifold.GetWorldSpaceContactPointOn1(0);
                e.point = glm::vec3(float(p.GetX()), float(p.GetY()), float(p.GetZ()));
                e.normal = toG(manifold.mWorldSpaceNormal);
                // Approximate impulse: relative normal speed × reduced mass
                const JPH::Vec3 v1 = b1.IsStatic() ? JPH::Vec3::sZero() : b1.GetLinearVelocity();
                const JPH::Vec3 v2 = b2.IsStatic() ? JPH::Vec3::sZero() : b2.GetLinearVelocity();
                const float speed = std::abs((v2 - v1).Dot(manifold.mWorldSpaceNormal));
                const float im1 = b1.IsDynamic() ? b1.GetMotionProperties()->GetInverseMass() : 0.0f;
                const float im2 = b2.IsDynamic() ? b2.GetMotionProperties()->GetInverseMass() : 0.0f;
                e.impulse = im1 + im2 > 0.0f ? speed / (im1 + im2) : 0.0f;
                std::lock_guard<std::mutex> lock(mutex);
                events.push_back(e);
            }
            std::mutex mutex;
            std::vector<ContactEvent> events;
        };
    } // namespace

    // ---- BodyDesc factories ----

    BodyDesc BodyDesc::box(const glm::vec3& size, MotionType motion) {
        BodyDesc d;
        d.shape = ShapeType::Box;
        d.halfExtents = size * 0.5f;
        d.motion = motion;
        return d;
    }
    BodyDesc BodyDesc::sphere(float radius, MotionType motion) {
        BodyDesc d;
        d.shape = ShapeType::Sphere;
        d.radius = radius;
        d.motion = motion;
        return d;
    }
    BodyDesc BodyDesc::capsule(float radius, float height, MotionType motion) {
        BodyDesc d;
        d.shape = ShapeType::Capsule;
        d.radius = radius;
        d.halfHeight = std::max(height * 0.5f - radius, 0.01f);
        d.motion = motion;
        return d;
    }
    BodyDesc BodyDesc::convexHull(const MeshData& mesh, MotionType motion) {
        BodyDesc d;
        d.shape = ShapeType::ConvexHull;
        d.mesh = &mesh;
        d.motion = motion;
        return d;
    }
    BodyDesc BodyDesc::triangleMesh(const MeshData& mesh, MotionType motion) {
        BodyDesc d;
        d.shape = ShapeType::Mesh;
        d.mesh = &mesh;
        d.motion = motion == MotionType::Dynamic ? MotionType::Static : motion;
        return d;
    }

    // ---- World ----

    struct JoltWorld::Impl {
        JoltSettings settings;
        BroadPhaseLayers broadLayers;
        ObjectVsBroadPhase objectVsBroad;
        ObjectPairs objectPairs;
        std::unique_ptr<JPH::TempAllocatorImpl> temp;
        std::unique_ptr<JPH::JobSystem> jobs;
        std::unique_ptr<JPH::PhysicsSystem> system;
        ContactRecorder contacts;
        std::vector<ContactEvent> lastContacts;
        JPH::Ref<SameGroupFilter> groupFilter; // Created after Jolt is registered (its allocator)
        std::map<std::uint32_t, JointEntry> joints;
        std::uint32_t nextJoint = 0;
        std::size_t bodies = 0;
        float lastDt = 1.0f / 60.0f;

        JPH::BodyInterface& bi() { return system->GetBodyInterfaceNoLock(); }
        const JPH::BodyInterface& bi() const { return system->GetBodyInterfaceNoLock(); }
        static JPH::BodyID id(BodyId b) { return JPH::BodyID(b.value); }

        JPH::ShapeRefC makeShape(const BodyDesc& d) const {
            JPH::ShapeSettings::ShapeResult result;
            switch (d.shape) {
            case ShapeType::Box: {
                const glm::vec3 h = glm::max(d.halfExtents, glm::vec3(0.01f));
                const float convex = std::min({h.x, h.y, h.z, 0.05f}) * 0.5f;
                result = JPH::BoxShapeSettings(toJ(h), convex).Create();
                break;
            }
            case ShapeType::Sphere:
                result = JPH::SphereShapeSettings(std::max(d.radius, 0.01f)).Create();
                break;
            case ShapeType::Capsule:
                result = JPH::CapsuleShapeSettings(std::max(d.halfHeight, 0.01f), std::max(d.radius, 0.01f))
                             .Create();
                break;
            case ShapeType::Cylinder: {
                const float convex = std::min({d.radius, d.halfHeight, 0.05f}) * 0.5f;
                result = JPH::CylinderShapeSettings(std::max(d.halfHeight, 0.01f), std::max(d.radius, 0.01f),
                                                    convex)
                             .Create();
                break;
            }
            case ShapeType::ConvexHull: {
                JPH::Array<JPH::Vec3> points;
                if (d.mesh)
                    for (const glm::vec3& p : d.mesh->positions) points.push_back(toJ(p));
                result = JPH::ConvexHullShapeSettings(points).Create();
                break;
            }
            case ShapeType::Mesh: {
                JPH::TriangleList triangles;
                if (d.mesh) {
                    const auto& pos = d.mesh->positions;
                    const auto& idx = d.mesh->indices;
                    for (std::size_t i = 0; i + 2 < idx.size(); i += 3) {
                        const glm::vec3 &p0 = pos[idx[i]], &p1 = pos[idx[i + 1]], &p2 = pos[idx[i + 2]];
                        triangles.push_back(JPH::Triangle(JPH::Float3(p0.x, p0.y, p0.z),
                                                          JPH::Float3(p1.x, p1.y, p1.z),
                                                          JPH::Float3(p2.x, p2.y, p2.z)));
                    }
                }
                result = JPH::MeshShapeSettings(triangles).Create();
                break;
            }
            }
            if (result.HasError()) {
                MGE_LOG_WARN("Physics", "Jolt shape failed (", result.GetError().c_str(),
                             "), using a small box");
                return JPH::BoxShapeSettings(JPH::Vec3::sReplicate(0.1f)).Create().Get();
            }
            return result.Get();
        }

        float jointForce(const JointEntry& j) const {
            const JPH::TwoBodyConstraint* c = j.constraint.GetPtr();
            float lambda = 0.0f;
            switch (j.kind) {
            case JointKind::Fixed:
                lambda = static_cast<const JPH::FixedConstraint*>(c)->GetTotalLambdaPosition().Length();
                break;
            case JointKind::Hinge:
                lambda = static_cast<const JPH::HingeConstraint*>(c)->GetTotalLambdaPosition().Length();
                break;
            case JointKind::Slider: {
                const JPH::Vector<2> l =
                    static_cast<const JPH::SliderConstraint*>(c)->GetTotalLambdaPosition();
                lambda = std::sqrt(l[0] * l[0] + l[1] * l[1]);
                break;
            }
            case JointKind::Ball:
                lambda = static_cast<const JPH::PointConstraint*>(c)->GetTotalLambdaPosition().Length();
                break;
            case JointKind::Cone:
                lambda = static_cast<const JPH::SwingTwistConstraint*>(c)->GetTotalLambdaPosition().Length();
                break;
            case JointKind::Distance:
                lambda = std::abs(static_cast<const JPH::DistanceConstraint*>(c)->GetTotalLambdaPosition());
                break;
            }
            return lambda / std::max(lastDt, 1e-6f); // Impulse per step → force
        }
    };

    JoltWorld::JoltWorld(const JoltSettings& settings) : m_impl(std::make_unique<Impl>()) {
        acquireJolt();
        Impl& w = *m_impl;
        w.settings = settings;
        w.groupFilter = new SameGroupFilter();
        w.temp = std::make_unique<JPH::TempAllocatorImpl>(16 * 1024 * 1024);
        if (settings.threads > 0)
            w.jobs = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs,
                                                                JPH::cMaxPhysicsBarriers, settings.threads);
        else
            w.jobs = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
        w.system = std::make_unique<JPH::PhysicsSystem>();
        w.system->Init(settings.maxBodies, 0, settings.maxBodyPairs, settings.maxContactConstraints,
                       w.broadLayers, w.objectVsBroad, w.objectPairs);
        w.system->SetGravity(toJ(settings.gravity));
        w.system->SetContactListener(&w.contacts);
    }

    JoltWorld::~JoltWorld() {
        if (m_impl) {
            for (auto& entry : m_impl->joints) m_impl->system->RemoveConstraint(entry.second.constraint);
            m_impl->joints.clear();
            JPH::BodyIDVector ids;
            m_impl->system->GetBodies(ids);
            for (const JPH::BodyID& id : ids) {
                if (m_impl->bi().IsAdded(id)) m_impl->bi().RemoveBody(id);
                m_impl->bi().DestroyBody(id);
            }
            m_impl.reset();
        }
        releaseJolt();
    }

    BodyId JoltWorld::addBody(const BodyDesc& desc, const glm::vec3& position, const glm::quat& rotation) {
        Impl& w = *m_impl;
        const JPH::ShapeRefC shape = w.makeShape(desc);
        const bool moving = desc.motion != MotionType::Static;
        JPH::BodyCreationSettings s(shape, toJR(position), toJ(rotation), toJ(desc.motion),
                                    moving ? kLayerMoving : kLayerStatic);
        s.mFriction = desc.friction;
        s.mRestitution = desc.restitution;
        s.mLinearDamping = desc.linearDamping;
        s.mAngularDamping = desc.angularDamping;
        s.mGravityFactor = desc.gravityFactor;
        s.mIsSensor = desc.sensor;
        s.mAllowSleeping = desc.allowSleep;
        s.mUserData = desc.userData;
        s.mMotionQuality = desc.continuous ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
        if (desc.motion == MotionType::Kinematic) s.mAllowDynamicOrKinematic = true;
        if (desc.collisionGroup != 0) {
            s.mCollisionGroup.SetGroupFilter(w.groupFilter);
            s.mCollisionGroup.SetGroupID(desc.collisionGroup);
        }
        if (desc.motion == MotionType::Dynamic && desc.mass > 0.0f) {
            s.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            s.mMassPropertiesOverride.mMass = desc.mass;
        }
        const JPH::BodyID id =
            w.bi().CreateAndAddBody(s, moving ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
        if (id.IsInvalid()) {
            MGE_LOG_WARN("Physics", "Jolt: body limit reached (", w.settings.maxBodies, ")");
            return {};
        }
        ++w.bodies;
        return BodyId{id.GetIndexAndSequenceNumber()};
    }

    void JoltWorld::removeBody(BodyId body) {
        if (!contains(body)) return;
        Impl& w = *m_impl;
        const JPH::BodyID id = Impl::id(body);
        // Joints first: Jolt constraints keep pointers to their bodies
        for (auto it = w.joints.begin(); it != w.joints.end();) {
            if (it->second.a == id || it->second.b == id) {
                w.system->RemoveConstraint(it->second.constraint);
                it = w.joints.erase(it);
            } else {
                ++it;
            }
        }
        w.bi().RemoveBody(id);
        w.bi().DestroyBody(id);
        --w.bodies;
    }

    bool JoltWorld::contains(BodyId body) const {
        return body.valid() && m_impl->bi().IsAdded(Impl::id(body));
    }
    std::size_t JoltWorld::bodyCount() const {
        return m_impl->bodies;
    }

    glm::vec3 JoltWorld::position(BodyId body) const {
        if (!contains(body)) return glm::vec3(0.0f);
        const JPH::RVec3 p = m_impl->bi().GetPosition(Impl::id(body));
        return {float(p.GetX()), float(p.GetY()), float(p.GetZ())};
    }
    glm::quat JoltWorld::rotation(BodyId body) const {
        return contains(body) ? toG(m_impl->bi().GetRotation(Impl::id(body))) : glm::quat(1, 0, 0, 0);
    }
    glm::vec3 JoltWorld::linearVelocity(BodyId body) const {
        return contains(body) ? toG(m_impl->bi().GetLinearVelocity(Impl::id(body))) : glm::vec3(0.0f);
    }
    glm::vec3 JoltWorld::angularVelocity(BodyId body) const {
        return contains(body) ? toG(m_impl->bi().GetAngularVelocity(Impl::id(body))) : glm::vec3(0.0f);
    }
    float JoltWorld::mass(BodyId body) const {
        if (!contains(body)) return 0.0f;
        JPH::BodyLockRead lock(m_impl->system->GetBodyLockInterfaceNoLock(), Impl::id(body));
        if (!lock.Succeeded() || !lock.GetBody().IsDynamic()) return 0.0f;
        const float inverse = lock.GetBody().GetMotionProperties()->GetInverseMass();
        return inverse > 0.0f ? 1.0f / inverse : 0.0f;
    }
    bool JoltWorld::sleeping(BodyId body) const {
        return contains(body) && !m_impl->bi().IsActive(Impl::id(body));
    }
    std::uint32_t JoltWorld::userData(BodyId body) const {
        return contains(body) ? std::uint32_t(m_impl->bi().GetUserData(Impl::id(body))) : 0u;
    }

    void JoltWorld::setTransform(BodyId body, const glm::vec3& position, const glm::quat& rotation) {
        if (contains(body))
            m_impl->bi().SetPositionAndRotation(Impl::id(body), toJR(position), toJ(rotation),
                                                JPH::EActivation::Activate);
    }
    void JoltWorld::moveKinematic(BodyId body, const glm::vec3& position, const glm::quat& rotation,
                                  float dt) {
        if (contains(body) && dt > 0.0f)
            m_impl->bi().MoveKinematic(Impl::id(body), toJR(position), toJ(rotation), dt);
    }
    void JoltWorld::setLinearVelocity(BodyId body, const glm::vec3& velocity) {
        if (contains(body)) m_impl->bi().SetLinearVelocity(Impl::id(body), toJ(velocity));
    }
    void JoltWorld::setAngularVelocity(BodyId body, const glm::vec3& velocity) {
        if (contains(body)) m_impl->bi().SetAngularVelocity(Impl::id(body), toJ(velocity));
    }
    void JoltWorld::addForce(BodyId body, const glm::vec3& force) {
        if (contains(body)) m_impl->bi().AddForce(Impl::id(body), toJ(force));
    }
    void JoltWorld::addTorque(BodyId body, const glm::vec3& torque) {
        if (contains(body)) m_impl->bi().AddTorque(Impl::id(body), toJ(torque));
    }
    void JoltWorld::addImpulse(BodyId body, const glm::vec3& impulse) {
        if (contains(body)) m_impl->bi().AddImpulse(Impl::id(body), toJ(impulse));
    }
    void JoltWorld::addImpulseAt(BodyId body, const glm::vec3& impulse, const glm::vec3& point) {
        if (contains(body)) m_impl->bi().AddImpulse(Impl::id(body), toJ(impulse), toJR(point));
    }
    void JoltWorld::wake(BodyId body) {
        if (contains(body)) m_impl->bi().ActivateBody(Impl::id(body));
    }

    // ---- Joints ----

    namespace {
        // Locks both bodies (b may be the world) and creates the constraint
        template <typename Settings>
        JPH::Ref<JPH::TwoBodyConstraint> createConstraint(JPH::PhysicsSystem& system, JPH::BodyID a,
                                                          JPH::BodyID b, const Settings& settings) {
            if (b.IsInvalid()) {
                JPH::BodyLockWrite lock(system.GetBodyLockInterfaceNoLock(), a);
                if (!lock.Succeeded()) return nullptr;
                return settings.Create(JPH::Body::sFixedToWorld, lock.GetBody());
            }
            JPH::BodyID ids[2] = {a, b};
            JPH::BodyLockMultiWrite lock(system.GetBodyLockInterfaceNoLock(), ids, 2);
            JPH::Body* bodyA = lock.GetBody(0);
            JPH::Body* bodyB = lock.GetBody(1);
            if (!bodyA || !bodyB) return nullptr;
            return settings.Create(*bodyA, *bodyB);
        }
    } // namespace

#define MGE_DETAIL_ADD_JOINT(KIND, SETTINGS)                                                                 \
    Impl& w = *m_impl;                                                                                       \
    if (!contains(a) || (b.valid() && !contains(b))) return {};                                              \
    /* Jolt order: body 1 = b (or the world), body 2 = a */                                                  \
    JPH::Ref<JPH::TwoBodyConstraint> c = createConstraint(*w.system, Impl::id(a), Impl::id(b), SETTINGS);    \
    if (!c) return {};                                                                                       \
    w.system->AddConstraint(c);                                                                              \
    w.bi().ActivateBody(Impl::id(a));                                                                        \
    if (b.valid()) w.bi().ActivateBody(Impl::id(b));                                                         \
    const std::uint32_t handle = w.nextJoint++;                                                              \
    w.joints[handle] = JointEntry{c, KIND, desc.breakForce, Impl::id(a), Impl::id(b)};                       \
    return JointId{handle};

    JointId JoltWorld::addFixedJoint(BodyId a, BodyId b, const FixedJointDesc& desc) {
        JPH::FixedConstraintSettings s;
        s.mAutoDetectPoint = true;
        MGE_DETAIL_ADD_JOINT(JointKind::Fixed, s)
    }

    JointId JoltWorld::addHingeJoint(BodyId a, BodyId b, const HingeJointDesc& desc) {
        JPH::HingeConstraintSettings s;
        const JPH::Vec3 axis = toJ(glm::normalize(desc.axis));
        s.mPoint1 = s.mPoint2 = toJR(desc.anchor);
        s.mHingeAxis1 = s.mHingeAxis2 = axis;
        s.mNormalAxis1 = s.mNormalAxis2 = perpendicular(axis);
        s.mLimitsMin = std::max(desc.minAngle, -JPH::JPH_PI);
        s.mLimitsMax = std::min(desc.maxAngle, JPH::JPH_PI);
        s.mMotorSettings.SetTorqueLimit(desc.maxMotorTorque);
        JointId result = [&]() -> JointId { MGE_DETAIL_ADD_JOINT(JointKind::Hinge, s) }();
        if (result.valid() && desc.motor) setMotor(result, true, desc.motorSpeed);
        return result;
    }

    JointId JoltWorld::addSliderJoint(BodyId a, BodyId b, const SliderJointDesc& desc) {
        JPH::SliderConstraintSettings s;
        const JPH::Vec3 axis = toJ(glm::normalize(desc.axis));
        s.mPoint1 = s.mPoint2 = toJR(desc.anchor);
        s.mSliderAxis1 = s.mSliderAxis2 = axis;
        s.mNormalAxis1 = s.mNormalAxis2 = perpendicular(axis);
        s.mLimitsMin = desc.minDistance;
        s.mLimitsMax = desc.maxDistance;
        s.mMotorSettings.SetForceLimit(desc.maxMotorForce);
        JointId result = [&]() -> JointId { MGE_DETAIL_ADD_JOINT(JointKind::Slider, s) }();
        if (result.valid() && desc.motor) setMotor(result, true, desc.motorSpeed);
        return result;
    }

    JointId JoltWorld::addBallJoint(BodyId a, BodyId b, const BallJointDesc& desc) {
        JPH::PointConstraintSettings s;
        s.mPoint1 = s.mPoint2 = toJR(desc.anchor);
        MGE_DETAIL_ADD_JOINT(JointKind::Ball, s)
    }

    JointId JoltWorld::addConeJoint(BodyId a, BodyId b, const ConeJointDesc& desc) {
        JPH::SwingTwistConstraintSettings s;
        const JPH::Vec3 axis = toJ(glm::normalize(desc.twistAxis));
        s.mPosition1 = s.mPosition2 = toJR(desc.anchor);
        s.mTwistAxis1 = s.mTwistAxis2 = axis;
        s.mPlaneAxis1 = s.mPlaneAxis2 = perpendicular(axis);
        s.mNormalHalfConeAngle = s.mPlaneHalfConeAngle = desc.coneAngle;
        s.mTwistMinAngle = desc.twistMin;
        s.mTwistMaxAngle = desc.twistMax;
        MGE_DETAIL_ADD_JOINT(JointKind::Cone, s)
    }

    JointId JoltWorld::addDistanceJoint(BodyId a, BodyId b, const DistanceJointDesc& desc) {
        JPH::DistanceConstraintSettings s;
        // Body 1 is b (or the world), body 2 is a
        s.mPoint1 = toJR(desc.anchorB);
        s.mPoint2 = toJR(desc.anchorA);
        s.mMinDistance = desc.minDistance;
        s.mMaxDistance = desc.maxDistance;
        if (desc.frequency > 0.0f) {
            s.mLimitsSpringSettings.mFrequency = desc.frequency;
            s.mLimitsSpringSettings.mDamping = desc.damping;
        }
        MGE_DETAIL_ADD_JOINT(JointKind::Distance, s)
    }

#undef MGE_DETAIL_ADD_JOINT

    void JoltWorld::removeJoint(JointId joint) {
        auto it = m_impl->joints.find(joint.value);
        if (it == m_impl->joints.end()) return;
        m_impl->system->RemoveConstraint(it->second.constraint);
        m_impl->bi().ActivateBody(it->second.b.IsInvalid() ? it->second.a : it->second.b);
        m_impl->bi().ActivateBody(it->second.a);
        m_impl->joints.erase(it);
    }

    bool JoltWorld::contains(JointId joint) const {
        return m_impl->joints.count(joint.value) != 0;
    }
    std::size_t JoltWorld::jointCount() const {
        return m_impl->joints.size();
    }

    void JoltWorld::setMotor(JointId joint, bool enabled, float speed) {
        auto it = m_impl->joints.find(joint.value);
        if (it == m_impl->joints.end()) return;
        const JPH::EMotorState state = enabled ? JPH::EMotorState::Velocity : JPH::EMotorState::Off;
        if (it->second.kind == JointKind::Hinge) {
            auto* hinge = static_cast<JPH::HingeConstraint*>(it->second.constraint.GetPtr());
            hinge->SetMotorState(state);
            hinge->SetTargetAngularVelocity(speed);
        } else if (it->second.kind == JointKind::Slider) {
            auto* slider = static_cast<JPH::SliderConstraint*>(it->second.constraint.GetPtr());
            slider->SetMotorState(state);
            slider->SetTargetVelocity(speed);
        } else {
            return;
        }
        m_impl->bi().ActivateBody(it->second.a);
    }

    float JoltWorld::hingeAngle(JointId joint) const {
        auto it = m_impl->joints.find(joint.value);
        if (it == m_impl->joints.end() || it->second.kind != JointKind::Hinge) return 0.0f;
        return static_cast<const JPH::HingeConstraint*>(it->second.constraint.GetPtr())->GetCurrentAngle();
    }

    float JoltWorld::sliderPosition(JointId joint) const {
        auto it = m_impl->joints.find(joint.value);
        if (it == m_impl->joints.end() || it->second.kind != JointKind::Slider) return 0.0f;
        return static_cast<const JPH::SliderConstraint*>(it->second.constraint.GetPtr())
            ->GetCurrentPosition();
    }

    // ---- Simulation ----

    void JoltWorld::step(float dt) {
        Impl& w = *m_impl;
        m_broken.clear();
        w.contacts.events.clear();
        if (dt <= 0.0f) return;
        w.lastDt = dt;
        const JPH::EPhysicsUpdateError error =
            w.system->Update(dt, std::max(w.settings.collisionSteps, 1), w.temp.get(), w.jobs.get());
        if (error != JPH::EPhysicsUpdateError::None)
            MGE_LOG_WARN("Physics", "Jolt update reported error flags ", int(error),
                         " (raise JoltSettings limits)");
        w.lastContacts = w.contacts.events;
        // Breakable joints: in id order, so breaking is deterministic
        for (auto it = w.joints.begin(); it != w.joints.end();) {
            if (it->second.breakForce > 0.0f && w.jointForce(it->second) > it->second.breakForce) {
                w.system->RemoveConstraint(it->second.constraint);
                m_broken.push_back(JointId{it->first});
                it = w.joints.erase(it);
            } else {
                ++it;
            }
        }
    }

    void JoltWorld::setGravity(const glm::vec3& gravity) {
        m_impl->settings.gravity = gravity;
        m_impl->system->SetGravity(toJ(gravity));
    }

    const std::vector<ContactEvent>& JoltWorld::contacts() const {
        return m_impl->lastContacts;
    }

    std::optional<PhysicsRayHit> JoltWorld::raycast(const Ray& ray, float maxDistance) const {
        const glm::vec3 dir = glm::normalize(ray.direction) * maxDistance;
        const JPH::RRayCast cast(toJR(ray.origin), toJ(dir));
        JPH::RayCastResult hit;
        if (!m_impl->system->GetNarrowPhaseQueryNoLock().CastRay(cast, hit)) return std::nullopt;
        PhysicsRayHit result;
        result.body.value = hit.mBodyID.GetIndexAndSequenceNumber();
        result.distance = hit.mFraction * maxDistance;
        const JPH::RVec3 point = cast.GetPointOnRay(hit.mFraction);
        result.point = glm::vec3(float(point.GetX()), float(point.GetY()), float(point.GetZ()));
        JPH::BodyLockRead lock(m_impl->system->GetBodyLockInterfaceNoLock(), hit.mBodyID);
        if (lock.Succeeded()) {
            JPH::Vec3 n = lock.GetBody().GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, point);
            if (n.Dot(toJ(dir)) > 0.0f) n = -n;
            result.normal = toG(n);
        }
        return result;
    }

    std::vector<BodyId> JoltWorld::overlapSphere(const glm::vec3& center, float radius) const {
        const JPH::SphereShape sphere(std::max(radius, 1e-3f));
        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
        m_impl->system->GetNarrowPhaseQueryNoLock().CollideShape(
            &sphere, JPH::Vec3::sReplicate(1.0f), JPH::RMat44::sTranslation(toJR(center)),
            JPH::CollideShapeSettings(), JPH::RVec3::sZero(), collector);
        std::vector<BodyId> bodies;
        for (const JPH::CollideShapeResult& hit : collector.mHits) {
            const BodyId id{hit.mBodyID2.GetIndexAndSequenceNumber()};
            if (std::find(bodies.begin(), bodies.end(), id) == bodies.end()) bodies.push_back(id);
        }
        std::sort(bodies.begin(), bodies.end(), [](BodyId x, BodyId y) { return x.value < y.value; });
        return bodies;
    }

    float JoltWorld::energy() const {
        JPH::BodyIDVector ids;
        m_impl->system->GetBodies(ids);
        const JPH::Vec3 g = m_impl->system->GetGravity();
        float total = 0.0f;
        for (const JPH::BodyID& id : ids) {
            JPH::BodyLockRead lock(m_impl->system->GetBodyLockInterfaceNoLock(), id);
            if (!lock.Succeeded() || !lock.GetBody().IsDynamic()) continue;
            const JPH::Body& body = lock.GetBody();
            const JPH::MotionProperties* mp = body.GetMotionProperties();
            if (mp->GetInverseMass() <= 0.0f) continue;
            const float m = 1.0f / mp->GetInverseMass();
            const JPH::Vec3 v = body.GetLinearVelocity();
            const JPH::Vec3 omega = body.GetAngularVelocity();
            const JPH::Mat44 inertia = body.GetInverseInertia().Inversed3x3();
            const JPH::RVec3 com = body.GetCenterOfMassPosition();
            total += 0.5f * m * v.LengthSq() + 0.5f * omega.Dot(inertia.Multiply3x3(omega)) -
                     m * g.Dot(JPH::Vec3(float(com.GetX()), float(com.GetY()), float(com.GetZ())));
        }
        return total;
    }

} // namespace mge
