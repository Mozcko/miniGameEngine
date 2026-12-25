#include <mge/physics/RigidBody.h>

#include <mge/physics/MeshCollider.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace mge {

    namespace {
        // Box around `box` after turning it by `rotation` and moving it to `center`
        Aabb turnedBounds(const Aabb& box, const glm::vec3& center, const glm::mat3& rotation) {
            const glm::vec3 middle = center + rotation * box.center();
            const glm::vec3 half = box.extents();
            const glm::vec3 reach = glm::abs(rotation[0]) * half.x + glm::abs(rotation[1]) * half.y +
                                    glm::abs(rotation[2]) * half.z;
            return Aabb(middle - reach, middle + reach);
        }
    } // namespace

    RigidBody RigidBody::box(const glm::vec3& halfExtents, float bodyMass) {
        RigidBody body;
        body.shape = ShapeType::Box;
        body.halfExtents = halfExtents;
        body.mass = bodyMass;
        body.rotates = true;
        return body;
    }

    RigidBody RigidBody::sphere(float radius, float bodyMass) {
        RigidBody body;
        body.shape = ShapeType::Sphere;
        body.radius = radius;
        body.mass = bodyMass;
        body.rotates = true;
        return body;
    }

    RigidBody RigidBody::capsule(float radius, float height, float bodyMass) {
        RigidBody body;
        body.shape = ShapeType::Capsule;
        body.radius = radius;
        body.height = height;
        body.mass = bodyMass;
        body.rotates = true;
        return body;
    }

    RigidBody RigidBody::staticMesh(std::shared_ptr<const MeshCollider> mesh) {
        RigidBody body;
        body.shape = ShapeType::Mesh;
        body.mesh = std::move(mesh);
        body.mass = 0.0f;
        body.rotates = true;
        return body;
    }

    Aabb RigidBody::otherBounds(const glm::vec3& center) const {
        if (shape == ShapeType::Capsule) {
            const glm::vec3 half(radius, std::max(height * 0.5f, radius), radius);
            return Aabb(center - half, center + half);
        }
        if (!mesh || mesh->empty()) {
            return Aabb(center, center);
        }
        return Aabb(center + mesh->bounds().min, center + mesh->bounds().max);
    }

    Aabb RigidBody::bounds(const glm::vec3& center, const glm::quat& rotation) const {
        if (shape == ShapeType::Sphere) {
            return bounds(center);
        }
        return turnedBounds(bounds(glm::vec3(0.0f)), center, glm::mat3_cast(rotation));
    }

    glm::vec3 RigidBody::inertia() const {
        if (!rotates || inverseMass() <= 0.0f) {
            return glm::vec3(0.0f);
        }
        switch (shape) {
        case ShapeType::Box: {
            const glm::vec3 sq = halfExtents * halfExtents;
            return glm::vec3(sq.y + sq.z, sq.x + sq.z, sq.x + sq.y) * (mass / 3.0f);
        }
        case ShapeType::Sphere: return glm::vec3(0.4f * mass * radius * radius);
        case ShapeType::Capsule: {
            // A cylinder and two half spheres that share out the mass by volume (π cancels out)
            const float length = std::max(height - 2.0f * radius, 0.0f);
            const float cylinder = radius * radius * length;
            const float caps = (4.0f / 3.0f) * radius * radius * radius;
            const float cylinderMass = mass * cylinder / (cylinder + caps);
            const float capsMass = mass - cylinderMass;
            const float r2 = radius * radius;
            const float along = 0.5f * cylinderMass * r2 + 0.4f * capsMass * r2;
            const float across = cylinderMass * (r2 / 4.0f + length * length / 12.0f) +
                                 capsMass * (0.4f * r2 + length * length / 4.0f + 0.375f * radius * length);
            return glm::vec3(across, along, across);
        }
        case ShapeType::Mesh: break;
        }
        return glm::vec3(0.0f);
    }

    glm::mat3 RigidBody::inverseInertia(const glm::quat& rotation) const {
        const glm::vec3 own = inertia();
        if (own.x <= 0.0f || own.y <= 0.0f || own.z <= 0.0f) {
            return glm::mat3(0.0f);
        }
        const glm::mat3 axes = glm::mat3_cast(rotation);
        const glm::mat3 scaled(axes[0] / own.x, axes[1] / own.y, axes[2] / own.z);
        return scaled * glm::transpose(axes);
    }

    void RigidBody::applyImpulse(const glm::vec3& impulse) {
        velocity += impulse * inverseMass();
    }

    void RigidBody::applyImpulse(const glm::vec3& impulse, const glm::vec3& offset,
                                 const glm::quat& rotation) {
        applyImpulse(impulse);
        angularVelocity += inverseInertia(rotation) * glm::cross(offset, impulse);
    }

} // namespace mge
