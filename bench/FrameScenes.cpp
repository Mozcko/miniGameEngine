#include "FrameScenes.h"

#include <game/SandboxBlocks.h>
#include <game/SandboxTerrain.h>
#include <mge/core/Application.h>
#include <mge/core/Random.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Transform.h>
#include <mge/physics/CharacterController.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/voxel/ChunkStreamer.h>

#if defined(MGE_BENCH_HAS_GPU)
#include <mge/core/2d/SpriteSheet.h>
#include <mge/core/2d/Tilemap.h>
#include <mge/core/anim/Animator.h>
#include <mge/core/anim/AnimatorPose.h>
#include <mge/core/math/Lod.h>
#include <mge/core/nav/NavAgent.h>
#include <mge/gltf/GltfModel.h>
#include <mge/graphics/Batch2D.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/TilemapDraw.h>
#include <mge/physics/Collision2D.h>
#endif

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <unordered_map>

namespace mge::bench {

    namespace {

        // Phases and systems below this are left out: comparing them with another run would only show noise
        constexpr double kSmallestRowNs = 5000.0;

        // Keeps what the profiler measured in every frame after the warm-up
        class FrameSampler final : public Module {
        public:
            FrameSampler(std::uint64_t warmUp, std::size_t frames) : m_warmUp(warmUp), m_frames(frames) {}

            const char* name() const override { return "FrameSampler"; }

            // Runs right after Profiler::endFrame(), so it reads the whole previous frame
            void onFrameBegin(Application& app) override {
                const Profiler& profiler = app.profiler();
                while (m_rows.size() < profiler.entries().size()) {
                    std::vector<double>& ns = m_rows.emplace_back().ns;
                    ns.reserve(m_frames);
                    ns.resize(m_sampled, 0.0);
                }
                if (app.getFrameCount() <= m_warmUp) return;
                for (std::size_t i = 0; i < m_rows.size(); ++i) {
                    const Profiler::Entry& entry = profiler.entries()[i];
                    m_rows[i].ns.push_back(static_cast<double>(entry.lastMs) * 1e6);
                    m_rows[i].allocations += entry.allocations;
                }
                m_allocations += profiler.frameAllocations().count;
                m_sampled++;
            }

            std::vector<BenchResult> results(const std::string& scene, const Profiler& profiler) const {
                std::vector<BenchResult> results;
                for (std::size_t i = 0; i < m_rows.size() && m_sampled > 0; ++i) {
                    const Profiler::Entry& entry = profiler.entries()[i];
                    const Distribution times = distributionOf(m_rows[i].ns);
                    if (times.median < kSmallestRowNs) continue;
                    BenchResult row;
                    row.name = entry.depth == 0 ? scene : scene + kRowSeparator + entry.name;
                    row.medianNs = times.median;
                    row.minNs = times.min;
                    row.iterations = m_sampled;
                    row.unit = "ns/frame";
                    row.frame = FrameStats{times.p95, times.max, -1.0, entry.depth};
                    // The frame's include the workers'; a scope only knows about its own thread
                    if (countsAllocations())
                        row.frame->allocations =
                            static_cast<double>(entry.depth == 0 ? m_allocations : m_rows[i].allocations) /
                            static_cast<double>(m_sampled);
                    results.push_back(std::move(row));
                }
                return results;
            }

        private:
            struct Row {
                std::vector<double> ns;
                std::uint64_t allocations = 0;
            };

            std::uint64_t m_warmUp;
            std::size_t m_frames;
            std::size_t m_sampled = 0;
            std::uint64_t m_allocations = 0;
            std::vector<Row> m_rows; // As Profiler::entries()
        };

        class FrameScene : public Application {
        public:
            // warmUp: frames until the scene settles and its buffers stop growing
            FrameScene(int warmUp, int frames)
                : Application(configFor(warmUp + frames + 1)), // The last one only reads the one before
                  m_sampler(addModule<FrameSampler>(static_cast<std::uint64_t>(warmUp),
                                                    static_cast<std::size_t>(frames))) {
                setClock(std::make_unique<ManualClock>(1.0 / 60.0));
                profiler().setEnabled(true); // Even with MGE_PROFILE=0
            }

