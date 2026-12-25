#include <mge/physics/RootMotionSystem.h>

#include <mge/physics/CapsuleCharacterController.h>
#include <mge/physics/CharacterController.h>

#include <glm/gtc/quaternion.hpp>

namespace mge {

    namespace {
        // Model space (facing +Z) → world, for a controller looking along its yaw
        template <typename Controller> void feed(Controller& controller, const RootMotion& rootMotion) {
            if (rootMotion.mode == RootMotionMode::Off) return;
            const glm::quat facing =
                glm::angleAxis(glm::radians(90.0f - controller.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
            controller.input.rootMotion = facing * rootMotion.delta;
            controller.input.rootMotionActive = true;
            // A counter-clockwise turn (seen from above) lowers the yaw angle
            if (rootMotion.mode == RootMotionMode::TranslationAndRotation && rootMotion.deltaYaw != 0.0f)
                controller.look(-glm::degrees(rootMotion.deltaYaw), 0.0f);
        }
    } // namespace

    void addRootMotionSystem(World& world) {
        const SystemAccess access =
            SystemAccess()
                .reads<Animator>()
                .writes<RootMotion, CharacterController, CapsuleCharacterController>();
        world.addSystem(SystemPhase::Fixed, "RootMotionSystem", access, [](World& w, float /*dt*/) {
            Registry& registry = w.registry();
            registry.each<Animator, RootMotion>(
                [&registry](Entity e, Animator& animator, RootMotion& rootMotion) {
                    accumulateRootMotion(rootMotion, animator);
                    if (auto* box = registry.tryGet<CharacterController>(e)) feed(*box, rootMotion);
                    if (auto* capsule = registry.tryGet<CapsuleCharacterController>(e))
                        feed(*capsule, rootMotion);
                });
        });
    }

} // namespace mge
