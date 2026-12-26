#include <mge/core/2d/Lighting2D.h>

#include <mge/core/Jobs.h>
#include <mge/core/LocalLights.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

// The lighting itself is also in shaders/include/mge/lighting2d.glsl: change them together
namespace mge {

    namespace {
        constexpr float kNever = 1e9f; // No shadow in this direction
        constexpr int kTaps = 8;

        float cross(const glm::vec2& a, const glm::vec2& b) {
            return a.x * b.y - a.y * b.x;
        }

        glm::mat4 worldMatrix(Registry& registry, Entity e, const Transform& t) {
            if (const WorldTransform* w = registry.tryGet<WorldTransform>(e)) return w->matrix;
            return t.localMatrix();
        }

        float distanceToOrigin(const glm::vec2& a, const glm::vec2& b) {
            const glm::vec2 e = b - a;
            const float length2 = glm::dot(e, e);
            const float t = length2 > 0.0f ? std::clamp(-glm::dot(a, e) / length2, 0.0f, 1.0f) : 0.0f;
            return glm::length(a + e * t);
        }

        // Columns of a row of shadows whose directions lie between those of a and b
        struct Columns {
            int first = 0;
            int last = -1; // May be past the end: they go around
        };
        Columns columnsOf(const glm::vec2& a, const glm::vec2& b, int resolution) {
            const float scale = static_cast<float>(resolution) / glm::two_pi<float>();
            const float ca = (std::atan2(a.y, a.x) + glm::pi<float>()) * scale - 0.5f;
            const float cb = (std::atan2(b.y, b.x) + glm::pi<float>()) * scale - 0.5f;
            float low = std::min(ca, cb);
            float high = std::max(ca, cb);
            const auto around = static_cast<float>(resolution);
            if (high - low > around * 0.5f) { // The short way goes through ±180°
                std::swap(low, high);
                high += around;
            }
            // A hair wider, so that there is no gap between segments that share a corner
            constexpr float kHair = 1e-3f;
            return {static_cast<int>(std::ceil(low - kHair)), static_cast<int>(std::floor(high + kHair))};
        }
    } // namespace

    Occluder2D Occluder2D::box(const glm::vec2& halfSize) {
        Occluder2D o;
        o.points = {-halfSize, {halfSize.x, -halfSize.y}, halfSize, {-halfSize.x, halfSize.y}};
        return o;
    }

    Occluder2D Occluder2D::circle(float radius, int sides) {
        Occluder2D o;
        sides = std::clamp(sides, 3, 256);
        for (int i = 0; i < sides; ++i) {
            const float angle = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(sides);
            o.points.push_back(radius * glm::vec2(std::cos(angle), std::sin(angle)));
        }
        return o;
    }

    void Lighting2D::clear() {
        m_added.clear();
        m_segments.clear();
    }

    void Lighting2D::add(const Light2D& light, const glm::vec2& position, float direction) {
        if (!light.enabled || !(light.range > 0.0f) || !(light.intensity > 0.0f)) return;
        GpuLight out;
        out.place = {position, light.range, std::max(light.height, 0.0f)};
        out.color = {light.color * light.intensity, std::max(light.softness, 0.0f)};
        out.cone = {std::cos(direction), std::sin(direction), -2.0f, -3.0f};
        if (light.outerAngle < 180.0f) {
            const float outer = std::max(light.outerAngle, 0.1f);
            out.cone.w = std::cos(glm::radians(outer));
            out.cone.z = std::max(std::cos(glm::radians(std::clamp(light.innerAngle, 0.0f, outer))),
                                  out.cone.w + 1e-4f);
        }
        out.shadow = glm::vec4(light.castsShadow ? 0.0f : -1.0f, 0.0f, 0.0f, 0.0f);
        m_added.push_back(out);
    }

    void Lighting2D::addOccluder(const glm::vec2* points, std::size_t count, bool closed) {
        if (!points || count < 2) return;
        if (count == 2) closed = false;
        if (!closed) { // From both sides
            for (std::size_t i = 0; i + 1 < count; ++i) {
                m_segments.push_back({points[i], points[i + 1]});
                m_segments.push_back({points[i + 1], points[i]});
            }
            return;
        }
        float area = 0.0f;
        for (std::size_t i = 0; i < count; ++i)
            area += cross(points[i] - points[0], points[(i + 1) % count] - points[0]);
        for (std::size_t i = 0; i < count; ++i) {
            const glm::vec2& a = points[i];
            const glm::vec2& b = points[(i + 1) % count];
            m_segments.push_back(area >= 0.0f ? Segment{a, b} : Segment{b, a});
        }
    }