            std::vector<BenchResult> measure(const std::string& name) {
                if (run() != 0) return {};
                return m_sampler.results(name, profiler());
            }

        private:
            static ApplicationConfig configFor(int frames) {
                ApplicationConfig config;
                config.headless = true;
                config.maxFrames = static_cast<std::uint64_t>(frames);
                return config;
            }

            FrameSampler& m_sampler;
        };

        Transform lookingAt(const glm::vec3& from, const glm::vec3& target) {
            Transform transform;
            transform.position = from;
            transform.rotation = glm::quatLookAt(glm::normalize(target - from), glm::vec3(0.0f, 1.0f, 0.0f));
            return transform;
        }

        float between(Pcg32& rng, float min, float max) {
            return min + (max - min) * rng.nextFloat01();
        }

        // The sandbox's world, view distance and meshing options, with the player flying over it so fast that
        // there are always chunks to load. "workers" is the wait for the chunks being generated and meshed
        // (a game doesn't wait): it makes every run do the same work in the same frames.
        class VoxelStreamingScene final : public FrameScene {
        public:
            explicit VoxelStreamingScene(bool quick)
                : FrameScene(quick ? 5 : 60, quick ? 15 : 240), m_lodRadius(quick ? 2 : 4) {}

        private:
            bool onInit() override {
                const sandbox::SandboxBlocks blocks = sandbox::registerSandboxBlocks(m_blocks);
                m_voxels =
                    std::make_unique<VoxelWorld>(m_blocks, std::make_unique<sandbox::SandboxTerrain>(blocks));

                StreamingSettings settings;
                settings.lodRadius = {m_lodRadius, 2 * m_lodRadius, 0};
                settings.meshRadius = 2 * m_lodRadius;
                settings.loadRadius = 2 * m_lodRadius + 1;
                settings.maxChunkY = sandbox::SandboxTerrain::kWorldChunksY - 1;
                settings.maxJobsInFlight = 64;
                settings.maxResultsPerUpdate = 12;
                settings.meshOptions.atlas = {sandbox::kAtlasColumns, sandbox::kAtlasRows};
                settings.meshOptions.ambientOcclusion = true;
                m_streamer = std::make_unique<ChunkStreamer>(*m_voxels, settings, &jobs());

                Registry& registry = world().registry();
                m_player = registry.create();
                registry.add<Transform>(m_player).position = {0.0f, 70.0f, 0.0f};
                CharacterController& player = registry.add<CharacterController>(m_player);
                player.setMode(CharacterMode::Fly);
                player.flySpeed = 60.0f;
                player.input.moveForward = 1.0f;
                m_camera = registry.create();
                registry.add<Transform>(m_camera);
                registry.add<Camera>(m_camera);
                registry.add<CharacterCamera>(m_camera).target = m_player;
                addCharacterSystem(world(), solidQuery(*m_voxels));
                addCharacterCameraSystem(world(), time());

                profiler().setEnabled(false); // Only frames count
                do {                          // Everything in view from the starting point
                    stream();
                    jobs().waitIdle();
                } while (!m_streamer->idle());
                profiler().setEnabled(true);
                return true;
            }

            void onUpdate(float /*dt*/) override {
                {
                    MGE_PROFILE_SCOPE(profiler(), "streaming");
                    stream();
                }
                MGE_PROFILE_SCOPE(profiler(), "workers");
                jobs().waitIdle();
            }

