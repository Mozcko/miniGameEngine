#include <mge/graphics/DecalSet.h>

#include <mge/core/Log.h>

#include <algorithm>
#include <cmath>

namespace mge {

    struct DecalSet::Data {
        glm::vec4 boxX;
        glm::vec4 boxY;
        glm::vec4 boxZ;
        glm::vec4 color;
        glm::vec4 params;
        glm::vec4 surface;
    };

    namespace {
        constexpr std::size_t kInitialDecals = 64;
        constexpr std::size_t kMaxDecals = 65536; // The clusters hold 16 bits per decal
        constexpr float kAngleFade = 15.0f; // Degrees before maxAngle where it begins to fade

    } // namespace

    DecalSet::DecalSet(GpuDevice& device, const DecalSettings& settings)
        : m_device(device), m_layers(device, settings.textureSize, settings.maxAnisotropy, false) {
        reserve(1);
    }

    bool DecalSet::setMaterial(const std::string& name, const DecalMaterial& material) {
        const auto known = m_materials.find(name);
        Material entry;
        entry.layer =
            known != m_materials.end() ? known->second.layer : static_cast<std::uint32_t>(m_materials.size());
        entry.surface =
            glm::vec4(material.roughness, material.metallic, material.emissive, material.albedoStrength);
        entry.normalScale = material.normal && *material.normal ? material.normalScale : 0.0f;

        if (!valid() || !m_layers.set(entry.layer, {material.albedo, material.normal,
                                                    material.metallicRoughness, true})) {
            MGE_LOG_ERROR("Graphics", "The decal material \"", name, "\" could not be created");
            return false;
        }
        m_materials[name] = entry;
        return true;
    }

    bool DecalSet::reserve(std::size_t count) {
        if (count <= m_capacity) return true;
        std::size_t capacity = std::max(m_capacity, kInitialDecals);
        while (capacity < count) capacity *= 2;
        const auto bytes = static_cast<std::uint32_t>(capacity * sizeof(Data));
        GpuBuffer buffer = m_device.createBuffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, bytes);
        GpuTransferBuffer staging = m_device.createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes);
        if (!buffer || !staging) return false; // Logged by the device
        m_buffer = std::move(buffer);
        m_staging = std::move(staging);
        m_capacity = capacity;
        return true;
    }

    void DecalSet::update(Registry& registry) {
        gatherDecals(registry, m_placed);
        update(m_placed);
    }

    void DecalSet::update(const std::vector<PlacedDecal>& decals) {
        m_bounds.clear();
        if (decals.empty() || !valid()) return;
        const std::size_t most = std::min(decals.size(), kMaxDecals);
        void* mapped =
            reserve(most) ? SDL_MapGPUTransferBuffer(m_device.get(), m_staging.get(), true) : nullptr;
        if (!mapped) {
            MGE_LOG_ERROR("Graphics", "No memory for ", most, " decals: they are left out");
            return;
        }
        Data* out = static_cast<Data*>(mapped);
        std::string name;
        for (const PlacedDecal& d : decals) {
            if (m_bounds.size() == most) break;
            name.assign(d.material);
            const auto material = m_materials.find(name);
            if (material == m_materials.end()) {
                if (std::find(m_missing.begin(), m_missing.end(), name) == m_missing.end()) {
                    MGE_LOG_WARN("Graphics", "There is no decal material \"", name, "\"");
                    m_missing.push_back(name);
                }
                continue;
            }
            const glm::mat4 rows = glm::transpose(d.toBox);
            const float end = std::clamp(d.maxAngle, 0.0f, 180.0f);
            // At 180 degrees there is no limit
            const float cosEnd = end < 180.0f ? std::cos(glm::radians(end)) : -3.0f;
            const float cosStart =
                end < 180.0f ? std::cos(glm::radians(std::max(end - kAngleFade, 0.0f))) : -2.0f;
            Data data;
            data.boxX = rows[0];
            data.boxY = rows[1];
            data.boxZ = rows[2];
            data.color = d.color;
            data.params = glm::vec4(float(material->second.layer), material->second.normalScale, cosEnd,
                                    std::max(cosStart, cosEnd + 1e-4f));
            data.surface = material->second.surface;
            *out++ = data;
            m_bounds.push_back(LocalLight::point(d.center, glm::vec3(0.0f), 0.0f, d.radius));
        }
        SDL_UnmapGPUTransferBuffer(m_device.get(), m_staging.get());
        if (m_bounds.empty()) return;
        CommandBuffer cmd = m_device.acquireCommandBuffer();
        if (!cmd) {
            m_bounds.clear();
            return;
        }
        {
            CopyPass copy = cmd.beginCopyPass();
            const SDL_GPUTransferBufferLocation source{m_staging.get(), 0};
            const SDL_GPUBufferRegion destination{m_buffer.get(), 0,
                                                  static_cast<std::uint32_t>(m_bounds.size() * sizeof(Data))};
            SDL_UploadToGPUBuffer(copy.get(), &source, &destination, true);
        }
        if (!cmd.submit()) m_bounds.clear();
    }

} // namespace mge
