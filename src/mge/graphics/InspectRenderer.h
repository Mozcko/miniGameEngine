#pragma once

#include <mge/graphics/Lighting.h>
#include <mge/graphics/MeshRenderer.h>

#include <glm/glm.hpp>

#include <optional>

namespace mge {

    // Studio lighting for an inspected prop: key (directional, from the viewer's upper left), fill
    // (hemisphere ambient) and rim (a point light behind the prop that outlines its silhouette)
    struct InspectLightRig {
        glm::vec3 keyDirection =
            glm::normalize(glm::vec3(0.5f, -0.6f, -0.6f)); // Direction the key light travels
        glm::vec3 keyColor{1.0f, 0.96f, 0.9f};
        glm::vec3 fillSky{0.35f, 0.38f, 0.45f};
        glm::vec3 fillGround{0.18f, 0.16f, 0.15f};
        glm::vec3 rimColor{0.8f, 0.85f, 1.0f};
        float rimIntensity = 3.0f;
        float rimDistance = 1.2f; // Behind the prop (−Z) and slightly above
    };

    // Draws an inspected prop on top of the frame in its own pass (#414): the scene's colour is kept, depth
    // starts cleared, so the prop never clips into the room's walls however close the camera is. The view is
    // the one of narrative::PropInspect – camera at the origin looking down −Z – so
    // `PropInspect::modelMatrix()` is the model.
    //
    //     inspect.begin(cmd, swapchain, w, h, glm::radians(40.0f));       // after the scene and
    //     post-processing inspect.draw(propMesh, prop.modelMatrix(), &propTexture, material); inspect.end();
    //     ... then the page overlay with mge_ui (screenAnchor places labels on the prop)
    class InspectRenderer {
    public:
        explicit InspectRenderer(MeshRenderer& renderer) : m_renderer(renderer) {}

        bool begin(CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width, std::uint32_t height,
                   float fovY, const InspectLightRig& rig = {});
        void draw(const GpuMesh& mesh, const glm::mat4& model, const Texture2D* texture = nullptr,
                  const MeshMaterial& material = {}, MeshPass pass = MeshPass::Opaque);
        void end();

        const glm::mat4& viewProjection() const { return m_viewProjection; }
        // Screen position (pixels, top-left origin) of a point on the prop (local space), for overlay labels
        std::optional<glm::vec2> screenAnchor(const glm::vec3& localPoint, const glm::mat4& model) const;

    private:
        MeshRenderer& m_renderer;
        glm::mat4 m_viewProjection{1.0f};
        glm::vec2 m_size{0.0f};
        bool m_active = false;
    };

} // namespace mge