            void onRender() override {
                MGE_PROFILE_SCOPE(profiler(), "cull and sort");
                Registry& registry = world().registry();
                const CameraMatrices camera = cameraMatrices(registry.get<Transform>(m_camera).localMatrix(),
                                                             registry.get<Camera>(m_camera), viewport());
                const glm::vec3 forward = registry.get<CharacterController>(m_player).forward();
                m_visible.clear();
                for (const auto& [coord, triangles] : m_triangles) {
                    const glm::vec3 origin(chunkOrigin(coord));
                    const Aabb bounds(origin, origin + glm::vec3(static_cast<float>(kChunkSize)));
                    if (triangles > 0 && camera.frustum.intersects(bounds))
                        m_visible.push_back({glm::dot(bounds.center() - camera.position, forward), coord});
                }
                std::sort(m_visible.begin(), m_visible.end(),
                          [](const VisibleChunk& a, const VisibleChunk& b) { return a.depth < b.depth; });
                doNotOptimize(m_visible);
            }

            void stream() {
                const glm::vec3 position = world().registry().get<Transform>(m_player).position;
                const StreamUpdate update = m_streamer->update(chunkOf(blockAt(position)));
                for (const auto& [coord, mesh, lod] : update.meshes)
                    m_triangles[coord] = (mesh.opaque.indices.size() + mesh.cutout.indices.size() +
                                          mesh.transparent.indices.size()) /
                                         3;
#if defined(MGE_BENCH_HAS_GPU)
                {
                    MGE_PROFILE_SCOPE(profiler(), "mesh upload"); // GpuDevice::uploadMesh, but for the copy
                    for (const auto& [coord, mesh, lod] : update.meshes)
                        for (const MeshData* data : {&mesh.opaque, &mesh.cutout, &mesh.transparent})
                            doNotOptimize(interleave(*data));
                }
#endif
                for (const ChunkCoord& coord : update.unloaded) m_triangles.erase(coord);
            }

            struct VisibleChunk {
                float depth = 0.0f;
                ChunkCoord coord;
            };

            int m_lodRadius;
            BlockRegistry m_blocks;
            std::unique_ptr<VoxelWorld> m_voxels;
            std::unique_ptr<ChunkStreamer> m_streamer;
            std::unordered_map<ChunkCoord, std::size_t, ChunkCoordHash> m_triangles; // Of each meshed chunk
            std::vector<VisibleChunk> m_visible;
            Entity m_player;
            Entity m_camera;
        };

        // Boxes and spheres that fell into a pit and pile up in it, a few of them thrown up again every step
        class BodiesScene final : public FrameScene {
        public:
            explicit BodiesScene(bool quick)
                : FrameScene(quick ? 10 : 180, quick ? 20 : 240), m_bodyCount(quick ? 500 : 10000) {}

        private:
            bool onInit() override {
                // About three layers of bodies
                const int half = static_cast<int>(std::sqrt(static_cast<float>(m_bodyCount) / 3.0f) * 0.5f);
                m_physics.setVoxels([half](const glm::ivec3& block) {
                    return block.y < 0 || block.x < -half || block.x >= half || block.z < -half ||
                           block.z >= half;
                });
                Registry& registry = world().registry();
                for (int i = 0; i < m_bodyCount; ++i) {
                    const int side = 2 * half - 1;
                    RigidBody body;
                    body.shape = i % 3 == 0 ? ShapeType::Sphere : ShapeType::Box;
                    body.radius = between(m_rng, 0.3f, 0.45f);
                    body.halfExtents = {between(m_rng, 0.25f, 0.45f), between(m_rng, 0.25f, 0.45f),
                                        between(m_rng, 0.25f, 0.45f)};
                    Transform transform;
                    transform.position = {static_cast<float>(i % side - half) + 1.0f,
                                          static_cast<float>(i / (side * side)) + 0.6f,
                                          static_cast<float>(i / side % side - half) + 1.0f};
                    body.previousPosition = transform.position;
                    const Entity entity = registry.create();
                    registry.add<Transform>(entity, transform);
                    registry.add<RigidBody>(entity, body);
                    m_bodies.push_back(entity);
                }
                m_camera = registry.create();
                registry.add<Transform>(
                    m_camera, lookingAt({0.0f, 25.0f, static_cast<float>(half)}, {0.0f, 0.0f, 0.0f}));
                registry.add<Camera>(m_camera);

                world().addSystem(SystemPhase::Fixed, "kicks", [this](World& w, float) {
                    for (int i = 0; i < m_bodyCount / 500; ++i) {
                        const std::uint32_t body = m_rng.nextBounded(static_cast<std::uint32_t>(m_bodyCount));
                        w.registry().get<RigidBody>(m_bodies[body]).velocity = {between(m_rng, -4.0f, 4.0f),
                                                                                between(m_rng, 6.0f, 12.0f),
                                                                                between(m_rng, -4.0f, 4.0f)};
                    }
                });
                addPhysicsSystem(world(), m_physics);
                world().addSystem(SystemPhase::Render, "transforms",
                                  [](World& w, float) { TransformSystem::update(w.registry()); });
                return true;
            }

