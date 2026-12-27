#pragma once

#include <mge/core/Input.h>
#include <mge/core/InputGlyph.h>
#include <mge/procgen/Font.h>
#include <mge/ui/TextLayout.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>
#include <string>
#include <string_view>
#include <vector>

// Immediate-mode UI (#207, ADR 0008), headless: widgets are functions called every frame that lay themselves
// out, handle mouse, keyboard and gamepad focus navigation, and append to a DrawList. drawUi (mge_graphics)
// draws the list with Renderer2D after the 3D pass.
//
//     ui.begin(screenSize, uiInputFrom(platform->input()), safeArea);
//     ui.beginPanel("pause", ui.anchored(ui::Anchor::Center, {320, 0}));
//     if (ui.button("Resume")) resume();
//     ui.slider("Music", musicVolume, 0.0f, 1.0f, 0.05f);
//     ui.toggle("Fullscreen", fullscreen);
//     ui.endPanel();
//     ui.end();
//     mge::drawUi(renderer2d, ui.drawList());
//
// Widget IDs come from their labels and the ID stack (pushId / panels); "Play##menu" shows "Play" with a
// distinct ID. Sizes are logical pixels (Renderer2D's units); setScale multiplies the style for UI scaling /
// DPI.
namespace mge::ui {

    using WidgetId = std::uint64_t;

    struct Rect {
        glm::vec2 pos{0.0f};
        glm::vec2 size{0.0f};
        glm::vec2 max() const { return pos + size; }
        glm::vec2 center() const { return pos + size * 0.5f; }
        bool contains(const glm::vec2& p) const {
            return p.x >= pos.x && p.y >= pos.y && p.x < pos.x + size.x && p.y < pos.y + size.y;
        }
        Rect shrink(float amount) const {
            return {pos + glm::vec2(amount), glm::max(size - glm::vec2(2.0f * amount), glm::vec2(0.0f))};
        }
        Rect intersect(const Rect& other) const;
        bool operator==(const Rect& o) const { return pos == o.pos && size == o.size; }
    };

    struct Insets {
        float left = 0.0f;
        float top = 0.0f;
        float right = 0.0f;
        float bottom = 0.0f;
    };

    // One frame of UI input (logical pixels, y down). uiInputFrom fills it from the engine's InputState.
    struct UiInput {
        glm::vec2 mouse{-1e9f};
        bool mouseDown = false;
        bool mousePressed = false;
        bool mouseReleased = false;
        float wheel = 0.0f;
        bool navUp = false, navDown = false, navLeft = false, navRight = false;
        bool confirm = false; // Activates the focused widget
        bool back = false;    // Closes menus (the game reads backPressed())
        std::string text;     // Typed text this frame (UTF-8), for text fields
        bool backspace = false;
        std::vector<Touch> touches; // For the controls on the screen
    };
    // Arrows / D-pad navigate, Enter / Space / gamepad South confirm, Escape / gamepad East go back
    UiInput uiInputFrom(const InputState& input, std::size_t gamepad = 0);

    // 9-slice image for panels and buttons: corners keep their size, edges and centre stretch
    struct NineSlice {
        const void* texture = nullptr; // Texture2D*; nullptr = flat colour
        glm::vec2 textureSize{0.0f};   // Pixels
        Insets border;                 // Pixels in the texture (and on screen, × scale)
    };

    struct Style {
        glm::vec4 text{0.92f, 0.93f, 0.95f, 1.0f};
        glm::vec4 textMuted{0.62f, 0.64f, 0.70f, 1.0f};
        glm::vec4 panel{0.09f, 0.10f, 0.13f, 0.94f};
        glm::vec4 panelBorder{0.30f, 0.33f, 0.42f, 1.0f};
        glm::vec4 frame{0.20f, 0.23f, 0.30f, 1.0f}; // Buttons, tracks, boxes
        glm::vec4 frameHovered{0.27f, 0.31f, 0.40f, 1.0f};
        glm::vec4 frameActive{0.16f, 0.18f, 0.24f, 1.0f};
        glm::vec4 accent{0.36f, 0.64f, 0.96f, 1.0f}; // Slider fill, toggle check, progress
        glm::vec4 focus{1.00f, 0.80f, 0.28f, 1.0f};  // Focus outline
        float fontScale = 2.0f;                      // Built-in 8×8 font → 16 px text
        float padding = 10.0f;                       // Inside panels
        float spacing = 6.0f;                        // Between widgets
        float framePadding = 6.0f;
        float border = 1.0f;
        glm::vec4 frameBorder{0.0f}; // Outline of buttons, tracks and boxes, `border` wide; alpha 0: none
        float focusWidth = 2.0f;
        float sliderWidth = 160.0f; // Default slider / progress track width
        TextEffects textEffects;    // Outline and shadow of every text (#533), × scale
        NineSlice panelImage;
        NineSlice buttonImage;