    void Lighting2D::addTiles(const glm::ivec2& first, const glm::ivec2& last, const glm::vec2& tileSize,
                              const std::function<bool(const glm::ivec2&)>& solid, const glm::vec2& origin) {
        if (!solid || !(tileSize.x > 0.0f) || !(tileSize.y > 0.0f)) return;
        // Edges between a solid tile and an empty one, as long as they go: along x (axis 0), then along y
        for (int axis = 0; axis < 2; ++axis) {
            const int other = 1 - axis;
            for (int side = -1; side <= 1; side += 2) {
                glm::ivec2 tile;
                for (tile[other] = first[other]; tile[other] <= last[other]; ++tile[other]) {
                    int start = 0;
                    bool open = false;
                    for (tile[axis] = first[axis]; tile[axis] <= last[axis] + 1; ++tile[axis]) {
                        bool edge = false;
                        if (tile[axis] <= last[axis] && solid(tile)) {
                            glm::ivec2 neighbour = tile;
                            neighbour[other] += side;
                            edge = !solid(neighbour);
                        }
                        if (edge && !open) start = tile[axis];
                        if (!edge && open) {
                            glm::vec2 a;
                            glm::vec2 b;
                            a[axis] = static_cast<float>(start);
                            b[axis] = static_cast<float>(tile[axis]);
                            a[other] = b[other] = static_cast<float>(tile[other] + (side > 0 ? 1 : 0));
                            a = origin + a * tileSize;
                            b = origin + b * tileSize;
                            // Around the tile like the points of a closed shape: the top to the right, the
                            // right side down, the bottom to the left, the left side up
                            const bool forward = axis == 0 ? side < 0 : side > 0;
                            m_segments.push_back(forward ? Segment{a, b} : Segment{b, a});
                        }
                        open = edge;
                    }
                }
            }
        }
    }

    void Lighting2D::gather(Registry& registry) {
        registry.each<Transform, Light2D>([&](Entity e, Transform& t, Light2D& light) {
            if (!light.enabled) return;
            const glm::mat4 world = worldMatrix(registry, e, t);
            add(light, glm::vec2(world[3]), std::atan2(world[0].y, world[0].x));
        });
        registry.each<Transform, Occluder2D>([&](Entity e, Transform& t, Occluder2D& occluder) {
            if (!occluder.enabled) return;
            const glm::mat4 world = worldMatrix(registry, e, t);
            m_outline.clear();
            for (const glm::vec2& p : occluder.points)
                m_outline.emplace_back(world * glm::vec4(p, 0.0f, 1.0f));
            addOccluder(m_outline.data(), m_outline.size(), occluder.closed);
        });
    }

    void Lighting2D::castShadows(const GpuLight& light, glm::vec2* row) const {
        std::fill_n(row, m_resolution, glm::vec2(kNever, 2.0f * kNever));
        const glm::vec2 position(light.place);
        const float range = light.place.z;
        // First what the light meets, then how far it gets into that
        for (int pass = 0; pass < 2; ++pass) {
            for (const Segment& s : m_segments) {
                const glm::vec2 a = s.a - position;
                const glm::vec2 b = s.b - position;
                const float facing = cross(a, b); // Below 0: the light is outside, in front of it
                const glm::vec2 edge = b - a;
                const float length = glm::length(edge);
                if (length <= 0.0f || (pass == 0 ? facing >= 0.0f : facing <= 0.0f)) continue;
                if (std::abs(facing) < 1e-4f * length) continue; // The light is in its line
                if (distanceToOrigin(a, b) >= range) continue;
                const float farthest = std::max(glm::length(a), glm::length(b));
                const float perpendicular = std::abs(facing) / length;
                const Columns columns = columnsOf(a, b, m_resolution);
                for (int i = columns.first; i <= columns.last; ++i) {
                    const int column = (i + m_resolution) % m_resolution;
                    const float along = cross(m_directions[static_cast<std::size_t>(column)], edge);
                    float distance = along != 0.0f ? facing / along : farthest;
                    distance = std::clamp(distance, perpendicular, farthest);
                    glm::vec2& hit = row[column];
                    if (pass == 0) {
                        if (distance >= hit.x) continue;
                        hit.x = distance;
                        hit.y = distance + std::max(depth, 0.0f) * distance / perpendicular;
                    } else if (hit.x < kNever && distance >= hit.x - 1e-3f * hit.x) {
                        hit.y = std::min(hit.y, std::max(distance, hit.x));
                    }
                }
            }
        }
        for (int i = 0; i < m_resolution; ++i) row[i].y = std::max(row[i].y, row[i].x + 1e-3f);
    }

