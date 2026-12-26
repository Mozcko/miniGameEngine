#include <mge/graphics/GpuParticles.h>

#include <mge/core/Log.h>
#include <mge/graphics/MeshRenderer.h>

#include <shaders/particle_frag.h>
#include <shaders/particles_gpu_vert.h>
#include <shaders/particles_simulate_comp.h>
#include <shaders/particles_sort_comp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace mge {

    namespace {
        constexpr std::uint32_t kGroup = 128;  // Invocations of a workgroup, in both compute shaders
        constexpr std::uint32_t kBlock = 1024; // particles_sort.comp
        constexpr std::size_t kMaxSteps = 32;  // Without a frame in between; then they are joined

        // As in particles.glsl
        struct GpuParticle {
            glm::vec4 positionAge;
            glm::vec4 velocityLife;
            glm::vec4 look;
        };

        // As in particles_simulate.comp
        struct StepUniform {
            glm::uvec4 range;
            glm::uvec4 random;
            glm::vec4 time;
            glm::vec4 gravity;
            glm::vec4 shift;
            glm::vec4 origin;
            glm::vec4 rotation;
            glm::vec4 axis;
            glm::vec4 extents;
            glm::vec4 lifeSpeed;
            glm::vec4 sizeSpin;
            glm::vec4 collision;
            glm::vec4 rect;
            glm::mat4 viewProjection;
            glm::mat4 unproject;
        };

        // As in particles_sort.comp
        enum class SortStep : std::uint32_t {
            Keys,
            Pairs,
            MirroredPairs,
            Blocks,
            BlockEnds
        };
        struct SortUniform {
            glm::uvec4 range;
            glm::uvec4 mode;
            glm::vec4 eye;
        };

        // As in particles_gpu.vert
        struct DrawUniform {
            glm::mat4 viewProjection;
            glm::uvec4 range;
            glm::uvec4 sheet;
            glm::uvec4 keys;
            glm::vec4 origin;
            glm::vec4 rotation;
            glm::vec4 right;
            glm::vec4 up;
            glm::vec4 colorTimes;
            std::array<glm::vec4, 4> colors;
            glm::vec4 sizeTimes;
            glm::vec4 sizes;
        };

        std::uint32_t groups(std::uint32_t count, std::uint32_t size) {
            return (count + size - 1) / size;
        }

        glm::vec4 toVec4(const std::array<float, 4>& v) {
            return {v[0], v[1], v[2], v[3]};
        }

        glm::vec4 toVec4(const glm::quat& q) {
            return {q.x, q.y, q.z, q.w};
        }

        std::uint32_t slotOf(std::uint64_t number, std::uint32_t capacity) {
            return static_cast<std::uint32_t>(number % capacity);
        }
    } // namespace

    // --- Emitter ---

    GpuParticleEmitter::GpuParticleEmitter(GpuDevice& device, const ParticleEmitterDesc& desc)
        : m_desc(desc) {
        m_desc.capacity = std::clamp(desc.capacity, 1u, kMaxCapacity);
        if (desc.capacity > kMaxCapacity)
            MGE_LOG_WARN("Graphics", "Particles on the GPU: at most ", kMaxCapacity, " per emitter, not ",
                         desc.capacity);
        m_particles = device.createBuffer(SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ |
                                              SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE |
                                              SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ,
                                          m_desc.capacity * static_cast<std::uint32_t>(sizeof(GpuParticle)));
    }

    void GpuParticleEmitter::setDesc(const ParticleEmitterDesc& desc) {
        const std::uint32_t capacity = m_desc.capacity;
        m_desc = desc;
        m_desc.capacity = capacity;
    }

    void GpuParticleEmitter::emit(Step& step, std::uint32_t count) {
        const std::uint32_t taken = std::min(count, m_desc.capacity - aliveAtMost());
        m_dropped += count - taken;
        step.spawned = m_end;
        step.end = m_end += taken;
        // Rounding: the GPU adds up their ages in single precision
        const double longest = std::max({m_desc.lifeMin, m_desc.lifeMax, 1e-3f}) + 1e-4;
        if (taken > 0) m_batches.push_back({m_end, m_time + longest});
    }

    void GpuParticleEmitter::add(const Step& step) {
        if (m_steps.size() < kMaxSteps) {
            m_steps.push_back(step);
            return;
        }
        // Nobody draws (a minimized window): longer steps instead of more
        Step& last = m_steps.back();
        last.dt += step.dt;
        last.damping *= step.damping;
        last.shift += step.shift;
        last.origin = step.origin;
        last.rotation = step.rotation;
        last.first = std::min(last.first, step.first);
        last.end = step.end;
    }

    void GpuParticleEmitter::update(float dt, const glm::vec3& origin, const glm::quat& rotation) {
        dt = std::max(dt, 0.0f);
        m_origin = origin;
        m_rotation = rotation;
        m_time += dt;
        // Those whose time is over, however long they were given
        while (m_oldest < m_batches.size() && m_time > m_batches[m_oldest].gone)
            m_first = m_batches[m_oldest++].end;
        if (m_oldest * 2 >= m_batches.size()) {
            m_batches.erase(m_batches.begin(), m_batches.begin() + std::ptrdiff_t(m_oldest));
            m_oldest = 0;
        }

        Step step;
        step.dt = dt;
        step.damping = m_desc.drag > 0.0f ? std::exp(-m_desc.drag * dt) : 1.0f;
        step.origin = origin;
        step.rotation = rotation;
        step.first = m_first;
        emit(step, m_emission.advance(m_desc, dt));
        if (step.end > step.first) add(step);
    }

    void GpuParticleEmitter::burst(int count, const glm::vec3& origin, const glm::quat& rotation) {
        m_origin = origin;
        m_rotation = rotation;
        Step step;
        step.origin = origin;
        step.rotation = rotation;
        step.first = m_end; // The others don't move
        emit(step, static_cast<std::uint32_t>(std::max(count, 0)));
        if (step.end > step.first) add(step);
    }

    void GpuParticleEmitter::clear() {
        m_first = m_end;
        m_batches.clear();
        m_oldest = 0;
        m_steps.clear();
    }

    void GpuParticleEmitter::shiftOrigin(const glm::vec3& shift) {
        if (!m_desc.worldSpace || aliveAtMost() == 0) return;
        Step step;
        step.shift = shift;
        step.origin = m_origin;
        step.rotation = m_rotation;
        step.first = m_first;
        step.spawned = step.end = m_end;
        add(step);
    }

    // --- Renderer ---

    GpuParticleRenderer::GpuParticleRenderer(GpuDevice& device, SDL_GPUTextureFormat colorFormat)
        : m_device(device) {
        ComputePipelineDesc compute;
        compute.bytecode = shaders::kParticlesSimulateComp;
        compute.threadcountX = kGroup;
        compute.samplers = 1;
        compute.readwriteStorageBuffers = 1;
        compute.uniformBuffers = 1;
        m_simulate = device.createComputePipeline(compute);
        compute = {};
        compute.bytecode = shaders::kParticlesSortComp;
        compute.threadcountX = kGroup;
        compute.readonlyStorageBuffers = 1;
        compute.readwriteStorageBuffers = 1;
        compute.uniformBuffers = 1;
        m_sort = device.createComputePipeline(compute);

        ShaderResources vertexResources;
        vertexResources.storageBuffers = 2;
        vertexResources.uniformBuffers = 1;
        ShaderResources fragmentResources;
        fragmentResources.samplers = 2;
        fragmentResources.uniformBuffers = 1;
        const GpuShader vertex = device.createShader(shaders::kParticlesGpuVert, vertexResources);
        const GpuShader fragment = device.createShader(shaders::kParticleFrag, fragmentResources);
        GraphicsPipelineDesc desc;
        desc.vertexShader = &vertex;
        desc.fragmentShader = &fragment;
        desc.gpuVertexInput = false;
        desc.colorFormat = colorFormat;
        desc.depthFormat = device.depthFormat();
        desc.depthWrite = false;
        desc.depthClip = true;
        desc.cullMode = SDL_GPU_CULLMODE_NONE;
        desc.blend = BlendMode::Alpha;
        m_alpha = device.createGraphicsPipeline(desc);
        desc.blend = BlendMode::Additive;
        m_additive = device.createGraphicsPipeline(desc);

        SDL_GPUSamplerCreateInfo sampler{};
        sampler.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_nearest = device.createSampler(sampler);
        sampler.min_filter = SDL_GPU_FILTER_LINEAR;
        sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
        m_linear = device.createSampler(sampler);
        m_dot = makeParticleDot(device);
        // Bound also without sorting
        m_orderCapacity = kBlock;
        m_order = device.createBuffer(SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE |
                                          SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ,
                                      m_orderCapacity * static_cast<std::uint32_t>(sizeof(glm::uvec2)));
        if (!valid()) MGE_LOG_ERROR("Graphics", "Failed to create GpuParticleRenderer");
    }

    bool GpuParticleRenderer::valid() const {
        return m_simulate && m_sort && m_alpha && m_additive && m_linear && m_nearest && m_dot && m_order;
    }

    void GpuParticleRenderer::simulate(CommandBuffer& frame, GpuParticleEmitter& emitter,
                                       const SceneDepth* scene) {
        if (emitter.m_steps.empty()) return;
        CommandBuffer cmd = valid() && emitter.valid() ? m_device.acquireCommandBuffer() : CommandBuffer();
        if (!cmd) {
            emitter.m_steps.clear();
            return;
        }
        const ParticleEmitterDesc& desc = emitter.m_desc;
        const std::uint32_t capacity = desc.capacity;
        const float length = glm::length(desc.direction);
        const glm::vec3 axis = length > 1e-6f ? desc.direction / length : glm::vec3(0, 1, 0);
        // The camera's image is of the world before it moved
        const bool moved = std::any_of(emitter.m_steps.begin(), emitter.m_steps.end(),
                                       [](const auto& step) { return step.shift != glm::vec3(0.0f); });
        const bool collides = emitter.collision.enabled && scene && *scene && !moved;

        StepUniform uniform{};
        uniform.axis = glm::vec4(axis, std::cos(glm::radians(std::clamp(desc.coneAngle, 0.0f, 180.0f))));
        uniform.extents = glm::vec4(desc.boxHalfExtents, desc.radius);
        uniform.lifeSpeed = {desc.lifeMin, desc.lifeMax, desc.speedMin, desc.speedMax};
        uniform.sizeSpin = {desc.sizeMin, desc.sizeMax, desc.spinMin, desc.spinMax};
        if (collides) {
            const ParticleCollision& c = emitter.collision;
            uniform.collision = {c.dies ? 2.0f : 1.0f, c.bounce, std::clamp(c.friction, 0.0f, 1.0f),
                                 c.thickness};
            uniform.rect = glm::vec4(scene->rect.x, scene->rect.y, scene->rect.width, scene->rect.height);
            uniform.viewProjection = scene->viewProjection;
            uniform.unproject = glm::inverse(scene->viewProjection);
        }
        for (const GpuParticleEmitter::Step& step : emitter.m_steps) {
            // Those that are gone since then don't matter any more
            const std::uint64_t first = std::max(step.first, emitter.m_first);
            const std::uint64_t spawned = std::max(step.spawned, first);
            if (step.end <= first) continue;
            const auto count = static_cast<std::uint32_t>(step.end - first);
            const glm::vec3 gravity =
                desc.worldSpace ? desc.gravity : glm::inverse(step.rotation) * desc.gravity;
            uniform.range = {slotOf(first, capacity), capacity, count,
                             static_cast<std::uint32_t>(spawned - first)};
            uniform.random = {
                static_cast<std::uint32_t>(desc.seed), static_cast<std::uint32_t>(desc.seed >> 32u),
                static_cast<std::uint32_t>(spawned), static_cast<std::uint32_t>(spawned >> 32u)};
            uniform.time = {step.dt, step.damping, 0.0f, desc.worldSpace ? 1.0f : 0.0f};
            uniform.gravity = glm::vec4(gravity, static_cast<float>(desc.shape));
            uniform.shift = glm::vec4(step.shift, 0.0f);
            uniform.origin = glm::vec4(step.origin, 0.0f);
            uniform.rotation = toVec4(step.rotation);
            ComputePass pass = cmd.beginComputePass(emitter.m_particles); // Each waits for the one before it
            pass.bindPipeline(m_simulate);
            const SDL_GPUTextureSamplerBinding depth{collides ? scene->texture : m_dot.gpu().get(),
                                                     m_nearest.get()};
            pass.bindSamplers(0, &depth, 1);
            pass.pushUniform(0, uniform);
            pass.dispatch(groups(count, kGroup));
        }
        emitter.m_steps.clear();
        frame.submitBefore(cmd, "particles");
    }

    bool GpuParticleRenderer::sort(CommandBuffer& frame, const GpuParticleEmitter& emitter,
                                   const glm::vec3& eye) {
        const std::uint32_t count = emitter.aliveAtMost();
        if (count > m_orderCapacity) {
            const std::uint32_t capacity =
                std::max(count, std::min(m_orderCapacity * 2, emitter.m_desc.capacity));
            GpuBuffer order = m_device.createBuffer(
                SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ,
                capacity * static_cast<std::uint32_t>(sizeof(glm::uvec2)));
            if (!order) return false;
            m_order = std::move(order);
            m_orderCapacity = capacity;
        }
        CommandBuffer cmd = m_device.acquireCommandBuffer();
        if (!cmd) return false;
        SortUniform uniform{};
        uniform.range = {slotOf(emitter.m_first, emitter.m_desc.capacity), emitter.m_desc.capacity, count, 0};
        uniform.eye = glm::vec4(
            emitter.m_desc.worldSpace ? eye : glm::inverse(emitter.m_rotation) * (eye - emitter.m_origin),
            0.0f);
        const auto run = [&](SortStep step, std::uint32_t apart, std::uint32_t groupCount) {
            uniform.mode = {static_cast<std::uint32_t>(step), apart, 0, 0};
            // Another buffer for another camera: the frame hasn't drawn from this one yet
            ComputePass pass = cmd.beginComputePass(m_order, step == SortStep::Keys);
            pass.bindPipeline(m_sort);
            pass.bindStorageBuffers(0, emitter.m_particles);
            pass.pushUniform(0, uniform);
            pass.dispatch(groupCount);
        };
        const std::uint32_t blocks = groups(count, kBlock);
        run(SortStep::Keys, 0, groups(count, kGroup));
        run(SortStep::Blocks, 0, blocks);
        for (std::uint32_t sorted = kBlock; sorted < count; sorted *= 2) {
            // The pairs whose first entry exists
            const auto pairs = [&](std::uint32_t apart) {
                const std::uint32_t whole = count / (2 * apart) * apart;
                return groups(whole + std::min(count % (2 * apart), apart), kGroup);
            };
            run(SortStep::MirroredPairs, sorted, pairs(sorted));
            for (std::uint32_t apart = sorted / 2; apart >= kBlock; apart /= 2)
                run(SortStep::Pairs, apart, pairs(apart));
            run(SortStep::BlockEnds, 0, blocks);
        }
        frame.submitBefore(cmd, "particle order");
        return true;
    }

    void GpuParticleRenderer::draw(MeshRenderer& renderer, GpuParticleEmitter& emitter,
                                   const CameraMatrices& camera, const ParticleBillboardOptions& options) {
        const VolumetricFog& fog = renderer.prepareVolumetricFog();
        SDL_GPURenderPass* const pass = renderer.currentPass();
        CommandBuffer* const cmd = renderer.currentCommandBuffer();
        if (!pass || !cmd || !valid() || !emitter.valid()) return;
        simulate(*cmd, emitter); // If the game didn't
        const std::uint32_t count = emitter.aliveAtMost();
        if (count == 0) return;
        const ParticleEmitterDesc& desc = emitter.m_desc;
        const bool sorted = desc.blend == ParticleBlend::Alpha && options.sortBackToFront && count > 1 &&
                            sort(*cmd, emitter, camera.position);

        const glm::mat4 toWorld = glm::inverse(camera.view);
        DrawUniform uniform{};
        uniform.viewProjection = renderer.viewProjection();
        uniform.range = {slotOf(emitter.m_first, desc.capacity), desc.capacity, count, sorted ? 1 : 0};
        uniform.sheet =
            glm::uvec4(glm::uvec2(glm::max(options.sheetGrid, glm::ivec2(1))), std::max(desc.frames, 1), 0);
        uniform.keys = {std::clamp(desc.colorOverLife.count, 1, 4), std::clamp(desc.sizeOverLife.count, 1, 4),
                        0, 0};
        uniform.origin = glm::vec4(emitter.m_origin, desc.worldSpace ? 1.0f : 0.0f);
        uniform.rotation = toVec4(emitter.m_rotation);
        uniform.right = toWorld[0];
        uniform.up = toWorld[1];
        uniform.colorTimes = toVec4(desc.colorOverLife.times);
        uniform.colors = desc.colorOverLife.colors;
        uniform.sizeTimes = toVec4(desc.sizeOverLife.times);
        uniform.sizes = toVec4(desc.sizeOverLife.values);

        SDL_BindGPUGraphicsPipeline(pass,
                                    desc.blend == ParticleBlend::Additive ? m_additive.get() : m_alpha.get());
        SDL_PushGPUVertexUniformData(cmd->get(), 0, &uniform, sizeof(uniform));
        SDL_GPUBuffer* const buffers[2] = {emitter.m_particles.get(), m_order.get()};
        SDL_BindGPUVertexStorageBuffers(pass, 0, buffers, 2);
        const Texture2D& texture = options.texture && *options.texture ? *options.texture : m_dot;
        bindParticleTextures(*cmd, pass, {texture.gpu().get(), m_linear.get()}, fog, desc.blend);
        SDL_DrawGPUPrimitives(pass, count * 6, 1, 0, 0);
        renderer.resetBoundPipeline(); // The next mesh binds its own again
    }

    std::vector<Particle> GpuParticleRenderer::read(const GpuParticleEmitter& emitter, bool sorted) {
        std::vector<Particle> particles;
        const std::uint32_t count = emitter.aliveAtMost();
        const std::uint32_t capacity = emitter.m_desc.capacity;
        if (!emitter.valid() || count == 0 || (sorted && count > m_orderCapacity)) return particles;
        const std::vector<std::uint8_t> bytes =
            m_device.downloadBuffer(emitter.m_particles, capacity * sizeof(GpuParticle));
        std::vector<glm::uvec2> order;
        if (sorted) {
            const std::vector<std::uint8_t> entries =
                m_device.downloadBuffer(m_order, count * sizeof(glm::uvec2));
            order.resize(entries.size() / sizeof(glm::uvec2));
            std::memcpy(order.data(), entries.data(), order.size() * sizeof(glm::uvec2));
        }
        if (bytes.empty() || (sorted && order.empty())) return particles;
        for (std::uint32_t i = 0; i < count; i++) {
            const std::uint32_t index = sorted ? order[i].y : i;
            if (index >= count) continue;
            GpuParticle in;
            std::memcpy(&in, bytes.data() + slotOf(emitter.m_first + index, capacity) * sizeof(in),
                        sizeof(in));
            if (in.positionAge.w >= in.velocityLife.w) continue;
            Particle p;
            p.position = glm::vec3(in.positionAge);
            p.velocity = glm::vec3(in.velocityLife);
            p.age = in.positionAge.w;
            p.life = in.velocityLife.w;
            p.size = in.look.x;
            p.rotation = in.look.y;
            p.spin = in.look.z;
            particles.push_back(p);
        }
        return particles;
    }

} // namespace mge
