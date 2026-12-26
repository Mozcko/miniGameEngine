#include <mge/graphics/Terrain.h>

#include <mge/core/Jobs.h>
#include <mge/core/Log.h>

#include <shaders/terrain_frag.h>
#include <shaders/terrain_vert.h>

#include <glm/packing.hpp>

#include <algorithm>
#include <cstring>
#include <utility>

namespace mge {

    namespace {
        constexpr std::uint32_t kSide = TerrainLod::kPatchQuads + 1; // Vertices
        constexpr std::uint32_t kPatchIndices = TerrainLod::kPatchQuads * TerrainLod::kPatchQuads * 6;
        constexpr std::size_t kPatchesPerDraw = 960;
        constexpr std::size_t kRowsPerJob = 32;

        // The Transforms block of terrain.vert: at most 4096 bytes fit in a push
        struct PatchUniform {
            glm::mat4 viewProjection;
            glm::vec4 origin;
            glm::vec4 eye;
            glm::ivec4 field;
            std::array<std::uint32_t, kPatchesPerDraw> patches;
        };
        static_assert(sizeof(PatchUniform) <= 4096);

        GpuSampler createSampler(GpuDevice& device, SDL_GPUFilter filter) {
            SDL_GPUSamplerCreateInfo info{};
            info.min_filter = info.mag_filter = filter;
            info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
            info.address_mode_u = info.address_mode_v = info.address_mode_w =
                SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            info.max_lod = 1000.0f;
            return device.createSampler(info);
        }

        GpuTexture createTexture(GpuDevice& device, SDL_GPUTextureFormat format, const glm::ivec2& size,
                                 std::uint32_t layers, bool mipmaps) {
            SDL_GPUTextureCreateInfo info{};
            info.type = layers > 1 ? SDL_GPU_TEXTURETYPE_2D_ARRAY : SDL_GPU_TEXTURETYPE_2D;
            info.format = format;
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
            if (mipmaps) info.usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
            info.width = std::uint32_t(size.x);
            info.height = std::uint32_t(size.y);
            info.layer_count_or_depth = layers;
            info.num_levels = mipmaps ? Texture2D::fullMipCount(info.width, info.height) : 1;
            info.sample_count = SDL_GPU_SAMPLECOUNT_1;
            return device.createTexture(info);
        }

        // x and z of the normal between the samples around one
        glm::vec2 slopeAt(const Heightfield& field, int x, int z) {
            const glm::ivec2 last = field.cells();
            const int left = std::max(x - 1, 0), right = std::min(x + 1, last.x);
            const int up = std::max(z - 1, 0), down = std::min(z + 1, last.y);
            const float dx =
                (field.at(right, z) - field.at(left, z)) / (float(right - left) * field.spacing());
            const float dz = (field.at(x, down) - field.at(x, up)) / (float(down - up) * field.spacing());
            const glm::vec3 n = glm::normalize(glm::vec3(-dx, 1.0f, -dz));
            return {n.x, n.z};
        }
    } // namespace

    // The Ground block of terrain.frag
    struct Terrain::GroundUniform {
        glm::vec4 normalUv{0.0f};
        glm::vec4 splatUv{0.0f};
        glm::vec4 options{0.0f};
        struct Layer {
            glm::vec4 color{1.0f};
            glm::vec4 surface{0.0f};
        };
        std::array<Layer, kLayers> layers;
    };

    Terrain::Terrain(GpuDevice& device, const TerrainSettings& settings)
        : m_device(device), m_settings(settings),
          m_layers(device, settings.textureSize, settings.maxAnisotropy, true) {
        std::vector<std::uint32_t> indices;
        indices.reserve(kPatchIndices);
        for (std::uint32_t z = 0; z + 1 < kSide; ++z) {
            for (std::uint32_t x = 0; x + 1 < kSide; ++x) { // Split like the cells of a Heightfield
                const std::uint32_t a = z * kSide + x;
                const std::uint32_t b = a + 1, c = a + kSide, d = c + 1;
                indices.insert(indices.end(), {a, c, b, b, c, d});
            }
        }
        const auto bytes = static_cast<std::uint32_t>(indices.size() * sizeof(std::uint32_t));
        m_indices = device.createBuffer(SDL_GPU_BUFFERUSAGE_INDEX, bytes);
        if (m_indices && !device.uploadToBuffer(m_indices, indices.data(), bytes)) m_indices = GpuBuffer();
        m_nearest = createSampler(device, SDL_GPU_FILTER_NEAREST);
        m_linear = createSampler(device, SDL_GPU_FILTER_LINEAR);
        // The arrays exist from the start, white and flat
        if (valid() && !m_layers.set(kLayers - 1, {})) m_indices = GpuBuffer();
        for (std::uint32_t i = 0; valid() && i + 1 < std::uint32_t(kLayers); ++i) m_layers.set(i, {});
    }

    void Terrain::setHeightfield(std::shared_ptr<const Heightfield> field) {
        if (field == m_field) return;
        m_field = std::move(field);
        m_newField = true;
        m_ready = false;
        m_failed = false;
    }

