#include <mge/core/ShadowAtlas.h>

#include <algorithm>

namespace mge {

    float shadowPriority(const LocalLight& light, const glm::vec3& camera) {
        return light.range / std::max(glm::length(light.position - camera), 1e-3f);
    }

    const std::vector<ShadowAtlasEntry>& ShadowAtlasAllocator::allocate(const std::vector<LocalLight>& lights,
                                                                        const glm::vec3& camera,
                                                                        int maxLights, int tileCount) {
        const std::vector<ShadowAtlasEntry> previous = std::move(m_entries);
        m_entries.clear();
        tileCount = std::clamp(tileCount, 0, kMaxShadowTiles);
        if (maxLights <= 0 || tileCount <= 0) return m_entries;

        auto previousOf = [&](std::uint32_t id) -> const ShadowAtlasEntry* {
            if (id == 0) return nullptr;
            for (const ShadowAtlasEntry& e : previous)
                if (e.id == id) return &e;
            return nullptr;
        };
        struct Candidate {
            std::uint32_t index;
            float score;
        };
        std::vector<Candidate> candidates;
        for (std::size_t i = 0; i < lights.size(); ++i) {
            const LocalLight& l = lights[i];
            if (!l.castsShadow || l.range <= 0.0f) continue;
            float score = shadowPriority(l, camera);
            if (previousOf(l.id)) score *= stability;
            candidates.push_back({std::uint32_t(i), score});
        }
        std::stable_sort(candidates.begin(), candidates.end(),
                         [](const Candidate& a, const Candidate& b) { return a.score > b.score; });

        // Who gets a shadow
        int remaining = tileCount;
        for (const Candidate& c : candidates) {
            if (int(m_entries.size()) >= maxLights) break;
            const LocalLight& l = lights[c.index];
            const int need = l.isSpot() ? 1 : 6;
            if (need > remaining) continue; // A spot may still fit
            ShadowAtlasEntry entry;
            entry.light = c.index;
            entry.id = l.id;
            entry.tileCount = need;
            entry.tiles.fill(-1);
            m_entries.push_back(entry);
            remaining -= need;
        }

        // Which tiles: the same as last frame where possible, then the lowest free ones
        std::array<bool, kMaxShadowTiles> used{};
        for (ShadowAtlasEntry& e : m_entries) {
            const ShadowAtlasEntry* before = previousOf(e.id);
            if (!before || before->tileCount != e.tileCount) continue;
            bool free = true;
            for (int t = 0; t < e.tileCount; ++t) {
                const int tile = before->tiles[std::size_t(t)];
                free = free && tile >= 0 && tile < tileCount && !used[std::size_t(tile)];
            }
            if (!free) continue;
            for (int t = 0; t < e.tileCount; ++t) {
                e.tiles[std::size_t(t)] = before->tiles[std::size_t(t)];
                used[std::size_t(e.tiles[std::size_t(t)])] = true;
            }
        }
        for (ShadowAtlasEntry& e : m_entries) {
            if (e.tiles[0] >= 0) continue;
            int next = 0;
            for (int t = 0; t < e.tileCount; ++t) {
                while (used[std::size_t(next)]) ++next;
                e.tiles[std::size_t(t)] = next;
                used[std::size_t(next)] = true;
            }
        }
        return m_entries;
    }

} // namespace mge
