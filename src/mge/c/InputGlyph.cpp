// NOLINTBEGIN(readability-identifier-naming)
// C API: which control to press, as a word or a picture (#548)
#include <mge/c/mge_c_internal.h>

#include <mge/core/InputGlyph.h>
#include <mge/ui/Ui.h>

#include <string>
#include <vector>

namespace {
    mge::InputGlyph glyphOf(mge_app* app, const char* action) {
        const std::string name = action ? action : "";
        std::vector<mge::InputBinding> bindings;
        if (const auto key = app->actionBindings.find(name); key != app->actionBindings.end())
            bindings.push_back(key->second);
        if (const auto pad = app->gamepadActionBindings.find(name); pad != app->gamepadActionBindings.end())
            for (const auto& bound : pad->second)
                bindings.push_back(mge::InputBinding::fromGamepad(bound.button, bound.gamepad));
        return mge::inputGlyph(bindings, app->input(), name);
    }
} // namespace

extern "C" {

const char* mge_input_action_label(mge_app* app, const char* action) {
    if (!app || !action) return "";
    app->actionLabel = glyphOf(app, action).text;
    return app->actionLabel.c_str();
}

void mge_ui_action_glyph(mge_app* app, const char* action, float height) {
    if (app && app->ui && app->uiOpen) app->ui->glyph(glyphOf(app, action), height);
}

void mge_ui_draw_action_glyph(mge_app* app, const char* action, float x, float y, float height, float alpha) {
    if (app && app->ui && app->uiOpen) app->ui->drawGlyph({x, y}, height, glyphOf(app, action), alpha);
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
