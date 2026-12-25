#include <mge/physics/Vehicles.h>

#include <mge/physics/ShapeRaycast.h>
#include <mge/physics/VoxelRaycast.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace mge {

    namespace {

        constexpr float kTwoPi = 6.28318531f;
        constexpr int kIterations = 8;
        // Under this speed a tire takes its slip as if it went at it. Low, so that a parked car doesn't
        // creep.
        constexpr float kSlowest = 1e-4f;
        constexpr float kStopped = 0.5f;    // m/s at which throttle against the movement drives, not brakes
        constexpr float kWheelMass = 0.02f; // Share of the vehicle's
        constexpr float kSteepest = 0.25f;  // Cosine between the ground and the vehicle: beyond, it's a wall
        constexpr float kPushOut = 3.0f;    // m/s, at most
        constexpr float kUsualFriction = 0.5f; // Of a RigidBody

        // Rays of a wheel: how far from its center, forward, and how much higher its edge is there. In radii.
        struct WheelRay {
            float along;
            float rise;
        };
        constexpr std::array<WheelRay, 5> kRays{
            {{0.0f, 0.0f}, {0.5f, 0.133975f}, {-0.5f, 0.133975f}, {0.85f, 0.473217f}, {-0.85f, 0.473217f}}};

        // Share of the grip that a tire gives for a slip of 1 = where it gives the most
        float tireCurve(float slip, float slideGrip) {
            if (slip < 1.0f) {
                return slip * (1.5f - 0.5f * slip * slip);
            }
            const float t = std::min((slip - 1.0f) / 3.0f, 1.0f);
            return 1.0f + (slideGrip - 1.0f) * t * t * (3.0f - 2.0f * t);
        }

        float unit(float value) {
            return std::clamp(value, -1.0f, 1.0f);
        }

        bool hasInput(const Vehicle& vehicle) {
            return vehicle.throttle != 0.0f || vehicle.steer != 0.0f;
        }

    } // namespace

    void Vehicles::step(Registry& registry, std::vector<PhysicsWorld::BodyEntry>& bodies,
                        const PhysicsSettings& settings, const SolidQuery& voxels, float dt) {
        m_vehicles.clear();
        for (std::uint32_t i = 0; i < bodies.size(); ++i) {
            RigidBody& body = *bodies[i].body;
            if (!body.rotates || body.inverseMass() <= 0.0f) {
                continue;
            }
            Vehicle* vehicle = registry.tryGet<Vehicle>(bodies[i].entity);
            if (!vehicle || vehicle->wheels.empty()) {
                continue;
            }
            if (hasInput(*vehicle)) {
                body.wake();
            } else if (body.sleeping) {
                continue; // Lying on something, or parked against it
            }
            m_vehicles.push_back({i, vehicle});
        }
        if (m_vehicles.empty()) {
            return;
        }

        m_bounds.clear();
        for (const PhysicsWorld::BodyEntry& entry : bodies) {
            m_bounds.push_back(entry.body->oriented()
                                   ? entry.body->bounds(entry.transform->position, entry.transform->rotation)
                                   : entry.body->bounds(entry.transform->position));
        }
        for (std::size_t i = 0; i < m_vehicles.size(); ++i) {
            drive(i, bodies, settings, voxels, dt);
        }
    }

    // The springs are for the weight that each wheel carries, so that a vehicle rests level wherever its
    // wheels are
    void Vehicles::shareWeight(const Vehicle& vehicle, float mass) {
        const auto count = static_cast<float>(vehicle.wheels.size());
        glm::mat3 sums(0.0f);
        for (const VehicleWheel& wheel : vehicle.wheels) {
            const glm::vec3 row(1.0f, wheel.attach.x, wheel.attach.z);
            sums += glm::outerProduct(row, row);
        }
        for (int axis = 0; axis < 3; ++axis) {
            sums[axis][axis] += 1e-4f; // Wheels in a line, or only one
        }
        const glm::vec3 plane = glm::inverse(sums) * glm::vec3(mass, 0.0f, 0.0f);
        m_weights.clear();
        bool fair = true;
        for (const VehicleWheel& wheel : vehicle.wheels) {
            m_weights.push_back(plane.x + plane.y * wheel.attach.x + plane.z * wheel.attach.z);
            fair = fair && m_weights.back() > 0.1f * mass / count;
        }
        if (!fair) {
            m_weights.assign(vehicle.wheels.size(), mass / count);
        }
    }

    void Vehicles::steer(Vehicle& vehicle, const glm::vec3& localVelocity, float gravity, float dt) const {
        float steered = 0.0f, fixed = 0.0f, steeredZ = 0.0f, fixedZ = 0.0f, grip = 0.0f;
        for (const VehicleWheel& wheel : vehicle.wheels) {
            (wheel.steering != 0.0f ? steered : fixed) += 1.0f;
            (wheel.steering != 0.0f ? steeredZ : fixedZ) += wheel.attach.z;
            grip += wheel.grip;
        }
        if (steered == 0.0f) {
            return;
        }
        grip /= steered + fixed;
        const float wheelbase = fixed > 0.0f ? std::abs(fixedZ / fixed - steeredZ / steered) : 0.0f;

        float low = -vehicle.maxSteer;
        float high = vehicle.maxSteer;
        const float ahead = -localVelocity.z;
        if (vehicle.steerAssist && ahead > 1.0f) {
            // What the tires can hold at this speed, and also as far as the vehicle is sliding, to steer
            // against a skid
            const float most =
                std::atan(wheelbase * grip * gravity / (ahead * ahead)) + 1.5f * std::atan(vehicle.peakSlip);
            const float sliding = std::atan2(localVelocity.x, ahead);
            low = std::max(low, std::min(sliding, 0.0f) - most);
            high = std::min(high, std::max(sliding, 0.0f) + most);
        }
        const float wanted = std::clamp(unit(vehicle.steer) * vehicle.maxSteer, low, high);
        const float turn = vehicle.steerSpeed * dt;
        for (VehicleWheel& wheel : vehicle.wheels) {
            float target = wanted * wheel.steering;
            if (wheelbase > 0.0f && std::abs(target) > 1e-4f) {
                // Every wheel aims around the same point, so the one inside turns more
                const float radius = wheelbase / std::tan(std::abs(target));
                const float inside = target > 0.0f ? wheel.attach.x : -wheel.attach.x;
                target = std::copysign(std::atan(wheelbase / std::max(radius - inside, 0.2f)), target);
            }
            wheel.steerAngle += std::clamp(target - wheel.steerAngle, -turn, turn);
        }
    }

    void Vehicles::findNear(std::size_t self, const Vehicle& vehicle,
                            const std::vector<PhysicsWorld::BodyEntry>& bodies) {
        const Transform& transform = *bodies[self].transform;
        const glm::vec3 up = transform.rotation * glm::vec3(0.0f, 1.0f, 0.0f);
        Aabb reach;
        for (const VehicleWheel& wheel : vehicle.wheels) {
            const glm::vec3 attach = transform.position + transform.rotation * wheel.attach;
            const float down = wheel.suspensionLength + wheel.radius;
            reach.merge(Aabb::fromCenterExtents(attach, glm::vec3(wheel.radius)));
            reach.merge(Aabb::fromCenterExtents(attach - up * down, glm::vec3(wheel.radius)));
        }
        m_near.clear();
        for (std::uint32_t i = 0; i < m_bounds.size(); ++i) {
            if (i != self && m_bounds[i].intersects(reach)) {
                m_near.push_back(i);
            }
        }
    }

    void Vehicles::drive(std::size_t index, std::vector<PhysicsWorld::BodyEntry>& bodies,
                         const PhysicsSettings& settings, const SolidQuery& voxels, float dt) {
        const std::uint32_t self = m_vehicles[index].body;
        Vehicle& vehicle = *m_vehicles[index].vehicle;
        RigidBody& body = *bodies[self].body;
        const glm::vec3 center = bodies[self].transform->position;
        const glm::quat rotation = glm::normalize(bodies[self].transform->rotation);
        const glm::vec3 up = rotation * glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec3 ahead = rotation * glm::vec3(0.0f, 0.0f, -1.0f);
        const float mass = body.mass;
        const float inverseMass = body.inverseMass();
        const glm::mat3 inverseInertia = body.inverseInertia(rotation);
        const float gravity = glm::length(settings.gravity * body.gravityScale);

        shareWeight(vehicle, mass);
        steer(vehicle, glm::conjugate(rotation) * body.velocity, gravity, dt);
        findNear(self, vehicle, bodies);

        // --- The ground under each wheel ---
        m_contacts.clear();
        glm::vec3 groundVelocity(0.0f);
        const float stiffness = kTwoPi * std::max(vehicle.suspensionFrequency, 0.1f);
        for (std::size_t i = 0; i < vehicle.wheels.size(); ++i) {
            VehicleWheel& wheel = vehicle.wheels[i];
            const float radius = std::max(wheel.radius, 0.01f);
            const glm::vec3 attach = center + rotation * wheel.attach;
            const glm::vec3 heading =
                ahead * std::cos(wheel.steerAngle) + glm::cross(ahead, up) * std::sin(wheel.steerAngle);
            Contact contact;
            contact.wheel = &wheel;
            std::uint32_t ground = kNoBody;
            float length = wheel.suspensionLength;
            bool grounded = false;
            for (const WheelRay& at : kRays) {
                // From a radius over the highest place of the wheel's center
                const Ray ray(attach + up * radius + heading * (at.along * radius), -up);
                const float edge = radius * (2.0f - at.rise);
                const auto take = [&](float distance, const glm::vec3& normal, std::uint32_t on) {
                    if (distance <= 0.0f || distance - edge > length || glm::dot(normal, up) < kSteepest) {
                        return;
                    }
                    length = distance - edge;
                    contact.normal = normal;
                    ground = on;
                    grounded = true;
                };
                const float reach = edge + length;
                if (voxels) {
                    if (const auto hit = raycastBlocks(ray, reach, voxels)) {
                        take(hit->distance, hit->faceNormal(), kNoBody);
                    }
                }
                for (const std::uint32_t other : m_near) {
                    const Transform& transform = *bodies[other].transform;
                    if (const auto hit = raycastBody(ray, *bodies[other].body, transform.position,
                                                     transform.rotation, reach)) {
                        take(hit->distance, hit->normal, other);
                    }
                }
            }
            wheel.grounded = grounded;
            wheel.ground = ground == kNoBody ? kNullEntity : bodies[ground].entity;
            wheel.length = std::max(length, 0.0f);
            if (!grounded) {
                wheel.load = 0.0f;
                wheel.tireForce = glm::vec2(0.0f);
                wheel.skid = 0.0f;
                continue;
            }
            wheel.contactPoint = attach - up * (length + radius);
            wheel.contactNormal = contact.normal;

            contact.forward = glm::normalize(heading - contact.normal * glm::dot(heading, contact.normal));
            contact.right = glm::cross(contact.forward, contact.normal);
            contact.offset = wheel.contactPoint - center;
            contact.tireOffset = contact.offset - up * (glm::dot(contact.offset, up) *
                                                        std::clamp(vehicle.stability, 0.0f, 1.0f));
            const glm::vec3 leverNormal = glm::cross(contact.offset, contact.normal);
            const glm::vec3 leverForward = glm::cross(contact.tireOffset, contact.forward);
            const glm::vec3 leverRight = glm::cross(contact.tireOffset, contact.right);
            contact.turnNormal = inverseInertia * leverNormal;
            contact.turnForward = inverseInertia * leverForward;
            contact.turnRight = inverseInertia * leverRight;
            contact.responseNormal = inverseMass + glm::dot(leverNormal, contact.turnNormal);
            contact.responseForward = inverseMass + glm::dot(leverForward, contact.turnForward);
            contact.responseRight = inverseMass + glm::dot(leverRight, contact.turnRight);

            contact.grip = std::max(wheel.grip, 0.0f);
            if (ground != kNoBody) {
                const RigidBody& other = *bodies[ground].body;
                const glm::vec3 moves =
                    other.velocityAt(wheel.contactPoint - bodies[ground].transform->position);
                contact.groundForward = glm::dot(moves, contact.forward);
                contact.groundRight = glm::dot(moves, contact.right);
                contact.grip *= std::min(other.friction / kUsualFriction, 1.0f);
                groundVelocity += moves;
                contact.groundNormal = glm::dot(moves, contact.normal);
                if (other.inverseMass() > 0.0f) {
                    contact.ground = ground;
                }
            }

            const float spring = stiffness * stiffness * m_weights[i];
            const float damper = 2.0f * vehicle.suspensionDamping * stiffness * m_weights[i];
            contact.springImpulse = spring * (wheel.suspensionLength - wheel.length) * dt;
            contact.springDamping = (damper + spring * dt) * dt;
            if (contact.ground != kNoBody) {
                // Something light under the wheel would be thrown up and down by the damper
                contact.groundNormal *= std::min(bodies[ground].body->mass / contact.springDamping, 1.0f);
            }
            contact.pushOut = length < 0.0f ? std::min(-length * 0.2f / dt, kPushOut) : -1.0f;
            // Starts from what the tire did in the step before
            contact.along = wheel.tireForce.y * dt;
            contact.across = wheel.tireForce.x * dt;
            m_contacts.push_back(contact);
        }
        for (Contact& contact : m_contacts) {
            if (contact.ground != kNoBody) {
                // As if nothing else held it. Its wheels share it.
                const auto sharing =
                    std::count_if(m_contacts.begin(), m_contacts.end(),
                                  [&](const Contact& other) { return other.ground == contact.ground; });
                contact.responseGround =
                    bodies[contact.ground].body->inverseMass() * static_cast<float>(sharing);
            }
        }
        vehicle.groundedWheels = static_cast<int>(m_contacts.size());
        if (!m_contacts.empty()) {
            groundVelocity /= static_cast<float>(m_contacts.size());
        }
        vehicle.speed = glm::dot(body.velocity - groundVelocity, ahead);

        // --- Engine and brakes ---
        float throttle = unit(vehicle.throttle);
        float braking = std::clamp(vehicle.brake, 0.0f, 1.0f);
        const float handbrake = std::clamp(vehicle.handbrake, 0.0f, 1.0f);
        if (throttle * vehicle.speed < 0.0f && std::abs(vehicle.speed) > kStopped) {
            braking = std::max(braking, std::abs(throttle));
            throttle = 0.0f;
        } else if (vehicle.autoHold && throttle == 0.0f && std::abs(vehicle.speed) < kStopped) {
            braking = 1.0f;
        }
        const float topSpeed = std::max(throttle < 0.0f ? vehicle.reverseSpeed : vehicle.topSpeed, 0.01f);
        const auto driven =
            static_cast<float>(std::count_if(vehicle.wheels.begin(), vehicle.wheels.end(),
                                             [](const VehicleWheel& wheel) { return wheel.driven; }));
        m_axles.clear();
        for (std::size_t i = 0; i < vehicle.wheels.size(); ++i) {
            const VehicleWheel& wheel = vehicle.wheels[i];
            const float radius = std::max(wheel.radius, 0.01f);
            Axle axle;
            axle.inertia = 0.5f * kWheelMass * mass * radius * radius;
            axle.momentum = axle.inertia * wheel.spin;
            axle.spin = wheel.spin;
            axle.sliding = wheel.skid > 0.0f;
            axle.brake = braking * vehicle.braking * m_weights[i] * radius * dt;
            if (wheel.driven) {
                const float share = mass * radius * dt / driven;
                const float pace = std::clamp(
                    std::copysign(wheel.spin * radius, wheel.spin * throttle) / topSpeed, 0.0f, 1.0f);
                axle.engine = throttle * vehicle.acceleration * share * (1.0f - pace * pace);
                if (throttle == 0.0f) {
                    axle.brake += vehicle.coasting * share;
                }
            }
            if (wheel.handbrake && handbrake > 0.0f) {
                axle.locks = true;
                axle.engine *= 1.0f - handbrake;
                axle.brake += handbrake * (2.0f * wheel.grip * gravity * m_weights[i] * radius * dt +
                                           std::abs(axle.momentum));
            }
            m_axles.push_back(axle);
        }

        // --- Springs and tires, against the velocity at the end of the step ---
        const float pace = std::min(std::abs(vehicle.speed) / std::max(vehicle.topSpeed, 0.01f), 1.0f);
        body.addForce(up * (-vehicle.downforce * mass * gravity * pace * pace));
        glm::vec3 velocity =
            (body.velocity + (settings.gravity * body.gravityScale + body.force * inverseMass) * dt) /
            (1.0f + dt * body.linearDamping);
        glm::vec3 turning =
            (body.angularVelocity + inverseInertia * body.torque * dt) / (1.0f + dt * body.angularDamping);
        const auto push = [&](const glm::vec3& axis, const glm::vec3& turn, float impulse) {
            velocity += axis * (impulse * inverseMass);
            turning += turn * impulse;
        };
        for (Contact& contact : m_contacts) {
            push(contact.forward, contact.turnForward, contact.along);
            push(contact.right, contact.turnRight, contact.across);
        }

        const float peakAcross = std::max(vehicle.peakSlip, 0.01f);
        const float peakAlong = 0.7f * peakAcross;
        const float slideGrip = std::clamp(vehicle.slideGrip, 0.0f, 1.0f);
        const float quick = std::abs(vehicle.speed);
        for (int iteration = 0; iteration < kIterations; ++iteration) {
            for (Contact& contact : m_contacts) {
                float leaving = glm::dot(velocity + glm::cross(turning, contact.offset), contact.normal) -
                                contact.groundNormal;
                const float before = contact.spring + contact.stop;
                const float wanted =
                    (contact.springImpulse - contact.springDamping * leaving - contact.spring) /
                    (1.0f + contact.springDamping * contact.responseNormal);
                contact.spring = std::max(contact.spring + wanted, 0.0f);
                if (contact.pushOut >= 0.0f) {
                    leaving += (contact.spring + contact.stop - before) * contact.responseNormal;
                    contact.stop =
                        std::max(contact.stop + (contact.pushOut - leaving) / contact.responseNormal, 0.0f);
                }
                push(contact.normal, contact.turnNormal, contact.spring + contact.stop - before);
            }
            for (Contact& contact : m_contacts) {
                VehicleWheel& wheel = *contact.wheel;
                const float radius = std::max(wheel.radius, 0.01f);
                Axle& axle = m_axles[static_cast<std::size_t>(&wheel - vehicle.wheels.data())];
                const float most = contact.grip * (contact.spring + contact.stop);
                const glm::vec3 passes = velocity + glm::cross(turning, contact.tireOffset);
                const float along = glm::dot(passes, contact.forward) - contact.groundForward +
                                    contact.responseGround * contact.along;
                const float across = glm::dot(passes, contact.right) - contact.groundRight +
                                     contact.responseGround * contact.across;

                // How much the tire slips, and with what force it answers to that
                const float scale =
                    1.0f / std::max({std::abs(along), std::abs(axle.spin * radius), kSlowest});
                const float slipAlong = (along - axle.spin * radius) * scale / peakAlong;
                const float slipAcross = across * scale / peakAcross;
                const float slip = std::sqrt(slipAlong * slipAlong + slipAcross * slipAcross);
                const float answer = most * scale * (slip > 1e-3f ? tireCurve(slip, slideGrip) / slip : 1.5f);

                // Sideways
                const float responseAcross = contact.responseRight + contact.responseGround;
                const float dampAcross = answer / peakAcross;
                const float impulse =
                    (-dampAcross * across - contact.across) / (1.0f + dampAcross * responseAcross);
                contact.across += impulse;
                push(contact.right, contact.turnRight, impulse);

                // Forward, together with the wheel, which is much lighter than the vehicle
                const float used = most > 0.0f ? std::min(std::abs(contact.across) / most, 1.0f) : 1.0f;
                const float left = 0.95f * most * std::max(std::sqrt(1.0f - used * used), 0.3f) * radius;
                float engine = axle.engine;
                float brake = axle.brake;
                // A wheel that already slides gets grip again only with less than what makes it slide
                const float eased = axle.sliding ? 0.6f * left : left;
                if (vehicle.tractionControl) {
                    engine = std::clamp(engine, -eased, eased);
                }
                if (vehicle.antiLock && !axle.locks && quick > 1.0f) {
                    brake = std::min(brake, eased);
                }
                const float fastest = axle.inertia * topSpeed / radius; // Sliding or not
                const float room = contact.along * radius - axle.momentum;
                engine = throttle >= 0.0f ? std::min(engine, std::max(room + fastest, 0.0f))
                                          : std::max(engine, std::min(room - fastest, 0.0f));
                const float responseAlong = contact.responseForward + contact.responseGround;
                const float momentum = axle.momentum + engine;
                const float dampAlong = answer / peakAlong;
                const float free = along - responseAlong * contact.along;
                float total = -dampAlong * free / (1.0f + dampAlong * responseAlong);
                const float excess = momentum - radius * total;
                if (std::abs(excess) <= brake) {
                    axle.spin = 0.0f;
                } else {
                    const float turns = (momentum - std::copysign(brake, excess)) / axle.inertia;
                    total = dampAlong * (radius * turns - free) /
                            (1.0f + dampAlong * (responseAlong + radius * radius / axle.inertia));
                    axle.spin = turns - radius * total / axle.inertia;
                }
                push(contact.forward, contact.turnForward, total - contact.along);
                contact.along = total;
                wheel.skid =
                    std::sqrt(across * across + (along - axle.spin * radius) * (along - axle.spin * radius)) *
                    (slip > 1.0f ? 1.0f - 1.0f / slip : 0.0f);
            }
        }

        // --- What comes out ---
        for (const Contact& contact : m_contacts) {
            const glm::vec3 press = contact.normal * ((contact.spring + contact.stop) / dt);
            const glm::vec3 tire = (contact.forward * contact.along + contact.right * contact.across) / dt;
            body.addForce(press, contact.offset);
            body.addForce(tire, contact.tireOffset);
            VehicleWheel& wheel = *contact.wheel;
            wheel.load = (contact.spring + contact.stop) / dt;
            wheel.tireForce = glm::vec2(contact.across, contact.along) / dt;
            if (contact.ground != kNoBody) {
                bodies[contact.ground].body->addForce(
                    -(press + tire), wheel.contactPoint - bodies[contact.ground].transform->position);
            }
        }
        for (std::size_t i = 0; i < vehicle.wheels.size(); ++i) {
            VehicleWheel& wheel = vehicle.wheels[i];
            Axle& axle = m_axles[i];
            if (!wheel.grounded) {
                const float fastest = axle.inertia * topSpeed / std::max(wheel.radius, 0.01f);
                float momentum = axle.momentum + axle.engine;
                if (throttle != 0.0f && std::abs(momentum) > fastest) {
                    momentum = std::copysign(std::max(fastest, std::abs(axle.momentum)), momentum);
                }
                axle.spin =
                    std::copysign(std::max(std::abs(momentum) - axle.brake, 0.0f), momentum) / axle.inertia;
            }
            wheel.spin = axle.spin;
            wheel.spinAngle = std::fmod(wheel.spinAngle + wheel.spin * dt, kTwoPi);
        }
    }

} // namespace mge
