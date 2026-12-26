#pragma once

#include <mge/gpu/GpuDevice.h>

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

namespace mge {

    // Joint matrices of every skinned instance drawn this frame, in one GPU storage buffer (#201). Per frame:
    //   palette.clear();
    //   first = palette.add(skinMatrices);     // per instance (computeSkinMatrices)
    //   palette.upload();                      // before MeshRenderer::begin (it is a copy pass)
    //   renderer.drawSkinned(mesh, palette, first, count, model, ...);
    // Uploading cycles the buffer, so the previous frame can still read its copy.
    class JointPalette {
    public:
        explicit JointPalette(GpuDevice& device);

        bool valid() const { return static_cast<bool>(m_buffer); }

        void clear() { m_matrices.clear(); }
        // Appends the matrices; returns the index of the first one (pass it to drawSkinned)
        std::uint32_t add(const std::vector<glm::mat4>& skin);
        // Copies the matrices to the GPU, growing the buffer when needed. false = upload failed
        bool upload();

        const GpuBuffer& buffer() const { return m_buffer; }
        std::uint32_t jointCount() const { return static_cast<std::uint32_t>(m_matrices.size()); }
        const std::vector<glm::mat4>& matrices() const { return m_matrices; }
        std::uint32_t capacity() const { return m_capacity; }

    private:
        GpuDevice& m_device;
        std::vector<glm::mat4> m_matrices;
        GpuBuffer m_buffer;
        std::uint32_t m_capacity = 0;
    };

} // namespace mge