        // White, black and yellow, with outlines and without images or transparency (#535), for players who
        // need it. The sizes of `from` stay
        static Style highContrast(const Style& from);
        static Style highContrast() { return highContrast(Style{}); }
    };

    // How a widget or layout is sized along one axis
    struct Size {
        enum class Mode : std::uint8_t {
            Auto,
            Fixed,
            Percent,
            Fill
        };
        Mode mode = Mode::Auto;
        float value = 0.0f;
        static Size autoSize() { return {}; }
        static Size fixed(float pixels) { return {Mode::Fixed, pixels}; }
        // Of the parent's inner size
        static Size percent(float fraction) { return {Mode::Percent, fraction}; }
        // The remaining space
        static Size fill() { return {Mode::Fill, 0.0f}; }
    };

    enum class Axis : std::uint8_t {
        Column,
        Row
    };
    enum class Anchor : std::uint8_t {
        TopLeft,
        Top,
        TopRight,
        Left,
        Center,
        Right,
        BottomLeft,
        Bottom,
        BottomRight
    };

    struct DrawCommand {
        enum class Kind : std::uint8_t {
            Rect,
            RectOutline,
            Circle,   // The largest one in rect
            Triangle, // As large as rect, pointing to `uvMin`: {-1, 0} is to the left, {0, -1} up
            Text,
            Image,
            PushClip,
            PopClip
        };
        Kind kind = Kind::Rect;
        Rect rect;
        glm::vec4 color{1.0f};
        float thickness = 1.0f; // RectOutline
        std::string text;
        float scale = 1.0f;            // Text
        const Font* font = nullptr;    // Text
        TextEffects effects;           // Text
        const void* texture = nullptr; // Image (Texture2D*)
        glm::vec2 uvMin{0.0f};
        glm::vec2 uvMax{1.0f};
    };
    using DrawList = std::vector<DrawCommand>;

    // A text that did not fit the space the layout gave it this frame (it was truncated with an ellipsis or
    // clipped). Games can check these in tests to catch strings that outgrow their panels.
    struct TextOverflow {
        std::string text; // The full text
        Rect rect;        // The widget's rect
    };

    struct TextOptions {
        bool wrap = false;
        Align align = Align::Left;
        bool muted = false;
        glm::vec4 color{0.0f}; // Alpha 0 = the style's text colour
    };

    struct TouchStickOptions {
        float radius = 60.0f;   // × the scale of the UI. Pushed that far, it is at its end.
        bool floating = true;   // Its middle is where the finger lands; if not, that of the area
        float deadzone = 0.15f; // Part of the radius that is rest
        bool drawn = true;      // false: the game draws it
    };
    struct TouchButton {
        bool down = false;
        bool pressed = false; // This frame
        bool released = false;
        explicit operator bool() const { return pressed; }
    };

    // A focusable widget of the last frame (navigation works on these)
    struct FocusTarget {
        WidgetId id = 0;
        Rect rect;
        bool horizontal = false; // Uses left/right itself (sliders)
        bool text = false;       // A text field
        int layer = 0;           // 1 = inside a modal (only those navigate while it is open)
    };

    // Screen position (logical pixels, y down) of a world point; nullopt behind the camera
    std::optional<glm::vec2> worldToScreen(const glm::mat4& viewProjection, const glm::vec3& world,
                                           const glm::vec2& screenSize);

    class Context {
    public:
        // font: nullptr = the built-in 8×8 font (owned by the context). The font must outlive the context.
        explicit Context(const Font* font = nullptr);
        ~Context();
        Context(const Context&) = delete;
        Context& operator=(const Context&) = delete;

