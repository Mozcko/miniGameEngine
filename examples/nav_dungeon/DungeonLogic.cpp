#include <examples/nav_dungeon/DungeonLogic.h>

#include <glm/gtc/matrix_inverse.hpp>

#include <algorithm>
#include <cmath>

namespace navdungeon {

    namespace {

        void carve(Layout& layout, int x0, int z0, int x1, int z1) {
            for (int z = std::min(z0, z1); z <= std::max(z0, z1); ++z) {
                for (int x = std::min(x0, x1); x <= std::max(x0, x1); ++x) {
                    if (x > 0 && z > 0 && x < layout.width - 1 && z < layout.height - 1) {
                        layout.floor[static_cast<std::size_t>(z * layout.width + x)] = 1;
                    }
                }
            }
        }

        void addQuad(mge::MeshData& mesh, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c,
                     const glm::vec3& d, const glm::vec3& normal, const glm::vec4& color) {
            const std::uint32_t i0 = mesh.addVertex(a, normal, color);
            const std::uint32_t i1 = mesh.addVertex(b, normal, color);
            const std::uint32_t i2 = mesh.addVertex(c, normal, color);
            const std::uint32_t i3 = mesh.addVertex(d, normal, color);
            mesh.addQuad(i0, i1, i2, i3);
        }

    } // namespace

    Layout generateLayout(std::uint32_t seed, int width, int height, int rooms) {
        Layout layout;
        layout.width = std::max(width, 12);
        layout.height = std::max(height, 12);
        layout.floor.assign(static_cast<std::size_t>(layout.width * layout.height), 0);
        mge::Pcg32 rng(seed);

        struct Room {
            int x, z, w, h;
        };
        std::vector<Room> placed;
        for (int attempt = 0; attempt < rooms * 40 && static_cast<int>(placed.size()) < rooms; ++attempt) {
            Room r{};
            r.w = 4 + static_cast<int>(rng.nextBounded(5));
            r.h = 4 + static_cast<int>(rng.nextBounded(5));
            r.x = 2 + static_cast<int>(rng.nextBounded(static_cast<std::uint32_t>(layout.width - r.w - 4)));
            r.z = 2 + static_cast<int>(rng.nextBounded(static_cast<std::uint32_t>(layout.height - r.h - 4)));
            bool overlaps = false;
            for (const Room& o : placed) {
                overlaps = overlaps || (r.x - 2 < o.x + o.w && o.x - 2 < r.x + r.w && r.z - 2 < o.z + o.h &&
                                        o.z - 2 < r.z + r.h);
            }
            if (overlaps) {
                continue;
            }
            placed.push_back(r);
            carve(layout, r.x, r.z, r.x + r.w - 1, r.z + r.h - 1);
            layout.roomCenters.push_back({r.x + r.w / 2, r.z + r.h / 2});
        }
        // L-shaped corridors, two tiles wide, from each room to the previous one
        for (std::size_t i = 1; i < layout.roomCenters.size(); ++i) {
            const glm::ivec2 a = layout.roomCenters[i - 1];
            const glm::ivec2 b = layout.roomCenters[i];
            carve(layout, a.x, a.y, b.x, a.y + 1);
            carve(layout, b.x, a.y, b.x + 1, b.y);
        }
        return layout;
    }

