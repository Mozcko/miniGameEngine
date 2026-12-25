#include <mge/graphics/RenderQueue.h>

#include <mge/core/math/Geometry.h>
#include <mge/core/math/OcclusionBuffer.h>
#include <mge/graphics/InstanceBuffer.h>

#include <algorithm>

namespace mge {

    std::uint32_t TextureSampler::key() const {
        const auto anisotropy = std::uint32_t(std::clamp(maxAnisotropy, 1.0f, 16.0f) + 0.5f);
        return std::uint32_t(magFilter) | std::uint32_t(minFilter) << 1 | std::uint32_t(mipmaps) << 2 |
               std::uint32_t(mipFilter) << 3 | std::uint32_t(wrapU) << 4 | std::uint32_t(wrapV) << 6 |
               anisotropy << 8;
    }

    void RenderQueue::add(const DrawItem& item) {
        if (item.mesh && !item.mesh->empty()) m_items.push_back(item);
    }

    void RenderQueue::sort(const glm::vec3& cameraPosition, const glm::vec3& cameraForward) {
        auto depth = [&](const DrawItem& item) {
            return glm::dot(item.center - cameraPosition, cameraForward);
        };
        std::stable_sort(m_items.begin(), m_items.end(), [&](const DrawItem& a, const DrawItem& b) {
            if (a.pass != b.pass) return a.pass < b.pass;
            if (a.pass == MeshPass::Transparent) return depth(a) > depth(b); // Back -> front
            return depth(a) < depth(b);                                      // Front -> back
        });
    }

    std::size_t RenderQueue::cull(const Frustum* frustum, const OcclusionBuffer* occlusion) {
        const std::size_t before = m_items.size();
        m_items.erase(std::remove_if(m_items.begin(), m_items.end(),
                                     [&](const DrawItem& item) {
                                         if (item.mesh->boundsRadius <= 0.0f) return false; // Unknown bounds
                                         const Sphere bounds = worldBounds(*item.mesh, item.model);
                                         if (frustum && !frustum->intersects(bounds)) return true;
                                         return occlusion && !occlusion->isVisible(bounds);
                                     }),
                      m_items.end());
        return before - m_items.size();
    }
}
