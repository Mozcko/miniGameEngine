#pragma once

#include <mge/core/anim/Morph.h>
#include <mge/gpu/GpuDevice.h>

#include <array>
#include <cstdint>
#include <vector>

// Morph targets on the GPU (#368): a mesh's target deltas in one vertex storage buffer, blended in
// mesh_morph.vert / mesh_skinned_morph.vert with the (up to 8) largest weights of the draw.
//   GpuMorphTargets morph = uploadMorphTargets(device, targets, mesh.positions.size());
//   renderer.drawMorphed(gpuMesh, MorphDraw::select(morph, weights), model);
namespace mge {

    struct GpuMorphTargets {
        GpuBuffer deltas; // Per target, per vertex: vec4 position delta, vec4 normal delta
        std::uint32_t vertexCount = 0;
        std::uint32_t targetCount = 0;

        bool valid() const { return static_cast<bool>(deltas) && targetCount > 0; }
    };

    // Uploads the position/normal deltas (missing attributes = zero). Invalid result for no targets.
    GpuMorphTargets uploadMorphTargets(GpuDevice& device, const std::vector<MorphTarget>& targets,
                                       std::size_t vertexCount);

    // The targets and weights blended by one draw
    struct MorphDraw {
        const GpuMorphTargets* targets = nullptr;
        std::uint32_t count = 0; // Active targets (0 = the base mesh)
        std::array<std::uint32_t, kMaxMorphTargetsPerDraw> indices{};
        std::array<float, kMaxMorphTargetsPerDraw> weights{};

        // The kMaxMorphTargetsPerDraw largest |weights| (selectMorphTargets)
        static MorphDraw select(const GpuMorphTargets& targets, const std::vector<float>& weights);
    };

} // namespace mge
