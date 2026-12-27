#include "Bench.h"
#include "FrameScenes.h"

#include <mge/core/Particles.h>
#include <mge/core/LightGrid.h>
#include <mge/core/LocalLights.h>
#include <mge/core/Random.h>
#include <mge/core/Jobs.h>
#include <mge/core/Profiler.h>
#include <mge/core/TaskGraph.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/core/math/Geometry.h>
#include <mge/core/math/Lod.h>
#include <mge/core/math/OcclusionBuffer.h>
#include <mge/core/nav/FlowField.h>
#include <mge/core/nav/GridHierarchy.h>
#include <mge/core/nav/GridPath.h>
#include <mge/core/nav/NavAgent.h>
#include <mge/core/nav/NavMesh.h>
#include <mge/core/2d/SpriteSheet.h>
#include <mge/core/2d/Tilemap.h>
#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Skeleton.h>
#include <mge/core/anim/SpringBones.h>
#include <mge/physics/MeshCollider.h>
#include <mge/physics/Collision2D.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/PhysicsWorld2D.h>
#include <mge/physics/RigidBody.h>
#include <mge/physics/SoftBody.h>
#include <mge/physics/SpatialHash.h>
#include <mge/physics/Vehicle.h>
#include <mge/physics/VoxelCollision.h>
#include <mge/physics/VoxelRaycast.h>
#include <mge/procgen/Noise.h>
#include <mge/procgen/Primitives.h>
#include <mge/voxel/Block.h>
#include <mge/voxel/Chunk.h>
#include <mge/voxel/ChunkMesher.h>
#include <mge/voxel/ChunkSnapshot.h>
#include <mge/voxel/ChunkStreamer.h>
#include <mge/voxel/VoxelWorld.h>

#if defined(MGE_BENCH_HAS_GPU)
#include <mge/gpu/GpuDevice.h>
#include <mge/gpu/GpuNoiseField.h>
#include <mge/graphics/InstanceBuffer.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/TilemapDraw.h>
#include <glm/gtc/matrix_transform.hpp>
#include <SDL3/SDL.h>
#endif

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <thread>
#include <vector>

using namespace mge;
using namespace mge::bench;

namespace {

    // --- 0) Core benchmarks ---
    void registerCoreBenchmarks(BenchRunner& runner) {
        const int count = runner.isQuick() ? 10000 : 100000;
        auto profiler = std::make_shared<Profiler>();
        profiler->beginFrame();

        // Register typical names to populate m_entries with a realistic frame
        const char* const kWarmupScopes[] = {"frame",     "modules.begin", "fixed",      "update",
                                             "streaming", "render",        "modules.end"};
        for (const char* name : kWarmupScopes) {
            profiler->begin(name);
            profiler->end();
        }

        runner.add("core: profiler scope", "ns/scope", count, [profiler, count] {
            for (int i = 0; i < count; ++i) {
                MGE_PROFILE_SCOPE(*profiler, "update");
            }
            doNotOptimize(profiler);
        });
        runner.add("core: profiler scope, looked up by name", "ns/scope", count, [profiler, count] {
            for (int i = 0; i < count; ++i) {
                const ScopedTimer timer(*profiler, "update");
            }
            doNotOptimize(profiler);
        });
    }

    // --- 0b) Job system (#495) ---
    void registerJobBenchmarks(BenchRunner& runner) {
        // Only arithmetic, so only the number of cores limits it. The threads of some machines share a core:
        // the last one tells how much 4 of them can do there.
        const std::size_t items = runner.isQuick() ? 2000 : 20000;
        constexpr std::size_t kGrain = 50;
        auto results = std::make_shared<std::vector<std::uint32_t>>(items);
        const auto work = [results](std::size_t first, std::size_t last) {
            for (std::size_t i = first; i < last; ++i) {
                std::uint32_t x = static_cast<std::uint32_t>(i);
                for (int k = 0; k < 1000; ++k) x = x * 1664525u + 1013904223u;
                (*results)[i] = x;
            }
        };
        auto jobs = std::make_shared<JobSystem>(3); // And this thread
        runner.add("jobs: loop of 1 us items, 1 thread", "ns/item", items, [=] {
            parallelFor(nullptr, items, kGrain, work);
            doNotOptimize(results);
        });
        runner.add("jobs: loop of 1 us items, parallelFor on 4 threads", "ns/item", items, [=] {
            jobs->parallelFor(items, kGrain, work);
            doNotOptimize(results);
        });
        runner.add("jobs: loop of 1 us items, 4 std::threads", "ns/item", items, [=] {
            std::atomic<std::size_t> next{0};
            const auto blocks = [&] {
                for (std::size_t first = next.fetch_add(kGrain); first < items;
                     first = next.fetch_add(kGrain)) {
                    work(first, std::min(first + kGrain, items));
                }
            };
            std::vector<std::thread> threads;
            for (int i = 0; i < 3; ++i) threads.emplace_back(blocks);
            blocks();
            for (std::thread& thread : threads) thread.join();
            doNotOptimize(results);
        });

        // What each thing costs by itself
        const int count = runner.isQuick() ? 200 : 2000;
        runner.add("jobs: parallelFor, 16 empty blocks", "ns/loop", count, [=] {
            for (int i = 0; i < count; ++i) jobs->parallelFor(16, 1, [](std::size_t, std::size_t) {});
        });
        runner.add("jobs: JobGroup of empty jobs", "ns/job", count, [=] {
            JobGroup group(*jobs);
            for (int i = 0; i < count; ++i) group.run([] {});
            group.wait();
        });
        runner.add("jobs: background jobs, run and waitIdle", "ns/job", count, [=] {
            for (int i = 0; i < count; ++i) jobs->run([] {});
            jobs->waitIdle();
        });
        runner.add("jobs: submit and get its future", "ns/job", count, [=] {
            for (int i = 0; i < count; ++i) jobs->submit([] {}).get();
        });
        auto graph = std::make_shared<TaskGraph>(); // 10 steps of 4 tasks
        std::vector<TaskGraph::Task> step;
        for (int i = 0; i < 10; ++i) {
            std::vector<TaskGraph::Task> next;
            for (int k = 0; k < 4; ++k) next.push_back(graph->add([] {}, step));
            step = next;
        }
        const int runs = count / 40;
        runner.add("jobs: TaskGraph of empty tasks", "ns/task", runs * graph->size(), [=] {
            for (int i = 0; i < runs; ++i) graph->run(jobs.get());
        });
    }

    // --- 1) Noise benchmarks ---
    void registerNoiseBenchmarks(BenchRunner& runner) {
        const int count = runner.isQuick() ? 100000 : 1000000;
        const Noise noise(1337);
        FractalSettings fractal;

        runner.add("noise: perlin 2D", "ns/sample", count, [=] {
            float sum = 0.0f;
            for (int i = 0; i < count; ++i) {
                const float x = static_cast<float>(i) * 0.0137f;
                sum += noise.perlin(x, x * 0.71f + 3.1f);
            }
            doNotOptimize(sum);
        });

        runner.add("noise: simplex 2D", "ns/sample", count, [=] {
            float sum = 0.0f;
            for (int i = 0; i < count; ++i) {
                const float x = static_cast<float>(i) * 0.0137f;
                sum += noise.simplex(x, x * 0.71f + 3.1f);
            }
            doNotOptimize(sum);
        });

        runner.add("noise: perlin 3D", "ns/sample", count, [=] {
            float sum = 0.0f;
            for (int i = 0; i < count; ++i) {
                const float x = static_cast<float>(i) * 0.0137f;
                sum += noise.perlin(x, x * 0.71f + 3.1f, x * 0.37f - 1.9f);
            }
            doNotOptimize(sum);
        });

        runner.add("noise: simplex 3D", "ns/sample", count, [=] {
            float sum = 0.0f;
            for (int i = 0; i < count; ++i) {
                const float x = static_cast<float>(i) * 0.0137f;
                sum += noise.simplex(x, x * 0.71f + 3.1f, x * 0.37f - 1.9f);
            }
            doNotOptimize(sum);
        });

        runner.add("noise: fbm simplex 2D", "ns/sample", count, [=] {
            float sum = 0.0f;
            for (int i = 0; i < count; ++i) {
                const float x = static_cast<float>(i) * 0.0137f;
                sum += noise.fbm(NoiseType::Simplex, x, x * 0.71f + 3.1f, fractal);
            }
            doNotOptimize(sum);
        });

        // CPU fbm 64³ vs GPU fbm 64³
        constexpr int kDim = 64;
        constexpr int kTotalSamples = kDim * kDim * kDim;
        const glm::vec3 origin(0.0f);
        const glm::vec3 scale(0.05f);

        runner.add("noise: CPU fbm 64^3", "ns/field", 1, [=] {
            std::vector<float> data(static_cast<std::size_t>(kTotalSamples));
            for (int z = 0; z < kDim; ++z) {
                for (int y = 0; y < kDim; ++y) {
                    for (int x = 0; x < kDim; ++x) {
                        const glm::vec3 pos = origin + glm::vec3(x, y, z) * scale;
                        data[static_cast<std::size_t>(x + y * kDim + z * (kDim * kDim))] =
                            noise.fbm(NoiseType::Simplex, pos.x, pos.y, pos.z, fractal);
                    }
                }
            }
            doNotOptimize(data.data());
        });

        // The same field a row at a time (#501)
        runner.add("noise: CPU fbm 64^3, fbmBatch", "ns/field", 1, [=] {
            std::vector<float> data(static_cast<std::size_t>(kTotalSamples));
            std::array<float, kDim> xs{}, ys{}, zs{};
            for (int x = 0; x < kDim; ++x)
                xs[static_cast<std::size_t>(x)] = origin.x + static_cast<float>(x) * scale.x;
            for (int z = 0; z < kDim; ++z) {
                zs.fill(origin.z + static_cast<float>(z) * scale.z);
                for (int y = 0; y < kDim; ++y) {
                    ys.fill(origin.y + static_cast<float>(y) * scale.y);
                    noise.fbmBatch(NoiseType::Simplex, xs.data(), ys.data(), zs.data(),
                                   data.data() + static_cast<std::size_t>(y * kDim + z * (kDim * kDim)), kDim,
                                   fractal);
                }
            }
            doNotOptimize(data.data());
        });
        const std::vector<float> batchX = [] {
            std::vector<float> xs(4096);
            for (std::size_t i = 0; i < xs.size(); ++i) xs[i] = static_cast<float>(i) * 0.13f;
            return xs;
        }();
        const std::vector<float> batchY(batchX.rbegin(), batchX.rend());
        for (const auto& [name, type] :
             {std::pair("value", NoiseType::Value), std::pair("perlin", NoiseType::Perlin),
              std::pair("simplex", NoiseType::Simplex)}) {
            runner.add(std::string("noise: ") + name + " 2D, batch", "ns/sample", batchX.size(),
                       [noise, batchX, batchY, noiseType = type] {
                           std::array<float, 4096> out;
                           noise.sample(noiseType, batchX.data(), batchY.data(), out.data(), out.size());
                           doNotOptimize(out);
                       });
            runner.add(std::string("noise: ") + name + " 3D, batch", "ns/sample", batchX.size(),
                       [noise, batchX, batchY, noiseType = type] {
                           std::array<float, 4096> out;
                           noise.sample(noiseType, batchX.data(), batchY.data(), batchX.data(), out.data(),
                                        out.size());
                           doNotOptimize(out);
                       });
        }

#if defined(MGE_BENCH_HAS_GPU)
        const char* const gpuName = "noise: GPU fbm 64^3 incl. download";
        if (!runner.selects(gpuName)) return; // Without the time it takes to create a GPU device
        if (!std::getenv("SDL_VIDEODRIVER")) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        if (SDL_InitSubSystem(SDL_INIT_VIDEO)) {
            GpuDeviceOptions options;
            options.debug = false;
            std::unique_ptr<GpuDevice> devicePtr = GpuDevice::create(options);
            if (devicePtr) {
                auto device = std::shared_ptr<GpuDevice>(std::move(devicePtr));
                auto field = std::make_shared<GpuNoiseField>(*device, noise);
                GpuNoiseFieldDesc desc;
                desc.width = kDim;
                desc.height = kDim;
                desc.depth = kDim;
                desc.origin = origin;
                desc.scale = scale;
                desc.fractal = fractal;

                runner.add(gpuName, "ns/field", 1, [device, field, desc] {
                    field->generate(desc);
                    const std::vector<float> data = field->download();
                    doNotOptimize(data.data());
                });
            }
        }
#endif
    }

