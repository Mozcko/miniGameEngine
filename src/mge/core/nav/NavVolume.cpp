#include <mge/core/nav/NavVolume.h>

#include <mge/core/Log.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/nav/OpenList.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace mge {

    namespace {

        constexpr int kMostCells = 1024; // Along a side: three coordinates fit into 32 bits
        constexpr float kInfinity = std::numeric_limits<float>::infinity();
        // Paths keep so far from the sides of a cube, in cells: rounding never puts them into the next one
        constexpr float kMargin = 0.05f;

        std::uint32_t pack(const glm::ivec3& cell) {
            return static_cast<std::uint32_t>(cell.z) << 20 | static_cast<std::uint32_t>(cell.y) << 10 |
                   static_cast<std::uint32_t>(cell.x);
        }
        glm::ivec3 unpack(std::uint32_t cube) {
            return {static_cast<int>(cube & 1023u), static_cast<int>(cube >> 10 & 1023u),
                    static_cast<int>(cube >> 20)};
        }

        // Cubes, numbered in the order in which they were added. A hash table with open addressing: a search
        // asks for far more cubes than it keeps
        class CubeSet {
        public:
            CubeSet() : m_table(1024, 0) {}

            std::uint32_t add(std::uint32_t cube) {
                std::size_t at = slot(cube);
                while (m_table[at] != 0) {
                    if ((*m_cubes)[m_table[at] - 1] == cube) return m_table[at] - 1;
                    at = (at + 1) & (m_table.size() - 1);
                }
                m_cubes->push_back(cube);
                m_table[at] = size();
                if (2 * m_cubes->size() > m_table.size()) grow();
                return size() - 1;
            }
            std::uint32_t cube(std::uint32_t number) { return (*m_cubes)[number]; }
            std::uint32_t size() { return static_cast<std::uint32_t>(m_cubes->size()); }

        private:
            std::size_t slot(std::uint32_t cube) const {
                const std::uint32_t mixed = cube * 0x9e3779b1u; // Its upper bits are the mixed ones
                return (mixed ^ mixed >> 15) & (m_table.size() - 1);
            }
            void grow() {
                m_table.assign(4 * m_table.size(), 0);
                for (std::uint32_t number = 0; number < size(); number++) {
                    std::size_t at = slot(cube(number));
                    while (m_table[at] != 0) at = (at + 1) & (m_table.size() - 1);
                    m_table[at] = number + 1;
                }
            }

            ScratchVector<std::uint32_t> m_cubes;
            std::vector<std::uint32_t> m_table; // Number + 1, 0 when empty
        };

        // Whether a triangle touches a box: no axis separates them (Akenine-Möller)
        bool touches(const glm::vec3& centre, const glm::vec3& half, glm::vec3 a, glm::vec3 b, glm::vec3 c) {
            a -= centre;
            b -= centre;
            c -= centre;
            const auto apart = [&](const glm::vec3& axis) {
                const float pa = glm::dot(a, axis);
                const float pb = glm::dot(b, axis);
                const float pc = glm::dot(c, axis);
                const float reach = glm::dot(half, glm::abs(axis));
                return std::min({pa, pb, pc}) > reach || std::max({pa, pb, pc}) < -reach;
            };
            const glm::vec3 edges[3] = {b - a, c - b, a - c};
            for (int i = 0; i < 3; i++) {
                glm::vec3 axis(0.0f);
                axis[i] = 1.0f;
                if (apart(axis)) return false;
                for (const glm::vec3& edge : edges) {
                    if (apart(glm::cross(axis, edge))) return false;
                }
            }
            return !apart(glm::cross(edges[0], edges[1]));
        }

        // Calls visit(cell, size) for each free cube beside a cube, through each of its faces. levelAt(cell)
        // as in NavVolume.
        template <typename LevelAt, typename Visit>
        void forNeighbours(const glm::ivec3& cube, int size, const LevelAt& levelAt, const Visit& visit) {
            for (int axis = 0; axis < 3; axis++) {
                const int u = (axis + 1) % 3;
                const int v = (axis + 2) % 3;
                for (const int side : {-1, size}) {
                    for (int j = 0; j < size;) {
                        int skipped = size; // Rows without anything new
                        for (int i = 0; i < size;) {
                            glm::ivec3 cell = cube;
                            cell[axis] += side;
                            cell[u] += i;
                            cell[v] += j;
                            const int level = levelAt(cell);
                            const int width = level > 0 ? 1 << (level - 1) : 1;
                            // Cubes lie on multiples of their size, so a smaller one starts beside this one
                            if (level > 0 && (width >= size || cell[v] % width == 0)) {
                                visit(cell - cell % width, width, axis);
                            }
                            skipped = std::min(skipped, width - (width >= size ? 0 : cell[v] % width));
                            i += width;
                        }
                        j += skipped;
                    }
                }
            }
        }

    } // namespace

    NavVolume::NavVolume(glm::ivec3 size, const SolidCell& isSolid, const NavVolumeSettings& settings,
                         JobSystem* jobs) {
        create(size, settings);
        if (m_bricks.empty() || !isSolid) return;
        parallelFor(jobs, static_cast<std::size_t>(m_size.z), 1, [&](std::size_t first, std::size_t last) {
            for (int z = static_cast<int>(first); z < static_cast<int>(last); z++) {
                for (int y = 0; y < m_size.y; y++) {
                    std::uint64_t* const row = m_solid.data() + rowOf(y, z);
                    for (int x = 0; x < m_size.x; x++) {
                        if (isSolid({x, y, z})) row[x >> 6] |= std::uint64_t{1} << (x & 63);
                    }
                }
            }
        });
        update(jobs);
    }

    NavVolume NavVolume::fromTriangles(glm::ivec3 size, const std::vector<glm::vec3>& positions,
                                       const std::vector<std::uint32_t>& indices,
                                       const NavVolumeSettings& settings, JobSystem* jobs) {
        NavVolume volume;
        volume.create(size, settings);
        if (volume.m_bricks.empty()) return volume;
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
            if (std::max({indices[i], indices[i + 1], indices[i + 2]}) >= positions.size()) continue;
            const glm::vec3 a = volume.toCells(positions[indices[i]]);
            const glm::vec3 b = volume.toCells(positions[indices[i + 1]]);
            const glm::vec3 c = volume.toCells(positions[indices[i + 2]]);
            const glm::vec3 low = glm::floor(glm::min(a, glm::min(b, c)));
            const glm::vec3 high = glm::floor(glm::max(a, glm::max(b, c)));
            const glm::vec3 end(volume.m_size - 1);
            if (glm::any(glm::greaterThan(low, end)) ||
                !glm::all(glm::greaterThanEqual(high, glm::vec3(0.0f)))) {
                continue;
            }
            const glm::ivec3 first(glm::max(low, glm::vec3(0.0f)));
            const glm::ivec3 last(glm::min(high, end));
            for (int z = first.z; z <= last.z; z++) {
                for (int y = first.y; y <= last.y; y++) {
                    for (int x = first.x; x <= last.x; x++) {
                        const glm::vec3 centre = glm::vec3(x, y, z) + 0.5f;
                        if (!touches(centre, glm::vec3(0.5f), a, b, c)) continue;
                        volume.m_solid[volume.rowOf(y, z) + static_cast<std::size_t>(x >> 6)] |=
                            std::uint64_t{1} << (x & 63);
                    }
                }
            }
        }
        volume.update(jobs);
        return volume;
    }

    void NavVolume::create(glm::ivec3 size, const NavVolumeSettings& settings) {
        if (glm::any(glm::lessThanEqual(size, glm::ivec3(0))) ||
            glm::any(glm::greaterThan(size, glm::ivec3(kMostCells))) || !(settings.cellSize > 0.0f)) {
            MGE_LOG_ERROR("Nav", "NavVolume: ", size.x, " x ", size.y, " x ", size.z, " cells of size ",
                          settings.cellSize, " (1 to ", kMostCells, " along each side)");
            return;
        }
        m_size = size;
        m_settings = settings;
        m_rowWords = static_cast<std::size_t>((size.x + 63) / 64);
        m_solid.assign(rowOf(0, size.z), 0);
        m_brickCount = (size + kBrick - 1) / kBrick;
        m_bricks.resize(static_cast<std::size_t>(m_brickCount.x) * static_cast<std::size_t>(m_brickCount.y) *
                        static_cast<std::size_t>(m_brickCount.z));
        m_changed.resize(m_bricks.size());
        std::iota(m_changed.begin(), m_changed.end(), 0u);

        // Two cells are one cell closer to each other than their positions
        const float radius = std::max(settings.agentRadius, 0.0f) / settings.cellSize;
        constexpr int kMostReach = (64 - kBrick) / 2; // A row of a brick and what reaches it are one number
        if (radius > static_cast<float>(kMostReach)) {
            MGE_LOG_WARN("Nav", "NavVolume: the agent is wider than ", 2 * kMostReach,
                         " cells, use larger ones");
        }
        m_reach.cells = std::min(static_cast<int>(std::ceil(radius)), kMostReach);
        const int across = 2 * m_reach.cells + 1;
        for (int i = 0; i < across * across; i++) {
            const auto gap = [&](int cells) { return static_cast<float>(std::max(std::abs(cells) - 1, 0)); };
            const glm::vec2 beside(gap(i % across - m_reach.cells), gap(i / across - m_reach.cells));
            int along = i == across * across / 2 ? 0 : -1; // Always the cell itself
            for (int x = 0; x <= m_reach.cells; x++) {
                if (glm::length(glm::vec3(gap(x), beside.x, beside.y)) < radius) along = x;
            }
            m_reach.along.push_back(along);
        }
    }

    void NavVolume::buildBricks(const std::vector<std::uint32_t>& bricks, JobSystem* jobs) {
        parallelFor(jobs, bricks.size(), 16, [&](std::size_t first, std::size_t last) {
            for (std::size_t i = first; i < last; i++) buildBrick(bricks[i]);
        });
    }

    void NavVolume::buildBrick(std::uint32_t index) {
        const int at = static_cast<int>(index);
        const glm::ivec3 first =
            kBrick * glm::ivec3(at % m_brickCount.x, at / m_brickCount.x % m_brickCount.y,
                                at / (m_brickCount.x * m_brickCount.y));
        const int reach = m_reach.cells;
        const int across = 2 * reach + 1;
        constexpr std::uint32_t kAll = (1u << kBrick) - 1u;

        // Rows of cells along x, a bit for each one
        std::array<std::array<std::uint32_t, kBrick>, kBrick> blocked{};
        const int beyond = std::max(first.x + kBrick - m_size.x, 0);
        const std::uint32_t outside = kAll & ~(kAll >> beyond);
        for (int z = 0; z < kBrick; z++) {
            for (int y = 0; y < kBrick; y++) {
                const bool isInside = first.y + y < m_size.y && first.z + z < m_size.z;
                blocked[static_cast<std::size_t>(z)][static_cast<std::size_t>(y)] = isInside ? outside : kAll;
            }
        }
        // Each row of solid cells around the brick, on the rows that it reaches
        for (int z = std::max(first.z - reach, 0); z < std::min(first.z + kBrick + reach, m_size.z); z++) {
            for (int y = std::max(first.y - reach, 0); y < std::min(first.y + kBrick + reach, m_size.y);
                 y++) {
                const std::uint64_t* const row = m_solid.data() + rowOf(y, z);
                std::uint64_t solid = 0; // From first.x - reach on
                const int word = first.x >> 6;
                const int shift = (first.x & 63) - reach; // Bricks start at a multiple of 16
                const auto wordAt = [&](int i) {
                    return i >= 0 && i < static_cast<int>(m_rowWords) ? row[i] : std::uint64_t{0};
                };
                if (shift >= 0) {
                    solid = wordAt(word) >> shift | (shift > 0 ? wordAt(word + 1) << (64 - shift) : 0);
                } else {
                    solid = wordAt(word) << -shift | wordAt(word - 1) >> (64 + shift);
                }
                if (kBrick + 2 * reach < 64) solid &= (std::uint64_t{1} << (kBrick + 2 * reach)) - 1;
                if (solid == 0) continue;
                for (int dz = -reach; dz <= reach; dz++) {
                    const int toZ = z + dz - first.z;
                    if (toZ < 0 || toZ >= kBrick) continue;
                    for (int dy = -reach; dy <= reach; dy++) {
                        const int toY = y + dy - first.y;
                        const int along =
                            m_reach.along[static_cast<std::size_t>((dz + reach) * across + dy + reach)];
                        if (toY < 0 || toY >= kBrick || along < 0) continue;
                        std::uint64_t wide = solid;
                        for (int i = 0; i < along; i++) wide |= wide << 1 | wide >> 1;
                        blocked[static_cast<std::size_t>(toZ)][static_cast<std::size_t>(toY)] |=
                            static_cast<std::uint32_t>(wide >> reach) & kAll;
                    }
                }
            }
        }

        std::array<std::uint8_t, kBrick * kBrick * kBrick> levels{};
        const auto level = [&](int x, int y, int z) -> std::uint8_t& {
            return levels[static_cast<std::size_t>((z * kBrick + y) * kBrick + x)];
        };
        for (int z = 0; z < kBrick; z++) {
            for (int y = 0; y < kBrick; y++) {
                const std::uint32_t row = blocked[static_cast<std::size_t>(z)][static_cast<std::size_t>(y)];
                for (int x = 0; x < kBrick; x++) level(x, y, z) = (row >> x & 1u) != 0 ? 0 : 1;
            }
        }
        // Eight free cubes that fill one of twice the size become one
        for (std::uint8_t size = 1; size < kLevels; size++) {
            const int half = 1 << (size - 1);
            const int whole = 2 * half;
            for (int z = 0; z < kBrick; z += whole) {
                for (int y = 0; y < kBrick; y += whole) {
                    for (int x = 0; x < kBrick; x += whole) {
                        bool all = true;
                        for (int i = 0; i < 8 && all; i++) {
                            all = level(x + (i & 1) * half, y + (i >> 1 & 1) * half, z + (i >> 2) * half) ==
                                  size;
                        }
                        if (!all) continue;
                        for (int k = z; k < z + whole; k++) {
                            for (int j = y; j < y + whole; j++) {
                                std::fill_n(&level(x, j, k), whole, static_cast<std::uint8_t>(size + 1));
                            }
                        }
                    }
                }
            }
        }

        Brick& brick = m_bricks[index];
        brick.same = levels[0];
        if (std::all_of(levels.begin(), levels.end(), [&](std::uint8_t l) { return l == levels[0]; })) {
            brick.levels = {};
        } else {
            brick.levels.assign(levels.begin(), levels.end());
        }
    }

    glm::ivec3 NavVolume::cellAt(const glm::vec3& point) const {
        // Anything outside is as good as the first cell outside
        return glm::ivec3(glm::clamp(glm::floor(toCells(point)), glm::vec3(-1.0f), glm::vec3(m_size)));
    }

    bool NavVolume::isSolid(const glm::ivec3& cell) const {
        if (!inside(cell)) return true;
        const std::uint64_t word = m_solid[rowOf(cell.y, cell.z) + static_cast<std::size_t>(cell.x >> 6)];
        return (word >> (cell.x & 63) & 1u) != 0;
    }

    void NavVolume::setSolid(const glm::ivec3& cell, bool solid) {
        if (!inside(cell) || isSolid(cell) == solid) return;
        m_solid[rowOf(cell.y, cell.z) + static_cast<std::size_t>(cell.x >> 6)] ^= std::uint64_t{1}
                                                                                  << (cell.x & 63);
        const glm::ivec3 first = glm::max(cell - m_reach.cells, 0) / kBrick;
        const glm::ivec3 last = glm::min(cell + m_reach.cells, m_size - 1) / kBrick;
        for (int z = first.z; z <= last.z; z++) {
            for (int y = first.y; y <= last.y; y++) {
                for (int x = first.x; x <= last.x; x++)
                    m_changed.push_back(brickOf(glm::ivec3(x, y, z) * kBrick));
            }
        }
    }

    void NavVolume::update(JobSystem* jobs) {
        std::sort(m_changed.begin(), m_changed.end());
        m_changed.erase(std::unique(m_changed.begin(), m_changed.end()), m_changed.end());
        buildBricks(m_changed, jobs);
        m_changed.clear();
    }

    std::size_t NavVolume::memoryBytes() const {
        std::size_t bytes = m_solid.capacity() * sizeof(std::uint64_t) + m_bricks.capacity() * sizeof(Brick);
        for (const Brick& brick : m_bricks) bytes += brick.levels.capacity();
        return bytes;
    }

    bool NavVolume::nearestFree(glm::vec3& point, float maxDistance) const {
        const auto inCell = [&](const glm::ivec3& cell) {
            return glm::clamp(point, glm::vec3(cell) + kMargin, glm::vec3(cell) + 1.0f - kMargin);
        };
        const glm::ivec3 at(glm::clamp(glm::floor(point), glm::vec3(-1.0f), glm::vec3(m_size)));
        if (levelAt(at) > 0) return true;
        if (!(maxDistance > 0.0f)) return false;
        const glm::vec3 end(m_size - 1);
        const glm::ivec3 first(glm::clamp(glm::floor(point - maxDistance), glm::vec3(0.0f), end));
        const glm::ivec3 last(glm::clamp(glm::floor(point + maxDistance), glm::vec3(0.0f), end));
        float best = maxDistance;
        glm::vec3 found = point;
        bool any = false;
        for (int z = first.z; z <= last.z; z++) {
            for (int y = first.y; y <= last.y; y++) {
                for (int x = first.x; x <= last.x; x++) {
                    const glm::vec3 place = inCell({x, y, z});
                    const float distance = glm::distance(place, point);
                    if (distance > best || (any && distance == best) || levelAt({x, y, z}) == 0) continue;
                    best = distance;
                    found = place;
                    any = true;
                }
            }
        }
        point = found;
        return any;
    }

    float NavVolume::fly(const glm::vec3& from, const glm::vec3& to) const {
        glm::ivec3 cell(glm::clamp(glm::floor(from), glm::vec3(-1.0f), glm::vec3(m_size)));
        if (levelAt(cell) == 0) return 0.0f;
        const glm::vec3 way = to - from;
        glm::ivec3 step(0);
        glm::vec3 next(kInfinity); // Where the line gets to the next cell along each axis, 0–1
        glm::vec3 perCell(kInfinity);
        for (int i = 0; i < 3; i++) {
            if (way[i] == 0.0f) continue;
            step[i] = way[i] > 0.0f ? 1 : -1;
            perCell[i] = 1.0f / std::abs(way[i]);
            const float side = static_cast<float>(cell[i] + (step[i] > 0 ? 1 : 0));
            next[i] = (side - from[i]) / way[i];
        }
        for (;;) {
            const float at = std::min({next.x, next.y, next.z});
            if (!(at < 1.0f)) return 1.0f;
            // Along an edge or through a corner, all cells around it count
            constexpr float kSame = 1e-6f;
            int through = 0;
            for (int i = 0; i < 3; i++) through |= next[i] <= at + kSame ? 1 << i : 0;
            for (int some = 1; some < 8; some++) {
                if ((some & through) != some) continue;
                const glm::ivec3 there = cell + step * glm::ivec3(some & 1, some >> 1 & 1, some >> 2);
                if (levelAt(there) == 0) return std::max(at, 0.0f);
            }
            for (int i = 0; i < 3; i++) {
                if ((through >> i & 1) == 0) continue;
                cell[i] += step[i];
                next[i] += perCell[i];
            }
        }
    }

    NavRaycastHit NavVolume::raycast(const glm::vec3& start, const glm::vec3& end) const {
        const float fraction = m_bricks.empty() ? 0.0f : fly(toCells(start), toCells(end));
        return {fraction < 1.0f, fraction, glm::mix(start, end, fraction)};
    }

    // Whether a cube is connected to less than so many others
    bool NavVolume::isEnclosed(const glm::ivec3& cube, std::size_t limit) const {
        CubeSet seen;
        seen.add(pack(cube));
        const auto levels = [this](const glm::ivec3& cell) { return levelAt(cell); };
        for (std::uint32_t i = 0; i < seen.size(); i++) {
            if (seen.size() >= limit) return false;
            const glm::ivec3 at = unpack(seen.cube(i));
            forNeighbours(at, 1 << (levelAt(at) - 1), levels,
                          [&](const glm::ivec3& next, int, int) { seen.add(pack(next)); });
        }
        return true;
    }

    // A* from cube to cube. The way enters each one at the place of its side that is best for going on to the
    // end
    std::vector<glm::vec3> NavVolume::search(const glm::vec3& from, const glm::vec3& to,
                                             int maxExpanded) const {
        // Counting what is left for a bit more than it is saves looking at most of the cubes beside the way,
        // and is hardly noticed once the way is pulled tight
        constexpr float kEager = 1.1f;
        struct Node {
            glm::vec3 entry{0.0f};
            float best = kInfinity; // As in the grid searches: -infinity once expanded
            std::uint32_t before = 0;
        };
        const auto cubeOf = [&](const glm::vec3& point) {
            const glm::ivec3 cell(glm::floor(point));
            return cell - cell % (1 << (levelAt(cell) - 1));
        };
        const glm::ivec3 first = cubeOf(from);
        const glm::ivec3 last = cubeOf(to);
        CubeSet cubes;
        ScratchVector<Node> scratch;
        std::vector<Node>& nodes = *scratch; // By their number in the set
        const std::uint32_t start = cubes.add(pack(first));
        const std::uint32_t goal = cubes.add(pack(last));
        nodes.resize(2);
        nodes[start] = {from, 0.0f, start};
        nav_detail::OpenList open;
        const float whole = kEager * glm::distance(from, to);
        open.reset(whole, 30);
        open.push(whole, whole, start);
        const auto levels = [this](const glm::ivec3& cell) { return levelAt(cell); };
        const auto isCurrent = [&](float f, float h, std::uint32_t i) { return nodes[i].best + h == f; };

        int expanded = 0;
        int nextCheck = 1024;
        std::uint32_t current = 0;
        while (open.pop(current, isCurrent)) {
            const glm::vec3 entry = nodes[current].entry;
            const float g = nodes[current].best;
            if (g == -kInfinity) continue;
            nodes[current].best = -kInfinity;
            if (current == goal) {
                std::vector<glm::vec3> points{to};
                for (std::uint32_t at = goal; at != start; at = nodes[at].before) {
                    points.push_back(nodes[at].entry);
                }
                points.push_back(from);
                std::reverse(points.begin(), points.end());
                return points;
            }
            if (++expanded > maxExpanded) return {};
            if (expanded == nextCheck) { // A long search: maybe there is no way, and the end is shut in
                if (isEnclosed(last, static_cast<std::size_t>(nextCheck))) return {};
                nextCheck *= 2;
            }

            const glm::ivec3 cube = unpack(cubes.cube(current));
            const int size = 1 << (levelAt(cube) - 1);
            forNeighbours(cube, size, levels, [&](const glm::ivec3& next, int width, int axis) {
                const std::uint32_t number = cubes.add(pack(next));
                if (number == nodes.size()) nodes.emplace_back();
                Node& other = nodes[number];
                if (other.best == -kInfinity) return;
                // Straight to the end, or as if the side were a mirror, kept inside the opening
                const float side = static_cast<float>(next[axis] > cube[axis] ? next[axis] : cube[axis]);
                const float before = std::abs(side - entry[axis]);
                const float after = std::abs(to[axis] - side);
                const float part = before + after > 0.0f ? before / (before + after) : 0.0f;
                const glm::vec3 low(glm::max(cube, next));
                const glm::vec3 high(glm::min(cube + size, next + width));
                glm::vec3 at = glm::clamp(glm::mix(entry, to, part), low + kMargin, high - kMargin);
                at[axis] = side;
                const float cost = g + glm::distance(entry, at);
                if (!(cost < other.best)) return;
                other = {at, cost, current};
                const float left = kEager * glm::distance(at, to);
                open.push(cost + left, left, number);
            });
        }
        return {};
    }

    // Leaves out what can be flown past
    void NavVolume::pullTight(std::vector<glm::vec3>& points) const {
        std::size_t kept = 1;
        for (std::size_t i = 0; i + 1 < points.size(); kept++) {
            std::size_t next = i + 1;
            while (next + 1 < points.size() && canFly(points[i], points[next + 1])) next++;
            points[kept] = points[next];
            i = next;
        }
        points.resize(kept);
    }

    NavPath NavVolume::findPath(const glm::vec3& start, const glm::vec3& end,
                                const NavQueryOptions& options) const {
        NavPath path;
        if (m_bricks.empty()) return path;
        glm::vec3 from = toCells(start);
        glm::vec3 to = toCells(end);
        const float snap = options.maxSnapDistance / m_settings.cellSize;
        if (!nearestFree(from, snap) || !nearestFree(to, snap)) return path;
        std::vector<glm::vec3> points =
            canFly(from, to) ? std::vector<glm::vec3>{from, to} : search(from, to, options.maxExpanded);
        if (points.empty()) return path;
        if (options.shortcut) pullTight(points);
        for (const glm::vec3& point : points) {
            path.points.push_back(m_settings.origin + point * m_settings.cellSize);
        }
        path.links.assign(path.points.size(), -1);
        return path;
    }

} // namespace mge
