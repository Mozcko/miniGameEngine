#include <mge/physics/Collision2D.h>

#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/physics/Narrowphase2D.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mge {

    namespace {
        constexpr float kTiny = 1e-6f;

        // The "core" of a round shape: a vertical segment (a point when y0 == y1)
        struct Core {
            float x = 0.0f;
            float y0 = 0.0f;
            float y1 = 0.0f;
            float radius = 0.0f;
        };

        Core coreOf(const Shape2D& s) {
            const float h = s.type == Shape2DType::Capsule ? s.halfSegment : 0.0f;
            return {s.center.x, s.center.y - h, s.center.y + h, s.radius};
        }

        // Closest points between two vertical segments
        void closestCorePoints(const Core& a, const Core& b, glm::vec2& pa, glm::vec2& pb) {
            const float lo = std::max(a.y0, b.y0);
            const float hi = std::min(a.y1, b.y1);
            if (lo <= hi) {
                const float y = (lo + hi) * 0.5f;
                pa = {a.x, y};
                pb = {b.x, y};
            } else if (a.y1 < b.y0) {
                pa = {a.x, a.y1};
                pb = {b.x, b.y0};
            } else {
                pa = {a.x, a.y0};
                pb = {b.x, b.y1};
            }
        }

        bool circles(const glm::vec2& pa, float ra, const glm::vec2& pb, float rb, Contact2D* contact) {
            const glm::vec2 d = pb - pa;
            const float dist2 = glm::dot(d, d);
            const float r = ra + rb;
            if (dist2 >= r * r) return false;
            if (contact) {
                const float dist = std::sqrt(dist2);
                contact->normal = dist > kTiny ? d / dist : glm::vec2(0.0f, -1.0f);
                contact->depth = r - dist;
            }
            return true;
        }

        Rect2 boxRect(const Shape2D& s) {
            return {s.center - s.halfExtents, s.center + s.halfExtents};
        }

        bool boxBox(const Rect2& a, const Rect2& b, Contact2D* contact) {
            const float ox = std::min(a.max.x, b.max.x) - std::max(a.min.x, b.min.x);
            const float oy = std::min(a.max.y, b.max.y) - std::max(a.min.y, b.min.y);
            if (ox <= 0.0f || oy <= 0.0f) return false;
            if (contact) {
                const glm::vec2 d = b.center() - a.center();
                if (ox < oy) {
                    contact->normal = {d.x >= 0.0f ? 1.0f : -1.0f, 0.0f};
                    contact->depth = ox;
                } else {
                    contact->normal = {0.0f, d.y >= 0.0f ? 1.0f : -1.0f};
                    contact->depth = oy;
                }
            }
            return true;
        }

        // Box (a) against a round shape (b)
        bool boxRound(const Rect2& box, const Core& core, Contact2D* contact) {
            // Point of the core closest to the box: x is fixed, y is the core's y closest to the box's y
            // range
            float y;
            if (core.y1 < box.min.y)
                y = core.y1;
            else if (core.y0 > box.max.y)
                y = core.y0;
            else
                y = std::clamp(box.center().y, std::max(core.y0, box.min.y), std::min(core.y1, box.max.y));
            const glm::vec2 p(core.x, y);
            const glm::vec2 q = glm::clamp(p, box.min, box.max);
            const glm::vec2 d = p - q;
            const float dist2 = glm::dot(d, d);
            if (dist2 > kTiny * kTiny) {
                if (dist2 >= core.radius * core.radius) return false;
                if (contact) {
                    const float dist = std::sqrt(dist2);
                    contact->normal = d / dist;
                    contact->depth = core.radius - dist;
                }
                return true;
            }
            // Core inside the box: out through the nearest face
            if (contact) {
                const float left = p.x - box.min.x, right = box.max.x - p.x;
                const float top = p.y - box.min.y, bottom = box.max.y - p.y;
                const float m = std::min({left, right, top, bottom});
                if (m == right)
                    contact->normal = {1.0f, 0.0f};
                else if (m == left)
                    contact->normal = {-1.0f, 0.0f};
                else if (m == bottom)
                    contact->normal = {0.0f, 1.0f};
                else
                    contact->normal = {0.0f, -1.0f};
                contact->depth = m + core.radius;
            }
            return true;
        }

        // Slab test; inside → 0
        std::optional<float> rayBox(const Rect2& box, const glm::vec2& o, const glm::vec2& d,
                                    float maxDistance, glm::vec2* normal) {
            float tMin = 0.0f;
            float tMax = maxDistance;
            glm::vec2 n(0.0f);
            for (int axis = 0; axis < 2; ++axis) {
                if (std::abs(d[axis]) < kTiny) {
                    if (o[axis] < box.min[axis] || o[axis] > box.max[axis]) return std::nullopt;
                    continue;
                }
                float t0 = (box.min[axis] - o[axis]) / d[axis];
                float t1 = (box.max[axis] - o[axis]) / d[axis];
                float sign = -1.0f;
                if (t0 > t1) {
                    std::swap(t0, t1);
                    sign = 1.0f;
                }
                if (t0 > tMin) {
                    tMin = t0;
                    n = glm::vec2(0.0f);
                    n[axis] = sign;
                }
                tMax = std::min(tMax, t1);
                if (tMin > tMax) return std::nullopt;
            }
            if (normal) *normal = n == glm::vec2(0.0f) ? -d : n;
            return tMin;
        }

        std::optional<float> rayCircle(const glm::vec2& c, float r, const glm::vec2& o, const glm::vec2& d,
                                       float maxDistance, glm::vec2* normal) {
            const glm::vec2 m = o - c;
            const float cc = glm::dot(m, m) - r * r;
            if (cc <= 0.0f) {
                if (normal) *normal = -d;
                return 0.0f;
            }
            const float b = glm::dot(m, d);
            if (b > 0.0f) return std::nullopt;
            const float disc = b * b - cc;
            if (disc < 0.0f) return std::nullopt;
            const float t = -b - std::sqrt(disc);
            if (t > maxDistance) return std::nullopt;
            if (normal) *normal = glm::normalize(o + d * t - c);
            return std::max(t, 0.0f);
        }

        // One that the fast tests for straight shapes don't know
        bool isTilted(const Shape2D& s) {
            return s.type == Shape2DType::Polygon || (s.angle != 0.0f && s.type != Shape2DType::Circle);
        }

        // Or almost (3°), after any number of quarter turns
        bool isStraight(const Shape2D& s) {
            const float quarters = s.angle / 1.57079633f;
            return std::abs(quarters - std::round(quarters)) < 0.034f;
        }

        // Angle around z, between -pi and pi
        float angleOf(const glm::quat& rotation) {
            const float angle = 2.0f * std::atan2(rotation.z, rotation.w);
            return angle > 3.14159265f    ? angle - 6.28318531f
                   : angle < -3.14159265f ? angle + 6.28318531f
                                          : angle;
        }

        bool rectsIntersect(const Rect2& a, const Rect2& b) {
            return a.min.x < b.max.x && b.min.x < a.max.x && a.min.y < b.max.y && b.min.y < a.max.y;
        }

        Rect2 translated(Rect2 b, const glm::vec2& d) {
            b.min += d;
            b.max += d;
            return b;
        }

        // Horizontal sweep against solid (two-way) boxes the mover doesn't already overlap
        float sweepBoxesX(const Rect2& b, float dx, float skin,
                          const std::vector<CollisionWorld2D::SolidBox>& solids, Entity* hitEntity) {
            float allowed = dx;
            for (const auto& s : solids) {
                if (s.oneWay || rectsIntersect(b, s.box)) continue;
                if (!(b.min.y < s.box.max.y && s.box.min.y < b.max.y)) continue;
                if (dx > 0.0f && s.box.min.x >= b.max.x - kTiny) {
                    const float a = std::max(s.box.min.x - b.max.x - skin, 0.0f);
                    if (a < allowed) {
                        allowed = a;
                        if (hitEntity) *hitEntity = s.entity;
                    }
                } else if (dx < 0.0f && s.box.max.x <= b.min.x + kTiny) {
                    const float a = std::min(s.box.max.x - b.min.x + skin, 0.0f);
                    if (a > allowed) {
                        allowed = a;
                        if (hitEntity) *hitEntity = s.entity;
                    }
                }
            }
            return allowed;
        }

        // Vertical sweep; going down, one-way boxes count (unless dropThrough)
        float sweepBoxesY(const Rect2& b, float dy, float skin, bool dropThrough,
                          const std::vector<CollisionWorld2D::SolidBox>& solids, Entity* hitEntity) {
            float allowed = dy;
            for (const auto& s : solids) {
                if (rectsIntersect(b, s.box)) continue;
                if (!(b.min.x < s.box.max.x && s.box.min.x < b.max.x)) continue;
                if (dy > 0.0f && s.box.min.y >= b.max.y - kTiny) {
                    if (s.oneWay && dropThrough) continue;
                    const float a = std::max(s.box.min.y - b.max.y - skin, 0.0f);
                    if (a < allowed) {
                        allowed = a;
                        if (hitEntity) *hitEntity = s.entity;
                    }
                } else if (dy < 0.0f && !s.oneWay && s.box.max.y <= b.min.y + kTiny) {
                    const float a = std::min(s.box.max.y - b.min.y + skin, 0.0f);
                    if (a > allowed) {
                        allowed = a;
                        if (hitEntity) *hitEntity = s.entity;
                    }
                }
            }
            return allowed;
        }
    } // namespace

    // --- Shapes ---

    ConvexPolygon2D ConvexPolygon2D::hull(const std::vector<glm::vec2>& points) {
        // Monotone chain. Corners that are on the line between their neighbours are left out.
        std::vector<glm::vec2> sorted = points;
        std::sort(sorted.begin(), sorted.end(),
                  [](const glm::vec2& a, const glm::vec2& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
        glm::vec2 low(std::numeric_limits<float>::max());
        glm::vec2 high(-low);
        for (const glm::vec2& p : sorted) {
            low = glm::min(low, p);
            high = glm::max(high, p);
        }
        const float size = sorted.empty() ? 0.0f : std::max(high.x - low.x, high.y - low.y);
        std::vector<glm::vec2> corners;
        const auto half = [&](auto begin, auto end) {
            const std::size_t first = corners.size();
            for (auto it = begin; it != end; ++it) {
                while (corners.size() >= first + 2) {
                    const glm::vec2 a = corners.back() - corners[corners.size() - 2];
                    const glm::vec2 b = *it - corners.back();
                    if (a.x * b.y - a.y * b.x > 1e-5f * size * size) break;
                    corners.pop_back();
                }
                corners.push_back(*it);
            }
            corners.pop_back(); // The first of the other half
        };
        if (sorted.size() >= 3) {
            half(sorted.begin(), sorted.end());
            half(sorted.rbegin(), sorted.rend());
        }
        ConvexPolygon2D result;
        if (corners.size() >= 3 && corners.size() <= kMaxPoints) {
            std::copy(corners.begin(), corners.end(), result.points.begin());
            result.count = static_cast<std::uint32_t>(corners.size());
        }
        return result;
    }

    Rect2 Shape2D::bounds() const {
        if (isTilted(*this)) return Hull2D::of(*this).bounds();
        switch (type) {
        case Shape2DType::Box: return boxRect(*this);
        case Shape2DType::Circle: return {center - glm::vec2(radius), center + glm::vec2(radius)};
        case Shape2DType::Capsule:
            return {center - glm::vec2(radius, halfSegment + radius),
                    center + glm::vec2(radius, halfSegment + radius)};
        case Shape2DType::Polygon: break; // Above
        }
        return {center, center};
    }

    bool overlaps(const Shape2D& a, const Shape2D& b, Contact2D* contact) {
        if (isTilted(a) || isTilted(b)) return overlapHulls(Hull2D::of(a), Hull2D::of(b), contact);
        const bool aBox = a.type == Shape2DType::Box;
        const bool bBox = b.type == Shape2DType::Box;
        if (aBox && bBox) return boxBox(boxRect(a), boxRect(b), contact);
        if (aBox) return boxRound(boxRect(a), coreOf(b), contact);
        if (bBox) {
            const bool hit = boxRound(boxRect(b), coreOf(a), contact);
            if (hit && contact) contact->normal = -contact->normal;
            return hit;
        }
        const Core ca = coreOf(a);
        const Core cb = coreOf(b);
        glm::vec2 pa, pb;
        closestCorePoints(ca, cb, pa, pb);
        return circles(pa, ca.radius, pb, cb.radius, contact);
    }

    std::optional<float> raycastShape(const Shape2D& shape, const glm::vec2& origin,
                                      const glm::vec2& direction, float maxDistance, glm::vec2* normal) {
        const float len = glm::length(direction);
        if (!(len > 0.0f)) return std::nullopt;
        const glm::vec2 d = direction / len;
        if (isTilted(shape)) return raycastHull(Hull2D::of(shape), origin, d, maxDistance, normal);
        switch (shape.type) {
        case Shape2DType::Box: return rayBox(boxRect(shape), origin, d, maxDistance, normal);
        case Shape2DType::Circle:
            return rayCircle(shape.center, shape.radius, origin, d, maxDistance, normal);
        case Shape2DType::Capsule: {
            const Core c = coreOf(shape);
            std::optional<float> best;
            glm::vec2 n(0.0f);
            auto consider = [&](std::optional<float> t, const glm::vec2& tn) {
                if (t && (!best || *t < *best)) {
                    best = t;
                    n = tn;
                }
            };
            glm::vec2 tn(0.0f);
            const auto top = rayCircle({c.x, c.y0}, c.radius, origin, d, maxDistance, &tn);
            consider(top, tn);
            const auto bottom = rayCircle({c.x, c.y1}, c.radius, origin, d, maxDistance, &tn);
            consider(bottom, tn);
            const auto middle =
                rayBox({{c.x - c.radius, c.y0}, {c.x + c.radius, c.y1}}, origin, d, maxDistance, &tn);
            consider(middle, tn);
            if (best && normal) *normal = n;
            return best;
        }
        case Shape2DType::Polygon: break; // Above
        }
        return std::nullopt;
    }

    Shape2D Collider2D::at(const glm::vec2& position, float angle) const {
        if (rotates && angle != 0.0f) {
            const float cosine = std::cos(angle);
            const float sine = std::sin(angle);
            const glm::vec2 turned(cosine * offset.x - sine * offset.y, sine * offset.x + cosine * offset.y);
            Shape2D s = at(position - offset + turned);
            s.angle = angle;
            return s;
        }
        const glm::vec2 c = position + offset;
        switch (shape) {
        case Shape2DType::Box: return Shape2D::box({c - halfExtents, c + halfExtents});
        case Shape2DType::Circle: return Shape2D::circle(c, radius);
        case Shape2DType::Capsule: return Shape2D::capsule(c, radius, height);
        case Shape2DType::Polygon: return Shape2D::polygon(c, corners);
        }
        return Shape2D::circle(c, radius);
    }

    // --- World ---

    void CollisionWorld2D::upsert(Entity entity, const Collider2D& collider, const glm::vec2& position,
                                  float angle) {
        auto [it, inserted] = m_entries.try_emplace(key(entity));
        Placed& e = it->second;
        e.entity = entity;
        e.collider = collider;
        e.previous = inserted ? position : e.position;
        e.position = position;
        e.previousAngle = inserted ? angle : e.angle;
        e.angle = angle;
    }

    void CollisionWorld2D::move(Entity entity, const glm::vec2& position) {
        const auto it = m_entries.find(key(entity));
        if (it != m_entries.end()) it->second.position = position;
    }

    void CollisionWorld2D::remove(Entity entity) {
        m_entries.erase(key(entity));
    }

    void CollisionWorld2D::clear() {
        m_entries.clear();
        m_touching.clear();
        m_events.clear();
    }

    bool CollisionWorld2D::contains(Entity entity) const {
        return m_entries.count(key(entity)) != 0;
    }

    void CollisionWorld2D::syncFromRegistry(Registry& registry) {
        ScratchVector<std::uint64_t> seen;
        registry.each<Transform, Collider2D>([&](Entity e, const Transform& t, const Collider2D& c) {
            seen->push_back(key(e));
            upsert(e, c, glm::vec2(t.position), c.rotates ? angleOf(t.rotation) : 0.0f);
        });
        std::sort(seen->begin(), seen->end());
        for (auto it = m_entries.begin(); it != m_entries.end();)
            it = std::binary_search(seen->begin(), seen->end(), it->first) ? std::next(it)
                                                                           : m_entries.erase(it);
    }

    std::optional<Shape2D> CollisionWorld2D::shape(Entity entity) const {
        const auto it = m_entries.find(key(entity));
        if (it == m_entries.end()) return std::nullopt;
        return it->second.collider.at(it->second.position, it->second.angle);
    }

    const Collider2D* CollisionWorld2D::collider(Entity entity) const {
        const auto it = m_entries.find(key(entity));
        return it == m_entries.end() ? nullptr : &it->second.collider;
    }

    glm::vec2 CollisionWorld2D::displacement(Entity entity) const {
        const auto it = m_entries.find(key(entity));
        return it == m_entries.end() ? glm::vec2(0.0f) : it->second.position - it->second.previous;
    }

    const std::vector<TriggerEvent2D>& CollisionWorld2D::stepTriggers() {
        m_events.clear();
        ScratchVector<std::pair<std::uint64_t, std::uint64_t>> now; // In key order, like m_entries
        for (const auto& [tk, t] : m_entries) {
            if (!t.collider.isTrigger || !t.collider.enabled) continue;
            const Shape2D ts = t.collider.at(t.position, t.angle);
            for (const auto& [ok, o] : m_entries) {
                if (ok == tk || !o.collider.enabled || (t.collider.mask & o.collider.layer) == 0) continue;
                if (!overlaps(ts, o.collider.at(o.position, o.angle))) continue;
                now->emplace_back(tk, ok);
                const bool was = std::binary_search(m_touching.begin(), m_touching.end(), now->back());
                m_events.push_back(
                    {was ? TriggerEvent2DType::Stay : TriggerEvent2DType::Enter, t.entity, o.entity});
            }
        }
        for (const auto& pair : m_touching) {
            if (std::binary_search(now->begin(), now->end(), pair)) continue;
            const Entity trigger{std::uint32_t(pair.first >> 32), std::uint32_t(pair.first & 0xFFFFFFFFu)};
            const Entity other{std::uint32_t(pair.second >> 32), std::uint32_t(pair.second & 0xFFFFFFFFu)};
            m_events.push_back({TriggerEvent2DType::Exit, trigger, other});
        }
        m_touching.swap(*now);
        return m_events;
    }

    std::optional<RaycastHit2D> CollisionWorld2D::raycast(const glm::vec2& origin, const glm::vec2& direction,
                                                          float maxDistance, std::uint32_t mask,
                                                          bool includeTriggers, Entity ignore) const {
        const float len = glm::length(direction);
        if (!(len > 0.0f)) return std::nullopt;
        const glm::vec2 d = direction / len;
        std::optional<RaycastHit2D> best;
        for (const auto& [k, e] : m_entries) {
            (void)k;
            const Collider2D& c = e.collider;
            if (!c.enabled || (c.layer & mask) == 0 || e.entity == ignore ||
                (c.isTrigger && !includeTriggers))
                continue;
            glm::vec2 n(0.0f);
            const auto t =
                raycastShape(c.at(e.position, e.angle), origin, d, best ? best->distance : maxDistance, &n);
            if (!t || (best && *t >= best->distance)) continue;
            if (c.oneWay && !(d.y > 0.0f && n.y < 0.0f)) continue; // One-way boxes: from above only
            RaycastHit2D hit;
            hit.entity = e.entity;
            hit.distance = *t;
            hit.point = origin + d * *t;
            hit.normal = n;
            best = hit;
        }
        return best;
    }

    void CollisionWorld2D::overlap(const Shape2D& shape, std::vector<Entity>& out, std::uint32_t mask,
                                   bool includeTriggers, Entity ignore) const {
        out.clear();
        for (const auto& [k, e] : m_entries) {
            (void)k;
            const Collider2D& c = e.collider;
            if (!c.enabled || (c.layer & mask) == 0 || e.entity == ignore ||
                (c.isTrigger && !includeTriggers))
                continue;
            if (overlaps(shape, c.at(e.position, e.angle))) out.push_back(e.entity);
        }
    }

    void CollisionWorld2D::solidBoxes(const Rect2& area, std::uint32_t mask, Entity ignore,
                                      std::vector<SolidBox>& out) const {
        out.clear();
        for (const auto& [k, e] : m_entries) {
            (void)k;
            const Collider2D& c = e.collider;
            if (!c.enabled || c.isTrigger || c.shape != Shape2DType::Box || (c.layer & mask) == 0 ||
                e.entity == ignore)
                continue;
            const Shape2D shape = c.at(e.position, e.angle);
            if (!isStraight(shape)) continue;
            const Rect2 box = shape.bounds();
            if (box.min.x <= area.max.x && area.min.x <= box.max.x && box.min.y <= area.max.y &&
                area.min.y <= box.max.y)
                out.push_back({e.entity, box, c.oneWay});
        }
    }

    // --- Movers ---

    MoveResult2D moveBox2D(const Rect2& box, const glm::vec2& delta, const Collision2DScene& scene,
                           const MoveOptions2D& options) {
        const float unit =
            scene.tiles ? std::max(std::min(scene.tiles->tileSize.x, scene.tiles->tileSize.y), kTiny) : 1.0f;
        const float skin = std::max(options.skin, 0.0f) * unit;
        ScratchVector<CollisionWorld2D::SolidBox> scratchSolids;
        std::vector<CollisionWorld2D::SolidBox>& solids = *scratchSolids;
        if (scene.colliders) {
            const float reach =
                std::max(options.stepHeight, 0.0f) + std::max(options.snapDistance, 0.0f) + unit;
            Rect2 area{glm::min(box.min, box.min + delta) - glm::vec2(reach),
                       glm::max(box.max, box.max + delta) + glm::vec2(reach)};
            scene.colliders->solidBoxes(area, scene.mask, scene.ignore, solids);
        }
        auto tileMove = [&](const Rect2& from, const glm::vec2& d, const MoveOptions2D& o) {
            if (scene.tiles) return moveBox2D(from, d, *scene.tiles, o);
            MoveResult2D r;
            r.box = translated(from, d);
            r.moved = d;
            return r;
        };

        MoveResult2D res;
        Rect2 b = box;
        MoveOptions2D noSnap = options;
        noSnap.snapDistance = 0.0f;

        if (delta.x != 0.0f) {
            const float allowed = sweepBoxesX(b, delta.x, skin, solids, nullptr);
            const MoveResult2D rx = tileMove(b, {allowed, 0.0f}, noSnap);
            const bool blocked = allowed != delta.x;
            res.hitRight = rx.hitRight || (blocked && delta.x > 0.0f);
            res.hitLeft = rx.hitLeft || (blocked && delta.x < 0.0f);
            res.stepped = rx.stepped;
            res.moved += rx.moved;
            if (rx.grounded) {
                res.grounded = true;
                res.onSlope = rx.onSlope;
                res.groundNormal = rx.groundNormal;
            }
            b = rx.box;
        }

        if (delta.y != 0.0f) {
            Entity hitEntity = kNullEntity;
            const float allowed = sweepBoxesY(b, delta.y, skin, options.dropThrough, solids, &hitEntity);
            const MoveResult2D ry = tileMove(b, {0.0f, allowed}, noSnap);
            res.moved += ry.moved;
            b = ry.box;
            if (delta.y < 0.0f) {
                res.hitCeiling = ry.hitCeiling || allowed != delta.y;
            } else {
                res.grounded = false;
                res.onSlope = false;
                res.groundNormal = {0.0f, -1.0f};
                if (ry.grounded) {
                    res.grounded = true;
                    res.onSlope = ry.onSlope;
                    res.groundNormal = ry.groundNormal;
                } else if (allowed != delta.y && std::abs(ry.moved.y - allowed) <= kTiny * unit + 1e-5f) {
                    res.grounded = true;
                    res.groundEntity = hitEntity;
                }
            }
        }

        // Snap down onto whichever floor (tile or box) is nearest
        if (options.grounded && !res.grounded && delta.y >= 0.0f && options.snapDistance > 0.0f) {
            float best = std::numeric_limits<float>::infinity();
            MoveResult2D tileSnap;
            if (scene.tiles) {
                MoveOptions2D o = noSnap;
                o.grounded = false;
                tileSnap = moveBox2D(b, {0.0f, options.snapDistance}, *scene.tiles, o);
                if (tileSnap.grounded) best = tileSnap.moved.y;
            }
            Entity hitEntity = kNullEntity;
            const float boxSnap =
                sweepBoxesY(b, options.snapDistance, skin, options.dropThrough, solids, &hitEntity);
            if (!hitEntity.isNull() && boxSnap < best) {
                b = translated(b, {0.0f, boxSnap});
                res.moved.y += boxSnap;
                res.grounded = res.snapped = true;
                res.groundEntity = hitEntity;
                res.onSlope = false;
                res.groundNormal = {0.0f, -1.0f};
            } else if (best < std::numeric_limits<float>::infinity()) {
                b = tileSnap.box;
                res.moved.y += tileSnap.moved.y;
                res.grounded = res.snapped = true;
                res.onSlope = tileSnap.onSlope;
                res.groundNormal = tileSnap.groundNormal;
            }
        }
        res.box = b;
        return res;
    }

    std::optional<RaycastHit2D> raycast2D(const Collision2DScene& scene, const glm::vec2& origin,
                                          const glm::vec2& direction, float maxDistance,
                                          bool includeTriggers) {
        std::optional<RaycastHit2D> best;
        if (scene.tiles) {
            if (const auto t = raycastTiles(*scene.tiles, origin, direction, maxDistance)) {
                RaycastHit2D hit;
                hit.hitTile = true;
                hit.tile = t->tile;
                hit.distance = t->distance;
                hit.point = t->point;
                hit.normal = t->normal;
                best = hit;
            }
        }
        if (scene.colliders) {
            const float limit = best ? best->distance : maxDistance;
            if (auto c = scene.colliders->raycast(origin, direction, limit, scene.mask, includeTriggers,
                                                  scene.ignore))
                if (!best || c->distance < best->distance) best = c;
        }
        return best;
    }

} // namespace mge