    void Terrain::setSplatMap(std::shared_ptr<const SplatMap> splat) {
        if (splat == m_splat) return;
        m_splat = std::move(splat);
        m_newSplat = true;
        m_ready = false;
        m_failed = false;
    }

    bool Terrain::setLayer(int index, const TerrainLayer& layer) {
        if (index < 0 || index >= kLayers) {
            MGE_LOG_ERROR("Graphics", "A terrain has layers 0 to ", kLayers - 1, ", not ", index);
            return false;
        }
        const auto i = std::size_t(index);
        if (!valid() || !m_layers.set(std::uint32_t(index),
                                      {layer.albedo, layer.normal, layer.metallicRoughness, false})) {
            MGE_LOG_ERROR("Graphics", "Layer ", index, " of a terrain could not be created");
            return false;
        }
        m_look[i] = layer;
        m_bumps[i] = layer.normal && *layer.normal;
        m_look[i].albedo = m_look[i].normal = m_look[i].metallicRoughness = nullptr;
        return true;
    }

    void Terrain::setSettings(const TerrainSettings& settings) {
        const std::uint32_t textureSize = m_settings.textureSize;
        const float maxAnisotropy = m_settings.maxAnisotropy;
        m_settings = settings;
        m_settings.textureSize = textureSize;
        m_settings.maxAnisotropy = maxAnisotropy;
    }

    bool Terrain::updateHeights(JobSystem* jobs) {
        const Heightfield& field = *m_field;
        if (m_newField || field.size() != m_size) {
            m_heights = createTexture(m_device, SDL_GPU_TEXTUREFORMAT_R32_FLOAT, field.size(), 1, false);
            m_normals = createTexture(m_device, SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT, field.size(), 1, true);
            if (!m_heights || !m_normals) return false;
            m_size = field.size();
            m_heightRevision = 0;
        } else if (field.changes().revision() == m_heightRevision) {
            return true;
        }
        const GridRect rect = m_newField ? GridRect{{0, 0}, m_size}
                                         : field.changes().since(m_heightRevision, m_size).clipped(m_size);
        if (!rect.empty()) {
            // A row at a time, on the jobs: both go to the GPU tightly packed
            const auto upload = [&](const GpuTexture& texture, const GridRect& part, const auto& texel) {
                const glm::ivec2 size = part.size();
                m_upload.resize(std::size_t(size.x) * std::size_t(size.y));
                parallelFor(jobs, std::size_t(size.y), kRowsPerJob, [&](std::size_t first, std::size_t last) {
                    for (std::size_t z = first; z < last; ++z) {
                        std::uint32_t* out = m_upload.data() + z * std::size_t(size.x);
                        for (int x = part.min.x; x < part.max.x; ++x) *out++ = texel(x, part.min.y + int(z));
                    }
                });
                return m_device.uploadTextureRegion(texture, glm::uvec2(part.min), glm::uvec2(size),
                                                    m_upload.data(), m_upload.size() * sizeof(std::uint32_t));
            };
            const GridRect around = GridRect{rect.min - 1, rect.max + 1}.clipped(m_size);
            const bool done = upload(m_heights, rect,
                                     [&](int x, int z) {
                                         const float height = field.at(x, z);
                                         std::uint32_t bits = 0;
                                         std::memcpy(&bits, &height, sizeof(bits));
                                         return bits;
                                     }) &&
                              upload(m_normals, around,
                                     [&](int x, int z) { return glm::packHalf2x16(slopeAt(field, x, z)); }) &&
                              m_device.generateMipmaps(m_normals);
            if (!done) return false;
        }
        m_heightRevision = field.changes().revision();
        m_newField = false;
        return true;
    }

    bool Terrain::updateSplat() {
        const bool none = !m_splat || m_splat->empty();
        const glm::ivec2 size = none ? glm::ivec2(1) : m_splat->size();
        const std::uint64_t revision = none ? 0 : m_splat->changes().revision();
        const bool all = m_newSplat || size != m_splatSize || !m_weights;
        if (!all && revision == m_splatRevision) return true;
        if (size != m_splatSize || !m_weights) {
            m_weights = createTexture(m_device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, size, 2, true);
            if (!m_weights) return false;
            m_splatSize = size;
        }
        const GridRect rect =
            all ? GridRect{{0, 0}, size} : m_splat->changes().since(m_splatRevision, size).clipped(size);
        const glm::ivec2 part = rect.size();
        for (std::uint32_t layer = 0; layer < 2 && !rect.empty(); ++layer) {
            m_upload.clear();
            for (int y = rect.min.y; y < rect.max.y; ++y) {
                for (int x = rect.min.x; x < rect.max.x; ++x) {
                    const SplatMap::Weights weights = none ? SplatMap::Weights{255} : m_splat->at(x, y);
                    std::uint32_t texel = 0;
                    std::memcpy(&texel, weights.data() + layer * 4, sizeof(texel));
                    m_upload.push_back(texel);
                }
            }
            if (!m_device.uploadTextureRegion(m_weights, glm::uvec2(rect.min), glm::uvec2(part),
                                              m_upload.data(), m_upload.size() * sizeof(std::uint32_t),
                                              layer))
                return false;
        }
        const bool mipmaps = !rect.empty() && std::max(size.x, size.y) > 1;
        if (mipmaps && !m_device.generateMipmaps(m_weights)) return false;
        m_splatRevision = revision;
        m_newSplat = false;
        return true;
    }

