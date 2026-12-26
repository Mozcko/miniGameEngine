#include "Render.h"
#include "App.h"

#include <mge/procgen/TextureGen.h>
#include <mge/procgen/MeshOps.h>

namespace mge::python {

    PyMesh::~PyMesh() {
        destroy();
    }

    void PyMesh::destroy() {
        if (m_alive && m_app && m_app->gpu()) {
            m_app->gpu()->device().tracker().unregisterResource(m_trackerId);
        }
        m_gpuMesh = mge::GpuMesh{};
        m_dynamicMesh = mge::DynamicMesh{};
        m_alive = false;
        m_app = nullptr;
    }

    void PyMesh::track() {
        m_alive = true;
        m_trackerId = m_app->gpu()->device().tracker().registerResource("GpuMesh", [this]() {
            m_gpuMesh = mge::GpuMesh{};
            m_dynamicMesh = mge::DynamicMesh{};
            m_alive = false;
            m_app = nullptr;
        });
    }

    std::shared_ptr<PyMesh> PyMesh::createDynamic(mge::Application* app) {
        auto mesh = std::make_shared<PyMesh>();
        mesh->m_app = app ? static_cast<PyApplication*>(app) : PyApplication::activeApp();
        mesh->m_dynamic = true;
        if (mesh->m_app && mesh->m_app->gpu()) mesh->track();
        return mesh;
    }

    void PyMesh::updateSoftBody(const mge::SoftBody& soft, float alpha, const mge::SoftMeshOptions& options) {
        if (!m_dynamic)
            throw nanobind::value_error("Mesh.update_soft_body: it isn't from Mesh.create_dynamic");
        mge::buildSoftBodyMesh(soft, glm::clamp(alpha, 0.0f, 1.0f), m_cpuMesh, options);
        if (m_alive && !m_dynamicMesh.update(m_app->gpu()->device(), m_cpuMesh)) {
            throw EngineError("Mesh.update_soft_body: the upload failed");
        }
    }

    std::shared_ptr<PyMesh> PyMesh::createAndRegister(mge::MeshData data, mge::Application* app) {
        auto* pyApp = app ? static_cast<PyApplication*>(app) : PyApplication::activeApp();
        auto mesh = std::make_shared<PyMesh>();
        mesh->m_app = pyApp;
        mesh->m_cpuMesh = std::move(data);
        mesh->m_alive = false;

        if (pyApp && pyApp->gpu()) {
            mesh->m_gpuMesh = pyApp->gpu()->device().uploadMesh(mesh->m_cpuMesh);
            if (!mesh->m_gpuMesh.empty()) mesh->track();
        }
        return mesh;
    }

    std::shared_ptr<PyMesh> PyMesh::createCube(float size, mge::Application* app) {
        return createAndRegister(mge::primitives::box(glm::vec3(size)), app);
    }

    std::shared_ptr<PyMesh> PyMesh::createSphere(float radius, int rings, int sectors,
                                                 mge::Application* app) {
        (void)rings;
        (void)sectors;
        return createAndRegister(mge::primitives::icosphere(radius, 2), app);
    }

    std::shared_ptr<PyMesh> PyMesh::createPlane(float width, float depth, mge::Application* app, int columns,
                                                int rows) {
        return createAndRegister(
            mge::primitives::plane(width, depth, std::clamp(columns, 1, 1024), std::clamp(rows, 1, 1024)),
            app);
    }

    std::shared_ptr<PyMesh> PyMesh::createCylinder(float radius, float height, int sectors,
                                                   mge::Application* app) {
        return createAndRegister(mge::primitives::cylinder(radius, height, sectors > 2 ? sectors : 16), app);
    }

    std::shared_ptr<PyMesh> PyMesh::upload(const std::vector<float>& vertices,
                                           const std::vector<uint32_t>& indices, mge::Application* app) {
        std::vector<glm::vec3> positions;
        const size_t vertexCount = vertices.size() / 3;
        positions.reserve(vertexCount);
        for (size_t i = 0; i < vertexCount; ++i) {
            positions.emplace_back(vertices[i * 3], vertices[i * 3 + 1], vertices[i * 3 + 2]);
        }
        return createAndRegister(mge::meshFromTriangles(std::move(positions), indices), app);
    }