    // --- 2) ECS benchmarks ---
    struct Position {
        float x = 0.0f, y = 0.0f, z = 0.0f;
    };
    struct Velocity {
        float x = 1.0f, y = 0.5f, z = 0.25f;
    };

    void registerEcsBenchmarks(BenchRunner& runner) {
        const int count = runner.isQuick() ? 10000 : 100000;
        auto registry = std::make_shared<Registry>();
        for (int i = 0; i < count; ++i) {
            Entity e = registry->create();
            registry->add<Position>(e, Position{float(i), 0.0f, 0.0f});
            registry->add<Velocity>(e, Velocity{1.0f, 0.5f, 0.25f});
        }

        const std::string ecsBenchName =
            "ecs: iterate " + std::to_string(count) + " entities with 2 components";
        runner.add(ecsBenchName, "ns/entity", count, [registry] {
            registry->each<Position, Velocity>([](Entity, Position& p, Velocity& v) {
                p.x += v.x * 0.016f;
                p.y += v.y * 0.016f;
                p.z += v.z * 0.016f;
            });
            doNotOptimize(*registry);
        });

        // The same with the two components in a group (#502), and with components registered at run time
        const auto grouped = std::make_shared<Registry>();
        grouped->group<Position, Velocity>();
        for (int i = 0; i < count; ++i) {
            const Entity e = grouped->create();
            grouped->add<Position>(e, Position{static_cast<float>(i), 0.0f, 0.0f});
            grouped->add<Velocity>(e, Velocity{1.0f, 0.5f, 0.25f});
        }
        runner.add("ecs: iterate a group of 2 components", "ns/entity", count, [grouped] {
            grouped->each<Position, Velocity>([](Entity, Position& p, Velocity& v) {
                p.x += v.x * 0.016f;
                p.y += v.y * 0.016f;
                p.z += v.z * 0.016f;
            });
            doNotOptimize(*grouped);
        });
        for (const bool asGroup : {false, true}) {
            const auto runtime = std::make_shared<Registry>();
            const std::array<ComponentTypeId, 2> types = {
                runtime->registerRuntimeComponent("Position", sizeof(Position), alignof(Position)),
                runtime->registerRuntimeComponent("Velocity", sizeof(Velocity), alignof(Velocity))};
            if (asGroup) runtime->groupRaw(types.data(), types.size());
            for (int i = 0; i < count; ++i) {
                const Entity e = runtime->create();
                for (const ComponentTypeId type : types) runtime->addRaw(e, type);
            }
            runner.add(asGroup ? "ecs: iterate a group of 2 runtime components"
                               : "ecs: iterate 2 runtime components",
                       "ns/entity", count, [runtime, types] {
                           runtime->eachRaw(types, [](Entity, void** data) {
                               static_cast<Position*>(data[0])->x += static_cast<Velocity*>(data[1])->x;
                           });
                           doNotOptimize(*runtime);
                       });
        }

        // Systems that declare what they use (#496): 4 that don't touch the same
        const auto fourSystems = [count](JobSystem* jobs) {
            auto world = std::make_shared<World>();
            const std::array<ComponentTypeId, 4> types = {
                world->registry().registerRuntimeComponent("A", sizeof(std::uint32_t), 4),
                world->registry().registerRuntimeComponent("B", sizeof(std::uint32_t), 4),
                world->registry().registerRuntimeComponent("C", sizeof(std::uint32_t), 4),
                world->registry().registerRuntimeComponent("D", sizeof(std::uint32_t), 4)};
            for (int i = 0; i < count / 100; ++i) {
                const Entity entity = world->registry().create();
                for (const ComponentTypeId type : types) world->registry().addRaw(entity, type);
            }
            for (const ComponentTypeId type : types) {
                world->addSystem(SystemPhase::Update, "system", SystemAccess().writesRuntime(type),
                                 [type](World& w, float) {
                                     w.registry().eachRaw(&type, 1, [](Entity, void** data) {
                                         std::uint32_t& x = *static_cast<std::uint32_t*>(data[0]);
                                         for (int k = 0; k < 500; ++k) x = x * 1664525u + 1013904223u;
                                     });
                                 });
            }
            return [world, jobs] {
                world->run(SystemPhase::Update, 0.016f, jobs);
                doNotOptimize(*world);
            };
        };
        auto systemJobs = std::make_shared<JobSystem>(3); // And this thread
        runner.add("ecs: 4 systems without conflicts, 1 thread", "ns/system", 4, fourSystems(nullptr));
        runner.add("ecs: 4 systems without conflicts, 4 threads", "ns/system", 4,
                   [systemJobs, run = fourSystems(systemJobs.get())] { run(); });

        runner.add("ecs: runtime component add", "ns/entity", count, [count] {
            Registry rawReg;
            const ComponentTypeId posId =
                rawReg.registerRuntimeComponent("RawPos", sizeof(Position), alignof(Position));
            for (int i = 0; i < count; ++i) {
                Entity e = rawReg.create();
                auto* p = static_cast<Position*>(rawReg.addRaw(e, posId));
                p->x = static_cast<float>(i);
            }
            doNotOptimize(rawReg);
        });

        auto rawRegistry = std::make_shared<Registry>();
        const ComponentTypeId rawPosId =
            rawRegistry->registerRuntimeComponent("RawPos", sizeof(Position), alignof(Position));
        const ComponentTypeId rawVelId =
            rawRegistry->registerRuntimeComponent("RawVel", sizeof(Velocity), alignof(Velocity));
        for (int i = 0; i < count; ++i) {
            Entity e = rawRegistry->create();
            auto* p = static_cast<Position*>(rawRegistry->addRaw(e, rawPosId));
            p->x = static_cast<float>(i);
            auto* v = static_cast<Velocity*>(rawRegistry->addRaw(e, rawVelId));
            v->x = 1.0f;
            v->y = 0.5f;
            v->z = 0.25f;
        }

        runner.add("ecs: runtime eachRaw", "ns/entity", count, [rawRegistry, rawPosId, rawVelId] {
            const ComponentTypeId types[2] = {rawPosId, rawVelId};
            rawRegistry->eachRaw(types, 2, [](Entity, void** ptrs) {
                auto* p = static_cast<Position*>(ptrs[0]);
                const auto* v = static_cast<const Velocity*>(ptrs[1]);
                p->x += v->x * 0.016f;
                p->y += v->y * 0.016f;
                p->z += v->z * 0.016f;
            });
            doNotOptimize(*rawRegistry);
        });
    }

    // --- 3) Voxel benchmarks ---
    class BenchTerrainGenerator : public TerrainGenerator {
    public:
        explicit BenchTerrainGenerator(BlockId stone, BlockId air = 0, std::uint32_t seed = 1337)
            : m_stone(stone), m_air(air), m_noise(seed) {}

