#include <mge/procgen/Brdf.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mge {

    namespace {
        constexpr float kPi = 3.14159265358979f;

        // Van der Corput radical inverse in base 2 (bit reversal)
        float radicalInverse(std::uint32_t bits) {
            bits = (bits << 16u) | (bits >> 16u);
            bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
            bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
            bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
            bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
            return static_cast<float>(bits) * 2.3283064365386963e-10f; // / 2^32
        }

        // Half vector around N = +Z, distributed by GGX with alpha = roughness²
        glm::vec3 importanceSampleGgx(float u, float v, float roughness) {
            const float a = roughness * roughness;
            const float phi = 2.0f * kPi * u;
            const float cosTheta = std::sqrt((1.0f - v) / (1.0f + (a * a - 1.0f) * v));
            const float sinTheta = std::sqrt(std::max(0.0f, 1.0f - cosTheta * cosTheta));
            return {sinTheta * std::cos(phi), sinTheta * std::sin(phi), cosTheta};
        }

        float geometrySchlick(float nDotX, float k) {
            return nDotX / (nDotX * (1.0f - k) + k);
        }
    } // namespace

    glm::vec2 integrateBrdf(float nDotV, float roughness, int samples) {
        nDotV = std::clamp(nDotV, 1e-4f, 1.0f);
        roughness = std::clamp(roughness, 0.0f, 1.0f);
        samples = std::max(samples, 1);
        const glm::vec3 view(std::sqrt(1.0f - nDotV * nDotV), 0.0f, nDotV);
        const float k = roughness * roughness / 2.0f;

        double scale = 0.0, bias = 0.0;
        for (int i = 0; i < samples; i++) {
            const glm::vec3 h = importanceSampleGgx(static_cast<float>(i) / static_cast<float>(samples),
                                                    radicalInverse(static_cast<std::uint32_t>(i)), roughness);
            const float vDotH = glm::dot(view, h);
            const glm::vec3 light = 2.0f * vDotH * h - view;
            const float nDotL = light.z;
            if (nDotL <= 0.0f) continue;
            const float nDotH = std::max(h.z, 1e-6f);
            const float geometry = geometrySchlick(nDotV, k) * geometrySchlick(nDotL, k);
            const float visibility = geometry * std::max(vDotH, 0.0f) / (nDotH * nDotV);
            const float fresnel = std::pow(1.0f - std::max(vDotH, 0.0f), 5.0f);
            scale += (1.0f - fresnel) * visibility;
            bias += fresnel * visibility;
        }
        return glm::vec2(static_cast<float>(scale / samples), static_cast<float>(bias / samples));
    }

    Image brdfLut(int size, int samples) {
        size = std::max(size, 1);
        Image image(static_cast<std::uint32_t>(size), static_cast<std::uint32_t>(size));
        for (int y = 0; y < size; y++) {
            const float roughness = (static_cast<float>(y) + 0.5f) / static_cast<float>(size);
            for (int x = 0; x < size; x++) {
                const float nDotV = (static_cast<float>(x) + 0.5f) / static_cast<float>(size);
                const glm::vec2 v = integrateBrdf(nDotV, roughness, samples);
                image.set(x, y, {v.x, v.y, 0.0f, 1.0f});
            }
        }
        return image;
    }

} // namespace mge