    // --- Texture2D ---
    PyTexture2D::~PyTexture2D() {
        destroy();
    }

    void PyTexture2D::destroy() {
        if (m_alive && m_app && m_app->gpu()) {
            m_app->gpu()->device().tracker().unregisterResource(m_trackerId);
        }
        m_texture = mge::Texture2D{};
        m_rendered.reset();
        m_alive = false;
        m_app = nullptr;
    }

    void PyTexture2D::adopt(PyApplication& app, mge::Texture2D texture) {
        m_texture = std::move(texture);
        m_alive = static_cast<bool>(m_texture);
        if (!m_alive) return;
        m_width = static_cast<int>(m_texture.width());
        m_height = static_cast<int>(m_texture.height());
        track(app);
    }

    void PyTexture2D::track(PyApplication& app) {
        m_app = &app;
        m_alive = true;
        m_trackerId = app.gpu()->device().tracker().registerResource("Texture2D", [this]() {
            m_texture = mge::Texture2D{};
            m_rendered.reset();
            m_alive = false;
            m_app = nullptr;
        });
    }

    std::shared_ptr<PyTexture2D> PyTexture2D::createRender(int width, int height, bool mipmaps,
                                                           mge::Application* app) {
        if (width <= 0 || height <= 0) throw nanobind::value_error("Texture2D.create_render: empty size");
        auto* pyApp = app ? static_cast<PyApplication*>(app) : PyApplication::activeApp();
        auto tex = std::make_shared<PyTexture2D>();
        tex->m_width = width;
        tex->m_height = height;
        if (!pyApp || !pyApp->gpu()) return tex;
        tex->m_rendered = std::make_unique<mge::RenderTexture>(
            pyApp->gpu()->device(), static_cast<uint32_t>(width), static_cast<uint32_t>(height), mipmaps);
        if (!*tex->m_rendered) throw EngineError("Texture2D.create_render: the GPU can't create it");
        tex->track(*pyApp);
        return tex;
    }

    std::shared_ptr<PyTexture2D> PyTexture2D::createRgba(int width, int height, const uint8_t* pixels,
                                                         size_t byteCount, mge::Application* app) {
        auto* pyApp = app ? static_cast<PyApplication*>(app) : PyApplication::activeApp();
        auto tex = std::make_shared<PyTexture2D>();
        tex->m_width = width;
        tex->m_height = height;
        if (pyApp && pyApp->gpu() && pixels && byteCount >= static_cast<size_t>(width * height * 4)) {
            tex->adopt(*pyApp,
                       mge::Texture2D::fromPixels(pyApp->gpu()->device(), static_cast<uint32_t>(width),
                                                  static_cast<uint32_t>(height), pixels));
        }
        return tex;
    }

    void PyTexture2D::write(const uint8_t* pixels) {
        if (m_alive && !m_rendered)
            m_texture.updateRegion(m_app->gpu()->device(), 0, 0, static_cast<uint32_t>(m_width),
                                   static_cast<uint32_t>(m_height), pixels);
    }

    std::shared_ptr<PyTexture2D> PyTexture2D::load(const std::string& path, mge::Application* app) {
        auto* pyApp = app ? static_cast<PyApplication*>(app) : PyApplication::activeApp();
        if (!pyApp || !pyApp->gpu()) throw EngineError("Texture2D.load: no GPU (headless app)");
        mge::Texture2D texture = mge::Texture2D::fromFile(pyApp->gpu()->device(), path);
        if (!texture) throw EngineError("Can't load texture " + path);
        auto tex = std::make_shared<PyTexture2D>();
        tex->adopt(*pyApp, std::move(texture));
        return tex;
    }

    std::shared_ptr<PyTexture2D> PyTexture2D::loadAsync(const std::string& path, mge::Application* app) {
        auto* pyApp = app ? static_cast<PyApplication*>(app) : PyApplication::activeApp();
        if (!pyApp) throw EngineError("Texture2D.load_async: no application");
        return pyApp->scene().loadAsync(path);
    }