        void generate(const ChunkCoord& coord, ChunkData& chunk) const override {
            const glm::ivec3 origin = chunkOrigin(coord);
            for (int z = 0; z < kChunkSize; ++z) {
                for (int x = 0; x < kChunkSize; ++x) {
                    const int wx = origin.x + x;
                    const int wz = origin.z + z;
                    const float h = m_noise.simplex(wx * 0.02f, wz * 0.02f) * 16.0f + 16.0f;
                    const int height = static_cast<int>(std::floor(h));
                    for (int y = 0; y < kChunkSize; ++y) {
                        const int wy = origin.y + y;
                        if (wy <= height) {
                            const float cave = m_noise.simplex(wx * 0.05f, wy * 0.05f, wz * 0.05f);
                            if (cave > 0.3f && wy < height) {
                                chunk.set(x, y, z, m_air);
                            } else {
                                chunk.set(x, y, z, m_stone);
                            }
                        } else {
                            chunk.set(x, y, z, m_air);
                        }
                    }
                }
            }
        }

    private:
        BlockId m_stone;
        BlockId m_air;
        Noise m_noise;
    };

    void convergeStreamer(ChunkStreamer& streamer, const ChunkCoord& center) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (std::chrono::steady_clock::now() < deadline) {
            streamer.update(center);
            if (streamer.idle()) {
                return;
            }
            const StreamingStats stats = streamer.stats();
            if (stats.pendingGenerate + stats.pendingMesh > 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
    }

    void registerVoxelBenchmarks(BenchRunner& runner) {
        auto registry = std::make_shared<BlockRegistry>();
        BlockDesc stoneDesc;
        stoneDesc.name = "stone";
        stoneDesc.shape = BlockShape::Cube;
        stoneDesc.layer = RenderLayer::Opaque;
        stoneDesc.color = {0.6f, 0.6f, 0.6f, 1.0f};
        const BlockId stoneId = registry->add(stoneDesc);

        auto gen = std::make_shared<BenchTerrainGenerator>(stoneId);

        // a) generate 16^3 chunk
        runner.add("voxel: generate chunk 16^3", "ns/voxel", kChunkVolume, [gen] {
            ChunkData chunk;
            gen->generate({0, 0, 0}, chunk);
            doNotOptimize(chunk);
        });

        // a2) bulk whole-chunk buffer fill vs per-block set()
        const std::array<BlockId, kChunkVolume> bulkSrc = [&] {
            ChunkData tmp;
            gen->generate({0, 0, 0}, tmp);
            return tmp.blocks();
        }();
        runner.add("voxel: fill chunk bulk memcpy 16^3", "ns/voxel", kChunkVolume, [&bulkSrc] {
            ChunkData chunk;
            std::memcpy(chunk.blocks().data(), bulkSrc.data(), bulkSrc.size() * sizeof(BlockId));
            doNotOptimize(chunk);
        });
        runner.add("voxel: fill chunk per-block set 16^3", "ns/voxel", kChunkVolume, [&bulkSrc] {
            ChunkData chunk;
            for (int y = 0; y < kChunkSize; ++y) {
                for (int z = 0; z < kChunkSize; ++z) {
                    for (int x = 0; x < kChunkSize; ++x) {
                        chunk.set(x, y, z, bulkSrc[ChunkData::index(x, y, z)]);
                    }
                }
            }
            doNotOptimize(chunk);
        });

        // Setup world with generated chunks to capture snapshot
        auto world =
            std::make_shared<VoxelWorld>(*registry, std::make_unique<BenchTerrainGenerator>(stoneId));
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    world->loadChunk({dx, dy, dz});
                }
            }
        }
        const ChunkSnapshot snapshot = ChunkSnapshot::capture(*world, {0, 0, 0});

        // b) mesh chunk with buildChunkMesh (greedy on/off, AO on/off). One mesh takes microseconds, so a
        // run makes several: on its own, the first one mostly measures cold caches.
        constexpr std::uint64_t kMeshesPerRun = 32;
        for (const bool ambientOcclusion : {false, true}) {
            for (const bool greedy : {false, true}) {
                const std::string name = std::string("voxel: mesh chunk (greedy=") + (greedy ? "on" : "off") +
                                         ", AO=" + (ambientOcclusion ? "on" : "off") + ")";
                runner.add(name, "ns/mesh", kMeshesPerRun, [=] {
                    ChunkMeshOptions opt;
                    opt.greedy = greedy;
                    opt.ambientOcclusion = ambientOcclusion;
                    for (std::uint64_t i = 0; i < kMeshesPerRun; ++i) {
                        const ChunkMesh mesh = buildChunkMesh(snapshot, *registry, opt);
                        doNotOptimize(mesh);
                    }
                });
            }
        }

        // c) ChunkStreamer load 8-chunk radius (sync vs async JobSystem)
        const int radius = runner.isQuick() ? 3 : 8;
        const std::uint64_t chunkCount = static_cast<std::uint64_t>((2 * radius + 1) * (2 * radius + 1));

        runner.add("voxel: streamer load 8-radius sync", "ns/chunk", chunkCount, [=] {
            VoxelWorld streamWorld(*registry, std::make_unique<BenchTerrainGenerator>(stoneId));
            StreamingSettings settings;
            settings.loadRadius = radius;
            settings.meshRadius = radius - 1;
            settings.unloadMargin = 2;
            settings.minChunkY = 0;
            settings.maxChunkY = 0;
            settings.maxResultsPerUpdate = 512;
            ChunkStreamer streamer(streamWorld, settings, nullptr);
            convergeStreamer(streamer, {0, 0, 0});
            doNotOptimize(streamWorld);
        });

        runner.add("voxel: streamer load 8-radius async (JobSystem)", "ns/chunk", chunkCount, [=] {
            VoxelWorld streamWorld(*registry, std::make_unique<BenchTerrainGenerator>(stoneId));
            StreamingSettings settings;
            settings.loadRadius = radius;
            settings.meshRadius = radius - 1;
            settings.unloadMargin = 2;
            settings.minChunkY = 0;
            settings.maxChunkY = 0;
            settings.maxResultsPerUpdate = 512;
            JobSystem jobs;
            ChunkStreamer streamer(streamWorld, settings, &jobs);
            convergeStreamer(streamer, {0, 0, 0});
            doNotOptimize(streamWorld);
        });
    }

    // --- 4) Physics benchmarks ---
    void registerPhysicsBenchmarks(BenchRunner& runner) {
        // a) moveAabb calls on a heightmap
        const int moveCalls = runner.isQuick() ? 1000 : 10000;
        const SolidQuery heightmap = [](const glm::ivec3& p) { return p.y <= 10 + (p.x % 3); };
        const std::string moveBenchName =
            "physics: moveAabb " + std::to_string(moveCalls) + " calls on heightmap";

        runner.add(moveBenchName, "ns/call", moveCalls, [=] {
            MoveResult lastRes;
            for (int i = 0; i < moveCalls; ++i) {
                const glm::vec3 center(static_cast<float>(i % 100), 12.0f,
                                       static_cast<float>((i / 100) % 100));
                const Aabb box = Aabb::fromCenterExtents(center, glm::vec3(0.3f, 0.9f, 0.3f));
                const glm::vec3 delta(0.2f, -2.5f, 0.1f);
                lastRes = moveAabb(box, delta, heightmap);
            }
            doNotOptimize(lastRes);
        });

        // b) raycastVoxels
        const int rayCount = runner.isQuick() ? 1000 : 10000;
        auto rayReg = std::make_shared<BlockRegistry>();
        BlockDesc stone;
        stone.name = "stone";
        stone.shape = BlockShape::Cube;
        const BlockId stoneId = rayReg->add(stone);
        auto rayWorld = std::make_shared<VoxelWorld>(*rayReg);
        // Put a solid layer from y = -5 to y = 5
        for (int z = -2; z <= 2; ++z) {
            for (int x = -2; x <= 2; ++x) {
                ChunkData& c = rayWorld->loadChunk({x, 0, z});
                for (int ly = 0; ly < 6; ++ly) {
                    for (int lz = 0; lz < kChunkSize; ++lz) {
                        for (int lx = 0; lx < kChunkSize; ++lx) {
                            c.set(lx, ly, lz, stoneId);
                        }
                    }
                }
            }
        }

        const std::string rayBenchName = "physics: raycastVoxels " + std::to_string(rayCount) + " rays";
        runner.add(rayBenchName, "ns/ray", rayCount, [rayReg, rayWorld, rayCount] {
            std::optional<VoxelRaycastHit> lastHit;
            for (int i = 0; i < rayCount; ++i) {
                const float ox = static_cast<float>((i * 7) % 30) - 15.0f;
                const float oz = static_cast<float>((i * 13) % 30) - 15.0f;
                const Ray ray{glm::vec3(ox, 25.0f, oz), glm::vec3(0.0f, -1.0f, 0.0f)};
                lastHit = raycastVoxels(*rayWorld, ray, 50.0f);
            }
            doNotOptimize(lastHit);
        });

        // c) PhysicsWorld::step with bodies on a floor
        const int bodyCount = runner.isQuick() ? 50 : 500;
        const SolidQuery floorQuery = [](const glm::ivec3& p) { return p.y <= 0; };
        auto world = std::make_shared<PhysicsWorld>(PhysicsSettings{}, floorQuery);
        auto reg = std::make_shared<Registry>();
        for (int i = 0; i < bodyCount; ++i) {
            Entity e = reg->create();
            const float x = static_cast<float>(i % 25) * 1.5f - 18.0f;
            const float z = static_cast<float>(i / 25) * 1.5f - 15.0f;
            const float y = 2.0f + static_cast<float>(i % 5) * 1.0f;
            reg->add<Transform>(e, Transform{glm::vec3(x, y, z)});
            RigidBody rb;
            rb.shape = ShapeType::Box;
            rb.halfExtents = glm::vec3(0.45f);
            rb.mass = 1.0f;
            reg->add<RigidBody>(e, rb);
        }

        const std::string pwBenchName =
            "physics: PhysicsWorld::step " + std::to_string(bodyCount) + " bodies x60";
        constexpr int kSteps = 60;
        const std::uint64_t pwItemsPerRun = static_cast<std::uint64_t>(bodyCount) * kSteps;

        runner.add(pwBenchName, "ns/body", pwItemsPerRun, [world, reg] {
            for (int s = 0; s < kSteps; ++s) {
                world->step(*reg, 1.0f / 60.0f);
            }
            doNotOptimize(*reg);
        });

        // c2) The same bodies when they rotate, and in a heap (#507)
        for (const auto& [heap, sleep] : {std::pair(false, false), {true, false}, {true, true}}) {
            PhysicsSettings settings;
            settings.sleepVelocity = sleep ? settings.sleepVelocity : 0.0f; // Asleep or as if just disturbed
            auto rotating = std::make_shared<PhysicsWorld>(settings, floorQuery);
            auto bodies = std::make_shared<Registry>();
            const int columns = heap ? 8 : 25;
            const float spacing = heap ? 0.95f : 1.5f;
            for (int i = 0; i < bodyCount; ++i) {
                const Entity e = bodies->create();
                const int layer = heap ? i / (columns * columns) : 0;
                const int row = heap ? (i / columns) % columns : i / columns;
                const glm::vec3 position(static_cast<float>(i % columns) * spacing,
                                         2.0f + static_cast<float>(heap ? layer : i % 5),
                                         static_cast<float>(row) * spacing);
                bodies->add<Transform>(e, position,
                                       glm::angleAxis(0.1f * static_cast<float>(i), glm::vec3(0, 1, 0)));
                bodies->add<RigidBody>(e, RigidBody::box(glm::vec3(0.45f)));
            }
            for (int s = 0; s < (sleep ? 900 : 240); ++s) { // At rest, or almost
                rotating->step(*bodies, 1.0f / 60.0f);
            }
            runner.add("physics: PhysicsWorld::step " + std::to_string(bodyCount) + " rotating bodies " +
                           (sleep  ? "asleep in a heap"
                            : heap ? "in a heap"
                                   : "on the floor"),
                       "ns/body", static_cast<std::uint64_t>(bodyCount) * 10, [rotating, bodies] {
                           for (int s = 0; s < 10; ++s) {
                               rotating->step(*bodies, 1.0f / 60.0f);
                           }
                           doNotOptimize(*bodies);
                       });
        }

        // c3) Chains of ten links that swing (#509)
        const int linkCount = runner.isQuick() ? 100 : 1000;
        PhysicsSettings swinging;
        swinging.sleepVelocity = 0.0f;
        auto hanging = std::make_shared<PhysicsWorld>(swinging);
        auto links = std::make_shared<Registry>();
        Entity previous = kNullEntity;
        for (int i = 0; i < linkCount; ++i) {
            const glm::vec3 top(static_cast<float>(i % 10), 0.0f, static_cast<float>(i / 10) * 2.0f);
            const Entity e = links->create();
            links->add<Transform>(e).position = top + glm::vec3(0.5f, 0.0f, 0.0f);
            links->add<RigidBody>(e, RigidBody::capsule(0.1f, 0.8f));
            BallJointDesc joint;
            joint.anchor = top;
            hanging->addBallJoint(*links, e, i % 10 == 0 ? kNullEntity : previous, joint);
            previous = e;
        }
        runner.add("physics: PhysicsWorld::step " + std::to_string(linkCount) + " links of chains", "ns/link",
                   static_cast<std::uint64_t>(linkCount) * 10, [hanging, links] {
                       for (int s = 0; s < 10; ++s) {
                           hanging->step(*links, 1.0f / 60.0f);
                       }
                       doNotOptimize(*links);
                   });

        // c4) The boxes of a 2D pyramid, straight or rotating (#510)
        const int rowCount = runner.isQuick() ? 9 : 30;
        for (const bool rotates : {false, true}) {
            auto flat = std::make_shared<PhysicsWorld2D>();
            flat->settings.sleepVelocity = 0.0f;
            auto colliders = std::make_shared<CollisionWorld2D>();
            auto boxes2D = std::make_shared<Registry>();
            auto floor = std::make_shared<TileCollisionMap>();
            floor->shape = [](const glm::ivec2& t) { return t.y >= 0 ? TileShape::solid() : TileShape{}; };
            const auto step = [flat, colliders, boxes2D, floor] {
                colliders->syncFromRegistry(*boxes2D);
                flat->step(*boxes2D, *colliders, floor.get(), 1.0f / 60.0f);
            };
            int boxCount2D = 0;
            for (int row = 0; row < rowCount; ++row) {
                for (int i = 0; i < rowCount - row; ++i, ++boxCount2D) {
                    const Entity e = boxes2D->create();
                    boxes2D->add<Transform>(e).position =
                        glm::vec3(static_cast<float>(i) * 1.1f + static_cast<float>(row) * 0.55f,
                                  -0.5f - static_cast<float>(row), 0.0f);
                    Collider2D box = Collider2D::box({0.5f, 0.5f});
                    box.rotates = rotates;
                    boxes2D->add<Collider2D>(e, box);
                    boxes2D->add<RigidBody2D>(e);
                }
            }
            for (int s = 0; s < 120; ++s) {
                step();
            }
            runner.add("physics: PhysicsWorld2D::step " + std::to_string(boxCount2D) +
                           (rotates ? " rotating bodies in a pyramid" : " straight bodies in a pyramid"),
                       "ns/body", static_cast<std::uint64_t>(boxCount2D) * 10, [step, boxes2D] {
                           for (int s = 0; s < 10; ++s) {
                               step();
                           }
                           doNotOptimize(*boxes2D);
                       });
        }

        // c5) Cars that drive in circles over a mesh (#511)
        const int carCount = runner.isQuick() ? 10 : 100;
        auto roads = std::make_shared<PhysicsWorld>();
        auto cars = std::make_shared<Registry>();
        const Entity plain = cars->create();
        cars->add<Transform>(plain);
        cars->add<RigidBody>(plain, RigidBody::staticMesh(std::make_shared<MeshCollider>(
                                        MeshCollider::fromMesh(primitives::plane(600.0f, 600.0f, 60, 60)))));
        for (int i = 0; i < carCount; ++i) {
            const Entity e = cars->create();
            cars->add<Transform>(e).position =
                glm::vec3(static_cast<float>(i % 10) - 4.5f, 0.0f, static_cast<float>(i / 10) - 4.5f) *
                    50.0f +
                glm::vec3(0.0f, 0.8f, 0.0f);
            cars->add<RigidBody>(e, RigidBody::box(glm::vec3(0.9f, 0.35f, 2.0f), 1200.0f));
            Vehicle car = Vehicle::car(1.6f, 2.6f, -0.1f, 0.35f);
            car.throttle = 0.5f;
            car.steer = 1.0f;
            cars->add<Vehicle>(e, car);
        }
        for (int s = 0; s < 240; ++s) {
            roads->step(*cars, 1.0f / 60.0f);
        }
        runner.add("physics: PhysicsWorld::step " + std::to_string(carCount) + " cars", "ns/car",
                   static_cast<std::uint64_t>(carCount) * 10, [roads, cars] {
                       for (int s = 0; s < 10; ++s) {
                           roads->step(*cars, 1.0f / 60.0f);
                       }
                       doNotOptimize(*cars);
                   });

        // Cloths that wave in the wind and ropes that swing (#512), so none of them sleeps
        const int softCount = runner.isQuick() ? 2 : 8;
        PhysicsSettings windy;
        windy.wind = {9.0f, 0.0f, 3.0f};
        auto air = std::make_shared<PhysicsWorld>(windy);
        auto softs = std::make_shared<Registry>();
        for (int i = 0; i < softCount; ++i) {
            const glm::vec3 corner(3.0f * static_cast<float>(i), 4.0f, 0.0f);
            SoftBody flag =
                SoftBody::cloth(corner, glm::vec3(1.5f, 0.0f, 0.0f), glm::vec3(0.0f, -1.5f, 0.0f), 21, 21);
            for (int row = 0; row < flag.rows; ++row) {
                flag.pin(flag.particle(0, row));
            }
            softs->add<SoftBody>(softs->create(), flag);
            SoftBody rope = SoftBody::rope(corner, corner + glm::vec3(2.0f, 0.0f, 0.0f), 41, 3.0f);
            rope.pin(0);
            softs->add<SoftBody>(softs->create(), rope);
        }
        for (int s = 0; s < 120; ++s) {
            air->step(*softs, 1.0f / 60.0f);
        }
        runner.add("physics: PhysicsWorld::step " + std::to_string(softCount) + " cloths (21x21) and ropes",
                   "ns/particle", static_cast<std::uint64_t>(softCount) * (21 * 21 + 41) * 10, [air, softs] {
                       for (int s = 0; s < 10; ++s) {
                           air->step(*softs, 1.0f / 60.0f);
                       }
                       doNotOptimize(*softs);
                   });

        // d) SpatialHash computePairs with boxes
        const int boxCount = runner.isQuick() ? 200 : 2000;
        auto hash = std::make_shared<SpatialHash>(2.0f);
        auto boxes = std::make_shared<std::vector<Aabb>>(static_cast<std::size_t>(boxCount));
        for (int i = 0; i < boxCount; ++i) {
            const float x = static_cast<float>(i % 40) * 1.5f;
            const float y = static_cast<float>((i / 40) % 10) * 1.5f;
            const float z = static_cast<float>(i / 400) * 1.5f;
            (*boxes)[static_cast<std::size_t>(i)] =
                Aabb::fromCenterExtents(glm::vec3(x, y, z), glm::vec3(0.5f));
        }

        const std::string shBenchName =
            "physics: SpatialHash computePairs " + std::to_string(boxCount) + " boxes";

        runner.add(shBenchName, "ns/box", boxCount, [hash, boxes, boxCount] {
            hash->clear();
            for (int i = 0; i < boxCount; ++i) {
                hash->insert(static_cast<std::uint32_t>(i), (*boxes)[static_cast<std::size_t>(i)]);
            }
            std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
            hash->computePairs(pairs);
            doNotOptimize(pairs);
        });

        // The same work shared out (#497), for more boxes
        auto many = std::make_shared<std::vector<Aabb>>();
        for (int i = 0; i < 20000; ++i) {
            const glm::vec3 cell(static_cast<float>(i % 100), static_cast<float>(i / 1000),
                                 static_cast<float>(i / 100 % 10));
            many->push_back(Aabb::fromCenterExtents(cell * 0.95f, glm::vec3(0.5f)));
        }
        auto jobs = std::make_shared<JobSystem>(3); // And this thread
        for (const bool parallel : {false, true}) {
            runner.add(std::string("physics: SpatialHash computePairs 20k boxes, ") +
                           (parallel ? "4 threads" : "1 thread"),
                       "ns/box", many->size(), [hash, many, jobs, parallel] {
                           hash->clear();
                           for (std::size_t i = 0; i < many->size(); ++i) {
                               hash->insert(static_cast<std::uint32_t>(i), (*many)[i]);
                           }
                           std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
                           hash->computePairs(pairs, parallel ? jobs.get() : nullptr);
                           doNotOptimize(pairs);
                       });
        }

        // e) MeshCollider BVH: 10k static triangles, 1k raycasts (#203)
        auto meshCollider = std::make_shared<MeshCollider>();
        constexpr int kGridSide = 71; // 71 * 71 * 2 = 10,082 triangles
        for (int gz = 0; gz < kGridSide; ++gz) {
            for (int gx = 0; gx < kGridSide; ++gx) {
                const float x0 = static_cast<float>(gx);
                const float z0 = static_cast<float>(gz);
                const float y0 = std::sin(x0 * 0.2f) * std::cos(z0 * 0.2f);
                const glm::vec3 v0(x0, y0, z0);
                const glm::vec3 v1(x0 + 1.0f, y0, z0);
                const glm::vec3 v2(x0 + 1.0f, y0, z0 + 1.0f);
                const glm::vec3 v3(x0, y0, z0 + 1.0f);
                meshCollider->addTriangle(v0, v2, v1);
                meshCollider->addTriangle(v0, v3, v2);
            }
        }
        meshCollider->build();

        constexpr int kMeshRayCount = 1000;
        runner.add("physics: MeshCollider BVH 1k raycasts (10k tris)", "ns/ray", kMeshRayCount,
                   [meshCollider] {
                       std::optional<MeshRaycastHit> lastHit;
                       for (int i = 0; i < kMeshRayCount; ++i) {
                           const float ox = static_cast<float>((i * 17) % kGridSide) + 0.35f;
                           const float oz = static_cast<float>((i * 29) % kGridSide) + 0.65f;
                           const Ray ray(glm::vec3(ox, 10.0f, oz), glm::vec3(0.0f, -1.0f, 0.0f));
                           lastHit = meshCollider->raycast(ray, 50.0f);
                       }
                       doNotOptimize(lastHit);
                   });
    }

} // namespace

