#pragma once

#include <mge/core/Random.h>
#include <mge/core/nav/NavMesh.h>
#include <mge/gltf/GltfModel.h>
#include <mge/procgen/MeshData.h>

#include <cstdint>
#include <vector>

// Navmesh demo (#209): enemies chase the player through a dungeon. The level is a mesh (procedural by
// default, or any glTF model); the navmesh is built from its triangles, enemies re-plan paths to the player a
// few times per second and walk them. Headless and deterministic; tested in
// tests/examples/test_nav_dungeon.cpp.
namespace navdungeon {

    // Tile layout: rooms joined by corridors, 1 = floor
    struct Layout {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> floor;
        std::vector<glm::ivec2> roomCenters;

        bool isFloor(int x, int z) const {
            return x >= 0 && z >= 0 && x < width && z < height &&
                   floor[static_cast<std::size_t>(z * width + x)] != 0;
        }
    };

    Layout generateLayout(std::uint32_t seed, int width = 36, int height = 36, int rooms = 7);

    // Floor quads at y = 0 (one tile = one unit, tile (x, z) covers [x, x+1) × [z, z+1)) and wall blocks on
    // every non-floor tile next to a floor tile. Colours baked in vertex colours.
    mge::MeshData buildDungeonMesh(const Layout& layout, float wallHeight = 2.0f);

    // Every primitive of every node in world space (scene graph applied), material base colour baked into
    // vertex colours. Use it for both the navmesh and drawing.
    mge::MeshData flattenGltf(const mge::GltfModel& model);

    struct Enemy {
        glm::vec3 position{0.0f};
        mge::NavPath path;
        std::size_t cursor = 1;
        float repathTimer = 0.0f;
        float speed = 3.0f;
    };

    struct SimSettings {
        int enemyCount = 12;
        float enemySpeed = 3.0f;
        float playerSpeed = 4.0f;
        float repathInterval = 0.4f; // Seconds between path updates per enemy (staggered)
        float catchRadius = 0.6f;
        float respawnDistance = 10.0f; // Caught enemies respawn at least this far from the player
    };

    class DungeonSim {
    public:
        DungeonSim(const mge::MeshData& level, glm::vec3 playerStart, std::uint32_t seed,
                   const SimSettings& settings = {});

        bool valid() const { return m_navMesh.triangleCount() > 0 && m_playerOnMesh; }

        // input: x/z direction (length ≤ 1). Zero input with autopilot on → the player wanders between random
        // reachable points; with it off, the player stands still.
        void step(float dt, glm::vec2 input = glm::vec2(0.0f));
        void setAutopilot(bool on) { m_autopilot = on; }

        const mge::NavMesh& navMesh() const { return m_navMesh; }
        glm::vec3 playerPosition() const { return m_player; }
        const std::vector<Enemy>& enemies() const { return m_enemies; }
        int catches() const { return m_catches; }
        const mge::NavPath& playerPath() const { return m_playerPath; }

    private:
        glm::vec3 randomReachablePoint(float minDistanceFromPlayer);
        void movePlayer(glm::vec3 delta);

        mge::NavMesh m_navMesh;
        SimSettings m_settings;
        mge::Pcg32 m_rng;
        glm::vec3 m_player{0.0f};
        bool m_playerOnMesh = false;
        bool m_autopilot = true;
        mge::NavPath m_playerPath;
        std::size_t m_playerCursor = 1;
        std::vector<Enemy> m_enemies;
        int m_catches = 0;
    };

} // namespace navdungeon
