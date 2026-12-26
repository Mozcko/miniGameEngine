#include <mge/procgen/Heightfield.h>

#include <mge/procgen/Noise.h>

#include <mge/core/Jobs.h>
#include <mge/core/Log.h>
#include <mge/core/ScratchVector.h>
#include <mge/procgen/Image.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace mge {

    namespace {
        constexpr std::size_t kRowsPerJob = 16;

        // 1 in the middle, 0 at the rim, flat at both
        float brush(float distance, float radius) {
            const float t = std::clamp(1.0f - distance / radius, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }
    } // namespace

    void GridRect::merge(const GridRect& other) {
        if (other.empty()) return;
        if (empty()) {
            *this = other;
            return;
        }
        min = glm::min(min, other.min);
        max = glm::max(max, other.max);
    }

    void GridChanges::add(const GridRect& rect) {
        ++m_revision;
        if (m_recent.empty()) m_recent.resize(kRemembered);
        m_recent[m_revision % kRemembered] = rect;
    }

    GridRect GridChanges::since(std::uint64_t revision, const glm::ivec2& size) const {
        if (revision >= m_revision) return {};
        if (m_revision - revision > kRemembered) return {glm::ivec2(0), size};
        GridRect all;
        for (std::uint64_t r = revision + 1; r <= m_revision; ++r) all.merge(m_recent[r % kRemembered]);
        return all.clipped(size);
    }

    Heightfield::Heightfield(const glm::ivec2& samples, float spacing, const glm::vec3& origin)
        : m_size(glm::clamp(samples, glm::ivec2(2), glm::ivec2(32769))), m_spacing(spacing),
          m_origin(origin) {
        if (!(m_spacing > 0.0f)) {
            MGE_LOG_ERROR("Procgen", "The samples of a heightfield need a distance over 0, not ", spacing);
            m_spacing = 1.0f;
        }
        m_heights.assign(std::size_t(m_size.x) * std::size_t(m_size.y), 0.0f);
        glm::ivec2 blocks = (cells() + kBlock - 1) / kBlock;
        while (true) {
            m_levels.push_back({blocks, std::vector<Range>(std::size_t(blocks.x) * std::size_t(blocks.y))});
            if (blocks.x == 1 && blocks.y == 1) break;
            blocks = (blocks + 1) / 2;
        }
        m_changes.add({glm::ivec2(0), m_size});
    }

    Heightfield Heightfield::fromImage(const Image& image, float minHeight, float maxHeight, float spacing,
                                       const glm::vec3& origin) {
        if (image.width() < 2 || image.height() < 2) {
            MGE_LOG_ERROR("Procgen", "A heightfield needs a picture of 2 × 2 pixels or more");
            return {};
        }
        Heightfield field(glm::ivec2(image.width(), image.height()), spacing, origin);
        for (std::size_t i = 0; i < field.m_heights.size(); ++i)
            field.m_heights[i] = minHeight + (maxHeight - minHeight) * float(image.pixels()[i * 4]) / 255.0f;
        field.changed({glm::ivec2(0), field.m_size});
        return field;
    }

    Aabb Heightfield::bounds() const {
        if (empty()) return {};
        const Range all = m_levels.back().blocks.front();
        const glm::vec2 far2 = extent();
        return Aabb(m_origin + glm::vec3(0.0f, all.min, 0.0f), m_origin + glm::vec3(far2.x, all.max, far2.y));
    }

    // Keeps the ranges of the blocks that these samples touch, and tells the others
    void Heightfield::changed(const GridRect& samples) {
        const GridRect rect = samples.clipped(m_size);
        if (rect.empty()) return;
        // A sample belongs to the cells at both sides of it
        GridRect blocks{glm::max(rect.min - 1, glm::ivec2(0)) / kBlock,
                        glm::min(rect.max - 1, cells() - 1) / kBlock + 1};
        for (int z = blocks.min.y; z < blocks.max.y; ++z) {
            for (int x = blocks.min.x; x < blocks.max.x; ++x) {
                const glm::ivec2 first = glm::ivec2(x, z) * kBlock;
                const glm::ivec2 last = glm::min(first + kBlock, cells());
                Range range{at(first.x, first.y), at(first.x, first.y)};
                for (int j = first.y; j <= last.y; ++j) {
                    const float* row = &m_heights[index(0, j)];
                    for (int i = first.x; i <= last.x; ++i) {
                        range.min = std::min(range.min, row[i]);
                        range.max = std::max(range.max, row[i]);
                    }
                }
                m_levels[0].blocks[std::size_t(z * m_levels[0].size.x + x)] = range;
            }
        }
        for (std::size_t level = 1; level < m_levels.size(); ++level) {
            const Level& finer = m_levels[level - 1];
            Level& coarser = m_levels[level];
            blocks = {blocks.min / 2, (blocks.max - 1) / 2 + 1};
            for (int z = blocks.min.y; z < blocks.max.y; ++z) {
                for (int x = blocks.min.x; x < blocks.max.x; ++x) {
                    Range range = finer.blocks[std::size_t(z * 2 * finer.size.x + x * 2)];
                    for (int j = z * 2; j < std::min(z * 2 + 2, finer.size.y); ++j) {
                        for (int i = x * 2; i < std::min(x * 2 + 2, finer.size.x); ++i) {
                            const Range& part = finer.blocks[std::size_t(j * finer.size.x + i)];
                            range.min = std::min(range.min, part.min);
                            range.max = std::max(range.max, part.max);
                        }
                    }
                    coarser.blocks[std::size_t(z * coarser.size.x + x)] = range;
                }
            }
        }
        m_changes.add(rect);
    }

    void Heightfield::set(int x, int z, float height) {
        if (x < 0 || z < 0 || x >= m_size.x || z >= m_size.y) return;
        m_heights[index(x, z)] = height;
        changed({{x, z}, {x + 1, z + 1}});
    }

    bool Heightfield::assign(std::vector<float> heights) {
        if (heights.size() != m_heights.size()) return false;
        m_heights = std::move(heights);
        changed({glm::ivec2(0), m_size});
        return true;
    }

    void Heightfield::generate(const std::function<float(float, float)>& height, JobSystem* jobs) {
        generateRows(
            [&](const float* x, float z, float* out, std::size_t count) {
                for (std::size_t i = 0; i < count; ++i) out[i] = height(x[i], z);
            },
            jobs);
    }

    void Heightfield::generateRows(const std::function<void(const float*, float, float*, std::size_t)>& row,
                                   JobSystem* jobs) {
        if (empty()) return;
        std::vector<float> xs(std::size_t(m_size.x));
        for (std::size_t i = 0; i < xs.size(); ++i) xs[i] = m_origin.x + float(i) * m_spacing;
        parallelFor(jobs, std::size_t(m_size.y), kRowsPerJob, [&](std::size_t first, std::size_t last) {
            for (std::size_t z = first; z < last; ++z)
                row(xs.data(), m_origin.z + float(z) * m_spacing, &m_heights[index(0, int(z))], xs.size());
        });
        changed({glm::ivec2(0), m_size});
    }

    GridRect Heightfield::samplesAround(const glm::vec2& center, float radius) const {
        const glm::vec2 local = (center - glm::vec2(m_origin.x, m_origin.z)) / m_spacing;
        const glm::vec2 reach(std::max(radius, 0.0f) / m_spacing);
        // Clamped as floats: far away, they don't fit an int
        const glm::vec2 most(m_size);
        return {glm::ivec2(glm::clamp(glm::ceil(local - reach), glm::vec2(0.0f), most)),
                glm::ivec2(glm::clamp(glm::floor(local + reach) + 1.0f, glm::vec2(0.0f), most))};
    }

    void Heightfield::edit(const GridRect& rect, const std::function<float(int, int, float)>& change) {
        const GridRect inside = rect.clipped(m_size);
        for (int z = inside.min.y; z < inside.max.y; ++z)
            for (int x = inside.min.x; x < inside.max.x; ++x) {
                float& height = m_heights[index(x, z)];
                height = change(x, z, height);
            }
        changed(inside);
    }

    void Heightfield::addNoise(const HeightNoise& noise, JobSystem* jobs) {
        if (empty() || !(noise.size > 0.0f)) return;
        const Noise source(noise.seed);
        FractalSettings hills;
        hills.octaves = glm::clamp(noise.octaves, 1, 16);
        hills.frequency = 1.0f / noise.size;
        FractalSettings bends;
        bends.octaves = 3;
        bends.frequency = 1.6f / noise.size;
        const auto simplex = NoiseType::Simplex;
        const std::vector<float> before = m_heights;
        const auto row = [&](const float* x, float z, float* out, std::size_t count) {
            std::vector<float> xs(x, x + count), zs(count, z);
            if (noise.bend != 0.0f) {
                std::vector<float> bendX(count), bendZ(count);
                source.fbmBatch(simplex, xs.data(), zs.data(), bendX.data(), count, bends);
                source.fbmBatch(simplex, zs.data(), xs.data(), bendZ.data(), count, bends);
                for (std::size_t i = 0; i < count; ++i) {
                    xs[i] += noise.bend * bendX[i];
                    zs[i] += noise.bend * bendZ[i];
                }
            }
            if (noise.ridged)
                source.ridgedBatch(simplex, xs.data(), zs.data(), out, count, hills);
            else
                source.fbmBatch(simplex, xs.data(), zs.data(), out, count, hills);
            const float* old = &before[std::size_t(std::lround((z - m_origin.z) / m_spacing)) * count];
            for (std::size_t i = 0; i < count; ++i) {
                if (noise.ridged) out[i] = std::pow(std::max(out[i], 0.0f), noise.sharpness);
                out[i] = old[i] + out[i] * noise.height;
            }
        };
        generateRows(row, jobs);
    }

    void Heightfield::raise(const glm::vec2& center, float radius, float amount) {
        edit(samplesAround(center, radius), [&](int x, int z, float height) {
            const glm::vec2 p = glm::vec2(m_origin.x, m_origin.z) + glm::vec2(x, z) * m_spacing;
            return height + amount * brush(glm::length(p - center), radius);
        });
    }

    void Heightfield::flatten(const glm::vec2& center, float radius, float height, float strength) {
        const float target = height - m_origin.y;
        edit(samplesAround(center, radius), [&](int x, int z, float now) {
            const glm::vec2 p = glm::vec2(m_origin.x, m_origin.z) + glm::vec2(x, z) * m_spacing;
            // Flat up to half of the radius
            const float amount = std::min(brush(glm::length(p - center), radius) * 2.0f, 1.0f);
            return now + (target - now) * amount * std::clamp(strength, 0.0f, 1.0f);
        });
    }

    void Heightfield::smooth(const glm::vec2& center, float radius, float strength) {
        const GridRect rect = samplesAround(center, radius);
        if (rect.empty()) return;
        // From a copy, with a border around it
        const GridRect source = GridRect{rect.min - 1, rect.max + 1}.clipped(m_size);
        const int width = source.size().x;
        ScratchVector<float> before;
        for (int z = source.min.y; z < source.max.y; ++z) {
            const float* row = &m_heights[index(0, z)];
            before->insert(before->end(), row + source.min.x, row + source.max.x);
        }
        const auto old = [&](int x, int z) {
            x = std::clamp(x, 0, m_size.x - 1) - source.min.x;
            z = std::clamp(z, 0, m_size.y - 1) - source.min.y;
            return (*before)[std::size_t(z * width + x)];
        };
        edit(rect, [&](int x, int z, float now) {
            const glm::vec2 p = glm::vec2(m_origin.x, m_origin.z) + glm::vec2(x, z) * m_spacing;
            const float sides = old(x - 1, z) + old(x + 1, z) + old(x, z - 1) + old(x, z + 1);
            const float diagonal =
                old(x - 1, z - 1) + old(x + 1, z - 1) + old(x - 1, z + 1) + old(x + 1, z + 1);
            const float mean = (now * 4.0f + sides * 2.0f + diagonal) / 16.0f;
            return now +
                   (mean - now) * std::clamp(strength, 0.0f, 1.0f) * brush(glm::length(p - center), radius);
        });
    }

    void Heightfield::smooth(int passes) {
        if (empty() || passes <= 0) return;
        std::vector<float> between(m_heights.size());
        for (int pass = 0; pass < passes; ++pass) {
            for (int z = 0; z < m_size.y; ++z)
                for (int x = 0; x < m_size.x; ++x)
                    between[index(x, z)] =
                        (at(std::max(x - 1, 0), z) + at(x, z) * 2.0f + at(std::min(x + 1, m_size.x - 1), z)) *
                        0.25f;
            for (int z = 0; z < m_size.y; ++z)
                for (int x = 0; x < m_size.x; ++x)
                    m_heights[index(x, z)] =
                        (between[index(x, std::max(z - 1, 0))] + between[index(x, z)] * 2.0f +
                         between[index(x, std::min(z + 1, m_size.y - 1))]) *
                        0.25f;
        }
        changed({glm::ivec2(0), m_size});
    }

    bool Heightfield::contains(float x, float z) const {
        const glm::vec2 local(x - m_origin.x, z - m_origin.z);
        const glm::vec2 end = extent();
        return !empty() && local.x >= 0.0f && local.y >= 0.0f && local.x <= end.x && local.y <= end.y;
    }

    float Heightfield::height(float x, float z) const {
        if (empty()) return m_origin.y;
        const glm::vec2 local = glm::clamp(glm::vec2(x - m_origin.x, z - m_origin.z) / m_spacing,
                                           glm::vec2(0.0f), glm::vec2(cells()));
        const glm::ivec2 cell = glm::min(glm::ivec2(local), cells() - 1);
        const glm::vec2 in = local - glm::vec2(cell);
        const float b = at(cell.x + 1, cell.y);
        const float c = at(cell.x, cell.y + 1);
        if (in.x + in.y <= 1.0f) {
            const float a = at(cell.x, cell.y);
            return m_origin.y + a + (b - a) * in.x + (c - a) * in.y;
        }
        const float d = at(cell.x + 1, cell.y + 1);
        return m_origin.y + d + (c - d) * (1.0f - in.x) + (b - d) * (1.0f - in.y);
    }

    glm::vec3 Heightfield::normal(float x, float z) const {
        if (empty()) return glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec2 local = glm::clamp(glm::vec2(x - m_origin.x, z - m_origin.z) / m_spacing,
                                           glm::vec2(0.0f), glm::vec2(cells()));
        const glm::ivec2 cell = glm::min(glm::ivec2(local), cells() - 1);
        const glm::vec2 in = local - glm::vec2(cell);
        const auto slope = [&](int i, int j) { // Of a sample
            const glm::ivec2 low(std::max(i - 1, 0), std::max(j - 1, 0));
            const glm::ivec2 high(std::min(i + 1, m_size.x - 1), std::min(j + 1, m_size.y - 1));
            return glm::vec2((at(high.x, j) - at(low.x, j)) / float(high.x - low.x),
                             (at(i, high.y) - at(i, low.y)) / float(high.y - low.y));
        };
        const glm::vec2 upper = glm::mix(slope(cell.x, cell.y), slope(cell.x + 1, cell.y), in.x);
        const glm::vec2 lower = glm::mix(slope(cell.x, cell.y + 1), slope(cell.x + 1, cell.y + 1), in.x);
        const glm::vec2 mean = glm::mix(upper, lower, in.y);
        return glm::normalize(glm::vec3(-mean.x, m_spacing, -mean.y));
    }

    Heightfield::Range Heightfield::range(const GridRect& cellRect) const {
        const GridRect rect = cellRect.clipped(cells());
        if (rect.empty()) return {};
        // The finest level where it is no more than about two blocks wide
        const glm::ivec2 size = rect.size();
        std::size_t level = 0;
        while (level + 1 < m_levels.size() && (kBlock << (level + 1)) <= std::max(size.x, size.y)) ++level;
        const int block = kBlock << level;
        const Level& blocks = m_levels[level];
        const glm::ivec2 first = rect.min / block;
        const glm::ivec2 last = (rect.max - 1) / block;
        Range all = blocks.blocks[std::size_t(first.y * blocks.size.x + first.x)];
        for (int z = first.y; z <= last.y; ++z)
            for (int x = first.x; x <= last.x; ++x) {
                const Range& part = blocks.blocks[std::size_t(z * blocks.size.x + x)];
                all.min = std::min(all.min, part.min);
                all.max = std::max(all.max, part.max);
            }
        return all;
    }

    void Heightfield::corners(std::uint32_t triangle, glm::vec3& a, glm::vec3& b, glm::vec3& c) const {
        const std::uint32_t cell = triangle / 2;
        const int x = int(cell % std::uint32_t(cells().x));
        const int z = int(cell / std::uint32_t(cells().x));
        const auto corner = [&](int i, int j) {
            return glm::vec3(float(i) * m_spacing, at(i, j), float(j) * m_spacing);
        };
        const glm::vec3 right = corner(x + 1, z);
        const glm::vec3 down = corner(x, z + 1);
        if (triangle % 2 == 0) {
            a = corner(x, z);
            b = down;
            c = right;
        } else {
            a = right;
            b = down;
            c = corner(x + 1, z + 1);
        }
    }

    std::optional<HeightfieldHit> Heightfield::raycast(const Ray& worldRay, float maxDistance) const {
        if (empty() || !(maxDistance >= 0.0f)) return std::nullopt;
        Ray ray = worldRay; // Relative to the origin of the field
        ray.origin -= m_origin;
        struct Node {
            int level;
            glm::ivec2 block;
            float distance;
        };
        const auto boxOf = [&](int level, const glm::ivec2& block) {
            const Level& l = m_levels[std::size_t(level)];
            const Range& r = l.blocks[std::size_t(block.y * l.size.x + block.x)];
            const glm::vec2 low = glm::vec2(block * (kBlock << level)) * m_spacing;
            const glm::vec2 high = glm::vec2(glm::min((block + 1) * (kBlock << level), cells())) * m_spacing;
            // A bit of margin, so that no ray slips through between two flat boxes
            const float margin = 1e-3f * m_spacing + 1e-6f * std::max(std::abs(r.min), std::abs(r.max));
            return Aabb(glm::vec3(low.x, r.min, low.y) - margin, glm::vec3(high.x, r.max, high.y) + margin);
        };
        std::array<Node, 64> stack; // Three more for each of at most 13 levels
        std::size_t count = 0;
        const int top = int(m_levels.size()) - 1;
        if (const auto t = intersectRayAabb(ray, boxOf(top, glm::ivec2(0))); t && *t <= maxDistance)
            stack[count++] = {top, glm::ivec2(0), *t};

        std::optional<HeightfieldHit> best;
        float closest = maxDistance;
        while (count > 0) {
            const Node node = stack[--count];
            if (node.distance > closest) continue;
            if (node.level > 0) {
                std::array<Node, 4> children;
                std::size_t found = 0;
                const glm::ivec2 size = m_levels[std::size_t(node.level - 1)].size;
                for (int i = 0; i < 4; ++i) {
                    const glm::ivec2 child = node.block * 2 + glm::ivec2(i & 1, i >> 1);
                    if (child.x >= size.x || child.y >= size.y) continue;
                    const auto t = intersectRayAabb(ray, boxOf(node.level - 1, child));
                    if (t && *t <= closest) children[found++] = {node.level - 1, child, *t};
                }
                // The nearest last, so that it comes first
                std::sort(children.begin(), children.begin() + std::ptrdiff_t(found),
                          [](const Node& a, const Node& b) { return a.distance > b.distance; });
                for (std::size_t i = 0; i < found; ++i) stack[count++] = children[i];
                continue;
            }
            // The cells of the block that are under its part of the ray
            const float length = std::min(closest - node.distance, float(kBlock) * 1000.0f * m_spacing);
            const glm::vec3 enter = ray.at(node.distance);
            const glm::vec3 leave = ray.at(node.distance + length);
            const glm::vec2 low =
                glm::min(glm::vec2(enter.x, enter.z), glm::vec2(leave.x, leave.z)) / m_spacing;
            const glm::vec2 high =
                glm::max(glm::vec2(enter.x, enter.z), glm::vec2(leave.x, leave.z)) / m_spacing;
            const glm::ivec2 begin = node.block * kBlock;
            const glm::ivec2 end = glm::min(begin + kBlock, cells());
            const glm::ivec2 first(glm::clamp(glm::floor(low - 0.01f), glm::vec2(begin), glm::vec2(end)));
            const glm::ivec2 last(glm::clamp(glm::ceil(high + 0.01f), glm::vec2(begin), glm::vec2(end)));
            for (int z = first.y; z < last.y; ++z) {
                for (int x = first.x; x < last.x; ++x) {
                    const std::uint32_t cell = std::uint32_t(z) * std::uint32_t(cells().x) + std::uint32_t(x);
                    for (std::uint32_t triangle = cell * 2; triangle < cell * 2 + 2; ++triangle) {
                        glm::vec3 a, b, c;
                        corners(triangle, a, b, c);
                        const auto t = intersectRayTriangle(ray, a, b, c);
                        if (!t || *t < 0.0f || *t > closest) continue;
                        closest = *t;
                        const glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
                        best = HeightfieldHit{*t, worldRay.at(*t),
                                              glm::dot(normal, ray.direction) <= 0.0f ? normal : -normal,
                                              triangle};
                    }
                }
            }
        }
        return best;
    }

} // namespace mge
