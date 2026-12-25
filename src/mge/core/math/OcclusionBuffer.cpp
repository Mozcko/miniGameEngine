#include <mge/core/math/OcclusionBuffer.h>

#include <mge/core/Jobs.h>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace mge {

    OcclusionBuffer::OcclusionBuffer(int width, int height)
        : m_width(std::max(width, 1)), m_height(std::max(height, 1)) {
        glm::ivec2 size(m_width, m_height);
        for (;;) {
            m_levelSizes.push_back(size);
            m_levels.emplace_back(std::size_t(size.x * size.y), 1.0f);
            if (size.x == 1 && size.y == 1) break;
            size = glm::max((size + 1) / 2, glm::ivec2(1));
        }
    }

    void OcclusionBuffer::begin(const glm::mat4& viewProjection) {
        m_viewProjection = viewProjection;
        std::fill(m_levels[0].begin(), m_levels[0].end(), 1.0f);
        m_built = false;
        m_stats = {};
    }

    void OcclusionBuffer::addTriangles(const glm::vec3* positions, std::size_t vertexCount,
                                       const glm::mat4& model) {
        const glm::mat4 m = m_viewProjection * model;
        for (std::size_t i = 0; i + 2 < vertexCount; i += 3)
            rasterizeClipped(m * glm::vec4(positions[i], 1.0f), m * glm::vec4(positions[i + 1], 1.0f),
                             m * glm::vec4(positions[i + 2], 1.0f));
        m_built = false;
    }

    void OcclusionBuffer::addTriangles(const std::vector<glm::vec3>& positions, const std::uint32_t* indices,
                                       std::size_t indexCount, const glm::mat4& model) {
        const glm::mat4 m = m_viewProjection * model;
        std::vector<glm::vec4> clip(positions.size());
        for (std::size_t i = 0; i < positions.size(); ++i) clip[i] = m * glm::vec4(positions[i], 1.0f);
        for (std::size_t i = 0; i + 2 < indexCount; i += 3) {
            const std::uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
            if (a >= clip.size() || b >= clip.size() || c >= clip.size()) continue;
            rasterizeClipped(clip[a], clip[b], clip[c]);
        }
        m_built = false;
    }

    void OcclusionBuffer::addOccluder(const Aabb& box, const glm::mat4& model) {
        if (box.isEmpty()) return;
        const glm::vec3& lo = box.min;
        const glm::vec3& hi = box.max;
        const glm::vec3 c[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z},
                                {lo.x, hi.y, lo.z}, {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z},
                                {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
        static const int kFaces[6][4] = {{0, 1, 2, 3}, {5, 4, 7, 6}, {4, 0, 3, 7},
                                         {1, 5, 6, 2}, {3, 2, 6, 7}, {4, 5, 1, 0}};
        glm::vec3 tris[36];
        int n = 0;
        for (const auto& f : kFaces) {
            tris[n++] = c[f[0]];
            tris[n++] = c[f[1]];
            tris[n++] = c[f[2]];
            tris[n++] = c[f[0]];
            tris[n++] = c[f[2]];
            tris[n++] = c[f[3]];
        }
        addTriangles(tris, 36, model);
    }

    void OcclusionBuffer::rasterizeClipped(glm::vec4 a, glm::vec4 b, glm::vec4 c) {
        // Clip against the near plane z >= 0 (Z in [0, 1]): up to 4 vertices
        const glm::vec4 in[3] = {a, b, c};
        glm::vec4 out[4];
        int n = 0;
        for (int i = 0; i < 3; ++i) {
            const glm::vec4& p = in[i];
            const glm::vec4& q = in[(i + 1) % 3];
            const bool pIn = p.z >= 0.0f;
            const bool qIn = q.z >= 0.0f;
            if (pIn) out[n++] = p;
            if (pIn != qIn) {
                const float t = p.z / (p.z - q.z);
                out[n++] = p + (q - p) * t;
            }
        }
        if (n < 3) return;
        rasterize(out[0], out[1], out[2]);
        if (n == 4) rasterize(out[0], out[2], out[3]);
    }

    void OcclusionBuffer::rasterize(const glm::vec4& a, const glm::vec4& b, const glm::vec4& c) {
        ++m_stats.occluderTriangles;
        const float kMinW = 1e-6f;
        if (a.w < kMinW || b.w < kMinW || c.w < kMinW) return;
        const auto toScreen = [&](const glm::vec4& p) {
            const glm::vec3 ndc = glm::vec3(p) / p.w;
            return glm::vec3((ndc.x * 0.5f + 0.5f) * float(m_width), (0.5f - ndc.y * 0.5f) * float(m_height),
                             ndc.z);
        };
        const glm::vec3 p0 = toScreen(a), p1 = toScreen(b), p2 = toScreen(c);
        const float area = (p1.x - p0.x) * (p2.y - p0.y) - (p1.y - p0.y) * (p2.x - p0.x);
        if (std::abs(area) < 1e-8f) return;
        const int x0 = std::max(0, int(std::floor(std::min({p0.x, p1.x, p2.x}))));
        const int x1 = std::min(m_width - 1, int(std::ceil(std::max({p0.x, p1.x, p2.x}))));
        const int y0 = std::max(0, int(std::floor(std::min({p0.y, p1.y, p2.y}))));
        const int y1 = std::min(m_height - 1, int(std::ceil(std::max({p0.y, p1.y, p2.y}))));
        if (x0 > x1 || y0 > y1) return;
        const float invArea = 1.0f / area;
        std::vector<float>& depth = m_levels[0];
        for (int y = y0; y <= y1; ++y) {
            const float py = float(y) + 0.5f;
            for (int x = x0; x <= x1; ++x) {
                const float px = float(x) + 0.5f;
                // Barycentrics (sign-independent: area carries the winding)
                const float w0 = ((p1.x - px) * (p2.y - py) - (p1.y - py) * (p2.x - px)) * invArea;
                const float w1 = ((p2.x - px) * (p0.y - py) - (p2.y - py) * (p0.x - px)) * invArea;
                const float w2 = 1.0f - w0 - w1;
                if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) continue;
                const float z = w0 * p0.z + w1 * p1.z + w2 * p2.z; // z/w is affine in screen space
                if (z < 0.0f) continue;
                float& d = depth[std::size_t(y * m_width + x)];
                d = std::min(d, z);
            }
        }
    }

    void OcclusionBuffer::finish() {
        for (std::size_t l = 1; l < m_levels.size(); ++l) {
            const glm::ivec2 src = m_levelSizes[l - 1];
            const glm::ivec2 dst = m_levelSizes[l];
            const std::vector<float>& s = m_levels[l - 1];
            std::vector<float>& d = m_levels[l];
            for (int y = 0; y < dst.y; ++y)
                for (int x = 0; x < dst.x; ++x) {
                    const int sx0 = x * 2, sy0 = y * 2;
                    const int sx1 = std::min(sx0 + 1, src.x - 1), sy1 = std::min(sy0 + 1, src.y - 1);
                    d[std::size_t(y * dst.x + x)] =
                        std::max({s[std::size_t(sy0 * src.x + sx0)], s[std::size_t(sy0 * src.x + sx1)],
                                  s[std::size_t(sy1 * src.x + sx0)], s[std::size_t(sy1 * src.x + sx1)]});
                }
        }
        m_built = true;
    }

    bool OcclusionBuffer::isVisible(const Aabb& worldBox) const {
        return isVisible(worldBox, glm::mat4(1.0f));
    }

    bool OcclusionBuffer::isVisible(const Sphere& sphere) const {
        return isVisible(Aabb::fromCenterExtents(sphere.center, glm::vec3(sphere.radius)));
    }

    bool OcclusionBuffer::isVisible(const Aabb& localBox, const glm::mat4& model) const {
        const bool hidden = hides(localBox, model);
        ++m_stats.tested;
        if (hidden) ++m_stats.culled;
        return !hidden;
    }

    bool OcclusionBuffer::hides(const Aabb& localBox, const glm::mat4& model) const {
        if (localBox.isEmpty()) return false;
        const glm::mat4 m = m_viewProjection * model;
        glm::vec2 lo(1e30f), hi(-1e30f);
        float nearest = 1.0f;
        for (int i = 0; i < 8; ++i) {
            const glm::vec3 corner((i & 1) ? localBox.max.x : localBox.min.x,
                                   (i & 2) ? localBox.max.y : localBox.min.y,
                                   (i & 4) ? localBox.max.z : localBox.min.z);
            const glm::vec4 p = m * glm::vec4(corner, 1.0f);
            if (p.z < 0.0f || p.w <= 1e-6f) return false; // Crosses the near plane
            const glm::vec3 ndc = glm::vec3(p) / p.w;
            lo = glm::min(lo, glm::vec2(ndc));
            hi = glm::max(hi, glm::vec2(ndc));
            nearest = std::min(nearest, ndc.z);
        }
        if (hi.x < -1.0f || lo.x > 1.0f || hi.y < -1.0f || lo.y > 1.0f)
            return false; // Outside: frustum's job
        // Pixel rectangle (y down), every pixel the box touches
        const int x0 = std::clamp(int(std::floor((lo.x * 0.5f + 0.5f) * float(m_width))), 0, m_width - 1);
        const int x1 = std::clamp(int(std::floor((hi.x * 0.5f + 0.5f) * float(m_width))), 0, m_width - 1);
        const int y0 = std::clamp(int(std::floor((0.5f - hi.y * 0.5f) * float(m_height))), 0, m_height - 1);
        const int y1 = std::clamp(int(std::floor((0.5f - lo.y * 0.5f) * float(m_height))), 0, m_height - 1);
        // Coarsest level where the rectangle covers at most ~2×2 texels
        int level = 0;
        if (m_built) {
            const int span = std::max(x1 - x0, y1 - y0);
            while (level + 1 < int(m_levels.size()) && (span >> level) > 1) ++level;
        }
        const glm::ivec2 size = m_levelSizes[std::size_t(level)];
        const std::vector<float>& depth = m_levels[std::size_t(level)];
        float farthest = 0.0f;
        for (int y = y0 >> level; y <= std::min(y1 >> level, size.y - 1); ++y)
            for (int x = x0 >> level; x <= std::min(x1 >> level, size.x - 1); ++x)
                farthest = std::max(farthest, depth[std::size_t(y * size.x + x)]);
        return nearest > farthest;
    }

    void OcclusionBuffer::findVisible(const Sphere* spheres, std::size_t count, const Frustum* frustum,
                                      const OcclusionBuffer* occlusion, std::uint8_t* visible,
                                      JobSystem* jobs) {
        std::atomic<std::uint32_t> tested{0}, culled{0};
        parallelFor(jobs, count, 256, [&](std::size_t first, std::size_t last) {
            std::uint32_t testedHere = 0, culledHere = 0;
            for (std::size_t i = first; i < last; ++i) {
                const Sphere& sphere = spheres[i];
                visible[i] = sphere.radius < 0.0f || !frustum || frustum->intersects(sphere) ? 1 : 0;
                if (!occlusion || visible[i] == 0 || sphere.radius < 0.0f) continue;
                testedHere++;
                const Aabb box = Aabb::fromCenterExtents(sphere.center, glm::vec3(sphere.radius));
                if (!occlusion->hides(box, glm::mat4(1.0f))) continue;
                culledHere++;
                visible[i] = 0;
            }
            tested.fetch_add(testedHere, std::memory_order_relaxed);
            culled.fetch_add(culledHere, std::memory_order_relaxed);
        });
        if (!occlusion) return;
        occlusion->m_stats.tested += tested;
        occlusion->m_stats.culled += culled;
    }

} // namespace mge
