#include <mge/graphics/ParticleDraw.h>

#include <algorithm>

namespace mge {

    void drawParticles2D(Batch2D& batch, const ParticleEmitter& emitter,
                         const ParticleDraw2DOptions& options) {
        const glm::ivec2 grid = glm::max(options.sheetGrid, glm::ivec2(1));
        const glm::vec2 cell(1.0f / float(grid.x), 1.0f / float(grid.y));
        const Particle* particles = emitter.particles();
        for (std::size_t i = 0; i < emitter.aliveCount(); ++i) {
            const Particle& p = particles[i];
            const glm::vec3 world = emitter.worldPosition(p);
            const glm::vec2 center = glm::vec2(world.x, world.y) * options.pixelsPerUnit + options.offset;
            const float size = emitter.sizeOf(p) * options.pixelsPerUnit;
            const glm::vec4 color = emitter.colorOf(p);
            if (size <= 0.0f || color.a <= 0.0f) continue;
            if (!options.texture) {
                batch.rect(center - glm::vec2(size * 0.5f), glm::vec2(size), color);
                continue;
            }
            const int frame = emitter.frameOf(p) % (grid.x * grid.y);
            const glm::ivec2 cellIndex(frame % grid.x, frame / grid.x);
            SpriteDraw draw;
            draw.position = center;
            draw.size = glm::vec2(size);
            draw.rotation = p.rotation;
            // Texture2D convention: v up, so row 0 (top of the image) is the highest v range
            draw.uvMin = glm::vec2(float(cellIndex.x) * cell.x, 1.0f - float(cellIndex.y + 1) * cell.y);
            draw.uvMax = draw.uvMin + cell;
            draw.tint = color;
            draw.nearest = options.nearest;
            batch.sprite(options.texture, draw);
        }
    }

} // namespace mge
