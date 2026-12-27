#pragma once

#include <mge/core/InputGlyph.h>
#include <mge/narrative/QuickTime.h>
#include <mge/ui/Ui.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

// Quick time events on the screen (#548): the control of the device in use, with the time that is left around
// it. Only this header needs mge_ui: link it (`MODULES … ui narrative`).
//
//   narrative::QteUi m_qteUi;
//   m_qteUi.draw(m_ui, m_quick, platform->actions(), platform->input(), screen); // Between begin and end
namespace mge::narrative {

    struct QteUi {
        float size = 72.0f; // Of the control, in pixels before the scale of the UI
        glm::vec4 time{1.0f, 1.0f, 1.0f, 0.95f};
        glm::vec4 hurry{1.0f, 0.45f, 0.3f, 1.0f}; // When little is left, and when it's lost
        glm::vec4 done{0.45f, 0.9f, 0.5f, 1.0f};
        float fade = 0.35f; // Seconds that it stays once it's over

        // Of a step. Directions are arrows, or the stick
        static InputGlyph glyphOf(const QteStep& step, const ActionMap& actions, const InputState& input) {
            InputGlyph glyph = inputGlyph(actions, input, step.action);
            const glm::vec2 way = step.direction();
            if (way == glm::vec2(0.0f)) return glyph;
            using Symbol = InputGlyph::Symbol;
            if (input.lastUsedDevice() == InputDevice::Gamepad) glyph.shape = InputGlyph::Shape::Stick;
            if (glyph.shape == InputGlyph::Shape::Stick || glyph.shape == InputGlyph::Shape::Touch)
                glyph.symbol = way.x < 0.0f   ? Symbol::Left
                               : way.x > 0.0f ? Symbol::Right
                               : way.y < 0.0f ? Symbol::Up
                                              : Symbol::Down;
            return glyph;
        }

        // At `def().at` of the screen
        void draw(ui::Context& ui, QuickTime& quick, const ActionMap& actions, const InputState& input,
                  const glm::vec2& screen) const {
            draw(ui, quick, actions, input, screen, quick.def().at * screen);
        }
        // Somewhere else, such as over what it's about: ui::worldToScreen()
        void draw(ui::Context& ui, QuickTime& quick, const ActionMap& actions, const InputState& input,
                  const glm::vec2& screen, glm::vec2 at) const {
            const QteDef& def = quick.def();
            if ((!quick.active() && !(quick.over() && quick.sinceOver() < fade)) || def.steps.empty()) return;
            const float scale = ui.scale(), tall = size * scale, ring = 0.95f * tall;
            const glm::vec2 margin(ring + 0.3f * tall);
            at = glm::clamp(at, margin, glm::max(margin, screen - margin));

            const QteStep* now = quick.step();
            const QteStep& step = now ? *now : def.steps[quick.stepIndex()];
            const float seen = quick.over() ? 1.0f - quick.sinceOver() / fade : 1.0f;
            const bool lost = quick.retrying() || (quick.over() && !quick.won());
            const float left = quick.over() || quick.retrying() ? 1.0f : quick.timeLeft();
            glm::vec4 color = lost ? hurry : quick.won() ? done : left < 0.3f ? hurry : time;

            // What is left, as a clock
            constexpr int kDots = 32;
            const auto lit = int(std::ceil(left * float(kDots) - 1.0e-3f));
            for (int i = 0; i < kDots; ++i) {
                const float angle = 6.2831853f * float(i) / float(kDots);
                glm::vec4 dot = i < lit ? color : ui.style().textMuted;
                dot.a *= i < lit ? seen : 0.35f * seen;
                ui.drawCircle(at + ring * glm::vec2(std::sin(angle), -std::cos(angle)), 0.045f * tall, dot);
            }

            // The control, with a push when it's the time to press
            const InputGlyph glyph = glyphOf(step, actions, input);
            if (glyph.shape == InputGlyph::Shape::Touch && now) {
                const ui::TouchButton button =
                    ui.touchButton("##qte", {at - glm::vec2(0.5f * tall), glm::vec2(tall)});
                quick.touch(button.pressed, button.down);
            }
            const bool presses = step.kind == PromptKind::Mash && now != nullptr;
            const float beat = presses ? 0.06f * std::sin(18.0f * quick.elapsed()) : 0.0f;
            ui.drawGlyph(at, tall * (1.0f - std::abs(beat)), glyph, seen);

            // How much has been done of it, and what it's for
            float y = at.y + ring + 0.22f * tall;
            if (now && step.kind != PromptKind::Press) {
                const glm::vec2 bar(1.5f * tall, 0.12f * tall);
                const glm::vec2 corner(at.x - 0.5f * bar.x, y);
                ui.drawRect({corner, bar}, ui.style().panel);
                ui.drawRect({corner, {bar.x * quick.progress(), bar.y}}, done);
                y += 0.3f * tall;
            }
            if (def.steps.size() > 1) {
                const float gap = 0.26f * tall;
                const float first = at.x - 0.5f * gap * float(def.steps.size() - 1);
                for (std::size_t i = 0; i < def.steps.size(); ++i) {
                    const bool past = i < quick.stepIndex() || quick.won();
                    glm::vec4 dot = past ? done : i == quick.stepIndex() ? color : ui.style().textMuted;
                    dot.a *= seen;
                    ui.drawCircle({first + gap * float(i), y}, 0.07f * tall, dot);
                }
                y += 0.22f * tall;
            }
            if (def.text.empty()) return;
            const glm::vec2 wide(ui::lineWidth(ui.font(), def.text, ui.textScale()), ui.lineHeight());
            const glm::vec2 above(at.x - 0.5f * wide.x, at.y - ring - 0.2f * tall - wide.y);
            glm::vec4 plate = ui.style().panel, ink = ui.style().text;
            plate.a *= 0.8f * seen;
            ink.a *= seen;
            ui.drawRect({above - glm::vec2(6.0f, 3.0f) * scale, wide + glm::vec2(12.0f, 6.0f) * scale},
                        plate);
            ui.drawText(above, def.text, ink);
        }
    };

} // namespace mge::narrative
