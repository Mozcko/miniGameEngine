#include <mge/narrative/CameraZone.h>

#include <mge/core/ecs/Registry.h>
#include <mge/physics/CollisionWorld.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace mge::narrative {

    glm::quat lookRotation(const glm::vec3& eye, const glm::vec3& target) {
        glm::vec3 forward = target - eye;
        if (glm::dot(forward, forward) < 1e-12f) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        forward = glm::normalize(forward);
        glm::vec3 up(0.0f, 1.0f, 0.0f);
        if (std::abs(glm::dot(forward, up)) > 0.999f) up = glm::vec3(0.0f, 0.0f, -1.0f);
        // quatLookAtRH builds the rotation whose −Z axis points along `forward`
        return glm::quatLookAtRH(forward, up);
    }

    CameraZoneDirector::Shot CameraZoneDirector::shotOf(const CameraZone& zone, const glm::vec3& subject) {
        Shot shot;
        shot.position = zone.position;
        shot.rotation =
            lookRotation(zone.position, zone.trackSubject ? subject + zone.trackOffset : zone.target);
        shot.fovY = zone.fovY;
        return shot;
    }

    void CameraZoneDirector::reset() {
        m_active = kNullEntity;
        m_held = 0.0f;
        m_cut = m_changed = false;
        m_blendT = 1.0f;
        m_hasShot = false;
    }

    bool CameraZoneDirector::update(Registry& registry, const CollisionWorld& collision,
                                    const glm::vec3& subjectPosition, Entity camera, float dt) {
        m_cut = m_changed = false;
        m_held += dt;

        // Zones that contain the subject (entry test)
        std::vector<Entity> inside;
        collision.overlapSphere(Sphere{subjectPosition, 1e-4f}, inside, m_settings.queryMask, true);
        auto usable = [&](Entity e) -> const CameraZone* {
            if (!registry.valid(e)) return nullptr;
            const CameraZone* zone = registry.tryGet<CameraZone>(e);
            return zone && zone->enabled ? zone : nullptr;
        };

        // Is the current zone still held (inside or within its exit margin)?
        const CameraZone* current = m_active != kNullEntity ? usable(m_active) : nullptr;
        bool currentHeld = false;
        if (current) {
            std::vector<Entity> near;
            collision.overlapSphere(Sphere{subjectPosition, std::max(current->exitMargin, 1e-4f)}, near,
                                    m_settings.queryMask, true);
            currentHeld = std::find(near.begin(), near.end(), m_active) != near.end();
        }

        // Best candidate: highest priority; ties prefer the current zone, then the lowest entity (sorted
        // list)
        Entity best = kNullEntity;
        const CameraZone* bestZone = nullptr;
        for (Entity e : inside) {
            const CameraZone* zone = usable(e);
            if (!zone) continue;
            if (!bestZone || zone->priority > bestZone->priority ||
                (zone->priority == bestZone->priority && e == m_active)) {
                best = e;
                bestZone = zone;
            }
        }

        Entity next = m_active;
        if (!current) {
            m_active = kNullEntity; // Nothing active (start, or the zone went away); the last shot stays
            next = best;
        } else if (!currentHeld) {
            if (best != kNullEntity) next = best; // Left the zone: switch if anything else covers us
        } else if (bestZone && best != m_active && bestZone->priority > current->priority &&
                   m_held >= m_settings.minHoldSeconds) {
            next = best; // A higher-priority zone overlapping the current one takes over
        }

        if (next != m_active && next != kNullEntity) {
            const CameraZone& zone = *usable(next);
            m_active = next;
            m_held = 0.0f;
            m_changed = true;
            const Shot target = shotOf(zone, subjectPosition);
            if (zone.transition == ShotTransition::Blend && m_hasShot && zone.blendSeconds > 0.0f) {
                m_from = m_current;
                m_blendT = 0.0f;
                m_blendSeconds = zone.blendSeconds;
            } else {
                m_current = target;
                m_blendT = 1.0f;
                m_cut = true;
            }
            m_hasShot = true;
        }

        if (const CameraZone* zone = m_active != kNullEntity ? usable(m_active) : nullptr) {
            const Shot target = shotOf(*zone, subjectPosition);
            if (m_blendT < 1.0f) {
                m_blendT = std::min(1.0f, m_blendT + dt / std::max(m_blendSeconds, 1e-4f));
                const float t = m_blendT * m_blendT * (3.0f - 2.0f * m_blendT);
                m_current.position = glm::mix(m_from.position, target.position, t);
                m_current.rotation = glm::slerp(m_from.rotation, target.rotation, t);
                m_current.fovY = m_from.fovY + (target.fovY - m_from.fovY) * t;
            } else {
                m_current = target; // Tracking shots follow the subject
            }
        }

        if (m_hasShot && registry.valid(camera)) {
            if (Transform* transform = registry.tryGet<Transform>(camera)) {
                transform->position = m_current.position;
                transform->rotation = m_current.rotation;
            }
            if (Camera* cam = registry.tryGet<Camera>(camera)) cam->fovY = m_current.fovY;
        }
        return m_changed;
    }

} // namespace mge::narrative
