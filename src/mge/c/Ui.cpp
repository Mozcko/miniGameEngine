// NOLINTBEGIN(readability-identifier-naming)
#include <mge/c/mge_c_internal.h>

#include <mge/graphics/UiDraw.h>

#include <algorithm>
#include <cstring>

namespace {

    // The context while a frame is open, else nullptr (widgets outside begin/end are ignored)
    mge::ui::Context* open(mge_app* app) {
        return app && app->ui && app->uiOpen ? app->ui.get() : nullptr;
    }

    std::string_view text(const char* s) {
        return s ? std::string_view(s) : std::string_view();
    }

} // namespace

extern "C" {

MGE_C_API void mge_ui_begin(mge_app* app, float width, float height) {
    if (!app) return;
    if (!app->ui) app->ui = std::make_unique<mge::ui::Context>();
    glm::vec2 screen(width, height);
    if (width <= 0.0f || height <= 0.0f) {
        const mge::GpuFrame* frame = app->gpu ? app->gpu->frame() : nullptr;
        if (!frame) {
            mge::c_impl::setLastError("mge_ui_begin: no window; pass the screen size");
            return;
        }
        const float scale = frame->displayScale > 0.0f ? frame->displayScale : 1.0f;
        screen = glm::vec2(float(frame->width), float(frame->height)) / scale;
    }
    app->ui->begin(screen, mge::ui::uiInputFrom(app->input()));
    app->uiOpen = true;
}

MGE_C_API void mge_ui_end(mge_app* app) {
    mge::ui::Context* ui = open(app);
    if (!ui) return;
    ui->end();
    app->uiOpen = false;
    app->uiDrawn = true;
    if (!app->uiRenderer || !app->gpu || !app->gpu->frame()) return;
    std::vector<mge::UiFont> fonts;
    if (app->uiFont) fonts.push_back({&app->uiFont->font.font, &app->uiFont->font});
    mge::drawUi(*app->uiRenderer, ui->drawList(), fonts);
}

MGE_C_API void mge_ui_set_scale(mge_app* app, float scale) {
    if (!app || scale <= 0.0f) return;
    if (!app->ui) app->ui = std::make_unique<mge::ui::Context>();
    app->ui->setScale(scale);
}

MGE_C_API void mge_ui_set_text_scale(mge_app* app, float scale) {
    if (!app || !(scale > 0.0f)) return;
    if (!app->ui) app->ui = std::make_unique<mge::ui::Context>();
    app->ui->setTextScale(scale);
}

MGE_C_API void mge_ui_set_high_contrast(mge_app* app, bool on) {
    if (!app) return;
    if (!app->ui) app->ui = std::make_unique<mge::ui::Context>();
    mge::ui::Style style; // Besides the font, C games can't change it
    style.fontScale = app->ui->style().fontScale;
    style.textEffects = app->ui->style().textEffects;
    app->ui->style() = on ? mge::ui::Style::highContrast(style) : style;
}

MGE_C_API void mge_ui_begin_panel(mge_app* app, const char* id, float x, float y, float width, float height) {
    if (mge::ui::Context* ui = open(app)) ui->beginPanel(text(id), mge::ui::Rect{{x, y}, {width, height}});
}

MGE_C_API void mge_ui_begin_panel_anchored(mge_app* app, const char* id, mge_ui_anchor anchor, float width,
                                           float height) {
    mge::ui::Context* ui = open(app);
    if (!ui) return;
    const int a = std::clamp(static_cast<int>(anchor), 0, static_cast<int>(MGE_UI_BOTTOM_RIGHT));
    ui->beginPanel(text(id), static_cast<mge::ui::Anchor>(a), {width, height});
}

MGE_C_API void mge_ui_end_panel(mge_app* app) {
    if (mge::ui::Context* ui = open(app)) ui->endPanel();
}

MGE_C_API void mge_ui_begin_row(mge_app* app) {
    if (mge::ui::Context* ui = open(app)) ui->beginRow();
}

MGE_C_API void mge_ui_begin_column(mge_app* app) {
    if (mge::ui::Context* ui = open(app)) ui->beginColumn();
}

MGE_C_API void mge_ui_end_layout(mge_app* app) {
    if (mge::ui::Context* ui = open(app)) ui->endLayout();
}

MGE_C_API void mge_ui_spacer(mge_app* app, float pixels) {
    if (mge::ui::Context* ui = open(app)) ui->spacer(pixels);
}

MGE_C_API void mge_ui_label(mge_app* app, const char* label) {
    if (mge::ui::Context* ui = open(app)) ui->label(text(label));
}

MGE_C_API bool mge_ui_button(mge_app* app, const char* label) {
    mge::ui::Context* ui = open(app);
    return ui && ui->button(text(label));
}

MGE_C_API bool mge_ui_toggle(mge_app* app, const char* label, bool* value) {
    mge::ui::Context* ui = open(app);
    if (!ui || !value) return false;
    return ui->toggle(text(label), *value);
}

MGE_C_API bool mge_ui_slider(mge_app* app, const char* label, float* value, float min, float max,
                             float step) {
    mge::ui::Context* ui = open(app);
    if (!ui || !value) return false;
    return ui->slider(text(label), *value, min, max, step);
}

MGE_C_API bool mge_ui_text_field(mge_app* app, const char* label, char* buffer, size_t capacity) {
    mge::ui::Context* ui = open(app);
    if (!ui || !buffer || capacity == 0) return false;
    std::string value(buffer, strnlen(buffer, capacity - 1));
    if (!ui->textField(text(label), value, capacity - 1)) return false;
    const std::size_t length = std::min(value.size(), capacity - 1);
    std::memcpy(buffer, value.data(), length);
    buffer[length] = '\0';
    return true;
}

MGE_C_API void mge_ui_progress_bar(mge_app* app, float fraction, const char* overlay) {
    if (mge::ui::Context* ui = open(app)) ui->progressBar(fraction, text(overlay));
}

MGE_C_API bool mge_ui_back_pressed(mge_app* app) {
    return app && app->ui && app->ui->backPressed();
}

MGE_C_API bool mge_ui_wants_mouse(mge_app* app) {
    return app && app->ui && app->ui->wantsMouse();
}

MGE_C_API bool mge_ui_wants_text_input(mge_app* app) {
    return app && app->ui && app->ui->wantsTextInput();
}

MGE_C_API size_t mge_ui_command_count(mge_app* app) {
    return app && app->ui ? app->ui->drawList().size() : 0;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