            // The matrices of the visible bodies, between their last two steps
            void onRender() override {
                MGE_PROFILE_SCOPE(profiler(), "draw list");
                Registry& registry = world().registry();
                const CameraMatrices camera = cameraMatrices(registry.get<WorldTransform>(m_camera).matrix,
                                                             registry.get<Camera>(m_camera), viewport());
                m_matrices.clear();
                registry.each<RigidBody, Transform>([&](Entity, RigidBody& body, Transform& transform) {
                    const glm::vec3 center =
                        glm::mix(body.previousPosition, transform.position, time().alpha());
                    if (!camera.frustum.intersects(body.bounds(center))) return;
                    const glm::vec3 scale =
                        body.shape == ShapeType::Box ? body.halfExtents : glm::vec3(body.radius);
                    m_matrices.push_back(glm::scale(glm::translate(glm::mat4(1.0f), center), scale));
                });
                doNotOptimize(m_matrices);
            }

            int m_bodyCount;
            Pcg32 m_rng{493};
            PhysicsWorld m_physics;
            std::vector<Entity> m_bodies;
            std::vector<glm::mat4> m_matrices;
            Entity m_camera;
        };

#if defined(MGE_BENCH_HAS_GPU)

        // A character as glTF files bring them: an armature, 30 joints that are nodes too, a skinned mesh,
        // and clips with a key per joint 30 times a second
        namespace character {

            enum Clip {
                Idle,
                Walk,
                Run,
                Wave,
                ClipCount
            };
            constexpr int kChest = 2;
            constexpr std::array<int, 30> kParents = {
                -1, 0,  1,  2,  3,  4,           // Hips, spine, chest, neck, head, jaw
                2,  6,  7,  8,  9,  9,  9,  9,   // Left shoulder, upper arm, forearm, hand, fingers
                2,  14, 15, 16, 17, 17, 17, 17,  // Right arm
                0,  22, 23, 24, 0,  26, 27, 28}; // Legs: thigh, shin, foot, toes
            constexpr int kJoints = static_cast<int>(kParents.size());

            GltfAnimation makeClip(const char* name, float amplitude, float swingsPerSecond) {
                GltfAnimation clip;
                clip.name = name;
                for (int joint = 0; joint < kJoints; ++joint) {
                    GltfAnimationChannel rotation;
                    rotation.node = joint + 1;
                    rotation.path = GltfAnimationPath::Rotation;
                    for (int key = 0; key <= 30; ++key) {
                        const float t = static_cast<float>(key) / 30.0f;
                        const float angle = amplitude * std::sin(6.2831853f * swingsPerSecond * t +
                                                                 static_cast<float>(joint));
                        rotation.times.push_back(t);
                        rotation.values.push_back(
                            {std::sin(angle * 0.5f), 0.0f, 0.0f, std::cos(angle * 0.5f)});
                    }
                    clip.channels.push_back(std::move(rotation));
                }
                GltfAnimationChannel bob;
                bob.node = 1;
                for (int key = 0; key <= 30; ++key) {
                    const float t = static_cast<float>(key) / 30.0f;
                    bob.times.push_back(t);
                    bob.values.push_back({0.0f, 1.0f + 0.05f * std::sin(12.566371f * t), 0.0f, 0.0f});
                }
                clip.channels.push_back(std::move(bob));
                return clip;
            }

