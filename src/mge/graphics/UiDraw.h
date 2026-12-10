#pragma once

#include <mge/graphics/Renderer2D.h>
#include <mge/ui/Ui.h>

#include <vector>

// Draws a ui::DrawList (#207) with Renderer2D, between ui.begin(...) and ui.flush(...). Text in a font listed
// in `fonts` uses its GPU atlas; any other font (the UI context's built-in one) uses the renderer's built-in
// font. Image commands carry Texture2D pointers.
namespace mge {

    struct UiFont {
        const Font* font = nullptr;
        const GpuFont* gpu = nullptr;
    };

    void drawUi(Renderer2D& renderer, const ui::DrawList& list, const std::vector<UiFont>& fonts = {});

} // namespace mge