        Style& style() { return m_style; }
        const Style& style() const { return m_style; }
        void setScale(float scale) { m_scale = scale; }
        float scale() const { return m_scale; }
        // Only the text (#535), on top of setScale: an option for the player. Panels and buttons with sizes
        // of their own keep them, so leave room or let texts wrap. The built-in font is even only when
        // Style::fontScale × both scales is a whole number.
        void setTextScale(float scale) { m_textScale = scale > 0.0f ? scale : 1.0f; }
        float textSizeScale() const { return m_textScale; }
        const Font& font() const { return *m_font; }
        // Of all texts, `pixels` tall (Font::size), before begin(). It has to live as long as the context
        // uses it; nullptr is the built-in one. drawUi needs its GpuFont
        void setFont(const Font* font, float pixels);

        void begin(const glm::vec2& screenSize, const UiInput& input, const Insets& safeArea = {});
        void end();
        const DrawList& drawList() const { return m_draw; }
        // Texts truncated or clipped in the current frame (cleared by begin())
        const std::vector<TextOverflow>& textOverflows() const { return m_overflows; }

        // --- Layout ---
        // The screen minus the safe area
        Rect safeArea() const { return m_safe; }
        // A rect of `size` placed at an anchor of the safe area (size 0 on an axis = content, resolved by
        // endPanel)
        Rect anchored(Anchor anchor, const glm::vec2& size, const glm::vec2& offset = glm::vec2(0.0f)) const;
        // Panel: background + padding, children stacked along `axis`. A zero height (or width) grows to fit
        // its content (the panel's background uses last frame's size).
        void beginPanel(std::string_view id, const Rect& rect, Axis axis = Axis::Column);
        // Same, placed at an anchor of the safe area; zero size components fit the content (using its size
        // from the previous frame to position it)
        void beginPanel(std::string_view id, Anchor anchor, const glm::vec2& size, Axis axis = Axis::Column,
                        const glm::vec2& offset = glm::vec2(0.0f));
        void endPanel();
        // Nested rows / columns inside the current container
        void beginRow(Size height = Size::autoSize(), Size width = Size::fill());
        void beginColumn(Size width = Size::fill(), Size height = Size::autoSize());
        void endLayout();
        void spacer(float pixels);
        // Next widget's size along the container's axes (default: fill the cross axis, content on the main
        // axis)
        void nextSize(Size width, Size height);
        // Reserves a rect in the current container (for custom drawing)
        Rect allocate(const glm::vec2& contentSize);

        // --- Widgets ---
        void label(std::string_view text, const TextOptions& options = {});
        bool button(std::string_view label,
                    const TextOptions& options = TextOptions{false, Align::Center, false, glm::vec4(0.0f)});
        bool toggle(std::string_view label, bool& value);
        // step > 0: keyboard/gamepad left/right change the value by step (else by 1/20 of the range)
        bool slider(std::string_view label, float& value, float min, float max, float step = 0.0f);
        void progressBar(float fraction, std::string_view overlay = {},
                         const glm::vec4& color = glm::vec4(0.0f));
        void image(const void* texture, const glm::vec2& size, const glm::vec2& uvMin = glm::vec2(0.0f),
                   const glm::vec2& uvMax = glm::vec2(1.0f), const glm::vec4& tint = glm::vec4(1.0f));
        bool imageButton(std::string_view id, const void* texture, const glm::vec2& size,
                         const glm::vec2& uvMin = glm::vec2(0.0f), const glm::vec2& uvMax = glm::vec2(1.0f));

        // Rich text with {#rrggbb} / {#rrggbbaa} colour, {b} bold, {/} or {/b} to end, {{ for a literal brace
        void richLabel(std::string_view markup, const TextOptions& options = {});
        // Single-line text input: typed text and backspace while focused (the game starts the platform's text
        // input when wantsTextInput()). Returns true when the text changed.
        bool textField(std::string_view label, std::string& text, std::size_t maxCharacters = 64);
        bool wantsTextInput() const { return m_textFocused; }

        // Scrolling list of `height` pixels: mouse wheel, and the focused widget is kept visible
        void beginScroll(std::string_view id, float height);
        void endScroll();
        // Grid of fixed-size cells, `columns` wide (inventories); widgets inside take one cell each
        void beginGrid(std::string_view id, int columns, const glm::vec2& cellSize);
        void endGrid();

        // Drag & drop on the last widget: drag with the mouse, or confirm to pick up and confirm on a target
        // to drop (gamepad / keyboard). Back or releasing elsewhere cancels.
        void dragSource(std::string_view type, int value);
        bool dropTarget(std::string_view type, int& value);
        bool isDragging(std::string_view type = {}) const;
        int dragValue() const { return m_drag.value; }
        void cancelDrag() { m_drag = {}; }

