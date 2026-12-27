// The immediate-mode UI toolkit for Python (#383): Application.ui, mirroring the C API's mge_ui_* functions
#include "Ui.h"
#include "App.h"
#include "Render.h"

#include <mge/graphics/UiDraw.h>

#include <algorithm>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        // What `with ui.panel(...)` returns: opens on __enter__, closes on __exit__
        struct UiScope {
            PyUi* ui = nullptr;
            PyUi::Scope kind = PyUi::Scope::Frame;
            std::string id;
            float width = 0.0f, height = 0.0f, x = 0.0f, y = 0.0f;
            mge::ui::Anchor anchor = mge::ui::Anchor::TopLeft;
            bool row = false;
            std::size_t depth = 0; // Scopes open before this one

            void enter() {
                depth = ui->depth();
                switch (kind) {
                case PyUi::Scope::Frame: ui->begin(width, height); break;
                case PyUi::Scope::Panel: ui->beginPanel(id, width, height, anchor, x, y); break;
                case PyUi::Scope::Layout: row ? ui->beginRow() : ui->beginColumn(); break;
                }
            }
        };

        const char* scopeName(PyUi::Scope scope) {
            switch (scope) {
            case PyUi::Scope::Frame: return "end()";
            case PyUi::Scope::Panel: return "end_panel()";
            case PyUi::Scope::Layout: return "end_layout()";
            }
            return "";
        }
    } // namespace

    // --- PyUi ---

    void PyUi::begin(float width, float height) {
        if (!m_scopes.empty()) throw EngineError("ui.begin(): the last frame is still open, call end()");
        glm::vec2 screen(width, height);
        if (width <= 0.0f || height <= 0.0f) {
            const mge::GpuFrame* frame = m_app->gpu() ? m_app->gpu()->frame() : nullptr;
            if (!frame) throw EngineError("ui.begin(): no window; pass the screen size");
            const float scale = frame->displayScale > 0.0f ? frame->displayScale : 1.0f;
            screen = glm::vec2(float(frame->width), float(frame->height)) / scale;
        }
        m_context.begin(screen, mge::ui::uiInputFrom(m_app->input().state()));
        m_scopes.push_back(Scope::Frame);
    }

    void PyUi::end() {
        close(Scope::Frame);
    }

    mge::InputGlyph PyUi::glyphOf(const std::string& action) const {
        return m_app->input().glyph(action);
    }

    mge::ui::Context& PyUi::open() {
        if (m_scopes.empty()) throw EngineError("UI calls go between ui.begin() and ui.end()");
        return m_context;
    }

    void PyUi::beginPanel(const std::string& id, float width, float height, mge::ui::Anchor anchor, float x,
                          float y) {
        open().beginPanel(id, anchor, {width, height}, mge::ui::Axis::Column, {x, y});
        m_scopes.push_back(Scope::Panel);
    }

    void PyUi::beginRow() {
        open().beginRow();
        m_scopes.push_back(Scope::Layout);
    }

    void PyUi::beginColumn() {
        open().beginColumn();
        m_scopes.push_back(Scope::Layout);
    }

    void PyUi::close(Scope scope) {
        open();
        if (m_scopes.back() != scope)
            throw EngineError(std::string("ui.") + scopeName(scope) + ": expected " +
                              scopeName(m_scopes.back()) + " first");
        closeLast();
    }

    void PyUi::unwind(std::size_t depth) {
        while (m_scopes.size() > depth) closeLast();
    }

    void PyUi::closeLast() {
        const Scope scope = m_scopes.back();
        m_scopes.pop_back();
        switch (scope) {
        case Scope::Panel: m_context.endPanel(); break;
        case Scope::Layout: m_context.endLayout(); break;
        case Scope::Frame:
            m_context.end();
            m_drawn = true;
            if (m_app->uiRenderer() && m_app->gpu() && m_app->gpu()->frame()) {
                std::vector<mge::UiFont> fonts;
                if (m_font) fonts.push_back({&m_font->font(), &m_font->gpu()});
                mge::drawUi(*m_app->uiRenderer(), m_context.drawList(), fonts);
            }
            break;
        }
    }

    void PyUi::endFrame() {
        unwind(0);
        // SDL only sends typed text while text input is on
        if (m_app->platform()) m_app->platform()->setTextInputActive(m_drawn && m_context.wantsTextInput());
        m_drawn = false;
    }

    void PyUi::setFont(std::shared_ptr<PyFont> font, float size) {
        if (!m_scopes.empty()) throw EngineError("ui.set_font(): not between begin() and end()");
        m_context.setFont(font ? &font->font() : nullptr, size);
        m_font = std::move(font);
    }

    // --- Bindings ---

    void initUi(nb::module_& m) {
        using mge::ui::Anchor;
        nb::enum_<Anchor>(m, "Anchor")
            .value("TOP_LEFT", Anchor::TopLeft)
            .value("TOP", Anchor::Top)
            .value("TOP_RIGHT", Anchor::TopRight)
            .value("LEFT", Anchor::Left)
            .value("CENTER", Anchor::Center)
            .value("RIGHT", Anchor::Right)
            .value("BOTTOM_LEFT", Anchor::BottomLeft)
            .value("BOTTOM", Anchor::Bottom)
            .value("BOTTOM_RIGHT", Anchor::BottomRight);

        nb::class_<UiScope>(m, "UiScope", "Returned by ui.frame/panel/row/column: use it with `with`.")
            .def("__enter__", [](UiScope& s) { s.enter(); })
            .def(
                "__exit__",
                [](UiScope& s, nb::handle type, nb::handle, nb::handle) {
                    if (type.is_none())
                        s.ui->close(s.kind);
                    else
                        s.ui->unwind(s.depth); // The exception may have left containers open inside
                },
                nb::arg("type").none(), nb::arg("value").none(), nb::arg("traceback").none());

        nb::class_<PyUi>(
            m, "Ui",
            "Menus and HUDs, rebuilt every frame in on_render. Coordinates are logical pixels, y "
            "down. Widget ids are their labels: \"Play##menu\" shows \"Play\". Arrows / D-pad move "
            "the focus, Enter / Space / South confirm.")
            .def("begin", &PyUi::begin, nb::arg("width") = 0.0f, nb::arg("height") = 0.0f,
                 "Starts the frame's UI. The size defaults to the window's (required headless).")
            .def("end", &PyUi::end, "Ends and draws it.")
            .def("begin_panel", &PyUi::beginPanel, nb::arg("id"), nb::arg("width") = 0.0f,
                 nb::arg("height") = 0.0f, nb::arg("anchor") = Anchor::TopLeft, nb::arg("x") = 0.0f,
                 nb::arg("y") = 0.0f,
                 "A panel with a background at an anchor of the screen, moved by (x, y); its children stack "
                 "vertically. A 0 width or height fits the content.")
            .def("end_panel", [](PyUi& ui) { ui.close(PyUi::Scope::Panel); })
            .def("begin_row", &PyUi::beginRow)
            .def("begin_column", &PyUi::beginColumn)
            .def(
                "end_layout", [](PyUi& ui) { ui.close(PyUi::Scope::Layout); }, "Ends a row or column.")
            .def(
                "frame",
                [](PyUi& ui, float width, float height) {
                    UiScope s;
                    s.ui = &ui;
                    s.width = width;
                    s.height = height;
                    return s;
                },
                nb::arg("width") = 0.0f, nb::arg("height") = 0.0f, nb::keep_alive<0, 1>(),
                "`with ui.frame():` = begin() … end().")
            .def(
                "panel",
                [](PyUi& ui, const std::string& id, float width, float height, Anchor anchor, float x,
                   float y) {
                    return UiScope{&ui, PyUi::Scope::Panel, id, width, height, x, y, anchor, false};
                },
                nb::arg("id"), nb::arg("width") = 0.0f, nb::arg("height") = 0.0f,
                nb::arg("anchor") = Anchor::TopLeft, nb::arg("x") = 0.0f, nb::arg("y") = 0.0f,
                nb::keep_alive<0, 1>(), "`with ui.panel(...):` = begin_panel(...) … end_panel().")
            .def(
                "row",
                [](PyUi& ui) {
                    UiScope s;
                    s.ui = &ui;
                    s.kind = PyUi::Scope::Layout;
                    s.row = true;
                    return s;
                },
                nb::keep_alive<0, 1>(), "`with ui.row():` lays its children out side by side.")
            .def(
                "column",
                [](PyUi& ui) {
                    UiScope s;
                    s.ui = &ui;
                    s.kind = PyUi::Scope::Layout;
                    return s;
                },
                nb::keep_alive<0, 1>())
            .def(
                "spacer", [](PyUi& ui, float pixels) { ui.open().spacer(pixels); }, nb::arg("pixels"))
            .def(
                "label", [](PyUi& ui, const std::string& text) { ui.open().label(text); }, nb::arg("text"))
            .def(
                "button", [](PyUi& ui, const std::string& label) { return ui.open().button(label); },
                nb::arg("label"), "True on the frame it is clicked or confirmed.")
            .def(
                "toggle",
                [](PyUi& ui, const std::string& label, bool value) {
                    ui.open().toggle(label, value);
                    return value;
                },
                nb::arg("label"), nb::arg("value"), "Returns the new value.")
            .def(
                "slider",
                [](PyUi& ui, const std::string& label, float value, float min, float max, float step) {
                    ui.open().slider(label, value, min, max, step);
                    return value;
                },
                nb::arg("label"), nb::arg("value"), nb::arg("min") = 0.0f, nb::arg("max") = 1.0f,
                nb::arg("step") = 0.0f,
                "Returns the new value. Left/right change it by step (default: 1/20 of the range).")
            .def(
                "text_field",
                [](PyUi& ui, const std::string& label, std::string text, std::size_t maxLength) {
                    ui.open().textField(label, text, maxLength);
                    return text;
                },
                nb::arg("label"), nb::arg("text"), nb::arg("max_length") = 64,
                "Single-line text input. Returns the new text.")
            .def(
                "progress_bar",
                [](PyUi& ui, float fraction, const std::string& overlay) {
                    ui.open().progressBar(fraction, overlay);
                },
                nb::arg("fraction"), nb::arg("overlay") = "")
            .def_prop_rw(
                "scale", [](const PyUi& ui) { return ui.context().scale(); },
                [](PyUi& ui, float scale) {
                    if (scale <= 0.0f) throw nb::value_error("The UI scale must be positive");
                    ui.context().setScale(scale);
                },
                "Size of text, padding and widgets (1 by default).")
            .def_prop_rw(
                "text_scale", [](const PyUi& ui) { return ui.context().textSizeScale(); },
                [](PyUi& ui, float scale) {
                    if (!(scale > 0.0f)) throw nb::value_error("The size of the text must be positive");
                    ui.context().setTextScale(scale);
                },
                "Of the texts alone, on top of scale; widgets grow with them.")
            .def(
                "set_font",
                [](PyUi& ui, std::shared_ptr<PyFont> font, float size) {
                    if (!(size > 0.0f)) throw nb::value_error("The size of the text must be positive");
                    ui.setFont(std::move(font), size);
                },
                nb::arg("font").none(), nb::arg("size") = 16.0f,
                "Of all widgets and subtitles, size in pixels; None: the built-in one.")
            .def_prop_rw(
                "text_effects", [](const PyUi& ui) { return ui.context().style().textEffects; },
                [](PyUi& ui, const mge::TextEffects& effects) { ui.context().style().textEffects = effects; },
                "Outline and shadow of all its texts, times the scale.")
            .def(
                "set_high_contrast",
                [](PyUi& ui, bool on) {
                    mge::ui::Style style;
                    style.fontScale = ui.context().style().fontScale;
                    style.textEffects = ui.context().style().textEffects;
                    ui.context().style() = on ? mge::ui::Style::highContrast(style) : style;
                },
                nb::arg("on"), "White, black and yellow with outlines, or the normal colours again.")
            .def_prop_ro(
                "back_pressed", [](const PyUi& ui) { return ui.context().backPressed(); },
                "Escape or gamepad East: close the menu.")
            .def(
                "touch_stick",
                [](PyUi& ui, const std::string& id, float x, float y, float width, float height,
                   float radius) {
                    mge::ui::TouchStickOptions options;
                    options.radius = radius;
                    const glm::vec2 stick = ui.open().touchStick(id, {{x, y}, {width, height}}, options);
                    return std::make_pair(stick.x, stick.y);
                },
                nb::arg("id"), nb::arg("x"), nb::arg("y"), nb::arg("width"), nb::arg("height"),
                nb::arg("radius") = 60.0f,
                "A stick for the thumb that lands in this area, without layout: (x, y) from -1 to 1 like "
                "that of a "
                "gamepad, y pointing down.")
            .def(
                "action_glyph",
                [](PyUi& ui, const std::string& action, float height) {
                    ui.open().glyph(ui.glyphOf(action), height);
                },
                nb::arg("action"), nb::arg("height") = 0.0f,
                "A picture of the control of an action: a key, or a button as it is on the gamepad that is "
                "in "
                "use. height 0: that of the text around it.")
            .def(
                "draw_action_glyph",
                [](PyUi& ui, const std::string& action, float x, float y, float height, float alpha) {
                    ui.open().drawGlyph({x, y}, height, ui.glyphOf(action), alpha);
                },
                nb::arg("action"), nb::arg("x"), nb::arg("y"), nb::arg("height"), nb::arg("alpha") = 1.0f,
                "The same around a point, without layout.")
            .def(
                "touch_button",
                [](PyUi& ui, const std::string& label, float x, float y, float width, float height) {
                    return ui.open().touchButton(label, {{x, y}, {width, height}});
                },
                nb::arg("label"), nb::arg("x"), nb::arg("y"), nb::arg("width"), nb::arg("height"),
                "A round button, without layout. Several can be held at once, with a stick.")
            .def(
                "wants_touch",
                [](const PyUi& ui, const mge::Touch& touch) { return ui.context().wantsTouch(touch); },
                nb::arg("touch"), "This finger landed on a control or a panel: the game should ignore it.")
            .def_prop_ro(
                "wants_mouse", [](const PyUi& ui) { return ui.context().wantsMouse(); },
                "The mouse is over a panel: the game should ignore the click.")
            .def_prop_ro(
                "wants_text_input", [](const PyUi& ui) { return ui.context().wantsTextInput(); },
                "A text field has the focus: the game should ignore letter keys.")
            .def_prop_ro(
                "command_count", [](const PyUi& ui) { return ui.context().drawList().size(); },
                "Draw commands of the last frame (for tests).");
    }

} // namespace mge::python
