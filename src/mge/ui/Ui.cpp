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
        ui.text = input.textInput();
        ui.backspace = input.wasPressed(Key::Backspace);
        ui.touches = input.touches();
        return ui;
    }

    Context::Context(const Font* font) {
        setFont(font, 0.0f);
    }

    Context::~Context() = default;

    void Context::setFont(const Font* font, float pixels) {
        if (!font) {
            if (!m_ownFont) m_ownFont = std::make_unique<Font>(Font::builtin());
            font = m_ownFont.get();
        }
        m_font = font;
        if (pixels > 0.0f) m_style.fontScale = pixels / font->size();
    }

    Style Style::highContrast(const Style& from) {
        const glm::vec4 white(1.0f);
        const glm::vec4 black(0.0f, 0.0f, 0.0f, 1.0f);
        Style style = from;
        style.text = white;
        style.textMuted = {0.85f, 0.85f, 0.85f, 1.0f};
        style.panel = style.frame = black;
        style.panelBorder = style.frameBorder = white;
        style.frameHovered = {0.0f, 0.16f, 0.45f, 1.0f};
        style.frameActive = {0.0f, 0.10f, 0.30f, 1.0f};
        style.accent = {0.0f, 0.40f, 0.85f, 1.0f}; // White on it can be read, and it is seen on black
        style.focus = {1.0f, 1.0f, 0.0f, 1.0f};
        style.border = std::max(from.border, 2.0f);
        style.focusWidth = std::max(from.focusWidth, 4.0f);
        style.panelImage = {};
        style.buttonImage = {};
        return style;
    }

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
        m_modalLastFrame = m_modalThisFrame;
        m_modalThisFrame = false;
        m_layer = 0;
        m_clips.clear();
        m_tooltip.clear();
        m_overflows.clear();
        m_lastId = 0;
        std::swap(m_lastTouchAreas, m_touchAreas);
        m_touchAreas.clear();
        navigate();
        if (m_drag.active && m_input.back) m_drag = {};
        // Root container: the safe area, a column
        Container root;
        root.rect = m_safe;
        root.axis = Axis::Column;
        root.spacing = m_style.spacing * m_scale;
        m_stack.push_back(root);
    }

    void Context::end() {
        if (m_input.mouseReleased || !m_input.mouseDown) {
            m_active = 0;
            // A mouse drag released outside any target is cancelled
            if (m_drag.active && !m_drag.byNavigation) m_drag = {};
            m_drag.pending = false;
        }
        if (!m_tooltip.empty()) {
            const float pad = m_style.framePadding * m_scale;
            const std::vector<std::string> lines =
                wrapText(*m_font, m_tooltip, 320.0f * m_scale, textScale());
            float widest = 0.0f;
            for (const std::string& line : lines)
                widest = std::max(widest, lineWidth(*m_font, line, textScale()));
            const glm::vec2 size{widest + 2.0f * pad, float(lines.size()) * lineHeight() + 2.0f * pad};
            // Below the widget, kept on screen
            glm::vec2 pos{m_tooltipAnchor.pos.x, m_tooltipAnchor.max().y + 4.0f * m_scale};
            pos = glm::clamp(pos, glm::vec2(0.0f), glm::max(m_screen.size - size, glm::vec2(0.0f)));
            drawRect({pos, size}, m_style.panel);
            drawOutline({pos, size}, m_style.panelBorder, m_style.border * m_scale);
            float y = pos.y + pad;
            for (const std::string& line : lines) {
                drawText({pos.x + pad, y}, line, m_style.text);
                y += lineHeight();
            }
        }
        m_stack.clear();
    }

    void Context::navigate() {
        // While a modal is open only its widgets can take focus
        if (m_modalLastFrame) {
            const bool any = std::any_of(m_lastTargets.begin(), m_lastTargets.end(),
                                         [](const FocusTarget& t) { return t.layer > 0; });
            if (any)
                m_lastTargets.erase(std::remove_if(m_lastTargets.begin(), m_lastTargets.end(),
                                                   [](const FocusTarget& t) { return t.layer == 0; }),
                                    m_lastTargets.end());
        }
        const auto focusedTarget = std::find_if(m_lastTargets.begin(), m_lastTargets.end(),
                                                [&](const FocusTarget& t) { return t.id == m_focus; });
        if (focusedTarget == m_lastTargets.end()) m_focus = 0;
        m_textFocused = m_focus != 0 && focusedTarget != m_lastTargets.end() && focusedTarget->text;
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
        if (m_input.confirm && m_focus != 0 && !m_textFocused) m_activated = m_focus;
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
        m_touchAreas.push_back({outer, false});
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

    float Context::availableWidth(const Container& c) const {
        if (c.gridColumns > 0) return c.cell.x;
        const Size width =
            m_hasNextSize ? m_nextWidth : (c.axis == Axis::Row ? Size::autoSize() : Size::fill());
        if (width.mode == Size::Mode::Fixed) return width.value * m_scale;
        const bool unconstrained = c.axis == Axis::Column ? c.autoCross : c.autoMain;
        if (unconstrained) return 0.0f;
        if (width.mode == Size::Mode::Percent) return width.value * c.rect.size.x;
        const float avail = c.axis == Axis::Column ? c.rect.size.x : c.rect.max().x - nextPosition(c).x;
        return std::max(avail, 0.0f);
    }

    void Context::nextSize(Size width, Size height) {
        m_nextWidth = width;
        m_nextHeight = height;
        m_hasNextSize = true;
    }

    Rect Context::place(const glm::vec2& content, Size width, Size height) {
        Container& c = m_stack.back();
        if (c.gridColumns > 0) {
            const int col = c.cellIndex % c.gridColumns;
            const int row = c.cellIndex / c.gridColumns;
            ++c.cellIndex;
            const Rect r{c.rect.pos + glm::vec2(float(col), float(row)) * (c.cell + glm::vec2(c.spacing)),
                         c.cell};
            c.cursor.y = std::max(c.cursor.y, r.max().y - c.rect.pos.y);
            c.crossExtent = std::max(c.crossExtent, r.max().x - c.rect.pos.x);
            c.first = false;
            m_last = r;
            return r;
        }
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

    void Context::addTarget(WidgetId id, const Rect& rect, bool horizontal, bool text) {
        m_targets.push_back({id, rect, horizontal, text, m_layer});
    }

    bool Context::interact(WidgetId id, const Rect& rect, bool horizontal, bool& hovered, bool& held,
                           bool text) {
        addTarget(id, rect, horizontal, text);
        m_lastId = id;
        m_last = rect;
        if (blocked()) {
            hovered = false;
            held = false;
            return false;
        }
        hovered = rect.contains(m_input.mouse) && clip().contains(m_input.mouse);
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

    void Context::drawFrame(const Rect& rect, const glm::vec4& color) {
        drawRect(rect, color);
        if (m_style.frameBorder.a > 0.0f && m_style.border > 0.0f)
            drawOutline(rect, m_style.frameBorder, m_style.border * m_scale);
    }

    void Context::drawText(const glm::vec2& pos, std::string_view text, const glm::vec4& color, float scale) {
        DrawCommand cmd;
        cmd.kind = DrawCommand::Kind::Text;
        cmd.rect = {pos, glm::vec2(0.0f)};
        cmd.text = std::string(text);
        cmd.color = color;
        cmd.scale = scale > 0.0f ? scale : textScale();
        cmd.font = m_font;
        cmd.effects = m_style.textEffects;
        cmd.effects.outline *= m_scale;
        cmd.effects.shadow *= m_scale;
        cmd.effects.shadowSoftness *= m_scale;
        m_draw.push_back(std::move(cmd));
    }

    void Context::drawImage(const Rect& rect, const void* texture, const glm::vec2& uvMin,
                            const glm::vec2& uvMax, const glm::vec4& tint) {
        if (!texture) return; // An empty slot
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
        std::vector<std::string> lines = wrapText(*m_font, visible(text), wrapWidth, scale);
        // Unwrapped lines wider than the space they get are truncated with an ellipsis (a single word wider
        // than a wrapped label still overflows, so it is truncated too)
        const float room = options.wrap && wrapWidth > 0.0f ? wrapWidth : availableWidth(c);
        bool truncated = false;
        if (room > 0.0f)
            for (std::string& line : lines)
                if (lineWidth(*m_font, line, scale) > room + 0.01f) {
                    line = truncateText(*m_font, line, room, scale);
                    truncated = true;
                }
        float widest = 0.0f;
        for (const std::string& line : lines) widest = std::max(widest, lineWidth(*m_font, line, scale));
        const Rect r = allocate({widest, static_cast<float>(lines.size()) * lineHeight()});
        if (truncated) m_overflows.push_back({std::string(text), r});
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

    bool Context::button(std::string_view label, const TextOptions& options) {
        const WidgetId id = makeId(label);
        const std::string_view text = visible(label);
        const float scale = textScale();
        const float pad = m_style.framePadding * m_scale;
        std::vector<std::string> lines;
        glm::vec2 textSize{0.0f};
        if (options.wrap) {
            const float boxW = availableWidth(m_stack.back());
            if (boxW > 2.0f * pad)
                lines = wrapText(*m_font, text, boxW - 2.0f * pad, scale);
            else if (boxW > 0.0f)
                lines.emplace_back(text);
            else
                lines = wrapText(*m_font, text, 0.0f, scale);
            float widest = 0.0f;
            for (const std::string& line : lines) widest = std::max(widest, lineWidth(*m_font, line, scale));
            textSize = {widest, static_cast<float>(lines.size()) * lineHeight()};
        } else {
            textSize = {lineWidth(*m_font, text, scale), lineHeight()};
        }
        const Rect r = allocate(textSize + glm::vec2(2.0f * pad));
        bool hovered = false, held = false;
        const bool activated = interact(id, r, false, hovered, held);
        const glm::vec4 color = held ? m_style.frameActive : hovered ? m_style.frameHovered : m_style.frame;
        if (m_style.buttonImage.texture)
            drawNineSlice(r, m_style.buttonImage, color / glm::max(m_style.frame, glm::vec4(1e-3f)));
        else
            drawFrame(r, color);
        const glm::vec4 textColor =
            options.color.a > 0.0f ? options.color : (options.muted ? m_style.textMuted : m_style.text);
        const float innerW = std::max(r.size.x - 2.0f * pad, 0.0f);
        if (!options.wrap) {
            const std::string shown =
                textSize.x > innerW ? truncateText(*m_font, text, innerW, scale) : std::string(text);
            const float shownW = lineWidth(*m_font, shown, scale);
            const bool needClip = shownW > innerW + 0.01f || textSize.y > r.size.y + 0.01f;
            if (needClip || shown.size() != text.size()) m_overflows.push_back({std::string(text), r});
            if (needClip) {
                DrawCommand push;
                push.kind = DrawCommand::Kind::PushClip;
                push.rect = clip().intersect(r);
                m_draw.push_back(push);
            }
            if (!shown.empty()) {
                float x = r.pos.x + pad;
                if (options.align == Align::Center) x += (innerW - shownW) * 0.5f;
                if (options.align == Align::Right) x += innerW - shownW;
                const float y = r.center().y - lineHeight() * 0.5f;
                drawText({std::round(x), std::round(y)}, shown, textColor);
            }
            if (needClip) {
                DrawCommand pop;
                pop.kind = DrawCommand::Kind::PopClip;
                m_draw.push_back(pop);
            }
        } else {
            const bool needClip = textSize.x > innerW + 0.01f || textSize.y > r.size.y + 0.01f;
            if (needClip) m_overflows.push_back({std::string(text), r});
            if (needClip) {
                DrawCommand push;
                push.kind = DrawCommand::Kind::PushClip;
                push.rect = clip().intersect(r);
                m_draw.push_back(push);
            }
            float y = r.center().y - textSize.y * 0.5f;
            for (const std::string& line : lines) {
                const float w = lineWidth(*m_font, line, scale);
                float x = r.pos.x + pad;
                if (options.align == Align::Center) x += (innerW - w) * 0.5f;
                if (options.align == Align::Right) x += innerW - w;
                drawText({std::round(x), std::round(y)}, line, textColor);
                y += lineHeight();
            }
            if (needClip) {
                DrawCommand pop;
                pop.kind = DrawCommand::Kind::PopClip;
                m_draw.push_back(pop);
            }
        }
        if (m_focus == id) drawOutline(r, m_style.focus, m_style.focusWidth * m_scale);
        m_last = r;
        return activated;
    }

    bool Context::toggle(std::string_view label, bool& value) {
        const WidgetId id = makeId(label);
        const std::string_view text = visible(label);
        const float pad = m_style.framePadding * m_scale;
        const float box = lineHeight();
        // The label takes what the box leaves, truncated with an ellipsis when it doesn't fit
        std::string shown(text);
        const float room = availableWidth(m_stack.back());
        const float textRoom = room - box - 3.0f * pad;
        if (room > 0.0f && lineWidth(*m_font, shown, textScale()) > textRoom + 0.01f)
            shown = truncateText(*m_font, text, std::max(textRoom, 0.0f), textScale());
        const float textWidth = lineWidth(*m_font, shown, textScale());
        const Rect r = allocate({box + pad + textWidth + 2.0f * pad, box + 2.0f * pad});
        if (shown.size() != text.size()) m_overflows.push_back({std::string(text), r});
        bool hovered = false, held = false;
        const bool activated = interact(id, r, false, hovered, held);
        if (activated) value = !value;
        const Rect boxRect{{r.pos.x + pad, r.center().y - box * 0.5f}, glm::vec2(box)};
        drawFrame(boxRect, hovered ? m_style.frameHovered : m_style.frame);
        if (value) drawRect(boxRect.shrink(std::max(2.0f, box * 0.2f)), m_style.accent);
        drawText(glm::round(glm::vec2(boxRect.max().x + pad, r.center().y - box * 0.5f)), shown,
                 m_style.text);
        if (m_focus == id) drawOutline(r, m_style.focus, m_style.focusWidth * m_scale);
        m_last = r;
        return activated;
    }

    bool Context::slider(std::string_view label, float& value, float min, float max, float step) {
        const WidgetId id = makeId(label);
        const std::string_view text = visible(label);
        const float pad = m_style.framePadding * m_scale;
        const float trackWidth = m_style.sliderWidth * m_scale;
        // The label never squeezes the track below half its width: past that it is truncated
        std::string shown(text);
        const float room = availableWidth(m_stack.back());
        const float textRoom = room - trackWidth * 0.5f - 3.0f * pad;
        if (room > 0.0f && !text.empty() && lineWidth(*m_font, shown, textScale()) > textRoom + 0.01f)
            shown = truncateText(*m_font, text, std::max(textRoom, 0.0f), textScale());
        const float textWidth = shown.empty() ? 0.0f : lineWidth(*m_font, shown, textScale()) + pad;
        const Rect r = allocate({textWidth + trackWidth + 2.0f * pad, lineHeight() + 2.0f * pad});
        if (shown.size() != text.size()) m_overflows.push_back({std::string(text), r});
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
        if (!shown.empty())
            drawText(glm::round(glm::vec2(r.pos.x + pad, r.center().y - lineHeight() * 0.5f)), shown,
                     m_style.text);
        const float t = range != 0.0f ? clamp01((value - min) / range) : 0.0f;
        drawFrame(track, m_style.frame);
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
        drawFrame(r, m_style.frame);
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
        drawFrame(r, held ? m_style.frameActive : hovered ? m_style.frameHovered : m_style.frame);
        drawImage(r.shrink(pad), texture, uvMin, uvMax);
        if (m_focus == wid) drawOutline(r, m_style.focus, m_style.focusWidth * m_scale);
        m_last = r;
        return activated;
    }

    // --- Part 2 widgets (#207) ---

    void Context::richLabel(std::string_view markup, const TextOptions& options) {
        const Container& c = m_stack.back();
        const float scale = textScale();
        float wrapWidth = 0.0f;
        if (options.wrap)
            wrapWidth = c.axis == Axis::Column ? c.rect.size.x : c.rect.max().x - nextPosition(c).x;
        glm::vec2 size{0.0f};
        const std::vector<RichRun> runs =
            layoutRichText(*m_font, parseRichText(markup), wrapWidth, scale, &size);
        const Rect r = allocate(size);
        const glm::vec4 base =
            options.color.a > 0.0f ? options.color : (options.muted ? m_style.textMuted : m_style.text);
        for (const RichRun& run : runs) {
            const glm::vec4 color = run.color.a > 0.0f ? run.color : base;
            const glm::vec2 pos = glm::round(r.pos + run.pos);
            drawText(pos, run.text, color);
            if (run.bold)
                drawText(pos + glm::vec2(std::max(1.0f, std::round(scale * 0.5f)), 0.0f), run.text, color);
        }
    }

    bool Context::textField(std::string_view label, std::string& text, std::size_t maxCharacters) {
        const WidgetId id = makeId(label);
        const std::string_view name = visible(label);
        const float pad = m_style.framePadding * m_scale;
        const float labelWidth = name.empty() ? 0.0f : lineWidth(*m_font, name, textScale()) + pad;
        const Rect r =
            allocate({labelWidth + m_style.sliderWidth * m_scale + 2.0f * pad, lineHeight() + 2.0f * pad});
        bool hovered = false, held = false;
        interact(id, r, true, hovered, held, true);
        if (m_focus == id) m_textFocused = true;
        const std::string before = text;
        if (m_focus == id && !blocked()) {
            auto count = [](const std::string& s) {
                std::size_t n = 0;
                for (std::size_t i = 0; i < s.size();) {
                    nextCodepoint(s, i);
                    ++n;
                }
                return n;
            };
            if (m_input.backspace && !text.empty()) {
                // Remove the last UTF-8 character
                std::size_t i = text.size() - 1;
                while (i > 0 && (static_cast<unsigned char>(text[i]) & 0xC0) == 0x80) --i;
                text.erase(i);
            }
            for (std::size_t i = 0; i < m_input.text.size();) {
                const std::size_t start = i;
                const char32_t cp = nextCodepoint(m_input.text, i);
                if (cp < 32 || count(text) >= maxCharacters) continue;
                text.append(m_input.text, start, i - start);
            }
        }
        if (!name.empty())
            drawText(glm::round(glm::vec2(r.pos.x + pad, r.center().y - lineHeight() * 0.5f)), name,
                     m_style.text);
        const Rect box{{r.pos.x + pad + labelWidth, r.pos.y}, {r.size.x - labelWidth - pad, r.size.y}};
        drawFrame(box, hovered ? m_style.frameHovered : m_style.frameActive);
        DrawCommand push;
        push.kind = DrawCommand::Kind::PushClip;
        push.rect = clip().intersect(box.shrink(pad * 0.5f));
        m_draw.push_back(push);
        const float textW = lineWidth(*m_font, text, textScale());
        // Keep the end of long text (and the caret) visible
        const float x =
            box.pos.x + pad + std::min(0.0f, box.size.x - 2.0f * pad - textW - lineHeight() * 0.5f);
        drawText(glm::round(glm::vec2(x, r.center().y - lineHeight() * 0.5f)), text, m_style.text);
        if (m_focus == id)
            drawRect({{x + textW + 1.0f, r.center().y - lineHeight() * 0.5f},
                      {std::max(1.0f, m_scale * 2.0f), lineHeight()}},
                     m_style.text);
        DrawCommand pop;
        pop.kind = DrawCommand::Kind::PopClip;
        m_draw.push_back(pop);
        if (m_focus == id) drawOutline(r, m_style.focus, m_style.focusWidth * m_scale);
        m_last = r;
        return text != before;
    }

    void Context::beginScroll(std::string_view id, float height) {
        pushId(id);
        const WidgetId sid = m_ids.back();
        const bool row = m_stack.back().axis == Axis::Row;
        const Rect view = place({0.0f, height * m_scale}, row ? Size::autoSize() : Size::fill(),
                                row ? Size::fixed(height) : Size::fixed(height));
        float& offset = m_scroll[sid];
        Container c;
        c.axis = Axis::Column;
        c.scroll = true;
        c.id = sid;
        c.view = view;
        c.rect = {view.pos - glm::vec2(0.0f, offset), {view.size.x, 0.0f}};
        c.autoMain = true;
        c.spacing = m_style.spacing * m_scale;
        c.firstTarget = m_targets.size();
        m_stack.push_back(c);
        const Rect clipped = clip().intersect(view);
        m_clips.push_back(clipped);
        DrawCommand push;
        push.kind = DrawCommand::Kind::PushClip;
        push.rect = clipped;
        m_draw.push_back(push);
    }

    void Context::endScroll() {
        if (m_stack.size() < 2 || !m_stack.back().scroll) return;
        const Container c = m_stack.back();
        m_stack.pop_back();
        m_clips.pop_back();
        DrawCommand pop;
        pop.kind = DrawCommand::Kind::PopClip;
        m_draw.push_back(pop);
        float& offset = m_scroll[c.id];
        const float content = c.cursor.y;
        const float maxOffset = std::max(0.0f, content - c.view.size.y);
        if (!blocked() && c.view.contains(m_input.mouse) && m_input.wheel != 0.0f)
            offset -= m_input.wheel * 3.0f * lineHeight();
        // The focused widget stays in view (keyboard / gamepad scrolling)
        for (std::size_t i = c.firstTarget; i < m_targets.size(); ++i) {
            if (m_targets[i].id != m_focus) continue;
            const Rect& t = m_targets[i].rect;
            if (t.pos.y < c.view.pos.y) offset -= c.view.pos.y - t.pos.y;
            if (t.max().y > c.view.max().y) offset += t.max().y - c.view.max().y;
        }
        offset = std::clamp(offset, 0.0f, maxOffset);
        // Scrollbar
        if (maxOffset > 0.0f) {
            const float barW = std::max(3.0f, 4.0f * m_scale);
            const float thumbH = c.view.size.y * c.view.size.y / content;
            const float thumbY = c.view.pos.y + (c.view.size.y - thumbH) * (offset / maxOffset);
            drawRect({{c.view.max().x - barW, c.view.pos.y}, {barW, c.view.size.y}}, m_style.frame);
            drawRect({{c.view.max().x - barW, thumbY}, {barW, thumbH}}, m_style.textMuted);
        }
        m_last = c.view;
        popId();
    }

    void Context::beginGrid(std::string_view id, int columns, const glm::vec2& cellSize) {
        pushId(id);
        columns = std::max(columns, 1);
        const glm::vec2 cell = cellSize * m_scale;
        const float spacing = m_style.spacing * m_scale;
        const float width = float(columns) * cell.x + float(columns - 1) * spacing;
        beginLayout(Axis::Column, Size::fixed(width / m_scale), Size::autoSize());
        Container& c = m_stack.back();
        c.gridColumns = columns;
        c.cell = cell;
        c.spacing = spacing;
    }

    void Context::endGrid() {
        if (m_stack.size() < 2 || m_stack.back().gridColumns == 0) return;
        endLayout();
        popId();
    }

    void Context::dragSource(std::string_view type, int value) {
        if (m_lastId == 0 || blocked()) return;
        // Gamepad / keyboard: confirm picks the item up
        if (!m_drag.active && m_activated == m_lastId) {
            m_drag = {std::string(type), value, true, true, false, m_lastId, m_input.mouse};
            m_activated = 0; // Not also a drop on itself this frame
            return;
        }
        // Mouse: press, then move a few pixels
        if (!m_drag.active && m_active == m_lastId && m_input.mousePressed)
            m_drag = {std::string(type), value, false, false, true, m_lastId, m_input.mouse};
        if (m_drag.pending && m_drag.source == m_lastId && m_input.mouseDown &&
            glm::length(m_input.mouse - m_drag.pressPos) > 4.0f * m_scale) {
            m_drag.active = true;
            m_drag.pending = false;
        }
    }

    bool Context::dropTarget(std::string_view type, int& value) {
        if (!m_drag.active || m_drag.type != type || m_lastId == 0 || blocked()) return false;
        const bool mouseDrop =
            !m_drag.byNavigation && m_input.mouseReleased && m_last.contains(m_input.mouse);
        const bool navDrop = m_drag.byNavigation && m_activated == m_lastId;
        if (!mouseDrop && !navDrop) {
            // Highlight a possible target
            if ((m_drag.byNavigation && m_focus == m_lastId) || m_last.contains(m_input.mouse))
                drawOutline(m_last, m_style.accent, m_style.focusWidth * m_scale);
            return false;
        }
        value = m_drag.value;
        m_drag = {};
        m_activated = 0;
        return true;
    }

    bool Context::isDragging(std::string_view type) const {
        return m_drag.active && (type.empty() || m_drag.type == type);
    }

    void Context::tooltip(std::string_view text) {
        if (m_lastId == 0 || blocked()) return;
        const bool hovered = m_last.contains(m_input.mouse) && clip().contains(m_input.mouse);
        if (hovered || m_focus == m_lastId) {
            m_tooltip = std::string(text);
            m_tooltipAnchor = m_last;
        }
    }

    void Context::beginModal(std::string_view id, std::string_view title, float width) {
        m_modalThisFrame = true;
        m_layer = 1;
        drawRect(m_screen, glm::vec4(0.0f, 0.0f, 0.0f, 0.55f));
        beginPanel(id, Anchor::Center, {width, 0.0f});
        if (!title.empty()) {
            TextOptions centred;
            centred.align = Align::Center;
            label(title, centred);
        }
    }

    void Context::endModal() {
        endPanel();
        m_layer = 0;
        m_mouseOverPanel = true;
    }

    void Context::healthBar(const glm::vec2& center, float fraction, const glm::vec2& size,
                            const glm::vec4& color) {
        const glm::vec2 s = size * m_scale;
        const Rect r{glm::round(center - s * 0.5f), s};
        drawRect(r.shrink(-1.0f), glm::vec4(0.0f, 0.0f, 0.0f, 0.7f));
        drawRect(r, m_style.frameActive);
        drawRect({r.pos, {r.size.x * clamp01(fraction), r.size.y}}, color);
    }

    std::optional<glm::vec2> worldToScreen(const glm::mat4& viewProjection, const glm::vec3& world,
                                           const glm::vec2& screenSize) {
        const glm::vec4 clipPos = viewProjection * glm::vec4(world, 1.0f);
        if (clipPos.w <= 1e-6f) return std::nullopt;
        const glm::vec2 ndc = glm::vec2(clipPos) / clipPos.w;
        return glm::vec2((ndc.x * 0.5f + 0.5f) * screenSize.x, (0.5f - ndc.y * 0.5f) * screenSize.y);
    }

    void DamageNumbers::add(const glm::vec3& world, std::string text, const glm::vec4& color,
                            float lifetime) {
        m_entries.push_back({world, std::move(text), color, 0.0f, std::max(lifetime, 1e-3f)});
    }

    void DamageNumbers::update(float dt) {
        for (Entry& e : m_entries) e.age += dt;
        m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(),
                                       [](const Entry& e) { return e.age >= e.lifetime; }),
                        m_entries.end());
    }

    void DamageNumbers::draw(Context& ui, const glm::mat4& viewProjection,
                             const glm::vec2& screenSize) const {
        for (const Entry& e : m_entries) {
            const std::optional<glm::vec2> screen = worldToScreen(viewProjection, e.world, screenSize);
            if (!screen) continue;
            const float t = e.age / e.lifetime;
            const float width = lineWidth(ui.font(), e.text, ui.textScale());
            glm::vec4 color = e.color;
            color.a *= 1.0f - t * t;
            const glm::vec2 pos =
                *screen - glm::vec2(width * 0.5f, ui.lineHeight() + e.age * riseSpeed * ui.scale());
            ui.drawText(glm::round(pos) + glm::vec2(1.0f), e.text, {0.0f, 0.0f, 0.0f, color.a * 0.8f});
            ui.drawText(glm::round(pos), e.text, color);
        }
    }

} // namespace mge::ui
