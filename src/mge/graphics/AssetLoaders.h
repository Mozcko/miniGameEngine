#pragma once

#include <mge/core/AssetManager.h>
#include <mge/gpu/GpuDevice.h>

// Asset loaders of mge_graphics (#219): Texture2D (decode on a worker, upload on the main thread) and
// GpuModel (glTF parse on a worker, upload on the main thread). The device must outlive the assets.
//
//     mge::registerGraphicsAssetLoaders(assets(), m_gpu->device());
//     mge::Handle<mge::Texture2D> crate = assets().load<mge::Texture2D>("textures/crate.png");
//     mge::Handle<mge::GpuModel> knight = assets().load<mge::GpuModel>("models/knight.glb");
namespace mge {

    struct GraphicsAssetOptions {
        bool textureMipmaps = false; // Texture2D assets get a generated mip chain (#407)
    };
    void registerGraphicsAssetLoaders(AssetManager& assets, GpuDevice& device,
                                      const GraphicsAssetOptions& options = {});

} // namespace mge
