#include <mge/procgen/SplatMap.h>

#include <mge/core/Jobs.h>
#include <mge/procgen/Noise.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        constexpr std::size_t kRowsPerJob = 16;
        using Blend = std::array<float, SplatMap::kLayers>;

        Blend toBlend(const SplatMap::Weights& weights) {
            Blend blend{};
            for (std::size_t i = 0; i < blend.size(); ++i) blend[i] = float(weights[i]);
            return blend;
        }

        // Rounded so that they still sum up to 255: the strongest takes what is left
        SplatMap::Weights toWeights(const Blend& blend) {
            float sum = 0.0f;
            for (const float w : blend) sum += std::max(w, 0.0f);
            SplatMap::Weights weights{};
            if (!(sum > 0.0f)) {
                weights[0] = 255;
                return weights;
            }
            int left = 255;
            std::size_t most = 0;
            for (std::size_t i = 0; i < blend.size(); ++i) {
                const int w = int(std::max(blend[i], 0.0f) / sum * 255.0f);
                weights[i] = std::uint8_t(w);
                left -= w;
                if (blend[i] > blend[most]) most = i;
            }
            weights[most] = std::uint8_t(int(weights[most]) + left);
            return weights;
        }

        void cover(Blend& blend, int layer, float amount) {
            float sum = 0.0f;
            for (const float w : blend) sum += w;
            for (float& w : blend) w *= 1.0f - amount;
            blend[std::size_t(layer)] += sum * amount;
        }

        // 0 under low − blend / 2, 1 over low + blend / 2
        float rise(float low, float blend, float value) {
            if (std::isinf(low)) return low < 0.0f ? 1.0f : 0.0f;
            if (!(blend > 0.0f)) return value >= low ? 1.0f : 0.0f;
            const float t = std::clamp((value - low) / blend + 0.5f, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        bool isLayer(int layer) {
            return layer >= 0 && layer < SplatMap::kLayers;
        }
    } // namespace

    SplatMap::SplatMap(const glm::ivec2& size, float spacing, const glm::vec2& origin)
        : m_size(glm::clamp(size, glm::ivec2(1), glm::ivec2(16384))),
          m_spacing(spacing > 0.0f ? spacing : 1.0f), m_origin(origin) {
        m_weights.resize(std::size_t(m_size.x) * std::size_t(m_size.y));
        fill(0);
    }

    SplatMap SplatMap::over(const Heightfield& field, int samplesPerTexel) {
        const int step = std::max(samplesPerTexel, 1);
        return SplatMap(field.cells() / step + 1, field.spacing() * float(step),
                        glm::vec2(field.origin().x, field.origin().z));
    }

    void SplatMap::set(int x, int y, const Weights& weights) {
        if (x < 0 || y < 0 || x >= m_size.x || y >= m_size.y) return;
        m_weights[index(x, y)] = toWeights(toBlend(weights));
        m_changes.add({{x, y}, {x + 1, y + 1}});
    }

    SplatMap::Weights SplatMap::sample(float x, float z) const {
        if (empty()) return Weights{255};
        const glm::vec2 texel = glm::clamp((glm::vec2(x, z) - m_origin) / m_spacing + 0.5f, glm::vec2(0.0f),
                                           glm::vec2(m_size - 1));
        return at(int(texel.x), int(texel.y));
    }

    int SplatMap::strongest(float x, float z) const {
        const Weights weights = sample(x, z);
        return int(std::max_element(weights.begin(), weights.end()) - weights.begin());
    }

    void SplatMap::fill(int layer) {
        if (!isLayer(layer)) return;
        Weights all{};
        all[std::size_t(layer)] = 255;
        std::fill(m_weights.begin(), m_weights.end(), all);
        m_changes.add({glm::ivec2(0), m_size});
    }

    void SplatMap::paint(const glm::vec2& center, float radius, int layer, float strength) {
        if (empty() || !isLayer(layer) || !(radius > 0.0f)) return;
        const glm::vec2 local = (center - m_origin) / m_spacing;
        const glm::vec2 reach(radius / m_spacing);
        const glm::vec2 most(m_size);
        const GridRect rect{glm::ivec2(glm::clamp(glm::ceil(local - reach), glm::vec2(0.0f), most)),
                            glm::ivec2(glm::clamp(glm::floor(local + reach) + 1.0f, glm::vec2(0.0f), most))};
        if (rect.empty()) return;
        for (int y = rect.min.y; y < rect.max.y; ++y) {
            for (int x = rect.min.x; x < rect.max.x; ++x) {
                const float away = glm::length(glm::vec2(x, y) - local) / reach.x;
                const float amount = std::clamp((1.0f - away) * 2.0f, 0.0f, 1.0f) * strength;
                if (amount <= 0.0f) continue;
                Blend blend = toBlend(at(x, y));
                cover(blend, layer, std::min(amount, 1.0f));
                m_weights[index(x, y)] = toWeights(blend);
            }
        }
        m_changes.add(rect);
    }

    void SplatMap::apply(const Heightfield& field, const std::vector<SplatRule>& rules, JobSystem* jobs,
                         const GridRect& part) {
        const GridRect rect = (part.empty() ? GridRect{glm::ivec2(0), m_size} : part).clipped(m_size);
        if (rect.empty() || field.empty()) return;
        std::vector<Noise> noises;
        noises.reserve(rules.size());
        for (const SplatRule& rule : rules) noises.emplace_back(rule.seed);
        parallelFor(jobs, std::size_t(rect.size().y), kRowsPerJob, [&](std::size_t first, std::size_t last) {
            for (std::size_t row = first; row < last; ++row) {
                const int y = rect.min.y + int(row);
                for (int x = rect.min.x; x < rect.max.x; ++x) {
                    const glm::vec2 p = m_origin + glm::vec2(x, y) * m_spacing;
                    const float height = field.height(p.x, p.y);
                    const float slope =
                        glm::degrees(std::acos(std::clamp(field.normal(p.x, p.y).y, 0.0f, 1.0f)));
                    Blend blend = toBlend(at(x, y));
                    for (std::size_t i = 0; i < rules.size(); ++i) {
                        const SplatRule& rule = rules[i];
                        if (!isLayer(rule.layer)) continue;
                        float amount = rule.strength * rise(rule.minHeight, rule.heightBlend, height) *
                                       (1.0f - rise(rule.maxHeight, rule.heightBlend, height));
                        // Flat ground is 0 degrees, and what goes up to 90 has no end
                        if (rule.minSlope > 0.0f) amount *= rise(rule.minSlope, rule.slopeBlend, slope);
                        if (rule.maxSlope < 90.0f)
                            amount *= 1.0f - rise(rule.maxSlope, rule.slopeBlend, slope);
                        if (amount > 0.0f && rule.noise > 0.0f) {
                            const glm::vec2 q = p / std::max(rule.noiseSize, 1e-3f);
                            const float patch =
                                noises[i].fbm(NoiseType::Simplex, q.x, q.y, {3, 1.0f}) * 2.0f + 0.5f;
                            amount *= 1.0f - rule.noise * std::clamp(patch, 0.0f, 1.0f);
                        }
                        if (amount > 0.0f) cover(blend, rule.layer, std::min(amount, 1.0f));
                    }
                    m_weights[index(x, y)] = toWeights(blend);
                }
            }
        });
        m_changes.add(rect);
    }

} // namespace mge