            GltfModel makeModel() {
                GltfModel model;
                GltfNode armature; // Node 0; joint j is node j + 1
                armature.name = "Armature";
                model.nodes.push_back(armature);
                GltfSkin skin;
                for (int joint = 0; joint < kJoints; ++joint) {
                    GltfNode node;
                    node.name = "Joint" + std::to_string(joint);
                    node.transform.position = {
                        0.0f, kParents[static_cast<std::size_t>(joint)] < 0 ? 1.0f : 0.15f, 0.0f};
                    model.nodes.push_back(node);
                    model.nodes[static_cast<std::size_t>(kParents[static_cast<std::size_t>(joint)] + 1)]
                        .children.push_back(joint + 1);
                    skin.joints.push_back(joint + 1);
                }
                GltfNode body;
                body.name = "Body";
                body.meshIndex = 0;
                body.skinIndex = 0;
                model.nodes[0].children.push_back(static_cast<int>(model.nodes.size()));
                model.nodes.push_back(body);
                model.scenes.push_back({"Scene", {0}});
                model.defaultScene = 0;

                const std::vector<glm::mat4> bind = model.computeWorldTransforms();
                for (const int node : skin.joints)
                    skin.inverseBindMatrices.push_back(glm::inverse(bind[static_cast<std::size_t>(node)]));
                model.skins.push_back(std::move(skin));

                GltfPrimitive triangle; // Only there to make the mesh a skinned one
                triangle.mesh.positions = {{0.0f, 0.0f, 0.0f}, {0.5f, 0.0f, 0.0f}, {0.0f, 1.8f, 0.0f}};
                triangle.joints.resize(3);
                triangle.weights.resize(3, {1.0f, 0.0f, 0.0f, 0.0f});
                model.meshes.push_back({"Body", {triangle}, {}, {}});

                model.animations = {makeClip("Idle", 0.05f, 1.0f), makeClip("Walk", 0.4f, 1.0f),
                                    makeClip("Run", 0.8f, 2.0f), makeClip("Wave", 0.6f, 2.0f)};
                return model;
            }

            // Walks by its "speed"; every fourth character waves now and then on top of it
            std::shared_ptr<AnimatorController> makeController(const Skeleton& skeleton, bool waves) {
                auto controller = std::make_shared<AnimatorController>();
                controller->addParameter("speed", AnimatorParameterType::Float);
                const int legs = controller->addLayer("Locomotion");
                AnimatorState locomotion;
                locomotion.name = "Locomotion";
                locomotion.blendSpace = {"speed", {{0.0f, Idle}, {1.5f, Walk}, {4.0f, Run}}};
                controller->layers[static_cast<std::size_t>(legs)].addState(locomotion);
                if (!waves) return controller;

                AnimatorLayer& arms =
                    controller->layers[static_cast<std::size_t>(controller->addLayer("Arms"))];
                arms.jointWeights = maskFromJoint(skeleton, kChest);
                AnimatorState wave;
                wave.name = "Wave";
                wave.clip = Wave;
                AnimatorState swing;
                swing.name = "Swing";
                swing.clip = Walk;
                const int waving = arms.addState(wave);
                const int swinging = arms.addState(swing);
                arms.addTransition(waving, swinging, 0.25f).exitTime = 0.9f;
                arms.addTransition(swinging, waving, 0.25f).exitTime = 0.9f;
                return controller;
            }

        } // namespace character

        // Characters that walk through a town towards the same place
        class CrowdScene final : public FrameScene {
        public:
            explicit CrowdScene(bool quick)
                : FrameScene(quick ? 5 : 30, quick ? 15 : 240), m_count(quick ? 50 : 1000) {}