namespace {
    // Navigation (#209): 256×256 map with scattered walls, deterministic
    void registerNavBenchmarks(BenchRunner& runner) {
        constexpr int kSize = 256;
        auto walls = std::make_shared<std::vector<std::uint8_t>>(static_cast<std::size_t>(kSize * kSize), 0);
        for (int y = 0; y < kSize; y++) {
            for (int x = 0; x < kSize; x++) {
                const std::uint32_t h =
                    (static_cast<std::uint32_t>(x) * 73856093u) ^ (static_cast<std::uint32_t>(y) * 19349663u);
                if ((h % 100u) < 18u && (x > 2 || y > 2) && (x < kSize - 3 || y < kSize - 3))
                    (*walls)[static_cast<std::size_t>(y * kSize + x)] = 1;
            }
        }
        const mge::GridCost cost = [walls](int x, int y) {
            return (*walls)[static_cast<std::size_t>(y * kSize + x)] ? 0.0f : 1.0f;
        };

        runner.add("nav: A* 256x256 corner to corner", "ns/query", 1, [=] {
            auto path = mge::findGridPath({kSize, kSize}, {0, 0}, {kSize - 1, kSize - 1}, cost);
            doNotOptimize(path);
        });

        // The same map as an array, and one with a single wall that A* has to flood half of. Every free cell
        // costs 1, so Jump Point Search can be used as well (#498)
        auto scattered = std::make_shared<std::vector<float>>();
        auto oneWall = std::make_shared<std::vector<float>>();
        for (int y = 0; y < kSize; y++) {
            for (int x = 0; x < kSize; x++) {
                scattered->push_back(cost(x, y));
                oneWall->push_back(x == kSize / 2 && y > 5 ? 0.0f : 1.0f);
            }
        }
        const auto addSearch = [&runner](const char* name, std::shared_ptr<const std::vector<float>> costs,
                                         glm::ivec2 start, glm::ivec2 goal, bool uniformCost) {
            mge::GridPathOptions options;
            options.uniformCost = uniformCost;
            runner.add(name, "ns/query", 1, [=] {
                auto path = mge::findGridPath({kSize, kSize}, start, goal, costs->data(), options);
                doNotOptimize(path);
            });
        };
        const glm::ivec2 corner(kSize - 1);
        const glm::ivec2 left(kSize / 4, kSize - 20);
        const glm::ivec2 right(kSize * 3 / 4, kSize - 20);
        addSearch("nav: A* 256x256, cost array", scattered, {0, 0}, corner, false);
        addSearch("nav: JPS 256x256, cost array", scattered, {0, 0}, corner, true);
        addSearch("nav: A* 256x256 around a wall", oneWall, left, right, false);
        addSearch("nav: JPS 256x256 around a wall", oneWall, left, right, true);

        // A large map with ground of several costs and a net of roads: A*, and through a hierarchy (#518)
        constexpr int kLarge = 1024;
        auto ground = std::make_shared<std::vector<float>>();
        for (int y = 0; y < kLarge; y++) {
            for (int x = 0; x < kLarge; x++) {
                const float height =
                    std::sin(static_cast<float>(x) * 0.21f) + std::sin(static_cast<float>(y) * 0.17f);
                const bool road = x % 97 == 5 || y % 111 == 9;
                ground->push_back(road ? 1.0f : height > 1.2f ? 0.0f : height > 0.3f ? 5.5f : 3.0f);
            }
        }
        const glm::ivec2 home(5, 60); // Both on a road
        const glm::ivec2 farAway(960, 1008);
        runner.add("nav: A* 1024x1024 with roads", "ns/query", 1, [=] {
            mge::GridPathOptions options;
            options.maxExpanded = kLarge * kLarge;
            auto path = mge::findGridPath({kLarge, kLarge}, home, farAway, ground->data(), options);
            doNotOptimize(path);
        });
        auto hierarchy = std::make_shared<mge::GridHierarchy>(glm::ivec2(kLarge), *ground);
        runner.add("nav: hierarchy 1024x1024 with roads", "ns/query", 1, [=] {
            auto path = hierarchy->findPath(home, farAway);
            doNotOptimize(path);
        });
        runner.add("nav: hierarchy 1024x1024, build", "ns/cell", std::uint64_t{kLarge} * kLarge, [=] {
            const mge::GridHierarchy built(glm::ivec2(kLarge), *ground);
            auto portals = built.portalCount();
            doNotOptimize(portals);
        });
        auto changing = std::make_shared<mge::GridHierarchy>(glm::ivec2(kLarge), *ground);
        runner.add("nav: hierarchy 1024x1024, one cell changes", "ns/update", 1, [=] {
            const glm::ivec2 cell(500, 300);
            changing->setCost(cell, changing->cost(cell) > 0.0f ? 0.0f : 1.0f);
            changing->update();
        });

        runner.add("nav: flow field build 256x256", "ns/cell", static_cast<std::uint64_t>(kSize * kSize),
                   [=] {
                       mge::FlowField field;
                       field.build({kSize, kSize}, {{kSize / 2, kSize / 2}}, cost);
                       doNotOptimize(field);
                   });

        auto field = std::make_shared<mge::FlowField>();
        field->build({kSize, kSize}, {{kSize / 2, kSize / 2}}, cost);
        constexpr int kAgents = 10000;
        auto agents = std::make_shared<std::vector<glm::vec2>>();
        for (int i = 0; i < kAgents; i++) {
            agents->push_back(
                {static_cast<float>((i * 37) % kSize) + 0.5f, static_cast<float>((i * 101) % kSize) + 0.5f});
        }
        runner.add("nav: 10k agents follow a flow field (1 step)", "ns/agent", kAgents, [=] {
            for (glm::vec2& p : *agents) p += field->sample(p) * 0.05f;
            doNotOptimize(*agents);
        });

        // NavAgent system with separation (acceptance target: 5,000 agents at 60 fps)
        constexpr int kNavAgents = 5000;
        auto registry = std::make_shared<Registry>();
        for (int i = 0; i < kNavAgents; i++) {
            const Entity e = registry->create();
            Transform t;
            t.position = {static_cast<float>((i * 37) % kSize) + 0.5f, 0.0f,
                          static_cast<float>((i * 101) % kSize) + 0.5f};
            registry->add<Transform>(e, t);
            registry->add<mge::NavAgent>(e, mge::NavAgent{});
        }
        runner.add("nav: 5k NavAgents step (separation)", "ns/agent", kNavAgents,
                   [=] { mge::stepNavAgents(*registry, *field, mge::NavGridMapping{}, 1.0f / 60.0f); });
        // The first step again and again (#497): the crowd above packs together while it is measured
        const auto firstStep = [&](JobSystem* threads) {
            auto crowd = std::make_shared<Registry>();
            registry->each<Transform>([&](Entity, Transform& t) {
                const Entity e = crowd->create();
                crowd->add<Transform>(e, t);
                crowd->add<mge::NavAgent>(e);
            });
            auto start = std::make_shared<std::vector<glm::vec3>>();
            crowd->each<Transform>([&](Entity, Transform& t) { start->push_back(t.position); });
            return [=] {
                std::size_t i = 0;
                crowd->each<Transform, mge::NavAgent>([&](Entity, Transform& t, mge::NavAgent& agent) {
                    t.position = (*start)[i++];
                    agent.velocity = glm::vec2(0.0f);
                });
                mge::stepNavAgents(*crowd, *field, mge::NavGridMapping{}, 1.0f / 60.0f, threads);
            };
        };
        auto jobs = std::make_shared<JobSystem>(3); // And this thread
        runner.add("nav: 5k NavAgents, first step, 1 thread", "ns/agent", kNavAgents, firstStep(nullptr));
        runner.add("nav: 5k NavAgents, first step, 4 threads", "ns/agent", kNavAgents,
                   [jobs, step = firstStep(jobs.get())] { step(); });

        // Navmesh: 128×128 floor of unit quads (separate vertices, welded on build) with the same walls
        constexpr int kMesh = 128;
        auto positions = std::make_shared<std::vector<glm::vec3>>();
        auto indices = std::make_shared<std::vector<std::uint32_t>>();
        for (int z = 0; z < kMesh; z++) {
            for (int x = 0; x < kMesh; x++) {
                if ((*walls)[static_cast<std::size_t>(z * kSize + x)]) continue;
                const auto base = static_cast<std::uint32_t>(positions->size());
                const auto fx = static_cast<float>(x);
                const auto fz = static_cast<float>(z);
                positions->insert(
                    positions->end(),
                    {{fx, 0.0f, fz}, {fx, 0.0f, fz + 1}, {fx + 1, 0.0f, fz + 1}, {fx + 1, 0.0f, fz}});
                indices->insert(indices->end(), {base, base + 1, base + 2, base, base + 2, base + 3});
            }
        }
        runner.add("nav: navmesh build 128x128 quads", "ns/triangle", indices->size() / 3, [=] {
            auto mesh = mge::NavMesh::build(*positions, *indices);
            doNotOptimize(mesh);
        });
        auto navMesh = std::make_shared<mge::NavMesh>(mge::NavMesh::build(*positions, *indices));
        runner.add("nav: navmesh path across 128x128", "ns/query", 1, [=] {
            auto path = navMesh->findPath({0.5f, 0.0f, 0.5f}, {kMesh - 0.5f, 0.0f, kMesh - 0.5f});
            doNotOptimize(path);
        });
    }
}

