#include <game/SandboxSave.h>

#include <mge/core/serial/Scene.h>
#include <mge/physics/PhysicsReflection.h>

namespace sandbox {

    mge::Reflection sandboxReflection() {
        mge::Reflection reflection;
        mge::registerCoreComponents(reflection);
        mge::registerPhysicsComponents(reflection);
        return reflection;
    }

    mge::json::Value saveSandbox(mge::Registry& registry, const mge::Reflection& reflection,
                                 const mge::BlockRegistry& blocks, const mge::BlockEdits& edits,
                                 mge::Entity player, const std::vector<mge::Entity>& bodies,
                                 const SandboxSnapshot& snapshot) {
        mge::json::Value::Object save;
        save["seed"] = static_cast<double>(snapshot.seed);
        save["hour"] = static_cast<double>(snapshot.hour);
        save["slot"] = snapshot.selectedSlot;
        save["player"] = mge::saveComponents(registry, reflection, player);
        mge::SceneSaveOptions options;
        for (const mge::Entity e : bodies)
            if (registry.valid(e)) options.entities.push_back(e);
        save["bodies"] =
            options.entities.empty()
                ? mge::json::Value(mge::json::Value::Object{{"entities", mge::json::Value::Array{}}})
                : mge::saveScene(registry, reflection, options);
        save["edits"] = edits.toJson(blocks);
        return save;
    }

    SandboxLoadResult loadSandbox(mge::Registry& registry, const mge::Reflection& reflection,
                                  const mge::BlockRegistry& blocks, mge::BlockEdits& edits,
                                  mge::Entity player, const mge::json::Value& save,
                                  std::uint32_t expectedSeed) {
        SandboxLoadResult result;
        if (!save.isObject() || !save["player"].isObject()) {
            result.error = "not a sandbox save";
            return result;
        }
        const auto seed = static_cast<std::uint32_t>(save.number("seed", -1.0));
        if (seed != expectedSeed) {
            result.error = "the save is from another world (seed " + std::to_string(seed) + ")";
            return result;
        }
        mge::BlockEdits loadedEdits;
        std::size_t skipped = 0;
        if (!loadedEdits.fromJson(save["edits"], blocks, &skipped)) {
            result.error = "corrupt block edits";
            return result;
        }
        if (skipped > 0)
            result.warnings.push_back(std::to_string(skipped) + " edited block(s) of unknown types skipped");

        result.snapshot.seed = seed;
        result.snapshot.hour = static_cast<float>(save.number("hour", 9.0));
        result.snapshot.selectedSlot = save.integer("slot", 0);
        for (std::string& w : mge::loadComponents(registry, reflection, player, save["player"]))
            result.warnings.push_back("player: " + w);
        mge::SceneLoadResult bodies = mge::loadScene(registry, reflection, save["bodies"]);
        result.bodies = std::move(bodies.entities);
        for (std::string& w : bodies.warnings) result.warnings.push_back("bodies: " + w);
        edits = std::move(loadedEdits);
        result.ok = true;
        return result;
    }

} // namespace sandbox
