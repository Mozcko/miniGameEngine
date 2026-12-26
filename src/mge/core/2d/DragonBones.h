#pragma once

#include <mge/core/2d/Rig2D.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace mge {

    class AssetManager;

    // Reads the characters of DragonBones, a free editor of 2D skeletons whose JSON format is open (#534):
    // `hero_ske.json` (bones, slots, skins, meshes, animations) and `hero_tex.json` (where each picture is in
    // `hero_tex.png`). Data versions 4 and 5.
    //
    // What comes in: bones, images (trimmed and turned ones too), meshes with and without weights, skins, IK,
    // movement with its curves, pieces that change, colours, shapes (FFD), drawing order, events. Curves
    // become straight pieces. What doesn't, with one warning in the log: armatures inside slots, surfaces,
    // slanted (sheared) bones, colours that add, blend modes, IK that changes in a clip, bones that don't
    // take the turn or the size of their parent.
    //
    // `armature`: empty = the first of the file. The atlas can also come inside the skeleton's file.
    std::optional<Rig2D> parseDragonBones(std::string_view skeleton, std::string_view atlas,
                                          std::string_view armature = {}, std::string* error = nullptr);

    // From the assets: "rigs/hero_ske.json" (its atlas is "rigs/hero_tex.json"; Rig2D::texture is the path of
    // the picture). Errors go to the log
    std::optional<Rig2D> loadRig2D(const std::filesystem::path& path, std::string_view armature = {});

    // assets.load<Rig2D>("rigs/hero_ske.json")
    void registerRig2DLoader(AssetManager& assets);

} // namespace mge