    bool PyTexture2D::finishLoad(PyApplication& app, const mge::DecodedImage* image) {
        if (image) adopt(app, mge::Texture2D::fromDecoded(app.gpu()->device(), *image, {}));
        m_state = m_alive ? AssetState::Ready : AssetState::Failed;
        return m_alive;
    }

    std::shared_ptr<PyTexture2D> PyTexture2D::createSolid(int width, int height, const glm::vec4& color,
                                                          mge::Application* app) {
        std::vector<uint8_t> pixels(static_cast<size_t>(width * height * 4));
        const auto r = static_cast<uint8_t>(glm::clamp(color.r, 0.0f, 1.0f) * 255.0f);
        const auto g = static_cast<uint8_t>(glm::clamp(color.g, 0.0f, 1.0f) * 255.0f);
        const auto b = static_cast<uint8_t>(glm::clamp(color.b, 0.0f, 1.0f) * 255.0f);
        const auto a = static_cast<uint8_t>(glm::clamp(color.a, 0.0f, 1.0f) * 255.0f);
        for (size_t i = 0; i < pixels.size(); i += 4) {
            pixels[i] = r;
            pixels[i + 1] = g;
            pixels[i + 2] = b;
            pixels[i + 3] = a;
        }
        return createRgba(width, height, pixels.data(), pixels.size(), app);
    }

    // --- Renderer ---
    void PyRenderer::drawMesh(const std::shared_ptr<PyMesh>& mesh, const glm::mat4& transform,
                              const glm::vec4& tint, const std::shared_ptr<PyTexture2D>& texture) {
        if (!mesh) return;
        if (!mesh->isAlive()) {
            throw EngineError("Cannot draw inert mesh: GPU resource was released at application shutdown");
        }
        if (texture && !texture->isAlive() && texture->state() == AssetState::Ready) {
            throw EngineError("Cannot draw inert texture: GPU resource was released at shutdown");
        }
        if (m_app) m_app->scene().draw(mesh, transform, texture, tint);
    }

    void PyRenderer::setLighting(const PyLighting& lighting) {
        if (!m_app) return;
        mge::Lighting l{};
        l.sunDirection = glm::normalize(lighting.sunDir);
        l.sunColor = lighting.sunColor * lighting.sunIntensity;
        l.skyAmbient = lighting.skyAmbient;
        l.groundAmbient = lighting.groundAmbient;
        l.fogColor = lighting.fogColor;
        l.fog = (lighting.fogDensity > 0.0f);
        if (lighting.fogDensity > 0.0f) {
            l.fogEnd = 1.0f / lighting.fogDensity;
            l.fogStart = l.fogEnd * 0.4f;
        }
        m_app->scene().setLighting(l);
    }

    void PyRenderer::setCamera(const glm::mat4& view, const glm::mat4& proj) {
        if (!m_app) return;
        m_app->scene().setView(view);
        m_app->scene().setProjection(proj);
    }

    void PyRenderer::setTimeOfDay(float hour) {
        if (!m_app) return;
        m_app->scene().dayNight().hour = hour;
    }

    void PyRenderer::advanceTime(float hours) {
        if (!m_app) return;
        mge::DayNight& dayNight = m_app->scene().dayNight();
        dayNight.advance(hours * dayNight.dayLengthSeconds / 24.0f); // advance() takes seconds
    }

    void PyRenderer::drawRect(float x, float y, float w, float h, const glm::vec4& color) {
        if (!m_app || !m_app->uiRenderer()) return;
        m_app->uiRenderer()->rect(glm::vec2(x, y), glm::vec2(w, h), color);
    }

    void PyRenderer::drawRectOutline(float x, float y, float w, float h, const glm::vec4& color,
                                     float thickness) {
        if (!m_app || !m_app->uiRenderer()) return;
        m_app->uiRenderer()->rectOutline(glm::vec2(x, y), glm::vec2(w, h), color, thickness);
    }

    void PyRenderer::drawLine(float x0, float y0, float x1, float y1, const glm::vec4& color,
                              float thickness) {
        if (!m_app || !m_app->uiRenderer()) return;
        m_app->uiRenderer()->line(glm::vec2(x0, y0), glm::vec2(x1, y1), color, thickness);
    }

