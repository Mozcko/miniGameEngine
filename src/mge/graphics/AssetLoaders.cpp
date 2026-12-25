#include <mge/graphics/AssetLoaders.h>

#include <mge/gltf/GltfLoader.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/Texture2D.h>

namespace mge {

    void registerGraphicsAssetLoaders(AssetManager& assets, GpuDevice& device,
                                      const GraphicsAssetOptions& options) {
        AssetLoader<Texture2D, DecodedImage> texture;
        texture.read = [](const std::filesystem::path& path) { return decodeImageFile(path); };
        texture.create = [&device, options](DecodedImage&& image) -> std::optional<Texture2D> {
            Texture2D result =
                Texture2D::fromDecoded(device, image, TextureOptions{false, options.textureMipmaps});
            if (!result) return std::nullopt;
            return result;
        };
        assets.registerLoader(std::move(texture));

        AssetLoader<GpuModel, GltfModel> model;
        model.read = [](const std::filesystem::path& path) { return loadGltfFile(path); };
        model.create = [&device](GltfModel&& source) -> std::optional<GpuModel> {
            return uploadModel(device, source);
        };
        assets.registerLoader(std::move(model));
    }

} // namespace mge