        private:
            bool onInit() override {
                m_model = modelStructure(character::makeModel());
                const Skeleton& skeleton = m_model.skins.at(0).skeleton;
                const std::shared_ptr<const AnimatorController> walks =
                    character::makeController(skeleton, false);
                const std::shared_ptr<const AnimatorController> wavesToo =
                    character::makeController(skeleton, true);

                constexpr int kSize = 128;
                const GridCost town = [](int x, int y) {
                    return hash2i(x / 2, y / 2, 7) % 12 == 0 ? 0.0f : 1.0f;
                };
                m_field.build({kSize, kSize}, {{kSize - 4, kSize / 2}}, town);

                Registry& registry = world().registry();
                Pcg32 rng(493);
                for (int i = 0; i < m_count; ++i) {
                    const ModelInstance instance = instantiateModel(world(), m_model);
                    const Entity root = instance.rootEntities.at(0);
                    registry.get<Transform>(root).position = {between(rng, 2.0f, 50.0f), 0.0f,
                                                              between(rng, 2.0f, kSize - 2.0f)};
                    registry.add<NavAgent>(root).maxSpeed = between(rng, 1.0f, 4.0f);
                    LodGroup lod;
                    lod.screenSizes = {0.2f, 0.08f, 0.0f};
                    lod.center = {0.0f, 1.0f, 0.0f};
                    registry.add<LodGroup>(root, lod);
                    const Entity body = instance.entities.back();
                    registry.add<Animator>(body, Animator(i % 4 == 0 ? wavesToo : walks));
                    m_characters.push_back({root, body});
                }
                m_camera = registry.create();
                registry.add<Transform>(m_camera, lookingAt({30.0f, 25.0f, 125.0f}, {30.0f, 0.0f, 60.0f}));
                registry.add<Camera>(m_camera);

                addNavAgentSystem(world(), m_field);
                const SystemAccess steering = SystemAccess().reads<NavAgent>().writes<Animator, Transform>();
                world().addSystem(SystemPhase::Fixed, "steering", steering, [this](World& w, float) {
                    for (const Character& character : m_characters) {
                        const glm::vec2 velocity = w.registry().get<NavAgent>(character.root).velocity;
                        const float speed = glm::length(velocity);
                        w.registry().get<Animator>(character.body).setFloat("speed", speed);
                        if (speed > 0.1f)
                            w.registry().get<Transform>(character.root).rotation = glm::angleAxis(
                                std::atan2(velocity.x, velocity.y), glm::vec3(0.0f, 1.0f, 0.0f));
                    }
                });
                addAnimatorSystem(world());
                world().addSystem(SystemPhase::Update, "transforms",
                                  [](World& w, float) { TransformSystem::update(w.registry()); });
                world().addSystem(SystemPhase::Update, "skinning", [](World& w, float dt) {
                    updateSkinnedModels(w.registry(), dt, w.jobs());
                });
                return true;
            }

            void onRender() override {
                MGE_PROFILE_SCOPE(profiler(), "lod and cull");
                Registry& registry = world().registry();
                const Camera& lens = registry.get<Camera>(m_camera);
                const CameraMatrices camera =
                    cameraMatrices(registry.get<WorldTransform>(m_camera).matrix, lens, viewport());
                updateLodGroups(registry, camera.position, lens.fovY, 1.0f, world().jobs());
                m_visible.clear();
                for (const Character& character : m_characters) {
                    const glm::vec3 feet(registry.get<WorldTransform>(character.root).matrix[3]);
                    if (camera.frustum.intersects(Sphere{feet + glm::vec3(0.0f, 1.0f, 0.0f), 1.0f}))
                        m_visible.push_back(character.body);
                }
                doNotOptimize(m_visible);
            }

            struct Character {
                Entity root; // Moves: the armature
                Entity body; // Animated: the skinned mesh
            };

            int m_count;
            GpuModel m_model;
            FlowField m_field;
            std::vector<Character> m_characters;
            std::vector<Entity> m_visible;
            Entity m_camera;
        };

