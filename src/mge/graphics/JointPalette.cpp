#include <mge/graphics/JointPalette.h>

#include <mge/core/Log.h>

namespace mge {

    namespace {
        constexpr std::uint32_t kInitialJoints = 256;

        GpuBuffer createPaletteBuffer(GpuDevice& device, std::uint32_t joints) {
            return device.createBuffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ,
                                       joints * static_cast<std::uint32_t>(sizeof(glm::mat4)));
        }
    } // namespace

    JointPalette::JointPalette(GpuDevice& device) : m_device(device) {
        m_buffer = createPaletteBuffer(device, kInitialJoints);
        if (!m_buffer) {
            MGE_LOG_ERROR("Graphics", "Failed to create the joint palette buffer");
            return;
        }
        m_capacity = kInitialJoints;
        // Identity matrices, so a draw before the first upload shows the bind pose
        const std::vector<glm::mat4> identity(kInitialJoints, glm::mat4(1.0f));
        m_device.uploadToBuffer(m_buffer, identity.data(), m_capacity * std::uint32_t(sizeof(glm::mat4)));
    }

    std::uint32_t JointPalette::add(const std::vector<glm::mat4>& skin) {
        const auto first = static_cast<std::uint32_t>(m_matrices.size());
        m_matrices.insert(m_matrices.end(), skin.begin(), skin.end());
        return first;
    }

    bool JointPalette::upload() {
        if (m_matrices.empty()) return true;
        const auto count = static_cast<std::uint32_t>(m_matrices.size());
        if (count > m_capacity) {
            std::uint32_t capacity = std::max(m_capacity, kInitialJoints);
            while (capacity < count) capacity *= 2;
            GpuBuffer grown = createPaletteBuffer(m_device, capacity);
            if (!grown) {
                MGE_LOG_ERROR("Graphics", "Failed to grow the joint palette to ", capacity, " joints");
                return false;
            }
            m_buffer = std::move(grown);
            m_capacity = capacity;
        }
        return m_device.uploadToBuffer(m_buffer, m_matrices.data(), count * std::uint32_t(sizeof(glm::mat4)),
                                       true);
    }

} // namespace mge