    void PyRenderer::drawText(const std::string& text, float x, float y, float scale, const glm::vec4& color,
                              const std::shared_ptr<PyFont>& font, float size,
                              const std::optional<mge::TextEffects>& effects) {
        if (!m_app || !m_app->uiRenderer()) return;
        const mge::GpuFont& used = font ? font->gpu() : m_app->uiRenderer()->builtinFont();
        if (!used.valid()) throw EngineError("Cannot draw with a font that was loaded without a window");
        m_app->uiRenderer()->text(used, glm::vec2(x, y), text, color,
                                  size > 0.0f ? size / used.font.size() : scale,
                                  effects.value_or(mge::TextEffects{}));
    }

    void PyRenderer::drawImage(const std::shared_ptr<PyTexture2D>& texture, float x, float y, float w,
                               float h, const glm::vec4& color) {
        if (!texture || texture->state() != AssetState::Ready) return; // Still loading, or it failed
        if (!texture->isAlive()) {
            throw EngineError("Cannot draw inert texture: GPU resource was released at shutdown");
        }
        if (!m_app || !m_app->uiRenderer()) return;
        m_app->uiRenderer()->image(&texture->texture(), glm::vec2(x, y), glm::vec2(w, h), glm::vec2(0.0f),
                                   glm::vec2(1.0f), color);
    }

    std::shared_ptr<PyMesh> PyRenderer::createCube(float size) {
        return PyMesh::createCube(size, m_app);
    }

    std::shared_ptr<PyMesh> PyRenderer::createSphere(float radius, int rings, int sectors) {
        return PyMesh::createSphere(radius, rings, sectors, m_app);
    }

    std::shared_ptr<PyMesh> PyRenderer::createPlane(float width, float depth, int columns, int rows) {
        return PyMesh::createPlane(width, depth, m_app, columns, rows);
    }

    std::shared_ptr<PyMesh> PyRenderer::createCylinder(float radius, float height, int sectors) {
        return PyMesh::createCylinder(radius, height, sectors, m_app);
    }

