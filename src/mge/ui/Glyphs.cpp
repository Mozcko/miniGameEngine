// Pictures of keys and buttons (#548)
#include <mge/ui/Ui.h>

#include <algorithm>
#include <cmath>

namespace mge::ui {

    namespace {
        using Shape = InputGlyph::Shape;
        using Symbol = InputGlyph::Symbol;

        // Null: it isn't one of the arrows
        glm::vec2 directionOf(Symbol symbol) {
            switch (symbol) {
            case Symbol::Left: return {-1.0f, 0.0f};
            case Symbol::Right: return {1.0f, 0.0f};
            case Symbol::Up: return {0.0f, -1.0f};
            case Symbol::Down: return {0.0f, 1.0f};
            default: return {0.0f, 0.0f};
            }
        }
        Rect around(const glm::vec2& center, const glm::vec2& size) {
            return {center - size * 0.5f, size};
        }
    } // namespace

    glm::vec2 Context::glyphSize(const InputGlyph& glyph, float height) const {
        const bool text =
            glyph.symbol == Symbol::None &&
            (glyph.shape == Shape::Key || glyph.shape == Shape::Shoulder || glyph.shape == Shape::None);
        if (!text) return {glyph.shape == Shape::Mouse ? 0.72f * height : height, height};
        const float letters = lineWidth(*m_font, glyph.text, 0.5f * height / m_font->lineHeight());
        const float least = glyph.shape == Shape::Shoulder ? 1.35f * height : height;
        return {std::max(letters + (glyph.shape == Shape::None ? 0.0f : 0.5f * height), least), height};
    }

    void Context::glyph(const InputGlyph& glyph, float height) {
        const float tall = height > 0.0f ? height * m_scale : 1.5f * lineHeight();
        const Rect rect = place(glyphSize(glyph, tall), Size::autoSize(), Size::autoSize());
        drawGlyph(rect.center(), tall, glyph);
        m_last = rect;
        m_lastId = 0;
    }