        // Tooltip for the last widget, shown while it is hovered or focused (drawn on top at end())
        void tooltip(std::string_view text);
        // Modal dialog: dims the screen and takes all input until it is no longer drawn; call it after the
        // rest
        void beginModal(std::string_view id, std::string_view title, float width = 360.0f);
        void endModal();
        bool modalOpen() const { return m_modalLastFrame; }

        // A key, a button of the mouse or of a gamepad, as inputGlyph() says (#548). height 0: that of the
        // text around it
        void glyph(const InputGlyph& glyph, float height = 0.0f);
        glm::vec2 glyphSize(const InputGlyph& glyph, float height) const;
        // Without layout. alpha: to make it appear or go
        void drawGlyph(const glm::vec2& center, float height, const InputGlyph& glyph, float alpha = 1.0f);

        // --- Controls on the screen (#536), for games played with the fingers; no layout ---
        // A stick for the thumb that lands in `area`: like that of a gamepad, -1 to 1 with y pointing down
        glm::vec2 touchStick(std::string_view id, const Rect& area, const TouchStickOptions& options = {});
        // A round button. Several can be held at once, with a stick.
        TouchButton touchButton(std::string_view label, const Rect& rect);
        // This finger landed on a control or a panel: the game should ignore it. For Gestures::update.
        bool wantsTouch(const Touch& touch) const;

        // World-space helper: a bar centred at a screen point (see worldToScreen); no layout
        void healthBar(const glm::vec2& center, float fraction, const glm::vec2& size,
                       const glm::vec4& color = glm::vec4(0.85f, 0.2f, 0.2f, 1.0f));

        // --- IDs, focus, state ---
        void pushId(std::string_view id);
        void popId();
        WidgetId idOf(std::string_view label) const;
        WidgetId focused() const { return m_focus; }
        void setFocus(WidgetId id) { m_focus = id; }
        bool isFocused(std::string_view label) const { return m_focus == idOf(label); }
        bool backPressed() const { return m_input.back; }
        const UiInput& input() const { return m_input; }
        // The mouse is over a panel: the game should ignore this click
        bool wantsMouse() const { return m_mouseOverPanel; }
        // Focusable widgets of the current frame, in layout order
        const std::vector<FocusTarget>& focusTargets() const { return m_targets; }
        // Rect of the last widget (for tests and custom decoration)
        Rect lastRect() const { return m_last; }
        // The last interactive widget is under the mouse / has the focus
        bool lastHovered() const {
            return m_lastId != 0 && m_last.contains(m_input.mouse) && clip().contains(m_input.mouse);
        }
        bool lastFocused() const { return m_lastId != 0 && m_focus == m_lastId; }

        // --- Drawing helpers (also for custom widgets) ---
        void drawRect(const Rect& rect, const glm::vec4& color);
        void drawFrame(const Rect& rect, const glm::vec4& color); // With the outline of Style::frameBorder
        void drawOutline(const Rect& rect, const glm::vec4& color, float thickness);
        void drawCircle(const glm::vec2& center, float radius, const glm::vec4& color);
        // Pointing to `direction`, one of the four sides
        void drawTriangle(const Rect& rect, const glm::vec2& direction, const glm::vec4& color);
        void drawText(const glm::vec2& pos, std::string_view text, const glm::vec4& color,
                      float scale = 0.0f);
        void drawImage(const Rect& rect, const void* texture, const glm::vec2& uvMin, const glm::vec2& uvMax,
                       const glm::vec4& tint = glm::vec4(1.0f));
        void drawNineSlice(const Rect& rect, const NineSlice& slice, const glm::vec4& tint);
        float textScale() const { return m_style.fontScale * m_scale * m_textScale; }
        float lineHeight() const { return m_font->lineHeight() * textScale(); }