    void initRender(nanobind::module_& m) {
        namespace nb = nanobind;

        // --- Mesh ---
        nb::class_<PyMesh>(m, "Mesh")
            .def_static("create_cube", &PyMesh::createCube, nb::arg("size") = 1.0f, nb::arg("app") = nullptr)
            .def_static("create_sphere", &PyMesh::createSphere, nb::arg("radius") = 0.5f,
                        nb::arg("rings") = 16, nb::arg("sectors") = 16, nb::arg("app") = nullptr)
            .def_static("create_plane", &PyMesh::createPlane, nb::arg("width") = 1.0f,
                        nb::arg("depth") = 1.0f, nb::arg("app") = nullptr, nb::arg("columns") = 1,
                        nb::arg("rows") = 1)
            .def_static("create_cylinder", &PyMesh::createCylinder, nb::arg("radius") = 0.5f,
                        nb::arg("height") = 1.0f, nb::arg("sectors") = 16, nb::arg("app") = nullptr)
            .def_static("upload", &PyMesh::upload, nb::arg("vertices"), nb::arg("indices"),
                        nb::arg("app") = nullptr)
            .def_static("create_dynamic", &PyMesh::createDynamic, nb::arg("app") = nullptr,
                        "An empty mesh whose shape changes every frame: see update_soft_body.")
            .def(
                "update_soft_body",
                [](PyMesh& mesh, const mge::SoftBody& soft, float alpha, int sides, int smoothing,
                   const glm::vec4& color, const glm::vec2& uvScale) {
                    mesh.updateSoftBody(soft, alpha, {sides, smoothing, color, uvScale});
                },
                nb::arg("soft"), nb::arg("alpha") = 1.0f, nb::arg("sides") = 8, nb::arg("smoothing") = 2,
                nb::arg("color") = glm::vec4(1.0f), nb::arg("uv_scale") = glm::vec2(1.0f),
                "Makes of a mesh from create_dynamic the shape of a SoftBody, in world space (draw it with "
                "an "
                "identity transform), between its last two steps. Once per frame. sides and smoothing "
                "(pieces "
                "drawn between two particles) are for ropes.")
            .def_prop_ro("is_alive", &PyMesh::isAlive)
            .def("destroy", &PyMesh::destroy);

        // --- Texture2D ---
        nb::class_<PyTexture2D>(m, "Texture2D")
            .def_static(
                "create_rgba",
                [](int w, int h, nb::bytes bytes, mge::Application* app) {
                    return PyTexture2D::createRgba(w, h, reinterpret_cast<const uint8_t*>(bytes.c_str()),
                                                   bytes.size(), app);
                },
                nb::arg("width"), nb::arg("height"), nb::arg("pixels"), nb::arg("app") = nullptr)
            .def_static(
                "create_normal_map",
                [](int w, int h, nb::bytes bytes, float strength, mge::Application* app) {
                    if (w <= 0 || h <= 0 || bytes.size() != std::size_t(w) * std::size_t(h) * 4)
                        throw nb::value_error("pixels: width * height * 4 bytes");
                    const auto* data = reinterpret_cast<const uint8_t*>(bytes.c_str());
                    const mge::Image normals = mge::texgen::normalMap(
                        mge::Image::fromPixels(static_cast<uint32_t>(w), static_cast<uint32_t>(h),
                                               std::vector<uint8_t>(data, data + bytes.size())),
                        strength);
                    return PyTexture2D::createRgba(w, h, normals.data(), normals.pixels().size(), app);
                },
                nb::arg("width"), nb::arg("height"), nb::arg("pixels"), nb::arg("strength") = 2.0f,
                nb::arg("app") = nullptr,
                "The normal map of a picture (RGBA) whose bright parts stand out, strength pixels from black "
                "to white.")
            .def_static("create_solid", &PyTexture2D::createSolid, nb::arg("width"), nb::arg("height"),
                        nb::arg("color"), nb::arg("app") = nullptr)
            .def_static("create_render", &PyTexture2D::createRender, nb::arg("width"), nb::arg("height"),
                        nb::arg("mipmaps") = false, nb::arg("app") = nullptr,
                        "A texture that views draw into (View.target), for meshes and draw_image. Black "
                        "until the first frame that draws it; what is drawn into it shows its image of the "
                        "frame before. mipmaps: for one that is seen from far away.")
            .def_static("load", &PyTexture2D::load, nb::arg("path"), nb::arg("app") = nullptr,
                        "PNG, JPG, ... or KTX2, relative to the asset root. Raises EngineError.")
            .def_static("load_async", &PyTexture2D::loadAsync, nb::arg("path"), nb::arg("app") = nullptr,
                        "Returns at once; the texture draws nothing until its state is READY.")
            .def_prop_ro("state", &PyTexture2D::state)
            .def_prop_ro("is_alive", &PyTexture2D::isAlive)
            .def_prop_ro("width", &PyTexture2D::width)
            .def_prop_ro("height", &PyTexture2D::height)
            .def("destroy", &PyTexture2D::destroy);

        // --- Lighting ---
        nb::class_<PyLighting>(m, "Lighting")
            .def(nb::init<>())
            .def(
                "__init__",
                [](PyLighting* self, const glm::vec3& sunDir, const glm::vec3& sunColor, float sunIntensity,
                   const glm::vec3& skyAmbient, const glm::vec3& groundAmbient, const glm::vec3& fogColor,
                   float fogDensity) {
                    new (self) PyLighting();
                    self->sunDir = sunDir;
                    self->sunColor = sunColor;
                    self->sunIntensity = sunIntensity;
                    self->skyAmbient = skyAmbient;
                    self->groundAmbient = groundAmbient;
                    self->fogColor = fogColor;
                    self->fogDensity = fogDensity;
                },
                nb::arg("sun_dir") = glm::vec3(0.0f, -1.0f, 0.0f), nb::arg("sun_color") = glm::vec3(1.0f),
                nb::arg("sun_intensity") = 1.0f, nb::arg("sky_ambient") = glm::vec3(0.2f, 0.2f, 0.25f),
                nb::arg("ground_ambient") = glm::vec3(0.1f),
                nb::arg("fog_color") = glm::vec3(0.7f, 0.8f, 0.9f), nb::arg("fog_density") = 0.0f)
            .def_rw("sun_dir", &PyLighting::sunDir)
            .def_rw("sun_color", &PyLighting::sunColor)
            .def_rw("sun_intensity", &PyLighting::sunIntensity)
            .def_rw("sky_ambient", &PyLighting::skyAmbient)
            .def_rw("ground_ambient", &PyLighting::groundAmbient)
            .def_rw("fog_color", &PyLighting::fogColor)
            .def_rw("fog_density", &PyLighting::fogDensity);

        // --- Renderer ---
        auto renderer = nb::class_<PyRenderer>(m, "Renderer");
        addRenderSetupMethods(renderer);
        renderer
            .def(
                "draw_mesh",
                [](PyRenderer& r, const std::shared_ptr<PyMesh>& mesh, nb::object transform,
                   const glm::vec4& tint, const std::shared_ptr<PyTexture2D>& texture) {
                    if (nb::isinstance<mge::Transform>(transform)) {
                        const auto t = nb::cast<mge::Transform>(transform);
                        const glm::mat4 model = glm::translate(glm::mat4(1.0f), t.position) *
                                                glm::mat4_cast(t.rotation) *
                                                glm::scale(glm::mat4(1.0f), t.scale);
                        r.drawMesh(mesh, model, tint, texture);
                    } else if (nb::isinstance<glm::mat4>(transform)) {
                        r.drawMesh(mesh, nb::cast<glm::mat4>(transform), tint, texture);
                    } else {
                        throw nb::type_error("transform must be Mat4 or Transform");
                    }
                },
                nb::arg("mesh"), nb::arg("transform"), nb::arg("tint") = glm::vec4(1.0f),
                nb::arg("texture").none() = nb::none(),
                "tint multiplies the vertex colours (RGB); a texture (sampled with the mesh's UVs) replaces "
                "it. Drawn when on_render ends, after the shadow pass.")
            .def("set_lighting", &PyRenderer::setLighting, nb::arg("lighting"))
            .def("set_camera", &PyRenderer::setCamera, nb::arg("view"), nb::arg("proj"))
            .def("set_time_of_day", &PyRenderer::setTimeOfDay, nb::arg("hour"))
            .def("advance_time", &PyRenderer::advanceTime, nb::arg("hours"))
            .def("draw_rect", &PyRenderer::drawRect, nb::arg("x"), nb::arg("y"), nb::arg("w"), nb::arg("h"),
                 nb::arg("color"))
            .def("draw_rect_outline", &PyRenderer::drawRectOutline, nb::arg("x"), nb::arg("y"), nb::arg("w"),
                 nb::arg("h"), nb::arg("color"), nb::arg("thickness") = 1.0f)
            .def("draw_line", &PyRenderer::drawLine, nb::arg("x0"), nb::arg("y0"), nb::arg("x1"),
                 nb::arg("y1"), nb::arg("color"), nb::arg("thickness") = 1.0f)
            .def("draw_text", &PyRenderer::drawText, nb::arg("text"), nb::arg("x"), nb::arg("y"),
                 nb::arg("scale") = 1.0f, nb::arg("color") = glm::vec4(1.0f),
                 nb::arg("font").none() = nb::none(), nb::arg("size") = 0.0f,
                 nb::arg("effects").none() = nb::none(),
                 "size: in pixels, instead of scale. font: the built-in 8x8 one without it, which is even "
                 "with "
                 "multiples of 8.")
            .def("draw_image", &PyRenderer::drawImage, nb::arg("texture"), nb::arg("x"), nb::arg("y"),
                 nb::arg("w"), nb::arg("h"), nb::arg("color") = glm::vec4(1.0f))
            .def("create_cube", &PyRenderer::createCube, nb::arg("size") = 1.0f)
            .def("create_sphere", &PyRenderer::createSphere, nb::arg("radius") = 0.5f, nb::arg("rings") = 16,
                 nb::arg("sectors") = 16)
            .def("create_plane", &PyRenderer::createPlane, nb::arg("width") = 1.0f, nb::arg("depth") = 1.0f,
                 nb::arg("columns") = 1, nb::arg("rows") = 1,
                 "columns, rows: how many squares, such as for water with waves (draw_water).")
            .def("create_cylinder", &PyRenderer::createCylinder, nb::arg("radius") = 0.5f,
                 nb::arg("height") = 1.0f, nb::arg("sectors") = 16);
    }

} // namespace mge::python
