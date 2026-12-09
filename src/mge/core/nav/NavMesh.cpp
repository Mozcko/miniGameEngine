#include <mge/core/nav/NavMesh.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <queue>
#include <unordered_map>
#include <utility>

namespace mge {

    namespace {

        constexpr float kPi = 3.14159265358979f;

        // 2D cross product on the ground plane (x, z): > 0 → b is on the "left" of the ray o → a
        float cross2(const glm::vec3& o, const glm::vec3& a, const glm::vec3& b) {
            return (a.x - o.x) * (b.z - o.z) - (a.z - o.z) * (b.x - o.x);
        }

        bool samePoint(const glm::vec3& a, const glm::vec3& b) {
            const glm::vec3 d = a - b;
            return glm::dot(d, d) < 1e-12f;
        }

        // Closest point on triangle abc to p (Ericson, Real-Time Collision Detection 5.1.5)
        glm::vec3 closestPointTriangle(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b,
                                       const glm::vec3& c) {
            const glm::vec3 ab = b - a;
            const glm::vec3 ac = c - a;
            const glm::vec3 ap = p - a;
            const float d1 = glm::dot(ab, ap);
            const float d2 = glm::dot(ac, ap);
            if (d1 <= 0.0f && d2 <= 0.0f) {
                return a;
            }
            const glm::vec3 bp = p - b;
            const float d3 = glm::dot(ab, bp);
            const float d4 = glm::dot(ac, bp);
            if (d3 >= 0.0f && d4 <= d3) {
                return b;
            }
            const float vc = d1 * d4 - d3 * d2;
            if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
                return a + ab * (d1 / (d1 - d3));
            }
            const glm::vec3 cp = p - c;
            const float d5 = glm::dot(ab, cp);
            const float d6 = glm::dot(ac, cp);
            if (d6 >= 0.0f && d5 <= d6) {
                return c;
            }
            const float vb = d5 * d2 - d1 * d6;
            if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
                return a + ac * (d2 / (d2 - d6));
            }
            const float va = d3 * d6 - d5 * d4;
            if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
                return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
            }
            const float denom = 1.0f / (va + vb + vc);
            return a + ab * (vb * denom) + ac * (vc * denom);
        }

        struct CellKey {
            std::int64_t x, y, z;
            bool operator==(const CellKey& o) const { return x == o.x && y == o.y && z == o.z; }
        };
        struct CellKeyHash {
            std::size_t operator()(const CellKey& k) const {
                std::uint64_t h = static_cast<std::uint64_t>(k.x) * 0x9E3779B97F4A7C15ull;
                h ^= static_cast<std::uint64_t>(k.y) * 0xC2B2AE3D27D4EB4Full + (h << 6) + (h >> 2);
                h ^= static_cast<std::uint64_t>(k.z) * 0x165667B19E3779F9ull + (h << 6) + (h >> 2);
                return static_cast<std::size_t>(h);
            }
        };

        // A portal between two consecutive corridor triangles, as seen walking through it
        struct Portal {
            glm::vec3 left;
            glm::vec3 right;
        };

        // Funnel algorithm (Mononen's "simple stupid funnel"); appends the corners after `start` up to
        // and including `end` (start itself is not appended)
        void stringPull(const glm::vec3& start, const glm::vec3& end, const std::vector<Portal>& inner,
                        std::vector<glm::vec3>& out) {
            std::vector<Portal> portals;
            portals.reserve(inner.size() + 2);
            portals.push_back({start, start});
            portals.insert(portals.end(), inner.begin(), inner.end());
            portals.push_back({end, end});

            glm::vec3 apex = start;
            glm::vec3 left = start;
            glm::vec3 right = start;
            std::size_t apexIndex = 0;
            std::size_t leftIndex = 0;
            std::size_t rightIndex = 0;

            for (std::size_t i = 1; i < portals.size(); ++i) {
                const glm::vec3& l = portals[i].left;
                const glm::vec3& r = portals[i].right;

                // Tighten the right side
                if (cross2(apex, right, r) >= 0.0f) {
                    if (samePoint(apex, right) || cross2(apex, left, r) < 0.0f) {
                        right = r;
                        rightIndex = i;
                    } else {
                        // Right crossed over left: left becomes a corner
                        apex = left;
                        apexIndex = leftIndex;
                        if (out.empty() || !samePoint(out.back(), apex)) {
                            out.push_back(apex);
                        }
                        left = apex;
                        right = apex;
                        leftIndex = apexIndex;
                        rightIndex = apexIndex;
                        i = apexIndex;
                        continue;
                    }
                }
                // Tighten the left side
                if (cross2(apex, left, l) <= 0.0f) {
                    if (samePoint(apex, left) || cross2(apex, right, l) > 0.0f) {
                        left = l;
                        leftIndex = i;
                    } else {
                        apex = right;
                        apexIndex = rightIndex;
                        if (out.empty() || !samePoint(out.back(), apex)) {
                            out.push_back(apex);
                        }
                        left = apex;
                        right = apex;
                        leftIndex = apexIndex;
                        rightIndex = apexIndex;
                        i = apexIndex;
                        continue;
                    }
                }
            }
            if (out.empty() || !samePoint(out.back(), end)) {
                out.push_back(end);
            }
        }

    } // namespace

    float NavPath::length() const {
        float total = 0.0f;
        for (std::size_t i = 1; i < points.size(); ++i) {
            total += glm::distance(points[i - 1], points[i]);
        }
        return total;
    }

    NavMesh NavMesh::build(const std::vector<glm::vec3>& positions, const std::vector<std::uint32_t>& indices,
                           const NavMeshBuildSettings& settings) {
        NavMesh mesh;
        const float weld = std::max(settings.weldDistance, 1e-6f);
        const float cosSlope = std::cos(std::clamp(settings.maxSlopeDegrees, 0.0f, 90.0f) * kPi / 180.0f);

        // Weld: every input vertex used by a walkable triangle maps to the first kept vertex within `weld`
        std::unordered_map<CellKey, std::vector<int>, CellKeyHash> grid;
        std::vector<int> remap(positions.size(), -1);
        auto weldVertex = [&](std::uint32_t index) {
            if (remap[index] >= 0) {
                return remap[index];
            }
            const glm::vec3& p = positions[index];
            const CellKey cell{static_cast<std::int64_t>(std::floor(p.x / weld)),
                               static_cast<std::int64_t>(std::floor(p.y / weld)),
                               static_cast<std::int64_t>(std::floor(p.z / weld))};
            int found = -1;
            for (std::int64_t dx = -1; dx <= 1 && found < 0; ++dx) {
                for (std::int64_t dy = -1; dy <= 1 && found < 0; ++dy) {
                    for (std::int64_t dz = -1; dz <= 1 && found < 0; ++dz) {
                        const auto it = grid.find({cell.x + dx, cell.y + dy, cell.z + dz});
                        if (it == grid.end()) {
                            continue;
                        }
                        for (int candidate : it->second) {
                            if (glm::distance(mesh.m_vertices[static_cast<std::size_t>(candidate)], p) <=
                                weld) {
                                found = candidate;
                                break;
                            }
                        }
                    }
                }
            }
            if (found < 0) {
                found = static_cast<int>(mesh.m_vertices.size());
                mesh.m_vertices.push_back(p);
                grid[cell].push_back(found);
            }
            remap[index] = found;
            return found;
        };

        for (std::size_t t = 0; t + 2 < indices.size(); t += 3) {
            const std::uint32_t i0 = indices[t];
            const std::uint32_t i1 = indices[t + 1];
            const std::uint32_t i2 = indices[t + 2];
            if (i0 >= positions.size() || i1 >= positions.size() || i2 >= positions.size()) {
                continue;
            }
            const glm::vec3 normal = glm::cross(positions[i1] - positions[i0], positions[i2] - positions[i0]);
            const float area2 = glm::length(normal);
            if (area2 < 1e-8f || normal.y / area2 < cosSlope - 1e-6f || normal.y <= 0.0f) {
                continue;
            }
            Triangle tri;
            tri.v = {weldVertex(i0), weldVertex(i1), weldVertex(i2)};
            if (tri.v.x == tri.v.y || tri.v.y == tri.v.z || tri.v.x == tri.v.z) {
                continue; // Collapsed by welding
            }
            const glm::vec3& a = mesh.m_vertices[static_cast<std::size_t>(tri.v.x)];
            const glm::vec3& b = mesh.m_vertices[static_cast<std::size_t>(tri.v.y)];
            const glm::vec3& c = mesh.m_vertices[static_cast<std::size_t>(tri.v.z)];
            tri.centroid = (a + b + c) / 3.0f;
            tri.min = glm::min(a, glm::min(b, c));
            tri.max = glm::max(a, glm::max(b, c));
            mesh.m_triangles.push_back(tri);
        }

        // Adjacency through shared (welded) edges; an edge shared by more than two triangles links the
        // first two only (non-manifold input)
        std::unordered_map<std::uint64_t, std::pair<int, int>> edges; // Edge → (triangle, edge slot)
        edges.reserve(mesh.m_triangles.size() * 2);
        for (std::size_t t = 0; t < mesh.m_triangles.size(); ++t) {
            Triangle& tri = mesh.m_triangles[t];
            for (int e = 0; e < 3; ++e) {
                const int a = tri.v[e];
                const int b = tri.v[(e + 1) % 3];
                const std::uint64_t key = (static_cast<std::uint64_t>(std::min(a, b)) << 32) |
                                          static_cast<std::uint64_t>(std::max(a, b));
                const auto it = edges.find(key);
                if (it == edges.end()) {
                    edges.emplace(key, std::make_pair(static_cast<int>(t), e));
                } else if (it->second.first >= 0) {
                    Triangle& other = mesh.m_triangles[static_cast<std::size_t>(it->second.first)];
                    if (other.n[it->second.second] < 0 && tri.n[e] < 0) {
                        other.n[it->second.second] = static_cast<int>(t);
                        tri.n[e] = it->second.first;
                    }
                    it->second.first = -1; // Already paired
                }
            }
        }
        mesh.m_linksFrom.assign(mesh.m_triangles.size(), {});
        mesh.buildCells();
        return mesh;
    }

    glm::vec3 NavMesh::closestOnTriangle(int index, const glm::vec3& p) const {
        const Triangle& tri = m_triangles[static_cast<std::size_t>(index)];
        return closestPointTriangle(p, m_vertices[static_cast<std::size_t>(tri.v.x)],
                                    m_vertices[static_cast<std::size_t>(tri.v.y)],
                                    m_vertices[static_cast<std::size_t>(tri.v.z)]);
    }

    void NavMesh::buildCells() {
        m_cellStart.clear();
        m_cellItems.clear();
        if (m_triangles.empty()) {
            return;
        }
        glm::vec2 lo(std::numeric_limits<float>::max());
        glm::vec2 hi(std::numeric_limits<float>::lowest());
        float extent = 0.0f;
        for (const Triangle& tri : m_triangles) {
            lo = glm::min(lo, glm::vec2(tri.min.x, tri.min.z));
            hi = glm::max(hi, glm::vec2(tri.max.x, tri.max.z));
            extent += std::max(tri.max.x - tri.min.x, tri.max.z - tri.min.z);
        }
        // About two average triangles per cell side, and no more cells than 4 × triangles
        m_cellSize = std::max(2.0f * extent / static_cast<float>(m_triangles.size()), 1e-3f);
        const glm::vec2 span = hi - lo;
        while ((std::floor(span.x / m_cellSize) + 1.0f) * (std::floor(span.y / m_cellSize) + 1.0f) >
               4.0f * static_cast<float>(m_triangles.size()) + 16.0f) {
            m_cellSize *= 2.0f;
        }
        m_cellOrigin = lo;
        m_cellDims = glm::ivec2(span / m_cellSize) + 1;

        auto range = [&](const Triangle& tri, glm::ivec2& c0, glm::ivec2& c1) {
            c0 = cellOf({tri.min.x, tri.min.z});
            c1 = cellOf({tri.max.x, tri.max.z});
        };
        m_cellStart.assign(static_cast<std::size_t>(m_cellDims.x * m_cellDims.y) + 1, 0);
        glm::ivec2 c0;
        glm::ivec2 c1;
        for (const Triangle& tri : m_triangles) {
            range(tri, c0, c1);
            for (int z = c0.y; z <= c1.y; ++z) {
                for (int x = c0.x; x <= c1.x; ++x) {
                    ++m_cellStart[static_cast<std::size_t>(z * m_cellDims.x + x) + 1];
                }
            }
        }
        for (std::size_t i = 1; i < m_cellStart.size(); ++i) {
            m_cellStart[i] += m_cellStart[i - 1];
        }
        m_cellItems.resize(static_cast<std::size_t>(m_cellStart.back()));
        std::vector<int> fill(m_cellStart.begin(), m_cellStart.end() - 1);
        for (std::size_t t = 0; t < m_triangles.size(); ++t) {
            range(m_triangles[t], c0, c1);
            for (int z = c0.y; z <= c1.y; ++z) {
                for (int x = c0.x; x <= c1.x; ++x) {
                    m_cellItems[static_cast<std::size_t>(
                        fill[static_cast<std::size_t>(z * m_cellDims.x + x)]++)] = static_cast<int>(t);
                }
            }
        }
    }

    glm::ivec2 NavMesh::cellOf(const glm::vec2& p) const {
        const glm::ivec2 c(glm::floor((p - m_cellOrigin) / m_cellSize));
        return glm::clamp(c, glm::ivec2(0), m_cellDims - 1);
    }

    NavPoint NavMesh::findNearest(const glm::vec3& point, float maxDistance) const {
        NavPoint best;
        float bestDist2 = maxDistance * maxDistance;
        auto visit = [&](int t) {
            const Triangle& tri = m_triangles[static_cast<std::size_t>(t)];
            // Bounding-box early out
            const glm::vec3 outside = glm::max(tri.min - point, glm::max(point - tri.max, glm::vec3(0.0f)));
            if (glm::dot(outside, outside) > bestDist2) {
                return;
            }
            const glm::vec3 q = closestOnTriangle(t, point);
            const glm::vec3 d = q - point;
            const float dist2 = glm::dot(d, d);
            // Ties → lowest triangle index, whatever order the cells list them in
            if (dist2 < bestDist2 || (dist2 == bestDist2 && (best.triangle < 0 || t < best.triangle))) {
                bestDist2 = dist2;
                best.triangle = t;
                best.position = q;
            }
        };
        if (m_cellStart.empty() || !(maxDistance >= 0.0f)) {
            return best;
        }
        const glm::vec2 p(point.x, point.z);
        const glm::vec2 lo = p - maxDistance;
        const glm::vec2 hi = p + maxDistance;
        const glm::vec2 meshHi = m_cellOrigin + glm::vec2(m_cellDims) * m_cellSize;
        if (hi.x < m_cellOrigin.x || hi.y < m_cellOrigin.y || lo.x > meshHi.x || lo.y > meshHi.y) {
            return best;
        }
        const float cellsAcross = 2.0f * maxDistance / m_cellSize + 2.0f;
        if (!std::isfinite(maxDistance) ||
            cellsAcross * cellsAcross > static_cast<float>(m_triangles.size())) {
            for (std::size_t t = 0; t < m_triangles.size(); ++t) {
                visit(static_cast<int>(t));
            }
            return best;
        }
        const glm::ivec2 c0 = cellOf(lo);
        const glm::ivec2 c1 = cellOf(hi);
        for (int z = c0.y; z <= c1.y; ++z) {
            for (int x = c0.x; x <= c1.x; ++x) {
                const auto cell = static_cast<std::size_t>(z * m_cellDims.x + x);
                for (int i = m_cellStart[cell]; i < m_cellStart[cell + 1]; ++i) {
                    visit(m_cellItems[static_cast<std::size_t>(i)]);
                }
            }
        }
        return best;
    }

    int NavMesh::addOffMeshLink(const OffMeshLink& link, float maxSnapDistance) {
        const NavPoint from = findNearest(link.start, maxSnapDistance);
        const NavPoint to = findNearest(link.end, maxSnapDistance);
        if (!from.valid() || !to.valid()) {
            return -1;
        }
        const int index = static_cast<int>(m_linkDescs.size());
        m_linkDescs.push_back(link);
        const float cost = link.cost >= 0.0f ? link.cost : glm::distance(from.position, to.position);
        auto add = [&](const NavPoint& a, const NavPoint& b) {
            m_linksFrom[static_cast<std::size_t>(a.triangle)].push_back(static_cast<int>(m_links.size()));
            m_links.push_back({a.triangle, b.triangle, a.position, b.position, cost, index});
        };
        add(from, to);
        if (link.bidirectional) {
            add(to, from);
        }
        return index;
    }

    int NavMesh::regionCount() const {
        std::vector<int> parent(m_triangles.size());
        for (std::size_t i = 0; i < parent.size(); ++i) {
            parent[i] = static_cast<int>(i);
        }
        auto find = [&](int x) {
            while (parent[static_cast<std::size_t>(x)] != x) {
                parent[static_cast<std::size_t>(x)] =
                    parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(x)])];
                x = parent[static_cast<std::size_t>(x)];
            }
            return x;
        };
        auto unite = [&](int a, int b) {
            a = find(a);
            b = find(b);
            if (a != b) {
                parent[static_cast<std::size_t>(std::max(a, b))] = std::min(a, b);
            }
        };
        for (std::size_t t = 0; t < m_triangles.size(); ++t) {
            for (int e = 0; e < 3; ++e) {
                if (m_triangles[t].n[e] >= 0) {
                    unite(static_cast<int>(t), m_triangles[t].n[e]);
                }
            }
        }
        for (const Link& link : m_links) {
            unite(link.fromTriangle, link.toTriangle);
        }
        int count = 0;
        for (std::size_t i = 0; i < parent.size(); ++i) {
            count += find(static_cast<int>(i)) == static_cast<int>(i) ? 1 : 0;
        }
        return count;
    }

    NavPath NavMesh::findPath(const glm::vec3& start, const glm::vec3& end,
                              const NavQueryOptions& options) const {
        NavPath path;
        const NavPoint from = findNearest(start, options.maxSnapDistance);
        const NavPoint to = findNearest(end, options.maxSnapDistance);
        if (!from.valid() || !to.valid()) {
            return path;
        }

        // A* over triangles. Each node remembers the point it was entered at (portal midpoint, link end or
        // the start), which gives a good distance estimate before string pulling.
        constexpr float kInf = std::numeric_limits<float>::infinity();
        const std::size_t n = m_triangles.size();
        std::vector<float> g(n, kInf);
        std::vector<glm::vec3> entry(n, glm::vec3(0.0f));
        std::vector<int> cameFrom(n, -1);
        std::vector<int> cameVia(n, 0); // >= 0: edge slot in the previous triangle; < 0: -(link + 1)
        std::vector<char> closed(n, 0);

        using Item = std::pair<float, int>; // (f, triangle); ties → lower triangle index
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
        const auto fromIndex = static_cast<std::size_t>(from.triangle);
        g[fromIndex] = 0.0f;
        entry[fromIndex] = from.position;
        open.push({glm::distance(from.position, to.position), from.triangle});

        int expanded = 0;
        bool reached = false;
        while (!open.empty()) {
            const int current = open.top().second;
            open.pop();
            const auto ci = static_cast<std::size_t>(current);
            if (closed[ci] != 0) {
                continue;
            }
            closed[ci] = 1;
            if (current == to.triangle) {
                reached = true;
                break;
            }
            if (++expanded > options.maxExpanded) {
                break;
            }
            auto relax = [&](int next, const glm::vec3& at, float stepCost, int via) {
                const auto ni = static_cast<std::size_t>(next);
                if (closed[ni] != 0) {
                    return;
                }
                const float cost = g[ci] + stepCost;
                if (cost < g[ni]) {
                    g[ni] = cost;
                    entry[ni] = at;
                    cameFrom[ni] = current;
                    cameVia[ni] = via;
                    const glm::vec3 target = next == to.triangle ? to.position : at;
                    const float h = glm::distance(target, to.position);
                    open.push({cost + h, next});
                }
            };
            const Triangle& tri = m_triangles[ci];
            for (int e = 0; e < 3; ++e) {
                const int next = tri.n[e];
                if (next < 0) {
                    continue;
                }
                const glm::vec3 mid = (m_vertices[static_cast<std::size_t>(tri.v[e])] +
                                       m_vertices[static_cast<std::size_t>(tri.v[(e + 1) % 3])]) *
                                      0.5f;
                relax(next, mid, glm::distance(entry[ci], mid), e);
            }
            for (int li : m_linksFrom[ci]) {
                const Link& link = m_links[static_cast<std::size_t>(li)];
                relax(link.toTriangle, link.to, glm::distance(entry[ci], link.from) + link.cost, -(li + 1));
            }
        }
        if (!reached) {
            return path;
        }

        // Corridor, start → goal
        std::vector<int> corridor;
        for (int t = to.triangle; t >= 0; t = cameFrom[static_cast<std::size_t>(t)]) {
            corridor.push_back(t);
        }
        std::reverse(corridor.begin(), corridor.end());

        // Portals per segment, split at off-mesh links
        path.points.push_back(from.position);
        path.links.push_back(-1);
        glm::vec3 segmentStart = from.position;
        std::vector<Portal> portals;
        for (std::size_t i = 1; i < corridor.size(); ++i) {
            const int prev = corridor[i - 1];
            const int via = cameVia[static_cast<std::size_t>(corridor[i])];
            if (via < 0) {
                const Link& link = m_links[static_cast<std::size_t>(-via - 1)];
                // Ends at link.from (already the last point when the link starts where we stand)
                stringPull(segmentStart, link.from, portals, path.points);
                path.links.resize(path.points.size(), -1);
                path.points.push_back(link.to);
                path.links.push_back(link.index);
                segmentStart = link.to;
                portals.clear();
                continue;
            }
            const Triangle& tri = m_triangles[static_cast<std::size_t>(prev)];
            const glm::vec3& a = m_vertices[static_cast<std::size_t>(tri.v[via])];
            const glm::vec3& b = m_vertices[static_cast<std::size_t>(tri.v[(via + 1) % 3])];
            const glm::vec3& behind = m_vertices[static_cast<std::size_t>(tri.v[(via + 2) % 3])];
            const glm::vec3 mid = (a + b) * 0.5f;
            if (cross2(behind, mid, a) > 0.0f) {
                portals.push_back({a, b});
            } else {
                portals.push_back({b, a});
            }
        }
        stringPull(segmentStart, to.position, portals, path.points);
        path.links.resize(path.points.size(), -1);
        if (path.points.size() == 1) { // Start and end are the same point
            path.points.push_back(to.position);
            path.links.push_back(-1);
        }
        if (options.shortcut) {
            shortcutPath(path);
        }
        return path;
    }

    void NavMesh::shortcutPath(NavPath& path) const {
        // Runs of points walked on the mesh, split at link hops (points[i] with links[i] >= 0)
        std::vector<glm::vec3> points;
        std::vector<int> links;
        std::size_t runStart = 0;
        while (runStart < path.points.size()) {
            std::size_t runEnd = runStart + 1; // Exclusive
            while (runEnd < path.points.size() && path.links[runEnd] < 0) {
                ++runEnd;
            }
            std::size_t i = runStart;
            points.push_back(path.points[i]);
            links.push_back(path.links[i]);
            while (i + 1 < runEnd) {
                // Furthest point still visible, scanning forwards (stops at the first blocked one)
                std::size_t j = i + 1;
                while (j + 1 < runEnd && !raycast(path.points[i], path.points[j + 1], 0.01f).hit) {
                    ++j;
                }
                points.push_back(path.points[j]);
                links.push_back(-1);
                i = j;
            }
            runStart = runEnd;
        }
        path.points = std::move(points);
        path.links = std::move(links);
    }

    NavRaycastHit NavMesh::raycast(const glm::vec3& start, const glm::vec3& end,
                                   float maxSnapDistance) const {
        NavRaycastHit result;
        result.position = end;
        const glm::vec3 d = end - start;
        const float len = std::sqrt(d.x * d.x + d.z * d.z);
        // Start in the triangle the line heads into (a start on a vertex or edge touches several)
        constexpr float kNudge = 1e-3f;
        const glm::vec3 probe = len > kNudge ? start + glm::vec3(d.x, 0.0f, d.z) * (kNudge / len) : start;
        const NavPoint at = findNearest(start, maxSnapDistance);
        const NavPoint from = probe == start ? at : findNearest(probe, maxSnapDistance + kNudge);
        if (!at.valid() || !from.valid()) {
            result.hit = true;
            result.fraction = 0.0f;
            result.position = start;
            return result;
        }
        if (len <= kNudge) {
            return result;
        }

        int current = from.triangle;
        for (int iteration = 0; iteration <= triangleCount(); ++iteration) {
            const Triangle& tri = m_triangles[static_cast<std::size_t>(current)];
            // Cyrus–Beck: walkable triangles are clockwise in (x, z), so inside is cross2 <= 0 for each edge
            float tExit = std::numeric_limits<float>::infinity();
            int exitEdge = -1;
            for (int e = 0; e < 3; ++e) {
                const glm::vec3& a = m_vertices[static_cast<std::size_t>(tri.v[e])];
                const glm::vec3& b = m_vertices[static_cast<std::size_t>(tri.v[(e + 1) % 3])];
                const float dn = cross2(glm::vec3(0.0f), b - a, d);
                if (dn <= 1e-12f) {
                    continue; // Parallel or entering
                }
                const float t = -cross2(a, b, start) / dn;
                constexpr float kTie = 1e-6f;
                // Leaving through a vertex: prefer the edge that has a neighbour
                if (t < tExit - kTie || (t <= tExit + kTie && tri.n[e] >= 0 && tri.n[exitEdge] < 0)) {
                    tExit = t;
                    exitEdge = e;
                }
            }
            if (exitEdge < 0 || tExit >= 1.0f) {
                return result; // End is inside this triangle
            }
            const int next = tri.n[exitEdge];
            if (next < 0) {
                result.hit = true;
                result.fraction = std::max(tExit, 0.0f);
                result.position = start + d * result.fraction;
                return result;
            }
            current = next;
        }
        result.hit = true; // Did not converge (degenerate input)
        result.fraction = 0.0f;
        result.position = start;
        return result;
    }

    bool advanceAlongPath(const NavPath& path, std::size_t& cursor, glm::vec3& position, float distance) {
        while (cursor < path.points.size()) {
            const glm::vec3 target = path.points[cursor];
            const float remaining = glm::distance(position, target);
            if (remaining > distance) {
                position += (target - position) * (distance / remaining);
                return false;
            }
            position = target;
            distance -= remaining;
            ++cursor;
        }
        return true;
    }

} // namespace mge
