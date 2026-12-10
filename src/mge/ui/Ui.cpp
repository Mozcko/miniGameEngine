#include <mge/ui/Ui.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mge::ui {

    namespace {
        constexpr std::uint64_t kFnvOffset = 1469598103934665603ull;
        constexpr std::uint64_t kFnvPrime = 1099511628211ull;

        std::uint64_t hashString(std::string_view text, std::uint64_t seed) {
            std::uint64_t h = seed ^ kFnvOffset;
            for (const char c : text) {
                h ^= static_cast<unsigned char>(c);
                h *= kFnvPrime;
            }
            return h == 0 ? 1 : h;
        }

        int mainAxis(Axis axis) {
            return axis == Axis::Column ? 1 : 0;
        }
        float clamp01(float v) {
            return std::clamp(v, 0.0f, 1.0f);
        }
    } // namespace

    Rect Rect::intersect(const Rect& other) const {
        const glm::vec2 lo = glm::max(pos, other.pos);
        const glm::vec2 hi = glm::min(max(), other.max());
        return {lo, glm::max(hi - lo, glm::vec2(0.0f))};
    }

    UiInput uiInputFrom(const InputState& input, std::size_t gamepad) {
        UiInput ui;
        ui.mouse = {input.mousePosition().x, input.mousePosition().y};
        ui.mouseDown = input.isDown(MouseButton::Left);
        ui.mousePressed = input.wasPressed(MouseButton::Left);
        ui.mouseReleased = input.wasReleased(MouseButton::Left);
        ui.wheel = input.wheel();
        ui.navUp = input.wasPressed(Key::Up) || input.wasPressed(GamepadButton::DpadUp, gamepad);
        ui.navDown = input.wasPressed(Key::Down) || input.wasPressed(GamepadButton::DpadDown, gamepad);
        ui.navLeft = input.wasPressed(Key::Left) || input.wasPressed(GamepadButton::DpadLeft, gamepad);
        ui.navRight = input.wasPressed(Key::Right) || input.wasPressed(GamepadButton::DpadRight, gamepad);
        ui.confirm = input.wasPressed(Key::Enter) || input.wasPressed(Key::Space) ||
                     input.wasPressed(GamepadButton::South, gamepad);
        ui.back = input.wasPressed(Key::Escape) || input.wasPressed(GamepadButton::East, gamepad);
        return ui;
    }

    Context::Context(const Font* font) {
        if (!font) {
            m_ownFont = std::make_unique<Font>(Font::builtin());
            font = m_ownFont.get();
        }
        m_font = font;
    }

    Context::~Context() = default;

    // --- Frame ---

    void Context::begin(const glm::vec2& screenSize, const UiInput& input, const Insets& safeArea) {
        m_input = input;
        m_screen = {glm::vec2(0.0f), screenSize};
        m_safe = {
            glm::vec2(safeArea.left, safeArea.top),
            glm::max(screenSize - glm::vec2(safeArea.left + safeArea.right, safeArea.top + safeArea.bottom),
                     glm::vec2(0.0f))};
        m_lastTargets = std::move(m_targets);
        m_targets.clear();
        m_draw.clear();
        m_stack.clear();
        m_ids.clear();
        m_activated = 0;
        m_mouseOverPanel = false;
        m_hasNextSize = false;
        navigate();
        // Root container: the safe area, a column
        Container root;
        root.rect = m_safe;
        root.axis = Axis::Column;
        root.spacing = m_style.spacing * m_scale;
        m_stack.push_back(root);
    }

    void Context::end() {
        if (m_input.mouseReleased || !m_input.mouseDown) m_active = 0;
        m_stack.clear();
    }

    void Context::navigate() {
        const auto focusedTarget = std::find_if(m_lastTargets.begin(), m_lastTargets.end(),
                                                [&](const FocusTarget& t) { return t.id == m_focus; });
        if (focusedTarget == m_lastTargets.end()) m_focus = 0;
        const bool vertical = m_input.navUp || m_input.navDown;
        const bool horizontal = m_input.navLeft || m_input.navRight;
        if ((vertical || horizontal) && !m_lastTargets.empty()) {
            if (m_focus == 0) {
                m_focus = m_lastTargets.front().id;
            } else if (!(horizontal && !vertical && focusedTarget->horizontal)) {
                // Closest widget in the pressed direction: distance along it + twice the sideways offset
                const glm::vec2 dir = m_input.navUp     ? glm::vec2(0, -1)
                                      : m_input.navDown ? glm::vec2(0, 1)
                                      : m_input.navLeft ? glm::vec2(-1, 0)
                                                        : glm::vec2(1, 0);
                const glm::vec2 from = focusedTarget->rect.center();
                float best = std::numeric_limits<float>::max();
                WidgetId bestId = 0;
                for (const FocusTarget& t : m_lastTargets) {
                    if (t.id == m_focus) continue;
                    const glm::vec2 v = t.rect.center() - from;
                    const float along = glm::dot(v, dir);
                    if (along <= 0.5f) continue;
                    const float sideways = std::abs(v.x * dir.y - v.y * dir.x);
                    const float score = along + 2.0f * sideways;
                    if (score < best) {
                        best = score;
                        bestId = t.id;
                    }
                }
                if (bestId != 0) m_focus = bestId;
            }
        }
        if (m_input.confirm && m_focus != 0) m_activated = m_focus;
    }

    // --- IDs ---

    WidgetId Context::makeId(std::string_view label) const {
        const std::uint64_t seed = m_ids.empty() ? 0 : m_ids.back();
        return hashString(label, seed);
    }

    WidgetId Context::idOf(std::string_view label) const {
        return makeId(label);
    }

    void Context::pushId(std::string_view id) {
        m_ids.push_back(makeId(id));
    }

    void Context::popId() {
        if (!m_ids.empty()) m_ids.pop_back();
    }

    std::string_view Context::visible(std::string_view label) {
        const std::size_t hidden = label.find("##");
        return hidden == std::string_view::npos ? label : label.substr(0, hidden);
    }

    // --- Layout ---

    Rect Context::anchored(Anchor anchor, const glm::vec2& size, const glm::vec2& offset) const {
        const int a = static_cast<int>(anchor);
        const float fx = static_cast<float>(a % 3) * 0.5f;
        const float fy = static_cast<float>(a / 3) * 0.5f;
        const glm::vec2 pos = m_safe.pos + (m_safe.size - size) * glm::vec2(fx, fy) + offset;
        return {pos, size};
    }

    glm::vec2* Context::panelSize(WidgetId id) {
        for (PanelMemory& memory : m_panels)
            if (memory.id == id) return &memory.size;
        return nullptr;
    }

    void Context::beginPanel(std::string_view id, Anchor anchor, const glm::vec2& size, Axis axis,
                             const glm::vec2& offset) {
        const glm::vec2* remembered = panelSize(makeId(id));
        glm::vec2 placed = size;
        if (remembered) {
            if (placed.x <= 0.0f) placed.x = remembered->x;
            if (placed.y <= 0.0f) placed.y = remembered->y;
        }
        Rect rect = anchored(anchor, placed, offset);
        rect.size = size; // Zero components still grow with the content
        beginPanel(id, rect, axis);
    }

    void Context::beginPanel(std::string_view id, const Rect& rect, Axis axis) {
        pushId(id);
        Container c;
        c.panel = true;
        c.id = m_ids.back();
        c.axis = axis;
        c.outer = rect;
        const float pad = m_style.padding * m_scale;
        c.rect = {rect.pos + glm::vec2(pad), glm::max(rect.size - glm::vec2(2.0f * pad), glm::vec2(0.0f))};
        const int main = mainAxis(axis);
        c.autoMain = rect.size[main] <= 0.0f;
        c.autoCross = rect.size[1 - main] <= 0.0f;
        c.spacing = m_style.spacing * m_scale;
        c.backgroundAt = m_draw.size();
        m_stack.push_back(c);
    }

    void Context::endPanel() {
        if (m_stack.size() < 2 || !m_stack.back().panel) return;
        Container c = m_stack.back();
        m_stack.pop_back();
        const int main = mainAxis(c.axis);
        const float pad = m_style.padding * m_scale;
        Rect outer = c.outer;
        if (c.autoMain) outer.size[main] = c.cursor[main] + 2.0f * pad;
        if (c.autoCross) outer.size[1 - main] = c.crossExtent + 2.0f * pad;
        if (glm::vec2* remembered = panelSize(c.id))
            *remembered = outer.size;
        else
            m_panels.push_back({c.id, outer.size});
        // Background under the panel's widgets
        DrawList background;
        std::swap(background, m_draw);
        if (m_style.panelImage.texture) {
            drawNineSlice(outer, m_style.panelImage, glm::vec4(1.0f));
        } else {
            drawRect(outer, m_style.panel);
            if (m_style.border > 0.0f) drawOutline(outer, m_style.panelBorder, m_style.border * m_scale);
        }
        std::swap(background, m_draw);
        m_draw.insert(m_draw.begin() + static_cast<std::ptrdiff_t>(c.backgroundAt), background.begin(),
                      background.end());
        if (outer.contains(m_input.mouse)) m_mouseOverPanel = true;
        m_last = outer;
        popId();
    }

    glm::vec2 Context::nextPosition(const Container& c) const {
        glm::vec2 pos = c.rect.pos + c.cursor;
        if (!c.first) pos[mainAxis(c.axis)] += c.spacing;
        return pos;
    }

    void Context::advance(Container& c, const Rect& r) {
        const int main = mainAxis(c.axis);
        c.cursor[main] = r.max()[main] - c.rect.pos[main];
        c.cursor[1 - main] = 0.0f;
        c.crossExtent = std::max(c.crossExtent, r.size[1 - main]);
        c.first = false;
        m_last = r;
    }

    float Context::resolve(Size size, float content, float available, float remaining) const {
        switch (size.mode) {
        case Size::Mode::Auto: return content;
        case Size::Mode::Fixed: return size.value * m_scale;
        case Size::Mode::Percent: return size.value * available;
        case Size::Mode::Fill: return std::max(remaining, 0.0f);
        }
        return content;
    }

    void Context::nextSize(Size width, Size height) {
        m_nextWidth = width;
        m_nextHeight = height;
        m_hasNextSize = true;
    }

    Rect Context::place(const glm::vec2& content, Size width, Size height) {
        Container& c = m_stack.back();
        const int main = mainAxis(c.axis);
        const int cross = 1 - main;
        const glm::vec2 pos = nextPosition(c);
        const Size sizes[2] = {width, height};
        glm::vec2 size{0.0f};
        // Main axis: Fill takes what is left (content size in a growing container)
        const float remaining = c.autoMain ? content[main] : c.rect.max()[main] - pos[main];
        size[main] = resolve(sizes[main], content[main], c.rect.size[main], remaining);
        const float crossAvailable =
            c.autoCross ? std::max(c.crossExtent, content[cross]) : c.rect.size[cross];
        size[cross] = resolve(sizes[cross], content[cross], crossAvailable, crossAvailable);
        const Rect r{pos, glm::max(size, glm::vec2(0.0f))};
        advance(c, r);
        return r;
    }

    Rect Context::allocate(const glm::vec2& contentSize) {
        Size width = Size::fill(), height = Size::autoSize();
        if (m_stack.back().axis == Axis::Row) std::swap(width, height);
        if (m_hasNextSize) {
            width = m_nextWidth;
            height = m_nextHeight;
            m_hasNextSize = false;
        }
        return place(contentSize, width, height);
    }

    void Context::beginLayout(Axis axis, Size width, Size height) {
        Container& parent = m_stack.back();
        Container c;
        c.axis = axis;
        c.width = width;
        c.height = height;
        const glm::vec2 pos = nextPosition(parent);
        const int pmain = mainAxis(parent.axis);
        const Size sizes[2] = {width, height};
        glm::vec2 size{0.0f};
        for (int axisIndex = 0; axisIndex < 2; ++axisIndex) {
            const bool parentMain = axisIndex == pmain;
            const float available = parent.rect.size[axisIndex];
            const float remaining = parentMain ? parent.rect.max()[axisIndex] - pos[axisIndex] : available;
            const bool grows =
                sizes[axisIndex].mode == Size::Mode::Auto ||
                (parentMain && parent.autoMain && sizes[axisIndex].mode == Size::Mode::Fill) ||
                (!parentMain && parent.autoCross && sizes[axisIndex].mode != Size::Mode::Fixed);
            size[axisIndex] = grows ? 0.0f : resolve(sizes[axisIndex], 0.0f, available, remaining);
            if (axisIndex == mainAxis(axis))
                c.autoMain = grows;
            else
                c.autoCross = grows;
        }
        c.rect = {pos, size};
        c.outer = c.rect;
        c.spacing = m_style.spacing * m_scale;
        // The parent continues after this layout once it ends: mark the position now
        m_stack.push_back(c);
    }

    void Context::beginRow(Size height, Size width) {
        beginLayout(Axis::Row, width, height);
    }

    void Context::beginColumn(Size width, Size height) {
        beginLayout(Axis::Column, width, height);
    }

    void Context::endLayout() {
        if (m_stack.size() < 2 || m_stack.back().panel) return;
        const Container c = m_stack.back();
        m_stack.pop_back();
        const int main = mainAxis(c.axis);
        Rect r = c.rect;
        if (c.autoMain) r.size[main] = c.cursor[main];
        if (c.autoCross) r.size[1 - main] = c.crossExtent;
        advance(m_stack.back(), r);
    }

    void Context::spacer(float pixels) {
        Container& c = m_stack.back();
        glm::vec2 content{0.0f};
        content[mainAxis(c.axis)] = pixels * m_scale;
        place(content, c.axis == Axis::Column ? Size::fixed(0) : Size::autoSize(),
              c.axis == Axis::Column ? Size::autoSize() : Size::fixed(0));
    }

    // --- Interaction ---

    void Context::addTarget(WidgetId id, const Rect& rect, bool horizontal) {
        m_targets.push_back({id, rect, horizontal});
    }

    bool Context::interact(WidgetId id, const Rect& rect, bool horizontal, bool& hovered, bool& held) {
        addTarget(id, rect, horizontal);
        hovered = rect.contains(m_input.mouse);
        if (hovered && m_input.mousePressed) {
            m_active = id;
            m_focus = id;
        }
        held = m_active == id && m_input.mouseDown;
        const bool clicked = m_active == id && m_input.mouseReleased && hovered;
        return clicked || m_activated == id;
    }

    // --- Drawing ---

    void Context::drawRect(const Rect& rect, const glm::vec4& color) {
        DrawCommand cmd;
        cmd.kind = DrawCommand::Kind::Rect;
        cmd.rect = rect;
        cmd.color = color;
        m_draw.push_back(std::move(cmd));
    }

    void Context::drawOutline(const Rect& rect, const glm::vec4& color, float thickness) {
        DrawCommand cmd;
        cmd.kind = DrawCommand::Kind::RectOutline;
        cmd.rect = rect;
        cmd.color = color;
        cmd.thickness = thickness;
        m_draw.push_back(std::move(cmd));
    }

    void Context::drawText(const glm::vec2& pos, std::string_view text, const glm::vec4& color, float scale) {
        DrawCommand cmd;
        cmd.kind = DrawCommand::Kind::Text;
        cmd.rect = {pos, glm::vec2(0.0f)};
        cmd.text = std::string(text);
        cmd.color = color;
        cmd.scale = scale > 0.0f ? scale : textScale();
        cmd.font = m_font;
        m_draw.push_back(std::move(cmd));
    }

    void Context::drawImage(const Rect& rect, const void* texture, const glm::vec2& uvMin,
                            const glm::vec2& uvMax, const glm::vec4& tint) {
        DrawCommand cmd;
        cmd.kind = DrawCommand::Kind::Image;
        cmd.rect = rect;
        cmd.texture = texture;
        cmd.uvMin = uvMin;
        cmd.uvMax = uvMax;
        cmd.color = tint;
        m_draw.push_back(std::move(cmd));
    }

    void Context::drawNineSlice(const Rect& rect, const NineSlice& slice, const glm::vec4& tint) {
        if (!slice.texture || slice.textureSize.x <= 0.0f || slice.textureSize.y <= 0.0f) return;
        // Screen and UV edges of the 3×3 grid (UVs: v up, image row 0 at v = 1)
        const float xs[4] = {rect.pos.x, rect.pos.x + slice.border.left * m_scale,
                             rect.max().x - slice.border.right * m_scale, rect.max().x};
        const float ys[4] = {rect.pos.y, rect.pos.y + slice.border.top * m_scale,
                             rect.max().y - slice.border.bottom * m_scale, rect.max().y};
        const float us[4] = {0.0f, slice.border.left / slice.textureSize.x,
                             1.0f - slice.border.right / slice.textureSize.x, 1.0f};
        const float vs[4] = {1.0f, 1.0f - slice.border.top / slice.textureSize.y,
                             slice.border.bottom / slice.textureSize.y, 0.0f};
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col) {
                const Rect cell{{xs[col], ys[row]}, {xs[col + 1] - xs[col], ys[row + 1] - ys[row]}};
                if (cell.size.x <= 0.0f || cell.size.y <= 0.0f) continue;
                drawImage(cell, slice.texture, {us[col], vs[row + 1]}, {us[col + 1], vs[row]}, tint);
            }
    }

    // --- Widgets ---

    void Context::label(std::string_view text, const TextOptions& options) {
        const Container& c = m_stack.back();
        const float scale = textScale();
        float wrapWidth = 0.0f;
        if (options.wrap) {
            wrapWidth = c.axis == Axis::Column ? c.rect.size.x : c.rect.max().x - nextPosition(c).x;
            if (m_hasNextSize && m_nextWidth.mode == Size::Mode::Fixed)
                wrapWidth = m_nextWidth.value * m_scale;
        }
        const std::vector<std::string> lines = wrapText(*m_font, visible(text), wrapWidth, scale);
        float widest = 0.0f;
        for (const std::string& line : lines) widest = std::max(widest, lineWidth(*m_font, line, scale));
        const Rect r = allocate({widest, static_cast<float>(lines.size()) * lineHeight()});
        const glm::vec4 color =
            options.color.a > 0.0f ? options.color : (options.muted ? m_style.textMuted : m_style.text);
        float y = r.pos.y;
        for (const std::string& line : lines) {
            const float w = lineWidth(*m_font, line, scale);
            float x = r.pos.x;
            if (options.align == Align::Center) x += (r.size.x - w) * 0.5f;
            if (options.align == Align::Right) x += r.size.x - w;
            drawText({std::round(x), std::round(y)}, line, color);
            y += lineHeight();
        }
    }

    bool Context::button(std::string_view label) {
        const WidgetId id = makeId(label);
        const std::string_view text = visible(label);
        const float pad = m_style.framePadding * m_scale;
        const glm::vec2 textSize{lineWidth(*m_font, text, textScale()), lineHeight()};
        const Rect r = allocate(textSize + glm::vec2(2.0f * pad));
        bool hovered = false, held = false;
        const bool activated = interact(id, r, false, hovered, held);
        const glm::vec4 color = held ? m_style.frameActive : hovered ? m_style.frameHovered : m_style.frame;
        if (m_style.buttonImage.texture)
            drawNineSlice(r, m_style.buttonImage, color / glm::max(m_style.frame, glm::vec4(1e-3f)));
        else
            drawRect(r, color);
        drawText(glm::round(r.center() - textSize * 0.5f), text, m_style.text);
        if (m_focus == id) drawOutline(r, m_style.focus, m_style.focusWidth * m_scale);
        m_last = r;
        return activated;
    }

    bool Context::toggle(std::string_view label, bool& value) {
        const WidgetId id = makeId(label);
        const std::string_view text = visible(label);
        const float pad = m_style.framePadding * m_scale;
        const float box = lineHeight();
        const float textWidth = lineWidth(*m_font, text, textScale());
        const Rect r = allocate({box + pad + textWidth + 2.0f * pad, box + 2.0f * pad});
        bool hovered = false, held = false;
        const bool activated = interact(id, r, false, hovered, held);
        if (activated) value = !value;
        const Rect boxRect{{r.pos.x + pad, r.center().y - box * 0.5f}, glm::vec2(box)};
        drawRect(boxRect, hovered ? m_style.frameHovered : m_style.frame);
        if (value) drawRect(boxRect.shrink(std::max(2.0f, box * 0.2f)), m_style.accent);
        drawText(glm::round(glm::vec2(boxRect.max().x + pad, r.center().y - box * 0.5f)), text, m_style.text);
        if (m_focus == id) drawOutline(r, m_style.focus, m_style.focusWidth * m_scale);
        m_last = r;
        return activated;
    }

    bool Context::slider(std::string_view label, float& value, float min, float max, float step) {
        const WidgetId id = makeId(label);
        const std::string_view text = visible(label);
        const float pad = m_style.framePadding * m_scale;
        const float textWidth = text.empty() ? 0.0f : lineWidth(*m_font, text, textScale()) + pad;
        const float trackWidth = m_style.sliderWidth * m_scale;
        const Rect r = allocate({textWidth + trackWidth + 2.0f * pad, lineHeight() + 2.0f * pad});
        bool hovered = false, held = false;
        interact(id, r, true, hovered, held);
        const float range = max - min;
        const float before = value;
        // The track takes what the label leaves
        const Rect track{{r.pos.x + pad + textWidth, r.center().y - pad * 0.5f},
                         {std::max(r.size.x - textWidth - 2.0f * pad, 1.0f), pad}};
        if (held && range != 0.0f) {
            float t = clamp01((m_input.mouse.x - track.pos.x) / track.size.x);
            value = min + t * range;
            if (step > 0.0f) value = min + std::round((value - min) / step) * step;
        }
        if (m_focus == id && (m_input.navLeft || m_input.navRight)) {
            const float delta = step > 0.0f ? step : range / 20.0f;
            value += m_input.navRight ? delta : -delta;
        }
        value = std::clamp(value, std::min(min, max), std::max(min, max));
        if (!text.empty())
            drawText(glm::round(glm::vec2(r.pos.x + pad, r.center().y - lineHeight() * 0.5f)), text,
                     m_style.text);
        const float t = range != 0.0f ? clamp01((value - min) / range) : 0.0f;
        drawRect(track, m_style.frame);
        drawRect({track.pos, {track.size.x * t, track.size.y}}, m_style.accent);
        const float thumb = lineHeight();
        drawRect({{track.pos.x + track.size.x * t - thumb * 0.25f, r.center().y - thumb * 0.5f},
                  {thumb * 0.5f, thumb}},
                 hovered || held ? m_style.text : m_style.textMuted);
        if (m_focus == id) drawOutline(r, m_style.focus, m_style.focusWidth * m_scale);
        m_last = r;
        return value != before;
    }

    void Context::progressBar(float fraction, std::string_view overlay, const glm::vec4& color) {
        const float pad = m_style.framePadding * m_scale;
        const Rect r = allocate({m_style.sliderWidth * m_scale, lineHeight() + pad});
        drawRect(r, m_style.frame);
        drawRect({r.pos, {r.size.x * clamp01(fraction), r.size.y}}, color.a > 0.0f ? color : m_style.accent);
        if (!overlay.empty()) {
            const glm::vec2 size{lineWidth(*m_font, overlay, textScale()), lineHeight()};
            drawText(glm::round(r.center() - size * 0.5f), overlay, m_style.text);
        }
        m_last = r;
    }

    void Context::image(const void* texture, const glm::vec2& size, const glm::vec2& uvMin,
                        const glm::vec2& uvMax, const glm::vec4& tint) {
        const Rect r = place(size * m_scale, Size::autoSize(), Size::autoSize());
        drawImage(r, texture, uvMin, uvMax, tint);
    }

    bool Context::imageButton(std::string_view id, const void* texture, const glm::vec2& size,
                              const glm::vec2& uvMin, const glm::vec2& uvMax) {
        const WidgetId wid = makeId(id);
        const float pad = m_style.framePadding * m_scale;
        const Rect r = place(size * m_scale + glm::vec2(2.0f * pad), Size::autoSize(), Size::autoSize());
        bool hovered = false, held = false;
        const bool activated = interact(wid, r, false, hovered, held);
        drawRect(r, held ? m_style.frameActive : hovered ? m_style.frameHovered : m_style.frame);
        drawImage(r.shrink(pad), texture, uvMin, uvMax);
        if (m_focus == wid) drawOutline(r, m_style.focus, m_style.focusWidth * m_scale);
        m_last = r;
        return activated;
    }

} // namespace mge::ui