        // A screen of a 2000x500 level, with walkers that run into its walls, fall through its gaps and trip
        // its triggers
        class LevelScene final : public FrameScene {
        public:
            explicit LevelScene(bool quick)
                : FrameScene(quick ? 5 : 60, quick ? 15 : 240), m_count(quick ? 100 : 2000) {}

        private:
            static constexpr float kTile = 16.0f;
            static constexpr glm::vec2 kHalfSize{5.0f, 7.0f};

            bool onInit() override {
                m_map = Tilemap({2000, 500}, {16, 16});
                const int back = m_map.addLayer("back");
                const int ground = m_map.addLayer("ground");
                for (int y = 0; y < m_map.size().y; ++y) {
                    for (int x = 0; x < m_map.size().x; ++x) {
                        const std::size_t tile = static_cast<std::size_t>(y * m_map.size().x + x);
                        m_map.layer(back).tiles[tile] = 1 + hash2i(x, y, 0) % 16;
                        const bool floor = y % 6 == 5 && (x + 7 * y) % 23 > 1;
                        const bool wall = x % 40 == 0 && y % 6 > 2;
                        if (floor || wall) m_map.layer(ground).tiles[tile] = 17 + hash2i(x, y, 1) % 8;
                    }
                }
                Tileset tiles;
                tiles.tileCount = 32;
                tiles.columns = 8;
                tiles.tileSize = {16, 16};
                tiles.imageSize = {128, 64};
                tiles.animations[3] = {{4, 0.2f}, {5, 0.2f}};
                m_map.tilesets.push_back(tiles);
                m_tiles = tileCollisionFromTilemap(m_map, ground, [](std::uint32_t id) {
                    return id ? TileShape::solid() : TileShape::empty();
                });

                m_sheet = SpriteSheet::grid({128, 128}, {16, 16});
                m_sheet.addAnimation({"run", {0, 1, 2, 3, 4, 5}, {}, AnimationMode::Loop});
                m_batchCamera.position = m_map.pixelSize() * 0.5f;

                Registry& registry = world().registry();
                Pcg32 rng(493);
                const glm::vec2 corner = m_batchCamera.position - m_batchCamera.viewport * 0.5f;
                for (int i = 0; i < m_count; ++i) {
                    const Entity entity = registry.create();
                    const float row = 6.0f * static_cast<float>(rng.range(0, 7)) + 2.0f;
                    registry.add<Transform>(entity).position = {
                        corner.x + between(rng, 0.0f, m_batchCamera.viewport.x), corner.y + row * kTile,
                        0.0f};
                    registry.add<Walker>(entity).velocity.x = rng.chance(0.5f) ? 60.0f : -60.0f;
                    SpriteAnimator& animator = registry.add<SpriteAnimator>(entity);
                    animator.play(m_sheet.animation("run"));
                    animator.speed = between(rng, 0.8f, 1.2f);
                    Collider2D collider = Collider2D::box(kHalfSize);
                    collider.layer = kWalkers;
                    collider.mask = kTriggers;
                    registry.add<Collider2D>(entity, collider);
                }
                for (int i = 0; i < 40; ++i) {
                    const Entity entity = registry.create();
                    registry.add<Transform>(entity).position = {
                        corner.x + between(rng, 0.0f, m_batchCamera.viewport.x),
                        corner.y + between(rng, 0.0f, m_batchCamera.viewport.y), 0.0f};
                    Collider2D collider = Collider2D::box({24.0f, 24.0f}, true);
                    collider.layer = kTriggers;
                    collider.mask = kWalkers;
                    registry.add<Collider2D>(entity, collider);
                }

                world().addSystem(SystemPhase::Fixed, "walkers",
                                  [this](World& w, float dt) { stepWalkers(w.registry(), dt); });
                world().addSystem(SystemPhase::Fixed, "triggers", [this](World& w, float) {
                    m_colliders.syncFromRegistry(w.registry());
                    doNotOptimize(m_colliders.stepTriggers());
                });
                world().addSystem(SystemPhase::Update, "sprite animation", [](World& w, float dt) {
                    w.registry().each<SpriteAnimator>(
                        [dt](Entity, SpriteAnimator& animator) { animator.update(dt); });
                });
                return true;
            }