    mge::MeshData buildDungeonMesh(const Layout& layout, float wallHeight) {
        mge::MeshData mesh;
        const glm::vec4 floorA(0.30f, 0.28f, 0.26f, 1.0f);
        const glm::vec4 floorB(0.34f, 0.31f, 0.28f, 1.0f);
        const glm::vec4 wallSide(0.45f, 0.42f, 0.50f, 1.0f);
        const glm::vec4 wallTop(0.22f, 0.20f, 0.26f, 1.0f);
        const float h = wallHeight;
        for (int z = 0; z < layout.height; ++z) {
            for (int x = 0; x < layout.width; ++x) {
                const auto fx = static_cast<float>(x);
                const auto fz = static_cast<float>(z);
                if (layout.isFloor(x, z)) {
                    addQuad(mesh, {fx, 0, fz}, {fx, 0, fz + 1}, {fx + 1, 0, fz + 1}, {fx + 1, 0, fz},
                            {0, 1, 0}, ((x + z) % 2) != 0 ? floorA : floorB);
                    continue;
                }
                bool nearFloor = false;
                for (int dz = -1; dz <= 1; ++dz) {
                    for (int dx = -1; dx <= 1; ++dx) nearFloor = nearFloor || layout.isFloor(x + dx, z + dz);
                }
                if (!nearFloor) {
                    continue;
                }
                addQuad(mesh, {fx, h, fz}, {fx, h, fz + 1}, {fx + 1, h, fz + 1}, {fx + 1, h, fz}, {0, 1, 0},
                        wallTop);
                if (layout.isFloor(x + 1, z)) {
                    addQuad(mesh, {fx + 1, 0, fz}, {fx + 1, h, fz}, {fx + 1, h, fz + 1}, {fx + 1, 0, fz + 1},
                            {1, 0, 0}, wallSide);
                }
                if (layout.isFloor(x - 1, z)) {
                    addQuad(mesh, {fx, 0, fz + 1}, {fx, h, fz + 1}, {fx, h, fz}, {fx, 0, fz}, {-1, 0, 0},
                            wallSide);
                }
                if (layout.isFloor(x, z + 1)) {
                    addQuad(mesh, {fx + 1, 0, fz + 1}, {fx + 1, h, fz + 1}, {fx, h, fz + 1}, {fx, 0, fz + 1},
                            {0, 0, 1}, wallSide);
                }
                if (layout.isFloor(x, z - 1)) {
                    addQuad(mesh, {fx, 0, fz}, {fx, h, fz}, {fx + 1, h, fz}, {fx + 1, 0, fz}, {0, 0, -1},
                            wallSide);
                }
            }
        }
        return mesh;
    }

    mge::MeshData flattenGltf(const mge::GltfModel& model) {
        mge::MeshData out;
        auto append = [&](const mge::GltfMesh& mesh, const glm::mat4& world) {
            const glm::mat3 normalMatrix = glm::inverseTranspose(glm::mat3(world));
            for (const mge::GltfPrimitive& primitive : mesh.primitives) {
                const mge::MeshData& src = primitive.mesh;
                glm::vec4 tint(1.0f);
                if (primitive.materialIndex >= 0 &&
                    static_cast<std::size_t>(primitive.materialIndex) < model.materials.size()) {
                    tint = model.materials[static_cast<std::size_t>(primitive.materialIndex)].baseColorFactor;
                }
                const auto base = static_cast<std::uint32_t>(out.positions.size());
                for (std::size_t i = 0; i < src.positions.size(); ++i) {
                    const glm::vec3 p = glm::vec3(world * glm::vec4(src.positions[i], 1.0f));
                    const glm::vec3 n = i < src.normals.size() ? glm::normalize(normalMatrix * src.normals[i])
                                                               : glm::vec3(0, 1, 0);
                    const glm::vec4 c = (i < src.colors.size() ? src.colors[i] : glm::vec4(1.0f)) * tint;
                    out.addVertex(p, n, c, i < src.uvs.size() ? src.uvs[i] : glm::vec2(0.0f));
                }
                if (src.indices.empty()) {
                    for (std::uint32_t i = 0; i + 2 < src.positions.size(); i += 3) {
                        out.addTriangle(base + i, base + i + 1, base + i + 2);
                    }
                } else {
                    for (std::uint32_t index : src.indices) out.indices.push_back(base + index);
                }
            }
        };
        if (model.nodes.empty()) {
            for (const mge::GltfMesh& mesh : model.meshes) append(mesh, glm::mat4(1.0f));
            return out;
        }
        const std::vector<glm::mat4> world = model.computeWorldTransforms();
        for (std::size_t i = 0; i < model.nodes.size(); ++i) {
            const int meshIndex = model.nodes[i].meshIndex;
            if (meshIndex >= 0 && static_cast<std::size_t>(meshIndex) < model.meshes.size()) {
                append(model.meshes[static_cast<std::size_t>(meshIndex)], world[i]);
            }
        }
        return out;
    }

