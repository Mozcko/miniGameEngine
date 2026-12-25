#include <mge/physics/SoftBody.h>

#include <mge/core/Log.h>
#include <mge/core/Random.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/physics/SoftBodies.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        constexpr float kPi = 3.14159265f;

        // Any unit vector perpendicular to `axis`
        glm::vec3 beside(const glm::vec3& axis) {
            const glm::vec3 a = glm::abs(axis);
            const glm::vec3 other = a.x <= a.y && a.x <= a.z ? glm::vec3(1.0f, 0.0f, 0.0f)
                                    : a.y <= a.z             ? glm::vec3(0.0f, 1.0f, 0.0f)
                                                             : glm::vec3(0.0f, 0.0f, 1.0f);
            return glm::normalize(other - axis * glm::dot(other, axis));
        }

        // `count` points at the same distance along an arc of that length that hangs between two points
        std::vector<glm::vec3> hanging(const glm::vec3& from, const glm::vec3& to, int count, float length) {
            const glm::vec3 across = to - from;
            const float distance = glm::length(across);
            const glm::vec3 along = distance > 1e-6f ? across / distance : glm::vec3(1.0f, 0.0f, 0.0f);
            glm::vec3 down = glm::vec3(0.0f, -1.0f, 0.0f) + along * along.y;
            down = glm::length(down) > 1e-3f ? glm::normalize(down) : beside(along);

            constexpr int kPieces = 256;
            std::vector<glm::vec3> curve(kPieces + 1);
            std::vector<float> reached(kPieces + 1);
            const auto lengthWith = [&](float sag) {
                for (int i = 0; i <= kPieces; ++i) {
                    const auto at = static_cast<std::size_t>(i);
                    const float u = static_cast<float>(i) / static_cast<float>(kPieces);
                    curve[at] = from + across * u + down * (4.0f * sag * u * (1.0f - u));
                    reached[at] = i > 0 ? reached[at - 1] + glm::length(curve[at] - curve[at - 1]) : 0.0f;
                }
                return reached.back();
            };
            float low = 0.0f, high = length;
            for (int i = 0; i < 32; ++i) {
                const float middle = 0.5f * (low + high);
                (lengthWith(middle) < length ? low : high) = middle;
            }
            const float total = lengthWith(high);

            std::vector<glm::vec3> points;
            std::size_t next = 1;
            for (int i = 0; i < count; ++i) {
                const float wanted = total * static_cast<float>(i) / static_cast<float>(count - 1);
                while (next + 1 < reached.size() && reached[next] < wanted) {
                    ++next;
                }
                const float piece = std::max(reached[next] - reached[next - 1], 1e-9f);
                points.push_back(
                    glm::mix(curve[next - 1], curve[next], (wanted - reached[next - 1]) / piece));
            }
            return points;
        }

        void start(SoftBody& soft) {
            soft.previousPositions = soft.positions;
            soft.velocities.assign(soft.positions.size(), glm::vec3(0.0f));
        }

        glm::vec3 between(const SoftBody& soft, std::size_t index, float alpha) {
            return index < soft.previousPositions.size()
                       ? glm::mix(soft.previousPositions[index], soft.positions[index], alpha)
                       : soft.positions[index];
        }

        void buildCloth(const SoftBody& soft, float alpha, MeshData& out, const SoftMeshOptions& options) {
            const auto columns = static_cast<std::size_t>(soft.columns);
            const auto rows = static_cast<std::size_t>(soft.rows);
            const std::size_t count = columns * rows;
            out.positions.resize(2 * count);
            out.normals.resize(2 * count);
            out.uvs.resize(2 * count);
            out.colors.assign(2 * count, options.color);
            for (std::size_t i = 0; i < count; ++i) {
                out.positions[i] = between(soft, i, alpha);
            }
            for (std::size_t row = 0; row < rows; ++row) {
                for (std::size_t column = 0; column < columns; ++column) {
                    const std::size_t i = row * columns + column;
                    const auto at = [&](std::size_t c, std::size_t r) {
                        return out.positions[r * columns + c];
                    };
                    const glm::vec3 right =
                        at(std::min(column + 1, columns - 1), row) - at(column > 0 ? column - 1 : 0, row);
                    const glm::vec3 down =
                        at(column, std::min(row + 1, rows - 1)) - at(column, row > 0 ? row - 1 : 0);
                    const glm::vec3 normal = glm::cross(down, right);
                    const float size = glm::length(normal);
                    out.normals[i] = size > 1e-12f ? normal / size : glm::vec3(0.0f, 1.0f, 0.0f);
                    out.uvs[i] = options.uvScale *
                                 glm::vec2(static_cast<float>(column) / static_cast<float>(columns - 1),
                                           1.0f - static_cast<float>(row) / static_cast<float>(rows - 1));
                    out.positions[count + i] = out.positions[i];
                    out.normals[count + i] = -out.normals[i];
                    out.uvs[count + i] = out.uvs[i];
                }
            }
            for (std::uint32_t row = 0; row + 1 < rows; ++row) {
                for (std::uint32_t column = 0; column + 1 < columns; ++column) {
                    const std::uint32_t a = row * static_cast<std::uint32_t>(columns) + column;
                    const std::uint32_t b = a + static_cast<std::uint32_t>(columns);
                    const auto back = static_cast<std::uint32_t>(count);
                    out.addQuad(a, b, b + 1, a + 1);
                    out.addQuad(back + a, back + a + 1, back + b + 1, back + b);
                }
            }
        }

        void buildRope(const SoftBody& soft, float alpha, MeshData& out, const SoftMeshOptions& options) {
            const std::size_t last = soft.positions.size() - 1;
            const std::size_t pieces = static_cast<std::size_t>(std::max(options.smoothing, 1));
            ScratchVector<glm::vec3> line;
            line->reserve(last * pieces + 1);
            for (std::size_t i = 0; i < last; ++i) {
                const glm::vec3 a = between(soft, i > 0 ? i - 1 : 0, alpha);
                const glm::vec3 b = between(soft, i, alpha);
                const glm::vec3 c = between(soft, i + 1, alpha);
                const glm::vec3 d = between(soft, std::min(i + 2, last), alpha);
                for (std::size_t piece = 0; piece < pieces; ++piece) {
                    // Catmull-Rom
                    const float t = static_cast<float>(piece) / static_cast<float>(pieces);
                    line->push_back(b + 0.5f * t *
                                            ((c - a) + t * ((2.0f * a - 5.0f * b + 4.0f * c - d) +
                                                            t * (3.0f * (b - c) + d - a))));
                }
            }
            line->push_back(between(soft, last, alpha));

            const int sides = std::max(options.sides, 3);
            const std::size_t ring = static_cast<std::size_t>(sides) + 1;
            const std::size_t rings = line->size();
            out.positions.reserve(rings * ring + 2);
            glm::vec3 side(0.0f);
            glm::vec3 ahead(0.0f, -1.0f, 0.0f);
            float length = 0.0f;
            const auto add = [&](const glm::vec3& position, const glm::vec3& normal, const glm::vec2& uv) {
                out.positions.push_back(position);
                out.normals.push_back(normal);
                out.colors.push_back(options.color);
                out.uvs.push_back(uv * options.uvScale);
            };
            for (std::size_t i = 0; i < rings; ++i) {
                const glm::vec3 center = (*line)[i];
                const glm::vec3 way = (*line)[std::min(i + 1, rings - 1)] - (*line)[i > 0 ? i - 1 : 0];
                if (glm::dot(way, way) > 1e-12f) {
                    ahead = glm::normalize(way);
                }
                // The ring before, turned as little as possible
                side -= ahead * glm::dot(side, ahead);
                side = glm::dot(side, side) > 1e-6f ? glm::normalize(side) : beside(ahead);
                const glm::vec3 other = glm::cross(ahead, side);
                length += i > 0 ? glm::length(center - (*line)[i - 1]) : 0.0f;
                for (int s = 0; s <= sides; ++s) {
                    const float turn = static_cast<float>(s) / static_cast<float>(sides);
                    const float angle = 2.0f * kPi * turn;
                    const glm::vec3 normal = side * std::cos(angle) + other * std::sin(angle);
                    add(center + normal * soft.radius, normal, {turn, length});
                }
            }
            for (std::size_t i = 0; i + 1 < rings; ++i) {
                for (std::size_t s = 0; s + 1 < ring; ++s) {
                    const auto a = static_cast<std::uint32_t>(i * ring + s);
                    const auto b = static_cast<std::uint32_t>((i + 1) * ring + s);
                    out.addQuad(a, a + 1, b + 1, b);
                }
            }
            // Ends
            const auto end = static_cast<std::uint32_t>((rings - 1) * ring);
            const auto center = static_cast<std::uint32_t>(out.positions.size());
            add(line->front(), glm::normalize(line->front() - (*line)[1] + ahead * 1e-9f), {0.5f, 0.0f});
            add(line->back(), ahead, {0.5f, length});
            for (std::uint32_t s = 0; s + 1 < ring; ++s) {
                out.addTriangle(center, s + 1, s);
                out.addTriangle(center + 1, end + s, end + s + 1);
            }
        }
    } // namespace

    SoftBody SoftBody::rope(const glm::vec3& from, const glm::vec3& to, int particles, float length,
                            float ropeRadius, float ropeMass) {
        SoftBody soft;
        soft.columns = std::max(particles, 2);
        soft.radius = ropeRadius;
        soft.mass = ropeMass;
        const float distance = glm::length(to - from);
        const float total = std::max(length > 0.0f ? length : distance, 1e-3f);
        soft.spacing = glm::vec2(total / static_cast<float>(soft.columns - 1));
        if (total > distance * 1.0001f) {
            soft.positions = hanging(from, to, soft.columns, total);
        } else {
            for (int i = 0; i < soft.columns; ++i) {
                soft.positions.push_back(
                    glm::mix(from, to, static_cast<float>(i) / static_cast<float>(soft.columns - 1)));
            }
        }
        start(soft);
        return soft;
    }

    SoftBody SoftBody::cloth(const glm::vec3& corner, const glm::vec3& right, const glm::vec3& down,
                             int clothColumns, int clothRows, float clothMass) {
        SoftBody soft;
        soft.columns = std::max(clothColumns, 2);
        soft.rows = std::max(clothRows, 2);
        soft.mass = clothMass;
        const glm::vec2 cells(static_cast<float>(soft.columns - 1), static_cast<float>(soft.rows - 1));
        soft.spacing = glm::max(glm::vec2(glm::length(right), glm::length(down)) / cells, glm::vec2(1e-4f));
        // One that is perfectly flat would never start to fold
        const glm::vec3 across = glm::cross(down, right);
        const float area = glm::length(across);
        const glm::vec3 uneven =
            area > 0.0f ? across * (0.01f * std::min(soft.spacing.x, soft.spacing.y) / area) : across;
        Pcg32 random(1337);
        for (int row = 0; row < soft.rows; ++row) {
            for (int column = 0; column < soft.columns; ++column) {
                soft.positions.push_back(corner + right * (static_cast<float>(column) / cells.x) +
                                         down * (static_cast<float>(row) / cells.y) +
                                         uneven * (random.nextFloat01() - 0.5f));
            }
        }
        start(soft);
        return soft;
    }

    void SoftBody::pin(std::uint32_t index) {
        if (index >= positions.size()) {
            MGE_LOG_WARN("Physics", "SoftBody::pin: there is no particle ", index);
            return;
        }
        unpin(index);
        pins.push_back({index, kNullEntity, positions[index]});
    }

    void SoftBody::pin(std::uint32_t index, Registry& registry, Entity entity) {
        glm::vec3 position;
        glm::quat rotation;
        if (index >= positions.size() || !softPinPose(registry, entity, position, rotation)) {
            MGE_LOG_WARN("Physics", "SoftBody::pin: there is no such particle, or entity with a Transform");
            return;
        }
        unpin(index);
        pins.push_back({index, entity, glm::conjugate(rotation) * (positions[index] - position)});
    }

    void SoftBody::unpin(std::uint32_t index) {
        const auto found =
            std::find_if(pins.begin(), pins.end(), [&](const SoftPin& pin) { return pin.particle == index; });
        if (found != pins.end()) {
            pins.erase(found);
            wake();
        }
    }

    bool SoftBody::pinned(std::uint32_t index) const {
        return std::any_of(pins.begin(), pins.end(),
                           [&](const SoftPin& pin) { return pin.particle == index; });
    }

    void SoftBody::shift(const glm::vec3& offset) {
        for (glm::vec3& position : positions) {
            position += offset;
        }
        for (glm::vec3& position : previousPositions) {
            position += offset;
        }
        for (SoftPin& pin : pins) {
            if (pin.entity.isNull()) {
                pin.offset += offset;
            }
        }
    }

    bool SoftBody::valid() const {
        if (columns < 2 || rows < 1) {
            return false;
        }
        return positions.size() == static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows);
    }

    void buildSoftBodyMesh(const SoftBody& soft, float alpha, MeshData& out, const SoftMeshOptions& options) {
        out.clear();
        if (!soft.valid()) {
            return;
        }
        if (soft.rows > 1) {
            buildCloth(soft, alpha, out, options);
        } else {
            buildRope(soft, alpha, out, options);
        }
    }

} // namespace mge
