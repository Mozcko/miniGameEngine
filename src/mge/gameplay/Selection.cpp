#include <mge/gameplay/Selection.h>

#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mge {

    ScreenView::ScreenView(const glm::mat4& viewProjection, glm::vec2 viewport)
        : m_matrix(viewProjection), m_viewport(viewport) {}

    ScreenView::ScreenView(const CameraMatrices& camera, glm::vec2 viewport)
        : ScreenView(camera.viewProjection, viewport) {}

    ScreenView::ScreenView(const Camera2D& camera) : ScreenView(glm::mat4(1.0f), camera.viewport) {
        const glm::vec2 toClip = glm::vec2(2.0f, -2.0f) / camera.viewport;
        const glm::vec2 origin = camera.worldToScreen({0.0f, 0.0f});
        m_matrix[0] = glm::vec4((camera.worldToScreen({1.0f, 0.0f}) - origin) * toClip, 0.0f, 0.0f);
        m_matrix[1] = glm::vec4((camera.worldToScreen({0.0f, 1.0f}) - origin) * toClip, 0.0f, 0.0f);
        m_matrix[2] = glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
        m_matrix[3] = glm::vec4(origin * toClip + glm::vec2(-1.0f, 1.0f), 0.0f, 1.0f);
    }

    std::optional<ScreenView::Spot> ScreenView::project(const glm::vec3& centre, float radius) const {
        const glm::vec4 clip = m_matrix * glm::vec4(centre, 1.0f);
        if (clip.w <= 1e-6f) {
            return std::nullopt;
        }
        // The rows of a view-projection are the axes of the view times the scales of the projection
        const glm::vec3 upward(m_matrix[0][1], m_matrix[1][1], m_matrix[2][1]);
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        return Spot{(ndc * glm::vec2(0.5f, -0.5f) + 0.5f) * m_viewport,
                    radius * glm::length(upward) / clip.w * 0.5f * m_viewport.y, clip.z / clip.w};
    }

    Ray ScreenView::ray(glm::vec2 point) const {
        const glm::vec2 ndc = (point / m_viewport - 0.5f) * glm::vec2(2.0f, -2.0f);
        const glm::mat4 back = glm::inverse(m_matrix);
        const glm::vec4 from = back * glm::vec4(ndc, 0.0f, 1.0f), to = back * glm::vec4(ndc, 1.0f, 1.0f);
        const glm::vec3 origin = glm::vec3(from) / from.w;
        return Ray(origin, glm::vec3(to) / to.w - origin);
    }

    std::optional<glm::vec3> ScreenView::ground(glm::vec2 point, float y) const {
        const Ray down = ray(point);
        const float along = (y - down.origin.y) / down.direction.y;
        return std::isfinite(along) && along >= 0.0f ? std::optional(down.at(along)) : std::nullopt;
    }

    Entity entityAt(Registry& registry, const ScreenView& view, glm::vec2 point, const SelectFilter& filter,
                    float slop) {
        Entity best;
        bool bestInside = false;
        float bestValue = std::numeric_limits<float>::max();
        registry.each<Selectable, Transform>([&](Entity entity, const Selectable& it, const Transform& at) {
            const auto spot = view.project(at.position, it.radius);
            if (!spot) {
                return;
            }
            const float distance = glm::distance(spot->centre, point) - spot->radius;
            const bool contains = distance <= 0.0f;
            const float value = contains ? spot->depth : distance;
            const bool better = contains != bestInside ? contains : value < bestValue;
            if (distance <= slop && better && (!filter || filter(entity, it))) {
                best = entity;
                bestInside = contains;
                bestValue = value;
            }
        });
        return best;
    }

    std::vector<Entity> entitiesInBox(Registry& registry, const ScreenView& view, glm::vec2 a, glm::vec2 b,
                                      const SelectFilter& filter) {
        const glm::vec2 low = glm::min(a, b), high = glm::max(a, b);
        std::vector<Entity> found;
        registry.each<Selectable, Transform>([&](Entity entity, const Selectable& it, const Transform& at) {
            const auto spot = view.project(at.position, it.radius);
            if (spot && glm::distance(glm::clamp(spot->centre, low, high), spot->centre) <= spot->radius &&
                (!filter || filter(entity, it))) {
                found.push_back(entity);
            }
        });
        return found;
    }

    void SelectGesture::press(glm::vec2 point) {
        m_down = true;
        m_isBox = false;
        m_from = m_to = point;
    }

    void SelectGesture::move(glm::vec2 point) {
        m_to = point;
        m_isBox = m_isBox || glm::distance(m_from, point) >= boxDistance;
    }

    std::optional<SelectGesture::Result> SelectGesture::release(glm::vec2 point, double time) {
        if (!m_down) {
            return std::nullopt;
        }
        move(point);
        m_down = false;
        if (m_isBox) {
            m_lastTime = -1e9;
            return Result{Kind::Box, m_from, m_to};
        }
        const bool again =
            time - m_lastTime <= doubleClickSeconds && glm::distance(point, m_lastClick) < boxDistance;
        m_lastTime = again ? -1e9 : time; // The third one isn't another double click
        m_lastClick = point;
        return Result{again ? Kind::DoubleClick : Kind::Click, point, point};
    }

    std::optional<std::array<glm::vec2, 2>> SelectGesture::box() const {
        if (!m_down || !m_isBox) {
            return std::nullopt;
        }
        return std::array<glm::vec2, 2>{glm::min(m_from, m_to), glm::max(m_from, m_to)};
    }

    bool Selection::takes(Entity entity, const Selectable& selectable) const {
        return (team < 0 || selectable.team == team) && (!filter || filter(entity, selectable));
    }

    void Selection::apply(Registry& registry, const ScreenView& view, const SelectGesture::Result& gesture,
                          SelectMode mode) {
        switch (gesture.kind) {
        case SelectGesture::Kind::Click: click(registry, view, gesture.to, mode); break;
        case SelectGesture::Kind::DoubleClick: kindAt(registry, view, gesture.to, mode); break;
        case SelectGesture::Kind::Box: box(registry, view, gesture.from, gesture.to, mode); break;
        }
    }

    void Selection::click(Registry& registry, const ScreenView& view, glm::vec2 point, SelectMode mode) {
        const Entity entity =
            entityAt(registry, view, point, [this](Entity e, const Selectable& it) { return takes(e, it); });
        select(registry, entity.isNull() ? std::vector<Entity>{} : std::vector<Entity>{entity}, mode);
    }

    void Selection::box(Registry& registry, const ScreenView& view, glm::vec2 a, glm::vec2 b,
                        SelectMode mode) {
        std::vector<Entity> found = entitiesInBox(
            registry, view, a, b, [this](Entity e, const Selectable& it) { return takes(e, it); });
        int highest = std::numeric_limits<int>::min();
        for (const Entity entity : found) {
            highest = std::max(highest, registry.get<Selectable>(entity).priority);
        }
        found.erase(std::remove_if(
                        found.begin(), found.end(),
                        [&](Entity entity) { return registry.get<Selectable>(entity).priority != highest; }),
                    found.end());
        select(registry, found, mode);
    }

    void Selection::kindAt(Registry& registry, const ScreenView& view, glm::vec2 point, SelectMode mode) {
        const Entity one =
            entityAt(registry, view, point, [this](Entity e, const Selectable& it) { return takes(e, it); });
        if (one.isNull()) {
            select(registry, {}, mode);
            return;
        }
        const int kind = registry.get<Selectable>(one).kind;
        select(registry,
               entitiesInBox(registry, view, {0.0f, 0.0f}, view.viewport(),
                             [&](Entity e, const Selectable& it) { return it.kind == kind && takes(e, it); }),
               // The first click of the two has already taken it, or taken it out
               mode == SelectMode::Toggle ? SelectMode::Add : mode);
    }

    void Selection::select(Registry& registry, const std::vector<Entity>& entities, SelectMode mode) {
        const std::vector<Entity> wanted = entities; // It may be m_entities
        if (mode == SelectMode::Replace) {
            for (const Entity entity : m_entities) {
                if (Selectable* const it = registry.tryGet<Selectable>(entity)) {
                    it->selected = false;
                }
            }
            m_entities.clear();
        }
        for (const Entity entity : wanted) {
            Selectable* const it = registry.tryGet<Selectable>(entity);
            if (!it || !takes(entity, *it)) {
                continue;
            }
            const auto found = std::find(m_entities.begin(), m_entities.end(), entity);
            if (found == m_entities.end()) {
                m_entities.push_back(entity);
                it->selected = true;
            } else if (mode == SelectMode::Toggle) {
                m_entities.erase(found);
                it->selected = false;
            }
        }
    }

    const std::vector<Entity>& Selection::entities(Registry& registry) {
        m_entities.erase(std::remove_if(m_entities.begin(), m_entities.end(),
                                        [&](Entity e) { return !registry.has<Selectable>(e); }),
                         m_entities.end());
        return m_entities;
    }

    void Selection::store(Registry& registry, int group) {
        if (group >= 0 && group < kGroups) {
            m_groups[static_cast<std::size_t>(group)] = entities(registry);
        }
    }

    bool Selection::recall(Registry& registry, int group, SelectMode mode) {
        if (group < 0 || group >= kGroups) {
            return false;
        }
        std::vector<Entity>& all = m_groups[static_cast<std::size_t>(group)];
        all.erase(
            std::remove_if(all.begin(), all.end(), [&](Entity e) { return !registry.has<Selectable>(e); }),
            all.end());
        if (all.empty()) {
            return false;
        }
        select(registry, all, mode);
        return true;
    }

} // namespace mge