namespace {
    // 2D toolkit (#216): a 2,000 × 500 map edited and drawn every frame (acceptance: scrolls at 60 fps)
    // Skeletal animation (#201): 100 characters × 30 joints, sample a clip and compute skin matrices
    // Local lights: what the CPU does per camera for 1000 of them (#520), and selectLocalLights (#212), the
    // strongest that reach each of 1000 objects
    void registerLightBenchmarks(BenchRunner& runner) {
        constexpr int kDraws = 1000;
        auto lights = std::make_shared<std::vector<mge::LocalLight>>();
        mge::Pcg32 rng(212, 1);
        for (int i = 0; i < 100; i++)
            lights->push_back(
                mge::LocalLight::point({rng.nextFloat01() * 60.0f, 2.0f, rng.nextFloat01() * 60.0f},
                                       {1.0f, 0.7f, 0.4f}, 1.0f, 4.0f + rng.nextFloat01() * 4.0f));
        auto many = std::make_shared<std::vector<mge::LocalLight>>();
        for (int i = 0; i < 10; i++) many->insert(many->end(), lights->begin(), lights->end());
        const glm::mat4 camera =
            glm::perspectiveRH_ZO(1.0f, 1.8f, 0.1f, 200.0f) *
            glm::lookAt(glm::vec3(30.0f, 5.0f, 70.0f), glm::vec3(30.0f, 0.0f, 30.0f), glm::vec3(0, 1, 0));
        auto sink = std::make_shared<std::uint64_t>(0);
        runner.add("lights: grid of a camera, 1000 lights", "ns/light", many->size(), [many, camera, sink] {
            const mge::LightGrid grid(camera, *many);
            for (const mge::LocalLight& light : *many) *sink += grid.visible(light) ? 1 : 0;
        });
        runner.add("lights: select 8 of 100 lights per draw", "ns/draw", kDraws, [lights, sink] {
            std::uint32_t chosen[mge::kMaxLightsPerDraw];
            for (int d = 0; d < kDraws; d++) {
                const glm::vec3 center(float(d % 40) * 1.5f, 0.0f, float(d / 40) * 2.4f);
                *sink += mge::selectLocalLights(*lights, center, 1.5f, chosen);
            }
        });
    }

