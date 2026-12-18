#include <mge/core/dialogue/DialogueAsset.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>

#include <string>

namespace mge {

    void registerDialogueAssetLoader(AssetManager& assets) {
        AssetLoader<DialogueAsset> loader;
        loader.read = [](const std::filesystem::path& path) -> std::optional<DialogueAsset> {
            std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
            if (!bytes) return std::nullopt;
            DialogueAsset asset;
            std::string error;
            if (!asset.program.parse(
                    std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()), &error)) {
                MGE_LOG_WARN("Dialogue", path.string(), ": ", error);
                return std::nullopt;
            }
            return asset;
        };
        assets.registerLoader(std::move(loader));
    }

} // namespace mge