    void Context::drawGlyph(const glm::vec2& center, float height, const InputGlyph& glyph, float alpha) {
        const auto faded = [&](glm::vec4 color) {
            color.a *= alpha;
            return color;
        };
        const Rect rect = around(center, glyphSize(glyph, height));
        const float edge = std::max(1.0f, std::round(height / 16.0f));
        const glm::vec4 border = faded(m_style.text), base = faded(m_style.panel);
        const glm::vec4 ink = faded(glm::vec4(glyph.color, 1.0f));

        // What it is
        switch (glyph.shape) {
        case Shape::None: break;
        case Shape::Key: // With the side of the key below
            drawRect(rect, faded(m_style.textMuted));
            drawRect({rect.pos + glm::vec2(edge), rect.size - glm::vec2(2.0f * edge, 4.0f * edge)}, base);
            break;
        case Shape::Shoulder:
            drawRect(rect, border);
            drawRect(rect.shrink(edge), base);
            break;
        case Shape::Mouse: {
            drawRect(rect, border);
            drawRect(rect.shrink(edge), base);
            const glm::vec2 button(0.5f * rect.size.x, 0.42f * rect.size.y);
            const glm::vec4 lit = faded(m_style.accent);
            if (glyph.symbol == Symbol::Left) drawRect(Rect{rect.pos, button}.shrink(edge), lit);
            if (glyph.symbol == Symbol::Right)
                drawRect(Rect{{center.x, rect.pos.y}, button}.shrink(edge), lit);
            if (glyph.symbol == Symbol::None)
                drawRect(around({center.x, rect.pos.y + 0.5f * button.y}, button * glm::vec2(0.4f, 0.7f)),
                         lit);
            drawRect({{rect.pos.x, rect.pos.y + button.y}, {rect.size.x, edge}}, border);
            return;
        }
        case Shape::Button:
        case Shape::Stick:
        case Shape::Touch:
            drawCircle(center, 0.5f * height, border);
            drawCircle(center, 0.5f * height - edge, base);
            break;
        case Shape::Dpad: {
            const float arm = 0.36f * height;
            drawRect(around(center, {arm, height}), border);
            drawRect(around(center, {height, arm}), border);
            drawRect(around(center, {arm - 2.0f * edge, height - 2.0f * edge}), base);
            drawRect(around(center, {height - 2.0f * edge, arm - 2.0f * edge}), base);
            break;
        }
        }

        // And what is on it
        const glm::vec2 way = directionOf(glyph.symbol);
        if (way != glm::vec2(0.0f)) {
            const float size = glyph.shape == Shape::Dpad ? 0.26f * height : 0.36f * height;
            glm::vec2 at = center - glm::vec2(0.0f, glyph.shape == Shape::Key ? edge : 0.0f);
            if (glyph.shape == Shape::Dpad) { // That arm of it
                at += way * 0.32f * height;
                const glm::vec2 arm(0.36f * height - 2.0f * edge);
                drawRect(around(at, arm), faded(m_style.accent));
            }
            if (glyph.shape == Shape::Stick) { // Pushed there
                drawCircle(center + way * 0.18f * height, 0.24f * height, faded(m_style.frameHovered));
                at += way * 0.2f * height;
            }
            drawTriangle(around(at, glm::vec2(size)), way, glyph.shape == Shape::Stick ? border : ink);
            return;
        }
        const float mark = 0.44f * height, line = 1.6f * edge;
        switch (glyph.symbol) {
        case Symbol::Circle:
            drawCircle(center, 0.5f * mark, ink);
            drawCircle(center, 0.5f * mark - line, base);
            return;
        case Symbol::Square: drawOutline(around(center, glm::vec2(0.9f * mark)), ink, line); return;
        case Symbol::Triangle:
            drawTriangle(around(center - glm::vec2(0.0f, 0.06f * mark), glm::vec2(1.1f * mark)),
                         {0.0f, -1.0f}, ink);
            drawTriangle(around(center + glm::vec2(0.0f, 0.06f * mark), glm::vec2(0.52f * mark)),
                         {0.0f, -1.0f}, base);
            return;
        case Symbol::Cross: { // Two bars, in steps, as nothing else here is at an angle
            const int steps = std::max(int(mark / std::max(edge, 1.0f)), 4);
            for (int i = 0; i <= steps; ++i) {
                const float t = (float(i) / float(steps) - 0.5f) * 0.9f * mark;
                drawRect(around(center + glm::vec2(t, t), glm::vec2(line)), ink);
                drawRect(around(center + glm::vec2(t, -t), glm::vec2(line)), ink);
            }
            return;
        }
        default: break;
        }
        if (glyph.shape == Shape::Touch) { // The mark of a finger
            drawCircle(center, 0.22f * height, faded(m_style.accent));
            return;
        }
        // Smaller, if it doesn't fit in a round one
        float scale = 0.5f * height / m_font->lineHeight();
        const float widest = rect.size.x - 0.25f * height;
        const float wide = lineWidth(*m_font, glyph.text, scale);
        if (wide > widest) scale *= widest / wide;
        const glm::vec2 size(lineWidth(*m_font, glyph.text, scale), m_font->lineHeight() * scale);
        const glm::vec2 at = center - 0.5f * size - glm::vec2(0.0f, glyph.shape == Shape::Key ? edge : 0.0f);
        drawText(glm::round(at), glyph.text, glyph.shape == Shape::None ? border : ink, scale);
    }

    void Context::drawTriangle(const Rect& rect, const glm::vec2& direction, const glm::vec4& color) {
        DrawCommand command;
        command.kind = DrawCommand::Kind::Triangle;
        command.rect = rect;
        command.uvMin = direction;
        command.color = color;
        m_draw.push_back(std::move(command));
    }

} // namespace mge::ui
