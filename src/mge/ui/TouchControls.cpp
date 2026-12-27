// Sticks and buttons on the screen (#536)
#include <mge/ui/Ui.h>

#include <algorithm>
#include <cmath>

namespace mge::ui {

    // Sticks have large areas, so buttons and panels go first
    bool Context::touchable(const Touch& touch, bool stick) const {
        if (blocked()) return false;
        const glm::vec2 start{touch.start.x, touch.start.y};
        const auto covered = [&](const std::vector<TouchArea>& areas) {
            return std::any_of(areas.begin(), areas.end(), [&](const TouchArea& area) {
                return !area.stick && area.rect.contains(start);
            });
        };
        return !stick || (!covered(m_lastTouchAreas) && !covered(m_touchAreas));
    }

    bool Context::wantsTouch(const Touch& touch) const {
        if (m_modalLastFrame || m_modalThisFrame) return true;
        const glm::vec2 start{touch.start.x, touch.start.y};
        const auto on = [&](const TouchArea& area) { return area.rect.contains(start); };
        return std::any_of(m_touchAreas.begin(), m_touchAreas.end(), on) ||
               std::any_of(m_lastTouchAreas.begin(), m_lastTouchAreas.end(), on);
    }

    glm::vec2 Context::touchStick(std::string_view id, const Rect& area, const TouchStickOptions& options) {
        const WidgetId widget = makeId(id);
        const float radius = std::max(options.radius * m_scale, 1.0f);
        m_touchAreas.push_back({area, true});
        m_last = area;
        m_lastId = 0;

        glm::vec2 middle = area.center();
        glm::vec2 knob{0.0f};
        const Touch* touch = nullptr;
        const auto held = m_sticks.find(widget);
        if (held != m_sticks.end()) {
            for (const Touch& candidate : m_input.touches)
                if (candidate.id == held->second.touch && !candidate.began && !candidate.ended)
                    touch = &candidate;
            if (touch && !blocked()) middle = held->second.middle;
        }
        for (const Touch& candidate : m_input.touches) {
            if (touch) break;
            if (!candidate.began || candidate.ended || !touchable(candidate, true)) continue;
            const glm::vec2 start{candidate.start.x, candidate.start.y};
            if (!area.contains(start)) continue;
            touch = &candidate;
            if (options.floating) middle = start;
        }
        if (blocked()) touch = nullptr;
        if (touch) {
            m_sticks[widget] = {touch->id, middle};
            knob = (glm::vec2(touch->position.x, touch->position.y) - middle) / radius;
            if (const float pushed = glm::length(knob); pushed > 1.0f) knob /= pushed;
            m_mouseOverPanel = true; // The first finger moves the mouse, too
        } else if (held != m_sticks.end()) {
            m_sticks.erase(held);
        }

        if (options.drawn) {
            const float alpha = touch ? 0.6f : 0.35f;
            glm::vec4 base = m_style.panel;
            glm::vec4 top = touch ? m_style.accent : m_style.frameHovered;
            base.a *= alpha;
            top.a *= alpha + 0.2f;
            drawCircle(middle, radius, base);
            drawCircle(middle + knob * radius, radius * 0.45f, top);
        }
        return applyRadialDeadzone(knob, options.deadzone);
    }

    TouchButton Context::touchButton(std::string_view label, const Rect& rect) {
        m_touchAreas.push_back({rect, false});
        m_last = rect;
        m_lastId = 0;
        TouchButton button;
        for (const Touch& touch : m_input.touches) {
            if (!rect.contains({touch.start.x, touch.start.y}) || !touchable(touch, false)) continue;
            button.down = button.down || !touch.ended;
            button.pressed = button.pressed || touch.began;
            button.released = button.released || touch.ended;
        }
        if (button.down) m_mouseOverPanel = true;

        const float radius = std::min(rect.size.x, rect.size.y) * 0.5f;
        glm::vec4 color = button.down ? m_style.accent : m_style.frame;
        color.a *= button.down ? 0.8f : 0.55f;
        drawCircle(rect.center(), radius, color);
        const std::string_view text = visible(label);
        // A long label shrinks to fit; in whole steps, with which fonts of pixels stay sharp
        float scale = textScale();
        const float fits = 1.7f * radius / std::max(lineWidth(*m_font, text, 1.0f), 1.0f);
        if (scale > fits) scale = fits > 1.0f ? std::floor(fits) : fits;
        const glm::vec2 size{lineWidth(*m_font, text, scale), m_font->lineHeight() * scale};
        drawText(rect.center() - size * 0.5f, text, m_style.text, scale);
        return button;
    }

    void Context::drawCircle(const glm::vec2& center, float radius, const glm::vec4& color) {
        DrawCommand command;
        command.kind = DrawCommand::Kind::Circle;
        command.rect = {center - glm::vec2(radius), glm::vec2(2.0f * radius)};
        command.color = color;
        m_draw.push_back(std::move(command));
    }

} // namespace mge::ui