    DungeonSim::DungeonSim(const mge::MeshData& level, glm::vec3 playerStart, std::uint32_t seed,
                           const SimSettings& settings)
        : m_navMesh(mge::NavMesh::build(level.positions, level.indices)), m_settings(settings), m_rng(seed) {
        const mge::NavPoint start = m_navMesh.findNearest(playerStart, 3.0f);
        m_playerOnMesh = start.valid();
        if (!m_playerOnMesh) {
            return;
        }
        m_player = start.position;
        const int count = std::max(settings.enemyCount, 0);
        for (int i = 0; i < count; ++i) {
            Enemy enemy;
            enemy.position = randomReachablePoint(settings.respawnDistance);
            enemy.speed = settings.enemySpeed * (0.85f + 0.3f * m_rng.nextFloat01());
            enemy.repathTimer = settings.repathInterval * static_cast<float>(i) / static_cast<float>(count);
            m_enemies.push_back(enemy);
        }
    }

    glm::vec3 DungeonSim::randomReachablePoint(float minDistanceFromPlayer) {
        glm::vec3 fallback = m_player;
        for (int attempt = 0; attempt < 64; ++attempt) {
            const int t =
                static_cast<int>(m_rng.nextBounded(static_cast<std::uint32_t>(m_navMesh.triangleCount())));
            const glm::ivec3 v = m_navMesh.triangle(t);
            float r1 = m_rng.nextFloat01();
            float r2 = m_rng.nextFloat01();
            if (r1 + r2 > 1.0f) {
                r1 = 1.0f - r1;
                r2 = 1.0f - r2;
            }
            const glm::vec3& a = m_navMesh.vertices()[static_cast<std::size_t>(v.x)];
            const glm::vec3& b = m_navMesh.vertices()[static_cast<std::size_t>(v.y)];
            const glm::vec3& c = m_navMesh.vertices()[static_cast<std::size_t>(v.z)];
            const glm::vec3 p = a + (b - a) * r1 + (c - a) * r2;
            if (!m_navMesh.findPath(m_player, p).found()) {
                continue; // Another region (e.g. the top of a wall)
            }
            fallback = p;
            if (glm::distance(p, m_player) >= minDistanceFromPlayer) {
                return p;
            }
        }
        return fallback;
    }

    void DungeonSim::movePlayer(glm::vec3 delta) {
        // Slide along walls: try the full move, then each axis on its own
        for (const glm::vec3& d : {delta, glm::vec3(delta.x, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, delta.z)}) {
            if (glm::dot(d, d) < 1e-12f) {
                continue;
            }
            if (!m_navMesh.raycast(m_player, m_player + d).hit) {
                const mge::NavPoint p = m_navMesh.findNearest(m_player + d, 1.0f);
                if (p.valid()) {
                    m_player = p.position;
                    return;
                }
            }
        }
    }

    void DungeonSim::step(float dt, glm::vec2 input) {
        if (!valid()) {
            return;
        }
        if (glm::dot(input, input) > 1e-4f) {
            if (glm::length(input) > 1.0f) {
                input = glm::normalize(input);
            }
            movePlayer(glm::vec3(input.x, 0.0f, input.y) * m_settings.playerSpeed * dt);
            m_playerPath = {};
        } else if (m_autopilot) {
            if (!m_playerPath.found() || m_playerCursor >= m_playerPath.points.size()) {
                m_playerPath = m_navMesh.findPath(m_player, randomReachablePoint(8.0f));
                m_playerCursor = 1;
            }
            mge::advanceAlongPath(m_playerPath, m_playerCursor, m_player, m_settings.playerSpeed * 0.8f * dt);
        }

        for (Enemy& enemy : m_enemies) {
            enemy.repathTimer -= dt;
            if (enemy.repathTimer <= 0.0f) {
                enemy.repathTimer += m_settings.repathInterval;
                enemy.path = m_navMesh.findPath(enemy.position, m_player);
                enemy.cursor = 1;
            }
            if (enemy.path.found()) {
                mge::advanceAlongPath(enemy.path, enemy.cursor, enemy.position, enemy.speed * dt);
            }
            if (glm::distance(enemy.position, m_player) < m_settings.catchRadius) {
                ++m_catches;
                enemy.position = randomReachablePoint(m_settings.respawnDistance);
                enemy.path = {};
                enemy.repathTimer = 0.0f;
            }
        }
    }

} // namespace navdungeon
