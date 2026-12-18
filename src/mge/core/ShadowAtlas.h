#pragma once

#include <mge/core/LocalLights.h>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <vector>

// Shadow atlas tile allocation for local lights (#365), headless: which shadow-casting point/spot lights get
// shadows this frame, and which atlas tiles they render into. ShadowMap uses it; the policy is testable here.
namespace mge {

    inline constexpr int kMaxShadowTiles = 16; // 4 × 4

    struct ShadowAtlasEntry {
        std::uint32_t light = 0; // Index into the lights list given to allocate()
        std::uint32_t id = 0;    // LocalLight::id
        int tileCount = 0;       // 1 for a spot, 6 for a point light (+X, −X, +Y, −Y, +Z, −Z)
        std::array<int, 6> tiles{};
    };

    // How much a light's shadow matters from `camera`: its range over its distance (a size-on-screen proxy;
    // lights around the camera rank first)
    float shadowPriority(const LocalLight& light, const glm::vec3& camera);

    class ShadowAtlasAllocator {
    public:
        // Lights with castsShadow, by shadowPriority (× stability for lights that had tiles last frame, so
        // they don't flicker in and out), take tiles while there are any (a point light needs 6): at most
        // maxLights of them. A light that keeps its shadow keeps its tiles (matched by LocalLight::id; id 0
        // never keeps). Entries are in priority order.
        const std::vector<ShadowAtlasEntry>& allocate(const std::vector<LocalLight>& lights,
                                                      const glm::vec3& camera, int maxLights, int tileCount);
        const std::vector<ShadowAtlasEntry>& entries() const { return m_entries; }
        void clear() { m_entries.clear(); }

        float stability = 1.5f;

    private:
        std::vector<ShadowAtlasEntry> m_entries;
    };

} // namespace mge