    bool Terrain::update(JobSystem* jobs) {
        m_ready = false;
        if (!m_field || m_field->empty() || !valid() || m_failed) return false;
        if (!updateHeights(jobs) || !updateSplat()) {
            MGE_LOG_ERROR("Graphics", "The GPU can't hold a terrain of ", m_field->size().x, " x ",
                          m_field->size().y, " samples");
            m_failed = true; // Until it gets another one
            return false;
        }
        m_ready = true;
        return true;
    }

    void Terrain::pushMaterial(CommandBuffer& cmd) const {
        GroundUniform data;
        const glm::vec2 texel = 1.0f / (m_field->spacing() * glm::vec2(m_size));
        data.normalUv = glm::vec4(texel, 0.5f / glm::vec2(m_size));
        if (m_splat && !m_splat->empty()) {
            // The two may lie apart
            const glm::vec2 apart = glm::vec2(m_field->origin().x, m_field->origin().z) - m_splat->origin();
            const glm::vec2 size(m_splatSize);
            data.splatUv =
                glm::vec4(1.0f / (m_splat->spacing() * size), (apart / m_splat->spacing() + 0.5f) / size);
        }
        const int flags = (m_settings.shading == Shading::Pbr ? 1 : 0) | (m_settings.receivesDecals ? 0 : 8);
        data.options = glm::vec4(float(flags), std::clamp(m_settings.variation, 0.0f, 1.0f),
                                 1.0f / std::max(m_settings.variationSize, 1e-3f), 0.0f);
        for (std::size_t i = 0; i < m_look.size(); ++i) {
            const TerrainLayer& look = m_look[i];
            data.layers[i].color = glm::vec4(look.color, 1.0f / std::max(look.tileSize, 1e-3f));
            data.layers[i].surface =
                glm::vec4(look.roughness, look.metallic, m_bumps[i] ? look.normalScale : 0.0f,
                          look.triplanar ? 1.0f : 0.0f);
        }
        SDL_PushGPUFragmentUniformData(cmd.get(), 3, &data, sizeof(data));
    }

    Terrain::Textures Terrain::textures() const {
        return {{m_layers.color(), m_layers.sampler()},
                {m_layers.surface(), m_layers.sampler()},
                {m_weights.get(), m_linear.get()},
                {m_normals.get(), m_linear.get()}};
    }

    std::uint32_t Terrain::draw(CommandBuffer& cmd, SDL_GPURenderPass* pass, const glm::mat4& viewProjection,
                                const Frustum& frustum, const glm::vec3& camera,
                                std::uint32_t& drawCalls) const {
        if (!m_ready || !pass) return 0;
        const float detail = std::max(m_settings.detail, TerrainLod::kMinDetail);
        TerrainLod::select(*m_field, camera, detail, &frustum, m_patches);
        if (m_patches.empty()) return 0;
        const SDL_GPUTextureSamplerBinding heights{m_heights.get(), m_nearest.get()};
        SDL_BindGPUVertexSamplers(pass, 0, &heights, 1);
        const SDL_GPUBufferBinding indices{m_indices.get(), 0};
        SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);

        PatchUniform data;
        data.viewProjection = viewProjection;
        data.origin = glm::vec4(m_field->origin(), m_field->spacing());
        data.eye = glm::vec4(TerrainLod::eye(*m_field, camera), detail);
        data.field = glm::ivec4(m_field->cells(), TerrainLod::maxLevel(*m_field), 0);
        for (std::size_t first = 0; first < m_patches.size(); first += kPatchesPerDraw) {
            const std::size_t count = std::min(m_patches.size() - first, kPatchesPerDraw);
            for (std::size_t i = 0; i < count; ++i) data.patches[i] = m_patches[first + i].packed();
            SDL_PushGPUVertexUniformData(cmd.get(), 0, &data, sizeof(data));
            SDL_DrawGPUIndexedPrimitives(pass, kPatchIndices, std::uint32_t(count), 0, 0, 0);
            ++drawCalls;
        }
        return std::uint32_t(m_patches.size());
    }

    GpuGraphicsPipeline Terrain::createPipeline(GpuDevice& device, GraphicsPipelineDesc desc) {
        ShaderResources resources;
        resources.samplers = 1;
        resources.uniformBuffers = 1;
        const GpuShader vertex = device.createShader(shaders::kTerrainVert, resources);
        if (!vertex) return {};
        desc.vertexShader = &vertex;
        desc.gpuVertexInput = false;
        return device.createGraphicsPipeline(desc);
    }

    GpuShader Terrain::createFragmentShader(GpuDevice& device) {
        ShaderResources resources; // As mesh.frag
        resources.samplers = 11;
        resources.uniformBuffers = 4;
        resources.storageBuffers = 4;
        return device.createShader(shaders::kTerrainFrag, resources);
    }

} // namespace mge