    void Lighting2D::build(const Rect2& view, JobSystem* jobs) {
        m_view = view;
        const glm::vec2 cellSize = glm::max(view.size(), glm::vec2(1e-3f)) / glm::vec2(kCellsX, kCellsY);
        const auto reaches = [](const GpuLight& light, const glm::vec2& low, const glm::vec2& high) {
            const glm::vec2 position(light.place);
            const glm::vec2 away = glm::clamp(position, low, high) - position;
            return glm::dot(away, away) < light.place.z * light.place.z;
        };

        m_built.clear();
        for (const GpuLight& light : m_added)
            if (reaches(light, view.min, view.max)) m_built.push_back(light);
        std::size_t rows = 0;
        for (GpuLight& light : m_built)
            light.shadow.x =
                light.shadow.x >= 0.0f && !m_segments.empty() ? static_cast<float>(rows++) : -1.0f;

        constexpr std::size_t kCells = std::size_t{kCellsX} * kCellsY;
        m_cells.assign(kCells * 2, 0);
        for (std::size_t cell = 0; cell < kCells; ++cell) {
            const glm::vec2 index(cell % kCellsX, cell / kCellsX);
            // Half a cell wider for the pixels at the border of the view
            const glm::vec2 low = view.min + (index - 0.01f) * cellSize;
            const glm::vec2 high = view.min + (index + 1.01f) * cellSize;
            m_cells[cell * 2] = static_cast<std::uint32_t>(m_cells.size());
            for (std::size_t i = 0; i < m_built.size(); ++i)
                if (reaches(m_built[i], low, high)) m_cells.push_back(static_cast<std::uint32_t>(i));
            m_cells[cell * 2 + 1] = static_cast<std::uint32_t>(m_cells.size()) - m_cells[cell * 2];
        }

        const int resolution = std::clamp(shadowResolution, 64, 4096);
        if (resolution != m_resolution) {
            m_resolution = resolution;
            m_directions.resize(static_cast<std::size_t>(resolution));
            for (int i = 0; i < resolution; ++i) {
                const float angle =
                    (static_cast<float>(i) + 0.5f) / static_cast<float>(resolution) * glm::two_pi<float>() -
                    glm::pi<float>();
                m_directions[static_cast<std::size_t>(i)] = {std::cos(angle), std::sin(angle)};
            }
        }
        m_shadows.resize(rows * static_cast<std::size_t>(resolution));
        parallelFor(jobs, m_built.size(), 1, [&](std::size_t begin, std::size_t end) {
            for (std::size_t i = begin; i < end; ++i) {
                if (m_built[i].shadow.x < 0.0f) continue;
                const auto row = static_cast<std::size_t>(m_built[i].shadow.x);
                castShadows(m_built[i], &m_shadows[row * static_cast<std::size_t>(resolution)]);
            }
        });
    }

    float Lighting2D::shadowAt(const GpuLight& light, const glm::vec2& offset, float distance) const {
        if (light.shadow.x < 0.0f || distance <= 1e-4f) return 1.0f;
        const glm::vec2* row =
            &m_shadows[static_cast<std::size_t>(light.shadow.x) * static_cast<std::size_t>(m_resolution)];
        const float scale = static_cast<float>(m_resolution) / glm::two_pi<float>();
        const float center = (std::atan2(offset.y, offset.x) + glm::pi<float>()) * scale - 0.5f;
        const float width = std::min(light.color.w / distance, 0.5f) * scale;
        const auto lit = [&](int column) {
            const glm::vec2 hit = row[(column + m_resolution) % m_resolution];
            return 1.0f - glm::smoothstep(hit.x, hit.y, distance);
        };
        float sum = 0.0f;
        for (int i = 0; i < kTaps; ++i) {
            const float at = center + ((static_cast<float>(i) + 0.5f) / kTaps - 0.5f) * width;
            const float low = std::floor(at);
            const auto column = static_cast<int>(low);
            sum += glm::mix(lit(column), lit(column + 1), at - low);
        }
        return sum / kTaps;
    }

    glm::vec3 Lighting2D::lightAt(const glm::vec2& point, const glm::vec3& normal) const {
        glm::vec3 sum = ambient;
        for (const GpuLight& light : m_built) {
            const glm::vec2 offset = point - glm::vec2(light.place);
            const float distance = glm::length(offset);
            float strength = localLightAttenuation(distance, light.place.z);
            if (strength <= 0.0f) continue;
            if (light.cone.z > -1.0f) {
                const float along =
                    distance > 1e-4f ? glm::dot(offset, glm::vec2(light.cone)) / distance : 1.0f;
                strength *= glm::smoothstep(light.cone.w, light.cone.z, along);
            }
            if (light.place.w > 0.0f)
                strength *=
                    std::max(glm::dot(normal, glm::normalize(glm::vec3(-offset, light.place.w))), 0.0f);
            if (strength <= 0.0f) continue;
            sum += glm::vec3(light.color) * strength * shadowAt(light, offset, distance);
        }
        return sum;
    }

} // namespace mge
