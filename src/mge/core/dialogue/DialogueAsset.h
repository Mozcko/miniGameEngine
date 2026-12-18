#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/dialogue/Dialogue.h>

// Yarn dialogue files as assets (#362): parsed off the main thread, hot-reloadable. A script with a syntax
// error fails the load (a failed reload keeps the previous program and logs the error).
//     auto script = app.assets().load<DialogueAsset>("dialogue/intro.yarn");
//     // each frame: if (script.version() != seen) { seen = script.version(); runner.reload(script->program);
//     }
namespace mge {

    struct DialogueAsset {
        DialogueProgram program;
    };
    void registerDialogueAssetLoader(AssetManager& assets);

} // namespace mge
