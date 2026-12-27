#pragma once

#include <mge/graphics/Batch2D.h>
#include <mge/graphics/PostProcess.h>
#include <mge/narrative/ShotDirector.h>

#include <glm/glm.hpp>

// How a shot looks on the screen: its grade and its focus in a PostProcess, and its black bars. Only a
// header, for games with mge_graphics: the rest of mge_narrative doesn't need a GPU.
//
//     narrative::applyShot(player.view(), post.settings()); // The depth of field also needs post.setDepth()
//     narrative::drawLetterbox(ui2d, player.view(), {width, height});
namespace mge::narrative {

    inline void applyShot(const ShotState& shot, PostSettings& settings) {
        const ShotGrade& g = shot.grade;
        settings.grade = {g.contrast, g.saturation, g.temperature, g.tint, g.lift, g.gamma, g.gain};
        // Less than a pixel can't be seen
        settings.dof = shot.lens.blur >= 1.0f;
        if (!settings.dof) return;
        settings.focalDistance = shot.lens.distance;
        settings.focalRegion = shot.lens.region;
        settings.focalFalloff = shot.lens.falloff;
        settings.maxBlurRadius = shot.lens.blur;
    }

    inline void drawLetterbox(Batch2D& batch, const ShotState& shot, const glm::vec2& screen) {
        const float bars = letterboxBars(shot.letterbox, screen.x / screen.y) * screen.y;
        if (bars <= 0.0f) return;
        const glm::vec4 black(0.0f, 0.0f, 0.0f, 1.0f);
        batch.rect({0.0f, 0.0f}, {screen.x, bars}, black);
        batch.rect({0.0f, screen.y - bars}, {screen.x, bars}, black);
    }

} // namespace mge::narrative
