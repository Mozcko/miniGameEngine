#pragma once

#include <mge/core/Jobs.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <future>
#include <memory>
#include <vector>

// Navigation meshes for 3D levels (#209), built in (no Recast): the walkable triangles of a collision mesh
// (slope test, welded vertices, shared-edge adjacency) become the graph. Path queries run A* over triangles,
// then the funnel algorithm ("string pulling") turns the triangle corridor into the shortest polyline on the
// mesh. Off-mesh links connect two points that are not joined by triangles (jumps, ladders, teleports).
// Headless and deterministic; Y is up. The agent radius is not baked in: give the mesh already shrunk
// away from walls, or keep agents' radius small compared with corridors.
namespace mge {

    struct NavMeshBuildSettings {
        float maxSlopeDegrees = 45.0f; // Steeper triangles (and every downward-facing one) are not walkable
        float weldDistance = 1e-3f;    // Vertices closer than this are merged so separate triangles connect
    };

    struct OffMeshLink {
        glm::vec3 start{0.0f};
        glm::vec3 end{0.0f};
        bool bidirectional = false;
        float cost = -1.0f;       // Traversal cost; < 0 → the straight-line distance between start and end
        std::uint32_t userId = 0; // Free for the game (link kind: jump, ladder…)
    };

    struct NavQueryOptions {
        float maxSnapDistance = 2.0f; // Start/end farther than this from every walkable triangle → no path
        int maxExpanded = 65536;      // A* gives up (no path) after expanding this many triangles
        // After string pulling, drop corners that can be skipped in a straight line (raycast). The A*
        // corridor is only near-optimal; this removes most of the detours it causes.
        bool shortcut = true;
    };

    struct NavRaycastHit {
        bool hit = false;      // The line left the walkable surface (a wall or a drop) before `end`
        float fraction = 1.0f; // Of start → end where it left; 1 when clear
        glm::vec3 position{0.0f};
    };

    struct NavPath {
        std::vector<glm::vec3> points; // Start, corners, end; empty when there is no path
        // Same length as points: the off-mesh link (index in the mesh) taken to reach points[i], or -1.
        // A link always appears as two points: its start (-1) followed by its end (the link index).
        std::vector<int> links;

        bool found() const { return !points.empty(); }
        float length() const;
    };

    struct NavPoint {
        int triangle = -1; // -1 → nothing within reach
        glm::vec3 position{0.0f};
        bool valid() const { return triangle >= 0; }
    };

    class NavMesh {
    public:
        NavMesh() = default;

        // positions + triangle list (3 indices per triangle, counter-clockwise front faces as in MeshData).
        // Index out of range / degenerate triangles are skipped.
        static NavMesh build(const std::vector<glm::vec3>& positions,
                             const std::vector<std::uint32_t>& indices,
                             const NavMeshBuildSettings& settings = {});

        // Returns the link's index, or -1 if an end is farther than maxSnapDistance from the mesh
        int addOffMeshLink(const OffMeshLink& link, float maxSnapDistance = 1.0f);

        int triangleCount() const { return static_cast<int>(m_triangles.size()); }
        int vertexCount() const { return static_cast<int>(m_vertices.size()); }
        const std::vector<glm::vec3>& vertices() const { return m_vertices; }
        // Three welded vertex indices of a walkable triangle
        glm::ivec3 triangle(int index) const { return m_triangles[static_cast<std::size_t>(index)].v; }
        // Neighbour across edge e (v[e] → v[(e + 1) % 3]), or -1
        int neighbour(int index, int edge) const {
            return m_triangles[static_cast<std::size_t>(index)].n[edge];
        }
        const std::vector<OffMeshLink>& offMeshLinks() const { return m_linkDescs; }
        // Number of connected regions (triangles joined by edges or links, ignoring link direction)
        int regionCount() const;

        // Closest point on the walkable surface within maxDistance
        NavPoint findNearest(const glm::vec3& point, float maxDistance) const;

        NavPath findPath(const glm::vec3& start, const glm::vec3& end,
                         const NavQueryOptions& options = {}) const;

        // Walks the straight line start → end (on the ground plane, following triangle adjacency, so it
        // stays on start's floor) and reports where it leaves the mesh. Line of sight for AI, path smoothing.
        // A start farther than maxSnapDistance from the mesh is a hit at fraction 0. Off-mesh links are
        // ignored.
        NavRaycastHit raycast(const glm::vec3& start, const glm::vec3& end,
                              float maxSnapDistance = 0.5f) const;

    private:
        struct Triangle {
            glm::ivec3 v{0};
            glm::ivec3 n{-1, -1, -1};
            glm::vec3 centroid{0.0f};
            glm::vec3 min{0.0f};
            glm::vec3 max{0.0f};
        };
        struct Link {
            int fromTriangle = -1;
            int toTriangle = -1;
            glm::vec3 from{0.0f};
            glm::vec3 to{0.0f};
            float cost = 0.0f;
            int index = -1; // In m_linkDescs
        };

        glm::vec3 closestOnTriangle(int index, const glm::vec3& p) const;
        void shortcutPath(NavPath& path) const;
        void buildCells();
        glm::ivec2 cellOf(const glm::vec2& p) const;

        std::vector<glm::vec3> m_vertices;
        std::vector<Triangle> m_triangles;
        std::vector<OffMeshLink> m_linkDescs;
        std::vector<Link> m_links;                 // One per direction
        std::vector<std::vector<int>> m_linksFrom; // Triangle → indices into m_links
        // Uniform grid on x/z for findNearest: cell → triangles whose bounds touch it (CSR)
        glm::vec2 m_cellOrigin{0.0f};
        glm::ivec2 m_cellDims{0};
        float m_cellSize = 1.0f;
        std::vector<int> m_cellStart;
        std::vector<int> m_cellItems;
    };

    // A path query on a worker thread (app.jobs()). The mesh is shared read-only: do not change it (no
    // addOffMeshLink) until the future is ready.
    inline std::future<NavPath> findNavPathAsync(JobSystem& jobs, std::shared_ptr<const NavMesh> mesh,
                                                 glm::vec3 start, glm::vec3 end,
                                                 NavQueryOptions options = {}) {
        return jobs.submit(
            [mesh = std::move(mesh), start, end, options] { return mesh->findPath(start, end, options); });
    }

    // Moves `position` up to `distance` along `path`; `cursor` is the index of the next point to reach (start
    // with 1 and position = points[0]). Updates both; returns true once the end is reached. Off-mesh link
    // hops are walked like any other segment (games that want a jump animation check path.links[cursor]).
    bool advanceAlongPath(const NavPath& path, std::size_t& cursor, glm::vec3& position, float distance);

} // namespace mge
