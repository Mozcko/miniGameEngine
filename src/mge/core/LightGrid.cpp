#include <mge/core/LightGrid.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mge {

    namespace {
        // Lights near the camera would leave most slices to its first centimetres
        constexpr float kMinNearRatio = 0.002f;
    } // namespace

    LightGrid::LightGrid(const glm::mat4& viewProjection, const std::vector<LocalLight>& lights) {
        // Rows of the matrix, scaled so that w is a distance (perspective) or 1 (orthographic)
        const glm::dmat4 rows = glm::transpose(glm::dmat4(viewProjection));
        const double slope = glm::length(glm::dvec3(rows[3]));
        const bool perspective = slope > 1e-6;
        const double scale = perspective ? slope : rows[3].w;
        if (!(std::abs(scale) > 0.0)) return;
        const glm::dvec4 x = rows[0] / scale;
        const glm::dvec4 y = rows[1] / scale;
        const glm::dvec4 z = rows[2] / scale;
        const double depthScale = perspective ? 1.0 : glm::length(glm::dvec3(z));
        if (!(depthScale > 0.0)) return;
        const glm::dvec4 depth = perspective ? rows[3] / scale : z / depthScale;

        // (NDC.x × w, NDC.y × w, depth) = m × (world − origin)
        const glm::dmat3 m = glm::transpose(glm::dmat3(glm::dvec3(x), glm::dvec3(y), glm::dvec3(depth)));
        const double determinant = glm::determinant(m);
        if (!(std::abs(determinant) > 1e-30) || !std::isfinite(determinant)) return;
        const glm::dmat3 inverse = glm::inverse(m);
        const glm::dvec3 forward(depth);
        const glm::dvec3 right = glm::normalize(glm::dvec3(x) - forward * glm::dot(glm::dvec3(x), forward));
        const glm::dvec3 up = glm::cross(right, forward);
        const glm::dmat3 axes = glm::transpose(glm::dmat3(right, up, forward));
        m_origin = glm::vec3(inverse * -glm::dvec3(x.w, y.w, depth.w));
        m_axes = glm::mat3(axes);
        m_unproject = glm::mat3(axes * inverse);
        m_depth = glm::vec4(depth);
        m_clip = glm::mat4(glm::transpose(glm::dmat4(x, y, z, rows[3] / scale)));
        m_perspective = perspective;
        m_frustum = Frustum::fromViewProjection(viewProjection);

        // From the nearest to the farthest light
        float nearest = std::numeric_limits<float>::max();
        float farthest = std::numeric_limits<float>::lowest();
        for (const LocalLight& light : lights) {
            if (!m_frustum.intersects(Sphere{light.position, light.range})) continue;
            const float d = glm::dot(m_depth, glm::vec4(light.position, 1.0f));
            nearest = std::min(nearest, d - light.range);
            farthest = std::max(farthest, d + light.range);
        }
        if (perspective) nearest = std::max(nearest, 0.0f);
        if (!(farthest > nearest)) return;
        m_start = nearest;
        m_far = farthest;
        const float slices = float(kLightGridSize.z);
        if (perspective) {
            m_near = std::max(nearest, farthest * kMinNearRatio);
            m_slices.x = slices / std::log2(m_far / m_near);
            m_slices.y = -std::log2(m_near) * m_slices.x;
        } else {
            m_near = nearest;
            m_slices.x = slices / (m_far - m_near);
            m_slices.y = -m_near * m_slices.x;
        }
        if (!std::isfinite(m_slices.x) || !std::isfinite(m_slices.y)) m_far = m_start; // Empty
    }

    bool LightGrid::visible(const LocalLight& light) const {
        return !empty() && m_frustum.intersects(Sphere{light.position, light.range});
    }

    std::uint32_t LightGrid::clusterAt(const glm::vec3& world) const {
        if (empty()) return kLightClusterCount;
        const glm::vec4 p(world, 1.0f);
        const float depth = glm::dot(m_depth, p);
        if (!(depth >= m_start && depth <= m_far)) return kLightClusterCount;
        const glm::vec4 clip = m_clip * p;
        const glm::vec2 tile = (glm::vec2(clip) / clip.w * 0.5f + 0.5f) * glm::vec2(kLightGridSize);
        const float f = m_perspective ? std::log2(std::max(depth, m_near)) : depth;
        const glm::ivec3 cell(glm::floor(glm::vec3(tile, f * m_slices.x + m_slices.y)));
        const glm::uvec3 c(glm::clamp(cell, glm::ivec3(0), glm::ivec3(kLightGridSize) - 1));
        return c.x + kLightGridSize.x * (c.y + kLightGridSize.y * c.z);
    }

    float LightGrid::sliceDepth(std::uint32_t slice) const {
        if (slice == 0) return m_start;
        const float t = float(slice) / float(kLightGridSize.z);
        return m_perspective ? m_near * std::pow(m_far / m_near, t) : m_near + (m_far - m_near) * t;
    }

    Aabb LightGrid::clusterBounds(const glm::uvec3& cluster) const {
        Aabb box;
        for (std::uint32_t corner = 0; corner < 8; corner++) {
            const glm::uvec3 c = cluster + glm::uvec3(corner & 1u, (corner >> 1u) & 1u, corner >> 2u);
            const glm::vec2 ndc = glm::vec2(c) / glm::vec2(kLightGridSize) * 2.0f - 1.0f;
            const float depth = sliceDepth(c.z);
            box.expand(m_unproject * glm::vec3(ndc * (m_perspective ? depth : 1.0f), depth));
        }
        return box;
    }

    bool lightReaches(const LocalLight& light, const Aabb& box) {
        if (!Sphere{light.position, light.range}.intersects(box)) return false;
        if (!light.isSpot()) return true;
        // The cone against the sphere around the box: how far its centre is from the side of the cone
        const glm::vec3 v = box.center() - light.position;
        const float radius = glm::length(box.extents());
        const float along = glm::dot(v, light.direction);
        const float across = std::sqrt(std::max(glm::dot(v, v) - along * along, 0.0f));
        const float sine = std::sqrt(std::max(1.0f - light.cosOuter * light.cosOuter, 0.0f));
        if (light.cosOuter > 0.0f && along < -radius) return false;
        return light.cosOuter * across - sine * along <= radius;
    }

} // namespace mge