            void stepWalkers(Registry& registry, float dt) {
                registry.each<Transform, Walker>([&](Entity, Transform& transform, Walker& walker) {
                    const glm::vec2 center(transform.position);
                    walker.velocity.y += 900.0f * dt;
                    MoveOptions2D options;
                    options.grounded = walker.grounded;
                    const MoveResult2D moved = moveBox2D({center - kHalfSize, center + kHalfSize},
                                                         walker.velocity * dt, m_tiles, options);
                    transform.position = glm::vec3(moved.box.center(), 0.0f);
                    walker.grounded = moved.grounded;
                    if (moved.grounded || moved.hitCeiling) walker.velocity.y = 0.0f;
                    if (moved.hitLeft || moved.hitRight) walker.velocity.x = -walker.velocity.x;
                });
            }

            void onUpdate(float /*dt*/) override {
                const float t = static_cast<float>(time().elapsed());
                m_batchCamera.position = m_map.pixelSize() * 0.5f + glm::vec2(200.0f * std::sin(t), 0.0f);
            }

            void onRender() override {
                m_batch.clear();
                {
                    MGE_PROFILE_SCOPE(profiler(), "tilemap");
                    TilemapDrawOptions options;
                    options.time = static_cast<float>(time().elapsed());
                    drawTilemap(m_batch, m_map, m_textures, m_batchCamera, options);
                }
                {
                    MGE_PROFILE_SCOPE(profiler(), "sprites");
                    world().registry().each<Transform, Walker, SpriteAnimator>(
                        [&](Entity, Transform& transform, Walker& walker, SpriteAnimator& animator) {
                            SpriteDraw sprite;
                            sprite.flipX = walker.velocity.x < 0.0f;
                            m_batch.setLayer(walker.grounded ? 1 : 2);
                            drawSpriteFrame(m_batch, nullptr, m_sheet, animator.frame(),
                                            glm::vec2(transform.position), m_batchCamera, sprite);
                        });
                    m_batch.setLayer(0);
                }
                MGE_PROFILE_SCOPE(profiler(), "sort layers");
                m_batch.sortLayers();
                doNotOptimize(m_batch);
            }

            static constexpr std::uint32_t kWalkers = 1u;
            static constexpr std::uint32_t kTriggers = 2u;

            struct Walker {
                glm::vec2 velocity{0.0f};
                bool grounded = false;
            };

            int m_count;
            Tilemap m_map;
            TileCollisionMap m_tiles;
            CollisionWorld2D m_colliders;
            SpriteSheet m_sheet;
            Camera2D m_batchCamera;
            Batch2D m_batch;
            std::vector<const Texture2D*> m_textures{nullptr}; // White: only the CPU side matters here
        };

#endif // MGE_BENCH_HAS_GPU

        template <typename Scene> void addScene(BenchRunner& runner, const std::string& name) {
            runner.addReport(name, [name, quick = runner.isQuick()] {
                return std::make_unique<Scene>(quick)->measure(name);
            });
        }

    } // namespace

    void registerFrameBenchmarks(BenchRunner& runner) {
#if MGE_PROFILING // The times come from the profiler
        addScene<VoxelStreamingScene>(runner, "frame: voxel streaming");
#if defined(MGE_BENCH_HAS_GPU)
        addScene<CrowdScene>(runner, "frame: 1k characters");
        addScene<LevelScene>(runner, "frame: 2D level, 2k sprites");
#endif
        addScene<BodiesScene>(runner, "frame: 10k bodies");
#else
        (void)runner;
#endif
    }

} // namespace mge::bench
