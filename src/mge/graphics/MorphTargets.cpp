#include <mge/graphics/MorphTargets.h>

#include <mge/core/Log.h>

#include <glm/glm.hpp>

namespace mge {

    GpuMorphTargets uploadMorphTargets(GpuDevice& device, const std::vector<MorphTarget>& targets,
                                       std::size_t vertexCount) {
        GpuMorphTargets out;
        if (targets.empty() || vertexCount == 0) return out;
        std::vector<glm::vec4> data(targets.size() * vertexCount * 2, glm::vec4(0.0f));
        for (std::size_t t = 0; t < targets.size(); ++t) {
            const MorphTarget& target = targets[t];
            glm::vec4* base = data.data() + t * vertexCount * 2;
            for (std::size_t v = 0; v < vertexCount && v < target.positions.size(); ++v)
                base[v * 2] = glm::vec4(target.positions[v], 0.0f);
            for (std::size_t v = 0; v < vertexCount && v < target.normals.size(); ++v)
                base[v * 2 + 1] = glm::vec4(target.normals[v], 0.0f);
        }
        const std::size_t bytes = data.size() * sizeof(glm::vec4);
        if (bytes > 0xFFFFFFFFu) {
            MGE_LOG_ERROR("Graphics", "Morph targets too large (", bytes, " bytes)");
            return out;
        }
        out.deltas = device.createBuffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, std::uint32_t(bytes));
        if (!out.deltas || !device.uploadToBuffer(out.deltas, data.data(), std::uint32_t(bytes))) {
            MGE_LOG_ERROR("Graphics", "Failed to upload ", targets.size(), " morph targets");
            return {};
        }
        out.vertexCount = static_cast<std::uint32_t>(vertexCount);
        out.targetCount = static_cast<std::uint32_t>(targets.size());
        return out;
    }

    MorphDraw MorphDraw::select(const GpuMorphTargets& targets, const std::vector<float>& weights) {
        MorphDraw draw;
        draw.targets = &targets;
        if (!targets.valid()) return draw;
        // Weights past the mesh's targets are ignored
        std::vector<float> usable(
            weights.begin(),
            weights.begin() + std::ptrdiff_t(std::min<std::size_t>(weights.size(), targets.targetCount)));
        draw.count = std::uint32_t(selectMorphTargets(usable, draw.indices.data(), draw.weights.data()));
        return draw;
    }

} // namespace mge
