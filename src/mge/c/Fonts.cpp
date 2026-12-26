// NOLINTBEGIN(readability-identifier-naming)
// C API: fonts and the outline and shadow of texts (#533)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>

#include <mge/graphics/TtfFont.h>
#include <mge/procgen/FontAtlas.h>

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace {

    const mge::Font& builtinFont() {
        static const mge::Font font = mge::Font::builtin();
        return font;
    }

    std::string lowerExtension(const std::filesystem::path& path) {
        std::string extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        return extension;
    }

    // false: not one of this library
    bool toEngine(const mge_text_effects* effects, mge::TextEffects& out) {
        out = {};
        if (!effects) return true;
        mge_text_effects e;
        mge_text_effects_default(&e);
        if (!mge::c_impl::readStruct(*effects, e, "mge_text_effects")) return false;
        out.outline = e.outline;
        out.outlineColor = glm::make_vec4(e.outline_color);
        out.shadow = {e.shadow[0], e.shadow[1]};
        out.shadowSoftness = e.shadow_softness;
        out.shadowColor = glm::make_vec4(e.shadow_color);
        return true;
    }

} // namespace

extern "C" {

mge_font* mge_font_load(mge_app* app, const char* path, float pixels) {
    if (!app || !path) {
        mge::c_impl::setLastError("mge_font_load: no app or path");
        return nullptr;
    }
    const std::filesystem::path file(path);
    mge::Font font;
    if (lowerExtension(file) == ".json")
        font = mge::loadFontAtlas(file);
    else if (pixels > 0.0f)
        font = mge::loadTtfFontFile(file, pixels, {mge::kLatin1Supplement});
    if (!font.valid()) {
        mge::c_impl::setLastError("mge_font_load: can't read " + file.generic_string());
        return nullptr;
    }
    auto handle = std::make_unique<mge_font>();
    if (app->gpu) {
        handle->font = mge::GpuFont::create(app->gpu->device(), std::move(font));
        if (!handle->font.valid()) {
            mge::c_impl::setLastError("mge_font_load: no texture for " + file.generic_string());
            return nullptr;
        }
    } else {
        handle->font.font = std::move(font);
    }
    handle->app = app;
    mge_font* raw = handle.release();
    mge::c_impl::addShutdownHook(*app, raw, [raw] {
        raw->font.texture = {};
        raw->app = nullptr;
    });
    return raw;
}

void mge_font_destroy(mge_font* font) {
    if (!font) return;
    if (font->app) {
        if (font->app->uiFont == font) {
            font->app->uiFont = nullptr;
            font->app->ui->setFont(nullptr, 16.0f);
        }
        mge::c_impl::removeShutdownHook(font->app, font);
    }
    delete font;
}

void mge_font_measure(const mge_font* font, const char* text, float pixels, float* out_width,
                      float* out_height) {
    const mge::Font& f = font ? font->font.font : builtinFont();
    const glm::vec2 size = f.measure(text ? text : "", pixels / f.size());
    if (out_width) *out_width = size.x;
    if (out_height) *out_height = size.y;
}

void mge_text_effects_default(mge_text_effects* effects) {
    if (!effects) return;
    const mge::TextEffects defaults;
    *effects = {};
    effects->struct_size = sizeof(*effects);
    for (int i = 0; i < 4; i++) {
        effects->outline_color[i] = defaults.outlineColor[i];
        effects->shadow_color[i] = defaults.shadowColor[i];
    }
}

void mge_ui_text_font(mge_app* app, const mge_font* font, float x, float y, const char* text, float pixels,
                      const float color[4], const mge_text_effects* effects) {
    mge::TextEffects behind;
    if (!app || !app->uiRenderer || !text || !(pixels > 0.0f) || !toEngine(effects, behind)) return;
    if (font && !font->font.valid()) return; // Of another app, which ended
    const mge::GpuFont& f = font ? font->font : app->uiRenderer->builtinFont();
    app->uiRenderer->text(f, {x, y}, text, color ? glm::make_vec4(color) : glm::vec4(1.0f),
                          pixels / f.font.size(), behind);
}

mge_result mge_ui_set_font(mge_app* app, mge_font* font, float pixels) {
    if (!app || (font && font->app != app)) return MGE_ERROR_INVALID_ARGUMENT;
    if (app->uiOpen) {
        mge::c_impl::setLastError("mge_ui_set_font: not between mge_ui_begin and mge_ui_end");
        return MGE_ERROR;
    }
    if (!app->ui) app->ui = std::make_unique<mge::ui::Context>();
    app->ui->setFont(font ? &font->font.font : nullptr, pixels > 0.0f ? pixels : 16.0f);
    app->uiFont = font;
    return MGE_OK;
}

mge_result mge_ui_set_text_effects(mge_app* app, const mge_text_effects* effects) {
    mge::TextEffects behind;
    if (!app || !toEngine(effects, behind)) return MGE_ERROR_INVALID_ARGUMENT;
    if (!app->ui) app->ui = std::make_unique<mge::ui::Context>();
    app->ui->style().textEffects = behind;
    return MGE_OK;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
