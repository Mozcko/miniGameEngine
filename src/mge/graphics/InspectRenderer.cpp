#include <mge/graphics/InspectRenderer.h>

#include <mge/core/LocalLights.h>

#include <glm/gtc/matrix_transform.hpp>

#include <vector>

namespace mge {

    bool InspectRenderer::begin(CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                                std::uint32_t height, float fovY, const InspectLightRig& rig) {
        if (!m_renderer.beginOverlay(cmd, target, width, height)) return false;
        m_active = true;
        m_size = glm::vec2(float(width), float(height));
        m_viewProjection = glm::perspectiveRH_ZO(fovY, float(width) / float(height), 0.02f, 50.0f);
        m_renderer.setCamera(m_viewProjection, glm::vec3(0.0f));
        Lighting lighting;
        lighting.sunDirection = glm::normalize(rig.keyDirection);
        lighting.sunColor = rig.keyColor;
        lighting.skyAmbient = rig.fillSky;
        lighting.groundAmbient = rig.fillGround;
        lighting.fog = false;
        m_renderer.setLighting(lighting);
        std::vector<LocalLight> rim;
        if (rig.rimIntensity > 0.0f)
            rim.push_back(LocalLight::point(glm::vec3(0.0f, 0.35f * rig.rimDistance, -1.0f - rig.rimDistance),
                                            rig.rimColor, rig.rimIntensity, 3.0f * rig.rimDistance + 2.0f));
        m_renderer.setLocalLights(rim);
        return true;
    }

    void InspectRenderer::draw(const GpuMesh& mesh, const glm::mat4& model, const Texture2D* texture,
                               const MeshMaterial& material, MeshPass pass) {
        if (m_active) m_renderer.draw(mesh, model, texture, pass, material);
    }

    void InspectRenderer::end() {
        if (!m_active) return;
        m_renderer.end();
        m_renderer.setLocalLights({});
        m_active = false;
    }

    std::optional<glm::vec2> InspectRenderer::screenAnchor(const glm::vec3& localPoint,
                                                           const glm::mat4& model) const {
        const glm::vec4 clip = m_viewProjection * model * glm::vec4(localPoint, 1.0f);
        if (clip.w <= 1e-6f) return std::nullopt;
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        return glm::vec2((ndc.x * 0.5f + 0.5f) * m_size.x, (0.5f - ndc.y * 0.5f) * m_size.y);
    }

} // namespace mge
