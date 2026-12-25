#include <mge/physics/ShapeRaycast.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mge {

    // Ray vs oriented box (transform ray into OBB local space, intersect local AABB, compute face
    // normal).
    std::optional<ShapeHit> raycastObb(const Ray& ray, const glm::vec3& center, const glm::quat& rot,
                                       const glm::vec3& halfExtents, float maxDistance) {
        const glm::quat invRot = glm::conjugate(rot);
        const glm::vec3 localOrigin = invRot * (ray.origin - center);
        const glm::vec3 localDir = invRot * ray.direction;
        const Ray localRay(localOrigin, localDir);
        const Aabb localBox(-halfExtents, halfExtents);
        const auto t = intersectRayAabb(localRay, localBox);
        if (!t || *t < 0.0f || *t > maxDistance) return std::nullopt;

        const glm::vec3 localHit = localRay.at(*t);
        glm::vec3 localNormal(0.0f, 1.0f, 0.0f);
        float minGap = std::numeric_limits<float>::max();
        for (int axis = 0; axis < 3; ++axis) {
            const float gap = std::abs(halfExtents[axis] - std::abs(localHit[axis]));
            if (gap < minGap) {
                minGap = gap;
                localNormal = glm::vec3(0.0f);
                localNormal[axis] = (localHit[axis] >= 0.0f) ? 1.0f : -1.0f;
            }
        }
        return ShapeHit{*t, glm::normalize(rot * localNormal)};
    }

    // Ray vs upright capsule (cylinder body + two hemisphere caps).
    std::optional<ShapeHit> raycastCapsule(const Ray& ray, const Capsule& cap, float maxDistance) {
        const glm::vec3 a = cap.bottomCenter();
        const glm::vec3 b = cap.topCenter();
        const float r = cap.radius;

        float bestT = maxDistance + 1.0f;
        glm::vec3 bestNormal(0.0f, 1.0f, 0.0f);
        bool hit = false;

        // Endcap spheres
        for (const glm::vec3& c : {a, b}) {
            const auto t = intersectRaySphere(ray, Sphere{c, r});
            if (t && *t >= 0.0f && *t <= maxDistance && *t < bestT) {
                bestT = *t;
                const glm::vec3 p = ray.at(*t);
                const glm::vec3 d = p - c;
                bestNormal = (glm::dot(d, d) > 1e-12f) ? glm::normalize(d) : -ray.direction;
                hit = true;
            }
        }

        // Infinite vertical cylinder around (a.x, a.z) clamped to [a.y, b.y]
        const float dx = ray.direction.x;
        const float dz = ray.direction.z;
        const float ox = ray.origin.x - a.x;
        const float oz = ray.origin.z - a.z;
        const float qa = dx * dx + dz * dz;
        if (qa > 1e-12f) {
            const float qb = 2.0f * (ox * dx + oz * dz);
            const float qc = ox * ox + oz * oz - r * r;
            const float disc = qb * qb - 4.0f * qa * qc;
            if (disc >= 0.0f) {
                const float sqrtDisc = std::sqrt(disc);
                for (const float tCand : {(-qb - sqrtDisc) / (2.0f * qa), (-qb + sqrtDisc) / (2.0f * qa)}) {
                    if (tCand < 0.0f || tCand > maxDistance || tCand >= bestT) continue;
                    const glm::vec3 p = ray.at(tCand);
                    if (p.y >= a.y && p.y <= b.y) {
                        bestT = tCand;
                        const glm::vec3 radial(p.x - a.x, 0.0f, p.z - a.z);
                        bestNormal =
                            (glm::dot(radial, radial) > 1e-12f) ? glm::normalize(radial) : -ray.direction;
                        hit = true;
                    }
                }
            }
        }

        if (!hit) return std::nullopt;
        return ShapeHit{bestT, bestNormal};
    }

    std::optional<ShapeHit> raycastBody(const Ray& ray, const RigidBody& body, const glm::vec3& position,
                                        const glm::quat& rotation, float maxDistance) {
        const glm::quat turn = body.oriented() ? rotation : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        switch (body.shape) {
        case ShapeType::Box: return raycastObb(ray, position, turn, body.halfExtents, maxDistance);
        case ShapeType::Sphere: {
            const auto t = intersectRaySphere(ray, Sphere{position, body.radius});
            if (!t || *t > maxDistance) {
                return std::nullopt;
            }
            const glm::vec3 out = ray.at(*t) - position;
            return ShapeHit{*t, *t > 0.0f ? out / body.radius : -ray.direction};
        }
        case ShapeType::Capsule: {
            const glm::quat back = glm::conjugate(turn);
            const Ray local(back * (ray.origin - position), back * ray.direction);
            const float height = std::max(body.height, 2.0f * body.radius);
            const glm::vec3 feet(0.0f, -0.5f * height, 0.0f);
            auto hit = raycastCapsule(local, Capsule{feet, body.radius, height}, maxDistance);
            if (hit) {
                hit->normal = turn * hit->normal;
            }
            return hit;
        }
        case ShapeType::Mesh: {
            if (!body.mesh) {
                return std::nullopt;
            }
            const glm::quat back = glm::conjugate(turn);
            const Ray local(back * (ray.origin - position), back * ray.direction);
            const auto hit = body.mesh->raycast(local, maxDistance);
            if (!hit) {
                return std::nullopt;
            }
            return ShapeHit{hit->distance, turn * hit->normal};
        }
        }
        return std::nullopt;
    }

} // namespace mge