    // City of 32×32 procedural buildings seen from street level (#367): occluder rasterization, frustum +
    // occlusion tests per building, and LOD selection. Prints how many buildings each culling step leaves.
    void registerCullingBenchmarks(BenchRunner& runner) {
        constexpr int kSide = 32;
        auto buildings = std::make_shared<std::vector<mge::Aabb>>();
        mge::Pcg32 rng(367, 1);
        for (int z = 0; z < kSide; ++z)
            for (int x = 0; x < kSide; ++x) {
                const glm::vec3 base(float(x) * 12.0f - 192.0f, 0.0f, -float(z) * 12.0f - 6.0f);
                const float height = 6.0f + rng.nextFloat01() * 30.0f;
                buildings->push_back(mge::Aabb(base, base + glm::vec3(8.0f, height, 8.0f)));
            }
        const glm::vec3 eye(-187.0f, 1.8f, 4.0f); // In a street, looking down it at an angle
        const glm::mat4 viewProj = glm::perspectiveRH_ZO(glm::radians(70.0f), 16.0f / 9.0f, 0.1f, 600.0f) *
                                   glm::lookAt(eye, eye + glm::vec3(0.35f, 0.0f, -1.0f), glm::vec3(0, 1, 0));
        auto occlusion = std::make_shared<mge::OcclusionBuffer>();
        const mge::Frustum frustum = mge::Frustum::fromViewProjection(viewProj);
        const auto rasterize = [buildings, occlusion, viewProj] {
            occlusion->begin(viewProj);
            for (const mge::Aabb& b : *buildings) occlusion->addOccluder(b);
            occlusion->finish();
        };
        rasterize();
        int inFrustum = 0, visible = 0;
        for (const mge::Aabb& b : *buildings)
            if (frustum.intersects(b)) {
                ++inFrustum;
                if (occlusion->isVisible(b)) ++visible;
            }
        std::printf("culling: %d buildings, %d in the frustum, %d after occlusion\n", kSide * kSide,
                    inFrustum, visible);

        runner.add("culling: rasterize 1024 building occluders (256x128)", "ns/occluder", kSide * kSide,
                   rasterize);
        auto sink = std::make_shared<int>(0);
        runner.add("culling: frustum + occlusion test 1024 buildings", "ns/box", kSide * kSide,
                   [buildings, occlusion, frustum, sink] {
                       for (const mge::Aabb& b : *buildings)
                           *sink += frustum.intersects(b) && occlusion->isVisible(b) ? 1 : 0;
                   });

        auto registry = std::make_shared<mge::Registry>();
        for (const mge::Aabb& b : *buildings) {
            const mge::Entity e = registry->create();
            registry->add<mge::WorldTransform>(
                e, mge::WorldTransform{glm::translate(glm::mat4(1.0f), b.center())});
            mge::LodGroup group;
            group.screenSizes = {0.4f, 0.15f, 0.05f, 0.0f};
            group.radius = glm::length(b.extents());
            group.cullScreenSize = 0.01f;
            registry->add<mge::LodGroup>(e, group);
        }
        runner.add(
            "culling: LOD selection for 1024 groups", "ns/group", kSide * kSide,
            [registry, eye, sink] { *sink += mge::updateLodGroups(*registry, eye, glm::radians(70.0f)); });

        // The same work shared out (#497), for many more of them
        auto spheres = std::make_shared<std::vector<mge::Sphere>>();
        auto many = std::make_shared<mge::Registry>();
        for (int i = 0; i < 20000; ++i) {
            const mge::Aabb& b = (*buildings)[static_cast<std::size_t>(i) % buildings->size()];
            spheres->push_back({b.center() + glm::vec3(0.0f, float(i % 7), 0.0f), 1.0f});
            const mge::Entity e = many->create();
            many->add<mge::WorldTransform>(
                e, mge::WorldTransform{glm::translate(glm::mat4(1.0f), spheres->back().center)});
            mge::LodGroup group;
            group.screenSizes = {0.4f, 0.15f, 0.05f, 0.0f};
            many->add<mge::LodGroup>(e, group);
        }
        auto visibleOnes = std::make_shared<std::vector<std::uint8_t>>(spheres->size());
        auto jobs = std::make_shared<JobSystem>(3); // And this thread
        for (const bool parallel : {false, true}) {
            const std::string threads = parallel ? "4 threads" : "1 thread";
            runner.add("culling: frustum + occlusion test 20k spheres, " + threads, "ns/sphere",
                       spheres->size(), [=] {
                           mge::OcclusionBuffer::findVisible(spheres->data(), spheres->size(), &frustum,
                                                             occlusion.get(), visibleOnes->data(),
                                                             parallel ? jobs.get() : nullptr);
                           doNotOptimize(*visibleOnes);
                       });
            runner.add("culling: LOD selection for 20k groups, " + threads, "ns/group", spheres->size(), [=] {
                *sink += mge::updateLodGroups(*many, eye, glm::radians(70.0f), 1.0f,
                                              parallel ? jobs.get() : nullptr);
            });
        }
    }

