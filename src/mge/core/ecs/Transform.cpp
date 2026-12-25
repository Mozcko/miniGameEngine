#include <mge/core/ecs/Transform.h>

#include <mge/core/Log.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Registry.h>

#include <glm/gtc/matrix_transform.hpp>
#include <cstdint>
#include <vector>

namespace mge {

    glm::mat4 Transform::localMatrix() const {
        glm::mat4 matrix = glm::translate(glm::mat4(1.0f), position);
        matrix *= glm::mat4_cast(rotation);
        return glm::scale(matrix, scale);
    }

    namespace {
        // Maximum hierarchy depth before assuming a cycle
        constexpr int kMaxDepth = 256;

        struct Solver {
            Registry& registry;
            std::vector<std::uint8_t>& done; // By entity index: its WorldTransform is up to date

            glm::mat4 world(Entity entity, int depth) {
                if (entity.index >= done.size()) done.resize(entity.index + 1, 0);
                if (done[entity.index]) return registry.get<WorldTransform>(entity).matrix;

                const Transform& transform = registry.get<Transform>(entity);
                glm::mat4 matrix = transform.localMatrix();

                const Parent* parent = registry.tryGet<Parent>(entity);
                if (parent && registry.has<Transform>(parent->entity)) {
                    if (depth >= kMaxDepth) {
                        MGE_LOG_WARN("ECS", "Transform hierarchy too deep or cyclic at entity ", entity.index,
                                     "; treating as root");
                    } else {
                        matrix = world(parent->entity, depth + 1) * matrix;
                    }
                }
                if (!done[entity.index]) { // In a cycle, the deepest visit stays
                    done[entity.index] = 1;
                    registry.add<WorldTransform>(entity, WorldTransform{matrix});
                }
                return matrix;
            }
        };
    }

    void TransformSystem::update(Registry& registry) {
        ScratchVector<std::uint8_t> done;
        Solver solver{registry, *done};
        registry.each<Transform>([&](Entity entity, Transform&) { solver.world(entity, 0); });
    }

    bool worldPose(Registry& registry, Entity entity, glm::vec3& position, glm::quat& rotation) {
        if (!registry.valid(entity)) return false;
        if (const WorldTransform* world = registry.tryGet<WorldTransform>(entity)) {
            glm::mat3 axes(world->matrix);
            for (int i = 0; i < 3; ++i) {
                const float length = glm::length(axes[i]);
                if (length > 0.0f) axes[i] /= length;
            }
            position = glm::vec3(world->matrix[3]);
            rotation = glm::normalize(glm::quat_cast(axes));
            return true;
        }
        if (const Transform* transform = registry.tryGet<Transform>(entity)) {
            position = transform->position;
            rotation = transform->rotation;
            return true;
        }
        return false;
    }
}
