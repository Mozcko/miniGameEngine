#pragma once

#include <mge/gpu/GpuDevice.h>

#include <cstdint>

// What every fragment shader with the lighting of meshes takes (mge/lighting.glsl and the files around it):
// meshes, terrain and water, which MeshRenderer::bindTextures binds for all of them.
namespace mge::detail {

    // Albedo, shadow map, metallic-roughness, normal, occlusion, emissive, irradiance, specular, BRDF LUT,
    // two of the decals, probes, the image of the scene and its depth (#526), volumetric fog (#527)
    constexpr std::uint32_t kMeshFragmentSamplers = 15;

    inline ShaderResources meshFragmentResources() {
        ShaderResources resources;
        resources.samplers = kMeshFragmentSamplers;
        resources.storageBuffers = 4; // Local lights and their clusters (#520), decals and theirs
        resources.uniformBuffers = 4; // Lighting (+ environment), LocalLights, Shadows, Material
        return resources;
    }

} // namespace mge::detail