    // 50k particles (#213): one emitter at steady state (rate 25k/s, life 2 s), one fixed step
    void registerParticleBenchmarks(BenchRunner& runner) {
        mge::ParticleEmitterDesc d;
        d.capacity = 60000;
        d.rate = 25000.0f;
        d.lifeMin = d.lifeMax = 2.0f;
        d.shape = mge::EmitterShape::Sphere;
        d.radius = 1.0f;
        d.drag = 0.5f;
        auto emitter = std::make_shared<mge::ParticleEmitter>(d);
        for (int i = 0; i < 130; i++) emitter->update(1.0f / 60.0f); // Fill to ~50k
        runner.add("particles: 50k update (fixed step)", "ns/particle", 50000,
                   [emitter] { emitter->update(1.0f / 60.0f); });

        // 2000 fires of a level (#497)
        auto world = std::make_shared<World>();
        for (int i = 0; i < 2000; i++) {
            const Entity e = world->registry().create();
            world->registry().add<Transform>(e).position.x = static_cast<float>(i);
            mge::ParticleEmitterDesc fire = mge::particles::fire();
            fire.seed = static_cast<std::uint64_t>(i);
            world->registry().add<mge::ParticleEmitter>(e, mge::ParticleEmitter(fire));
        }
        mge::addParticleSystem(*world);
        for (int i = 0; i < 90; i++) world->run(SystemPhase::Fixed, 1.0f / 60.0f);
        auto jobs = std::make_shared<JobSystem>(3); // And this thread
        runner.add("particles: 2000 fires, 1 thread", "ns/emitter", 2000,
                   [world] { world->run(SystemPhase::Fixed, 1.0f / 60.0f); });
        runner.add("particles: 2000 fires, 4 threads", "ns/emitter", 2000,
                   [world, jobs] { world->run(SystemPhase::Fixed, 1.0f / 60.0f, jobs.get()); });
    }

    // 10k cubes: one draw per cube vs one instanced draw (#214); a whole frame each (record + submit + wait)
    void registerInstancingBenchmarks(BenchRunner& runner) {
#if defined(MGE_BENCH_HAS_GPU)
        // What the CPU pays for a RenderQueue of 10k meshes, 1% of them moving, without the GPU's time
        // (#521): cull, sort and a draw for each, against a GpuScene
        const char* const queueNames[] = {"render queue: 10k meshes, a draw each",
                                          "render queue: 10k meshes, GPU-driven"};
        const char* const names[] = {queueNames[0],
                                     queueNames[1],
                                     "instancing: 10k cubes as 10k draws (frame)",
                                     "instancing: 10k cubes as 1 instanced draw (frame)",
                                     "instancing: 1k skinned figures as 1k draws (frame)",
                                     "instancing: 1k skinned figures as 1 instanced draw (frame)"};
        if (std::none_of(std::begin(names), std::end(names),
                         [&](const char* name) { return runner.selects(name); })) {
            return; // Without the time it takes to create a GPU device
        }
        if (!std::getenv("SDL_VIDEODRIVER")) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return;
        GpuDeviceOptions options;
        options.debug = false;
        std::unique_ptr<GpuDevice> devicePtr = GpuDevice::create(options);
        if (!devicePtr) return;
        struct State {
            std::unique_ptr<GpuDevice> device;
            std::unique_ptr<MeshRenderer> renderer;
            std::unique_ptr<InstanceBuffer> instances;
            std::unique_ptr<InstanceBuffer> crowd;
            std::unique_ptr<JointPalette> palette;
            std::unique_ptr<GpuScene> scene;
            RenderQueue queue;
            int frame = 0;
            GpuMesh cube;
            GpuSkinnedMesh figure;
            GpuTexture target;
            std::vector<glm::mat4> models;
            ~State() {
                cube = {};
                figure = {};
                target = {};
                instances.reset();
                crowd.reset();
                palette.reset();
                scene.reset();
                renderer.reset();
            }
        };
        auto st = std::make_shared<State>();
        st->device = std::move(devicePtr);
        st->renderer = std::make_unique<MeshRenderer>(*st->device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        st->instances = std::make_unique<InstanceBuffer>(*st->device);
        st->cube =
            st->device->uploadMesh(primitives::box(glm::vec3(0.5f), glm::vec4(0.8f, 0.6f, 0.3f, 1.0f)));
        st->target = st->device->createRenderTarget(256, 256);
        constexpr int kCount = 10000;
        for (int i = 0; i < kCount; i++)
            st->models.push_back(
                glm::translate(glm::mat4(1.0f), glm::vec3(float(i % 100) - 50.0f, 0.0f, -float(i / 100))));
        for (const glm::mat4& m : st->models) st->instances->add({m, glm::vec4(1.0f), glm::vec4(0.0f)});
        st->instances->upload();
        const glm::mat4 viewProj =
            glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 200.0f) *
            glm::lookAt(glm::vec3(0, 20, 20), glm::vec3(0, 0, -50), glm::vec3(0, 1, 0));
        auto frame = [st, viewProj](bool instanced) {
            CommandBuffer cmd = st->device->acquireCommandBuffer();
            if (st->renderer->begin(cmd, st->target.get(), 256, 256, glm::vec4(0.0f))) {
                st->renderer->setCamera(viewProj);
                if (instanced)
                    st->renderer->drawInstanced(st->cube, *st->instances, 0,
                                                std::uint32_t(st->models.size()));
                else
                    for (const glm::mat4& m : st->models) st->renderer->draw(st->cube, m);
                st->renderer->end();
            }
            cmd.submitAndWait();
        };
        st->scene = std::make_unique<GpuScene>(*st->device);
        const CameraMatrices camera =
            viewCamera(glm::lookAt(glm::vec3(0, 20, 20), glm::vec3(0, 0, -50), glm::vec3(0, 1, 0)),
                       glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 200.0f));
        const auto queueFrame = [st, camera](bool gpuDriven) {
            const auto start = std::chrono::steady_clock::now();
            st->queue.clear();
            st->frame++;
            for (int i = 0; i < kCount; i++) {
                DrawItem item;
                item.mesh = &st->cube;
                item.model = st->models[std::size_t(i)];
                if (i % 100 == 0) item.model[3].y += 0.1f * float(st->frame % 10);
                item.center = glm::vec3(item.model[3]);
                st->queue.add(item);
            }
            if (!gpuDriven) {
                st->queue.cull(&camera.frustum);
                st->queue.sort(camera.position, -glm::vec3(glm::inverse(camera.view)[2]));
            }
            CommandBuffer cmd = st->device->acquireCommandBuffer();
            if (st->renderer->begin(cmd, st->target.get(), 256, 256, glm::vec4(0.0f))) {
                st->renderer->setGpuScene(gpuDriven ? st->scene.get() : nullptr);
                st->renderer->setCamera(camera.viewProjection);
                st->renderer->submit(st->queue);
                st->renderer->end();
            }
            cmd.cancel(); // Recorded, which is what is measured, but not run
            const std::chrono::duration<double, std::nano> time = std::chrono::steady_clock::now() - start;
            SDL_WaitForGPUIdle(st->device->get()); // A software GPU takes the cores that the next one needs
            return time.count() / kCount;
        };
        const auto queueReport = [queueFrame, frames = runner.isQuick() ? 10 : 200](const char* name,
                                                                                    bool gpuDriven) {
            for (int i = 0; i < 3; i++) queueFrame(gpuDriven); // Makes its buffers
            std::vector<double> samples;
            for (int i = 0; i < frames; i++) samples.push_back(queueFrame(gpuDriven));
            const Distribution times = distributionOf(std::move(samples));
            BenchResult result;
            result.name = name;
            result.medianNs = times.median;
            result.minNs = times.min;
            result.iterations = static_cast<std::uint64_t>(frames);
            result.unit = "ns/mesh";
            return std::vector<BenchResult>{result};
        };
        for (const bool gpuDriven : {false, true}) {
            const char* const name = names[gpuDriven ? 1 : 0];
            runner.addReport(name, [queueReport, name, gpuDriven] { return queueReport(name, gpuDriven); });
        }
        runner.add(names[2], "ns/cube", kCount, [frame] { frame(false); });
        runner.add(names[3], "ns/cube", kCount, [frame] { frame(true); });

