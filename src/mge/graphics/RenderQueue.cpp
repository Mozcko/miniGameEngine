#include <mge/graphics/RenderQueue.h>

#include <mge/core/Jobs.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/math/Geometry.h>
#include <mge/core/math/OcclusionBuffer.h>
#include <mge/graphics/InstanceBuffer.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace mge {

    std::uint32_t TextureSampler::key() const {
        const auto anisotropy = std::uint32_t(std::clamp(maxAnisotropy, 1.0f, 16.0f) + 0.5f);
        return std::uint32_t(magFilter) | std::uint32_t(minFilter) << 1 | std::uint32_t(mipmaps) << 2 |
               std::uint32_t(mipFilter) << 3 | std::uint32_t(wrapU) << 4 | std::uint32_t(wrapV) << 6 |
               anisotropy << 8;
    }

    void RenderQueue::add(const DrawItem& item) {
        if (!item.mesh || item.mesh->empty()) return;
        m_items.push_back(item);
        m_items.back().sequence = m_nextSequence++;
        m_revision = 0;
    }

    std::uint64_t RenderQueue::revision() const {
        static std::atomic<std::uint64_t> s_last{0};
        if (m_revision == 0) m_revision = ++s_last;
        return m_revision;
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

    std::size_t RenderQueue::cull(const Frustum* frustum, const OcclusionBuffer* occlusion, JobSystem* jobs) {
        const std::size_t before = m_items.size();
        ScratchVector<Sphere> bounds;
        ScratchVector<std::uint8_t> visible;
        bounds->resize(before);
        visible->resize(before);
        parallelFor(jobs, before, 256, [&](std::size_t first, std::size_t last) {
            for (std::size_t i = first; i < last; ++i) {
                const DrawItem& item = m_items[i];
                const bool known = item.mesh->boundsRadius > 0.0f;
                (*bounds)[i] = known ? worldBounds(*item.mesh, item.model) : Sphere{glm::vec3(0.0f), -1.0f};
            }
        });
        OcclusionBuffer::findVisible(bounds->data(), before, frustum, occlusion, visible->data(), jobs);
        std::size_t kept = 0;
        for (std::size_t i = 0; i < before; ++i) {
            if ((*visible)[i] == 0) continue;
            if (kept != i) m_items[kept] = m_items[i];
            kept++;
        }
        m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(kept), m_items.end());
        if (kept != before) m_revision = 0;
        return before - kept;
    }
}
