// Fonts, and the outline and shadow of texts, for Python (#533)
#include "App.h"
#include "Render.h"

#include <mge/graphics/TtfFont.h>
#include <mge/procgen/FontAtlas.h>

#include <nanobind/stl/pair.h>
#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>

#include <filesystem>

namespace mge::python {

    namespace nb = nanobind;

    std::shared_ptr<PyFont> PyFont::load(const std::string& path, float size, mge::Application* app) {
        const std::filesystem::path file(path);
        mge::Font font = file.extension() == ".json"
                             ? mge::loadFontAtlas(file)
                             : mge::loadTtfFontFile(file, size, {mge::kLatin1Supplement});
        if (!font.valid()) throw EngineError("Can't load font " + path);
        auto result = std::make_shared<PyFont>();
        auto* pyApp = app ? static_cast<PyApplication*>(app) : PyApplication::activeApp();
        if (!pyApp || !pyApp->gpu()) {
            result->m_font.font = std::move(font);
            return result;
        }
        mge::GpuDevice& device = pyApp->gpu()->device();
        result->m_font = mge::GpuFont::create(device, std::move(font));
        if (!result->m_font.valid()) throw EngineError("Font.load: the GPU can't create its texture");
        result->m_app = pyApp;
        PyFont* raw = result.get();
        result->m_trackerId = device.tracker().registerResource("Texture2D", [raw] {
            raw->m_font.texture = {};
            raw->m_app = nullptr;
        });
        return result;
    }

    PyFont::~PyFont() {
        if (m_app && m_app->gpu()) m_app->gpu()->device().tracker().unregisterResource(m_trackerId);
    }

    void initFonts(nb::module_& m) {
        nb::class_<mge::TextEffects>(
            m, "TextEffects",
            "Behind the letters, in pixels: an outline, and a shadow or, without offset, a "
            "glow. Fonts of `mge font` have round outlines and soft shadows.")
            .def(
                "__init__",
                [](mge::TextEffects* self, float outline, const glm::vec4& outlineColor,
                   const glm::vec2& shadow, float shadowSoftness, const glm::vec4& shadowColor) {
                    new (self) mge::TextEffects{outline, outlineColor, shadow, shadowSoftness, shadowColor};
                },
                nb::arg("outline") = 0.0f, nb::arg("outline_color") = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f),
                nb::arg("shadow") = glm::vec2(0.0f), nb::arg("shadow_softness") = 0.0f,
                nb::arg("shadow_color") = glm::vec4(0.0f, 0.0f, 0.0f, 0.6f))
            .def_rw("outline", &mge::TextEffects::outline)
            .def_rw("outline_color", &mge::TextEffects::outlineColor)
            .def_rw("shadow", &mge::TextEffects::shadow)
            .def_rw("shadow_softness", &mge::TextEffects::shadowSoftness)
            .def_rw("shadow_color", &mge::TextEffects::shadowColor);

        nb::class_<PyFont>(m, "Font", "For Renderer.draw_text and Ui.set_font.")
            .def_static("load", &PyFont::load, nb::arg("path"), nb::arg("size") = 32.0f,
                        nb::arg("app") = nullptr,
                        "\"fonts/title.json\" is made by `mge font Title.ttf` and is sharp at any size. A "
                        ".ttf or .otf "
                        "works, too, for texts of about `size` pixels. Relative to the asset root. Raises "
                        "EngineError.")
            .def(
                "measure",
                [](const PyFont& font, const std::string& text, float size) {
                    const glm::vec2 result = font.font().measure(text, size / font.font().size());
                    return std::make_pair(result.x, result.y);
                },
                nb::arg("text"), nb::arg("size"), "Width and height of a text of `size` pixels.")
            .def_prop_ro(
                "scalable", [](const PyFont& font) { return font.font().distanceRange() > 0.0f; },
                "Sharp at any size.");
    }

} // namespace mge::python