        // Skinned crowd: 1000 two-joint figures, each with its own pose, as 1000 drawSkinned vs 1 instanced
        // draw
        constexpr int kCrowd = 1000;
        MeshData body = primitives::box(glm::vec3(0.4f, 1.6f, 0.3f), glm::vec4(0.6f, 0.7f, 0.9f, 1.0f));
        std::vector<glm::u16vec4> joints;
        std::vector<glm::vec4> weights;
        for (const glm::vec3& p : body.positions) {
            joints.emplace_back(p.y > 0.0f ? 1 : 0, 0, 0, 0);
            weights.emplace_back(1.0f, 0.0f, 0.0f, 0.0f);
        }
        st->figure = st->device->uploadSkinnedMesh(body, joints, weights);
        st->palette = std::make_unique<JointPalette>(*st->device);
        st->crowd = std::make_unique<InstanceBuffer>(*st->device);
        for (int i = 0; i < kCrowd; i++) {
            const glm::mat4 lean =
                glm::rotate(glm::mat4(1.0f), 0.3f * std::sin(float(i)), glm::vec3(0, 0, 1));
            st->palette->add(std::vector<glm::mat4>{glm::mat4(1.0f), lean});
            st->crowd->add({st->models[std::size_t(i) * 10], glm::vec4(1.0f), glm::vec4(0.0f)});
        }
        st->palette->upload();
        st->crowd->upload();
        auto crowdFrame = [st, viewProj](bool instanced) {
            CommandBuffer cmd = st->device->acquireCommandBuffer();
            if (st->renderer->begin(cmd, st->target.get(), 256, 256, glm::vec4(0.0f))) {
                st->renderer->setCamera(viewProj);
                if (instanced)
                    st->renderer->drawSkinnedInstanced(st->figure, *st->palette, 0, 2, *st->crowd, 0, kCrowd);
                else
                    for (std::uint32_t i = 0; i < std::uint32_t(kCrowd); i++)
                        st->renderer->drawSkinned(st->figure, *st->palette, i * 2, 2,
                                                  st->crowd->instances()[i].model);
                st->renderer->end();
            }
            cmd.submitAndWait();
        };
        runner.add(names[4], "ns/figure", kCrowd, [crowdFrame] { crowdFrame(false); });
        runner.add(names[5], "ns/figure", kCrowd, [crowdFrame] { crowdFrame(true); });
#else
        (void)runner;
#endif
    }

    void registerAnimationBenchmarks(BenchRunner& runner) {
        constexpr int kJoints = 30;
        constexpr int kCharacters = 100;
        std::vector<mge::Joint> joints(kJoints);
        auto clip = std::make_shared<mge::AnimationClip>();
        for (int j = 0; j < kJoints; j++) {
            joints[std::size_t(j)].parent = j == 0 ? -1 : (j - 1) / 2;
            joints[std::size_t(j)].rest.position = {0.0f, 0.2f, 0.0f};
            mge::AnimationChannel rotation;
            rotation.joint = j;
            rotation.path = mge::AnimationPath::Rotation;
            mge::AnimationChannel translation = rotation;
            translation.path = mge::AnimationPath::Translation;
            for (int k = 0; k <= 30; k++) { // 1 s at 30 keys/s
                const float angle = 0.3f * std::sin(float(k) * 0.4f + float(j));
                rotation.times.push_back(float(k) / 30.0f);
                rotation.values.push_back({0.0f, 0.0f, std::sin(angle * 0.5f), std::cos(angle * 0.5f)});
                translation.times.push_back(float(k) / 30.0f);
                translation.values.push_back({0.0f, 0.2f + 0.01f * float(k % 3), 0.0f, 0.0f});
            }
            clip->channels.push_back(std::move(rotation));
            clip->channels.push_back(std::move(translation));
        }
        clip->computeDuration();
        auto skeleton = std::make_shared<mge::Skeleton>(std::move(joints));
        auto poses = std::make_shared<std::vector<mge::Pose>>(kCharacters, skeleton->restPose());
        auto skins = std::make_shared<std::vector<std::vector<glm::mat4>>>(kCharacters);
        auto t = std::make_shared<float>(0.0f);
        runner.add("anim: 100 characters x 30 joints sample + skin", "ns/character", kCharacters,
                   [clip, skeleton, poses, skins, t] {
                       *t += 1.0f / 60.0f;
                       for (int c = 0; c < kCharacters; c++) {
                           mge::Pose& pose = (*poses)[std::size_t(c)];
                           mge::samplePose(*clip, *t + float(c) * 0.01f, true, pose);
                           mge::computeSkinMatrices(*skeleton, pose, (*skins)[std::size_t(c)]);
                       }
                       doNotOptimize(*skins);
                   });

        // Hair and a skirt on each of them (#550): 4 strands of 4 joints against 4 capsules, in steps of 1/60
        // s
        std::vector<mge::Joint> hanging(1);
        hanging[0].name = "head";
        hanging[0].rest.position = {0.0f, 1.6f, 0.0f};
        auto springs = std::make_shared<mge::SpringBones>();
        for (int strand = 0; strand < 4; ++strand) {
            const float angle = 1.5708f * float(strand);
            for (int i = 0; i < 4; ++i) {
                mge::Joint joint;
                joint.name = "strand_" + std::to_string(strand) + "_" + std::to_string(i);
                joint.parent = i == 0 ? 0 : int(hanging.size()) - 1;
                joint.rest.position = i == 0 ? glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * 0.12f
                                             : glm::vec3(0.0f, -0.08f, 0.0f);
                hanging.push_back(joint);
            }
            springs->chains.push_back({"strand_" + std::to_string(strand) + "_0"});
            springs->colliders.push_back(
                {"head", {0.0f, -0.1f * float(strand), 0.0f}, {0.0f, -0.1f * float(strand + 1), 0.0f}, 0.1f});
        }
        auto hair = std::make_shared<mge::Skeleton>(std::move(hanging));
        auto states = std::make_shared<std::vector<mge::SpringState>>(kCharacters);
        runner.add("anim: 100 characters x 16 joints on springs", "ns/character", kCharacters,
                   [springs, hair, poses, states, t] {
                       *t += 1.0f / 60.0f;
                       for (int c = 0; c < kCharacters; c++) {
                           mge::Pose& pose = (*poses)[std::size_t(c)];
                           hair->restPose(pose);
                           glm::mat4 place(1.0f);
                           place[3].x = 0.3f * std::sin(5.0f * *t + float(c));
                           mge::applySprings(*springs, *hair, pose, place, 1.0f / 60.0f,
                                             (*states)[std::size_t(c)]);
                       }
                       doNotOptimize(*poses);
                   });
    }

    void register2dBenchmarks(BenchRunner& runner) {
        auto map = std::make_shared<mge::Tilemap>(glm::ivec2(2000, 500), glm::ivec2(16, 16));
        const int ground = map->addLayer("ground");
        const int deco = map->addLayer("deco");
        for (int y = 0; y < 500; y++) {
            for (int x = 0; x < 2000; x++) {
                map->layer(ground).tiles[static_cast<std::size_t>(y * 2000 + x)] =
                    1 + static_cast<mge::TileId>((x * 7 + y * 3) % 16);
                if ((x + y) % 5 == 0) map->layer(deco).tiles[static_cast<std::size_t>(y * 2000 + x)] = 17;
            }
        }
        mge::Tileset ts;
        ts.tileCount = 32;
        ts.columns = 8;
        ts.tileSize = {16, 16};
        ts.imageSize = {128, 64};
        ts.animations[16] = {{17, 0.2f}, {18, 0.2f}};
        map->tilesets.push_back(ts);
        runner.add("2d: tilemap edit + dirty chunks (1k sets)", "ns/set", 1000, [=] {
            for (int i = 0; i < 1000; i++)
                map->set(ground, {(i * 37) % 2000, (i * 11) % 500}, 1 + static_cast<mge::TileId>(i % 4));
            auto dirty = map->takeDirtyChunks();
            doNotOptimize(dirty);
        });
        auto sheet = std::make_shared<mge::SpriteSheet>(mge::SpriteSheet::grid({128, 128}, {16, 16}));
        auto anim = std::make_shared<mge::SpriteAnimation>(
            mge::SpriteAnimation{"run", {0, 1, 2, 3, 4, 5}, {}, mge::AnimationMode::Loop});
        auto animators = std::make_shared<std::vector<mge::SpriteAnimator>>(10000);
        for (mge::SpriteAnimator& a : *animators) a.play(anim.get());
        // Capture anim too: the animators point at it
        runner.add("2d: 10k sprite animators update", "ns/sprite", 10000, [animators, anim] {
            for (mge::SpriteAnimator& a : *animators) a.update(1.0f / 60.0f);
            doNotOptimize(*animators);
            doNotOptimize(*anim);
        });
#if defined(MGE_BENCH_HAS_GPU)
        auto batch = std::make_shared<mge::Batch2D>();
        auto camera = std::make_shared<mge::Camera2D>();
        camera->viewport = {1280.0f, 720.0f};
        camera->zoom = 2.0f;
        auto t = std::make_shared<float>(0.0f);
        const std::vector<const mge::Texture2D*> textures{nullptr};
        runner.add("2d: draw 2000x500 tilemap, 2 layers (1280x720, zoom 2)", "ns/frame", 1, [=] {
            *t += 1.0f / 60.0f;
            camera->position = {300.0f + *t * 400.0f, 4000.0f};
            batch->clear();
            mge::TilemapDrawOptions options;
            options.time = *t;
            const int drawn = mge::drawTilemap(*batch, *map, textures, *camera, options);
            doNotOptimize(drawn);
        });
#endif
    }
}

int main(int argc, char** argv) {
    BenchRunner runner(argc, argv);

    registerCoreBenchmarks(runner);
    registerJobBenchmarks(runner);
    registerNoiseBenchmarks(runner);
    registerEcsBenchmarks(runner);
    registerVoxelBenchmarks(runner);
    registerPhysicsBenchmarks(runner);
    registerNavBenchmarks(runner);
    register2dBenchmarks(runner);
    registerAnimationBenchmarks(runner);
    registerParticleBenchmarks(runner);
    registerInstancingBenchmarks(runner);
    registerLightBenchmarks(runner);
    registerCullingBenchmarks(runner);
    registerFrameBenchmarks(runner);

    const int repeats = runner.isQuick() ? 3 : 7;
    const bool ok = runner.run(repeats);
    runner.printTable();

    if (!runner.jsonPath().empty()) {
        runner.writeJson(runner.jsonPath());
    }

    return ok ? 0 : 1;
}