    private:
        struct Container {
            Rect rect; // Content area (inside padding)
            Axis axis = Axis::Column;
            glm::vec2 cursor{0.0f};
            float crossExtent = 0.0f; // Largest child on the cross axis
            float spacing = 0.0f;
            bool first = true;
            bool autoMain = false;  // Grows on the main axis (size 0)
            bool autoCross = false; // Grows on the cross axis
            bool panel = false;
            WidgetId id = 0;
            Rect outer;
            std::size_t backgroundAt = 0; // Draw-list index for the panel background (inserted by endPanel)
            Size width, height;           // Nested layouts: requested size in the parent
            int gridColumns = 0;          // > 0: a grid of cells
            glm::vec2 cell{0.0f};
            int cellIndex = 0;
            bool scroll = false;
            Rect view;                   // Scroll: the visible area
            std::size_t firstTarget = 0; // Scroll: focus targets registered inside
        };
        struct Drag {
            std::string type;
            int value = -1;
            bool active = false;
            bool byNavigation = false;
            bool pending = false; // Mouse pressed on a source, not moved far enough yet
            WidgetId source = 0;
            glm::vec2 pressPos{0.0f};
        };
        struct TouchArea {
            Rect rect;
            bool stick = false;
        };
        struct Stick {
            std::uint64_t touch = 0;
            glm::vec2 middle{0.0f};
        };
        bool touchable(const Touch& touch, bool stick) const;
        struct PanelMemory {
            WidgetId id = 0;
            glm::vec2 size{0.0f};
        };

        Rect place(const glm::vec2& content, Size width, Size height);
        glm::vec2 nextPosition(const Container& c) const;
        void advance(Container& c, const Rect& r);
        void beginLayout(Axis axis, Size width, Size height);
        float resolve(Size size, float content, float available, float remaining) const;
        float availableWidth(const Container& c) const;
        WidgetId makeId(std::string_view label) const;
        static std::string_view visible(std::string_view label);
        // Mouse + keyboard behaviour of a clickable rect; returns true when activated
        bool interact(WidgetId id, const Rect& rect, bool horizontal, bool& hovered, bool& held,
                      bool text = false);
        void addTarget(WidgetId id, const Rect& rect, bool horizontal, bool text = false);
        Rect clip() const { return m_clips.empty() ? m_screen : m_clips.back(); }
        bool blocked() const { return m_modalLastFrame && m_layer == 0; }
        void navigate();
        glm::vec2* panelSize(WidgetId id);

        std::unique_ptr<Font> m_ownFont;
        const Font* m_font = nullptr;
        Style m_style;
        float m_scale = 1.0f;
        float m_textScale = 1.0f;
        UiInput m_input;
        Rect m_screen;
        Rect m_safe;
        DrawList m_draw;
        std::vector<Container> m_stack;
        std::vector<WidgetId> m_ids;
        std::vector<FocusTarget> m_targets;     // This frame
        std::vector<FocusTarget> m_lastTargets; // Last frame (navigation)
        std::vector<PanelMemory> m_panels;
        WidgetId m_focus = 0;
        WidgetId m_activated = 0; // Confirmed this frame
        WidgetId m_active = 0;    // Mouse pressed on it
        bool m_mouseOverPanel = false;
        Size m_nextWidth = Size::fill();
        Size m_nextHeight = Size::autoSize();
        bool m_hasNextSize = false;
        Rect m_last;
        WidgetId m_lastId = 0;
        std::vector<Rect> m_clips;
        std::unordered_map<WidgetId, float> m_scroll;
        Drag m_drag;
        bool m_textFocused = false;
        int m_layer = 0;
        bool m_modalThisFrame = false;
        bool m_modalLastFrame = false;
        std::vector<TouchArea> m_touchAreas; // This frame
        std::vector<TouchArea> m_lastTouchAreas;
        std::unordered_map<WidgetId, Stick> m_sticks; // Those that are held
        std::string m_tooltip;
        std::vector<TextOverflow> m_overflows;
        Rect m_tooltipAnchor;
    };

    // Floating numbers above world positions (damage, pickups): rise and fade, then disappear
    class DamageNumbers {
    public:
        void add(const glm::vec3& world, std::string text,
                 const glm::vec4& color = glm::vec4(1.0f, 0.9f, 0.3f, 1.0f), float lifetime = 1.0f);
        void update(float dt);
        void draw(Context& ui, const glm::mat4& viewProjection, const glm::vec2& screenSize) const;
        std::size_t size() const { return m_entries.size(); }
        float riseSpeed = 30.0f; // Pixels per second on screen

    private:
        struct Entry {
            glm::vec3 world;
            std::string text;
            glm::vec4 color;
            float age = 0.0f;
            float lifetime = 1.0f;
        };
        std::vector<Entry> m_entries;
    };

} // namespace mge::ui
