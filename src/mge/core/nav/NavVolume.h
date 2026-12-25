#pragma once

#include <mge/core/Jobs.h>
#include <mge/core/nav/NavMesh.h>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <vector>

// Navigation in the air or under water (#518): the free space of a box of cells, for agents that move in all
// directions. Free cells are joined into cubes of up to 16 cells a side, so open space costs little memory
// and few steps of a search, and only the surroundings of obstacles are looked at cell by cell. The way
// through the cubes is then pulled tight. Headless and deterministic.
namespace mge {

    struct NavVolumeSettings {
        glm::vec3 origin{0.0f}; // The corner of the first cell
        float cellSize = 1.0f;  // In world units
        // Cells with something solid closer than this can't be flown through. The whole cell has to be far
        // enough: for narrow passages the cells must be small compared with the agent.
        float agentRadius = 0.0f;
    };

    class NavVolume {
    public:
        // Whether a cell is solid. Asked once for each cell, from several threads if there are jobs
        using SolidCell = std::function<bool(const glm::ivec3& cell)>;

        NavVolume() = default;
        // At most 1024 cells along each side. Everything outside of the box is solid.
        NavVolume(glm::ivec3 size, const SolidCell& isSolid, const NavVolumeSettings& settings = {},
                  JobSystem* jobs = nullptr);
        // The cells that the triangles touch are solid. (Those inside a closed mesh are not, but nothing gets
        // there.)
        static NavVolume fromTriangles(glm::ivec3 size, const std::vector<glm::vec3>& positions,
                                       const std::vector<std::uint32_t>& indices,
                                       const NavVolumeSettings& settings = {}, JobSystem* jobs = nullptr);

        glm::ivec3 size() const { return m_size; }
        const NavVolumeSettings& settings() const { return m_settings; }
        glm::ivec3 cellAt(const glm::vec3& point) const; // Also outside of the box
        bool isSolid(const glm::ivec3& cell) const;
        // Whether an agent can be there, as of the last update()
        bool isFree(const glm::vec3& point) const { return levelAt(cellAt(point)) > 0; }

        // Changes the map; takes effect with the next update(), which only looks at the parts around the
        // changes
        void setSolid(const glm::ivec3& cell, bool solid);
        void update(JobSystem* jobs = nullptr);

        // From start to end, or without points when there is no way. An end that isn't free is moved to the
        // nearest free place within options.maxSnapDistance. Follow it with advanceAlongPath (NavMesh.h).
        // Several threads can search at the same time, while nobody calls update().
        NavPath findPath(const glm::vec3& start, const glm::vec3& end,
                         const NavQueryOptions& options = {}) const;
        // Where a straight flight from start to end first gets to something that isn't free
        NavRaycastHit raycast(const glm::vec3& start, const glm::vec3& end) const;

        std::size_t memoryBytes() const;

    private:
        static constexpr int kBrick = 16; // Cells along each side of a brick
        static constexpr int kLevels = 5; // Cubes of 1, 2, 4, 8 and 16 cells a side
        struct Brick {
            // Per cell: 0 when it isn't free, otherwise 1 + the binary logarithm of the size of its cube.
            // Empty when all cells have the same
            std::vector<std::uint8_t> levels;
            std::uint8_t same = 0;
        };
        // How far a solid cell reaches along x, for each distance along y and z
        struct Reach {
            int cells = 0;
            std::vector<int> along; // -1: not at all
        };

        void create(glm::ivec3 size, const NavVolumeSettings& settings);
        void buildBricks(const std::vector<std::uint32_t>& bricks, JobSystem* jobs);
        void buildBrick(std::uint32_t index);
        bool inside(const glm::ivec3& cell) const {
            return cell.x >= 0 && cell.y >= 0 && cell.z >= 0 && cell.x < m_size.x && cell.y < m_size.y &&
                   cell.z < m_size.z;
        }
        std::size_t rowOf(int y, int z) const {
            return (static_cast<std::size_t>(z) * static_cast<std::size_t>(m_size.y) +
                    static_cast<std::size_t>(y)) *
                   m_rowWords;
        }
        std::uint32_t brickOf(const glm::ivec3& cell) const {
            const glm::ivec3 brick = cell / kBrick;
            return static_cast<std::uint32_t>((brick.z * m_brickCount.y + brick.y) * m_brickCount.x +
                                              brick.x);
        }
        int levelAt(const glm::ivec3& cell) const {
            if (!inside(cell)) return 0;
            const Brick& brick = m_bricks[brickOf(cell)];
            if (brick.levels.empty()) return brick.same;
            const glm::ivec3 local = cell % kBrick;
            return brick.levels[static_cast<std::size_t>((local.z * kBrick + local.y) * kBrick + local.x)];
        }
        glm::vec3 toCells(const glm::vec3& point) const {
            return (point - m_settings.origin) / m_settings.cellSize;
        }
        // Everything below in cells
        bool nearestFree(glm::vec3& point, float maxDistance) const;
        float fly(const glm::vec3& from, const glm::vec3& to) const; // How much of the way is free, 0–1
        bool canFly(const glm::vec3& from, const glm::vec3& to) const { return fly(from, to) >= 1.0f; }
        bool isEnclosed(const glm::ivec3& cube, std::size_t limit) const;
        std::vector<glm::vec3> search(const glm::vec3& from, const glm::vec3& to, int maxExpanded) const;
        void pullTight(std::vector<glm::vec3>& points) const;

        glm::ivec3 m_size{0};
        NavVolumeSettings m_settings;
        std::vector<std::uint64_t> m_solid; // A bit per cell, in rows along x
        std::size_t m_rowWords = 0;
        Reach m_reach;
        glm::ivec3 m_brickCount{0};
        std::vector<Brick> m_bricks;
        std::vector<std::uint32_t> m_changed; // Bricks to build again
    };

    // A search on a worker thread (app.jobs()): no update() until the future is ready
    inline std::future<NavPath> findVolumePathAsync(JobSystem& jobs, std::shared_ptr<const NavVolume> volume,
                                                    glm::vec3 start, glm::vec3 end,
                                                    NavQueryOptions options = {}) {
        return jobs.submit([volume = std::move(volume), start, end, options] {
            return volume->findPath(start, end, options);
        });
    }

} // namespace mge
