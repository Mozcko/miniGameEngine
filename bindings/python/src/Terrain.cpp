// Terrain for Python (#525): heights, layers, drawing and collision, mirroring the C API's mge_terrain_*
#include "Terrain.h"
#include "App.h"
#include "RenderSetup.h"

#include <mge/core/Assets.h>
#include <mge/physics/CapsuleCharacterController.h>
#include <mge/procgen/Image.h>

#include <algorithm>
#include <cstring>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;

    PyTerrain::PyTerrain(mge::Heightfield field, mge::Application* app)
        : m_field(std::make_shared<mge::Heightfield>(std::move(field))),
          m_collider(std::make_shared<mge::MeshCollider>(mge::MeshCollider::fromHeightfield(m_field))),
          m_app(app ? static_cast<PyApplication*>(app) : PyApplication::activeApp()) {}

    PyTerrain::~PyTerrain() {
        if (m_drawn && m_app && m_app->gpu())
            m_app->gpu()->device().tracker().unregisterResource(m_trackerId);
    }

    // Not the one of m_app, which may have ended
    mge::JobSystem* PyTerrain::jobs() const {
        PyApplication* app = PyApplication::activeApp();
        return app ? &app->jobs() : nullptr;
    }

    mge::SplatMap& PyTerrain::makeSplat() {
        if (!m_splat) {
            m_splat = std::make_shared<mge::SplatMap>(mge::SplatMap::over(*m_field));
            if (m_drawn) m_drawn->setSplatMap(m_splat);
        }
        return *m_splat;
    }

    void PyTerrain::setSettings(const mge::TerrainSettings& settings) {
        const std::uint32_t textureSize = m_drawn ? m_settings.textureSize : settings.textureSize;
        m_settings = settings;
        m_settings.textureSize = textureSize;
        if (m_drawn) m_drawn->setSettings(m_settings);
    }

    mge::Terrain* PyTerrain::drawn() {
        PyApplication* app = PyApplication::activeApp();
        if (!m_drawn && app && app == m_app && app->gpu()) {
            m_drawn = std::make_shared<mge::Terrain>(app->gpu()->device(), m_settings);
            m_drawn->setHeightfield(m_field);
            m_drawn->setSplatMap(m_splat);
            m_trackerId = app->gpu()->device().tracker().registerResource("Terrain", [this]() {
                m_drawn.reset();
                m_app = nullptr;
            });
        }
        return m_drawn.get();
    }

    namespace {
        int validLayer(int layer) {
            if (layer < 0 || layer >= mge::Terrain::kLayers)
                throw nb::value_error("Terrain: layers are 0 to 7");
            return layer;
        }

        // 32-bit floats in a bytes-like object, such as a NumPy array, or any sequence of numbers
        std::vector<float> floatsOf(nb::handle data) {
            Py_buffer view;
            if (PyObject_GetBuffer(data.ptr(), &view, PyBUF_C_CONTIGUOUS | PyBUF_FORMAT) == 0) {
                const std::string format = view.format ? view.format : "B";
                std::vector<float> out;
                if (format == "f" || format == "B") {
                    out.resize(static_cast<std::size_t>(view.len) / sizeof(float));
                    std::memcpy(out.data(), view.buf, out.size() * sizeof(float));
                } else if (format == "d") {
                    const auto* values = static_cast<const double*>(view.buf);
                    out.assign(values, values + static_cast<std::size_t>(view.len) / sizeof(double));
                }
                PyBuffer_Release(&view);
                if (out.empty()) throw nb::type_error("Terrain.set_heights: 32- or 64-bit floats expected");
                return out;
            }
            PyErr_Clear();
            return nb::cast<std::vector<float>>(data);
        }

        void addNoise(PyTerrain& terrain, std::uint32_t seed, float height, float size, int octaves,
                      float bend, bool ridged, float sharpness) {
            if (!(size > 0.0f) || octaves < 1 || octaves > 16)
                throw nb::value_error("Terrain.add_noise: a size over 0 and 1 to 16 octaves");
            terrain.field()->addNoise({seed, height, size, octaves, bend, ridged, sharpness}, terrain.jobs());
        }

        void setLayer(PyTerrain& terrain, int index, const std::shared_ptr<PyTexture2D>& albedo,
                      const std::shared_ptr<PyTexture2D>& normal,
                      const std::shared_ptr<PyTexture2D>& metallicRoughness, const glm::vec3& color,
                      float tileSize, float roughness, float metallic, float normalScale, bool triplanar) {
            validLayer(index);
            mge::Terrain* drawn = terrain.drawn();
            if (!drawn) return; // Headless: nothing to draw
            const auto use = [](const std::shared_ptr<PyTexture2D>& texture) -> const mge::Texture2D* {
                if (!texture) return nullptr;
                if (!texture->isAlive())
                    throw nb::value_error("Terrain.set_layer: a texture isn't loaded, or was destroyed");
                return &texture->texture();
            };
            const mge::TerrainLayer layer{use(albedo),
                                          use(normal),
                                          use(metallicRoughness),
                                          color,
                                          std::max(tileSize, 0.001f),
                                          roughness,
                                          metallic,
                                          normalScale,
                                          triplanar};
            if (!drawn->setLayer(index, layer))
                throw EngineError("Terrain.set_layer: the GPU can't create it");
        }

        using Hit = std::tuple<glm::vec3, glm::vec3>;

        std::optional<Hit> raycast(const PyTerrain& terrain, const glm::vec3& origin,
                                   const glm::vec3& direction, float maxDistance) {
            const float length = glm::length(direction);
            if (!(length > 0.0f)) return std::nullopt;
            const auto hit = terrain.field()->raycast(mge::Ray{origin, direction / length}, maxDistance);
            if (!hit) return std::nullopt;
            return Hit{hit->point, hit->normal};
        }
    } // namespace

    void initTerrain(nb::module_& m) {
        using Move = mge::CapsuleMoveResult;
        nb::class_<Move>(m, "TerrainMove", "What Terrain.move_capsule returns.")
            .def_ro("feet", &Move::feet)
            .def_ro("ground_normal", &Move::groundNormal)
            .def_ro("grounded", &Move::grounded)
            .def_ro("on_steep_slope", &Move::onSteepSlope, "Steeper than it can climb.")
            .def_ro("hit_wall", &Move::hitWall);

        using Rule = mge::SplatRule;
        nb::class_<Rule>(m, "TerrainRule",
                         "Where a layer grows by itself, for Terrain.apply_rules. Heights in the world, "
                         "slopes in degrees (0 is flat); noise (0 to 1) leaves patches without it.")
            .def(
                "__init__",
                [](Rule* self, int layer, float minHeight, float maxHeight, float heightBlend, float minSlope,
                   float maxSlope, float slopeBlend, float strength, float noise, float noiseSize,
                   std::uint32_t seed) {
                    new (self) Rule{validLayer(layer), minHeight, maxHeight, heightBlend, minSlope, maxSlope,
                                    slopeBlend,        strength,  noise,     noiseSize,   seed};
                },
                nb::arg("layer"), nb::arg("min_height") = Rule{}.minHeight,
                nb::arg("max_height") = Rule{}.maxHeight, nb::arg("height_blend") = Rule{}.heightBlend,
                nb::arg("min_slope") = Rule{}.minSlope, nb::arg("max_slope") = Rule{}.maxSlope,
                nb::arg("slope_blend") = Rule{}.slopeBlend, nb::arg("strength") = 1.0f,
                nb::arg("noise") = 0.0f, nb::arg("noise_size") = Rule{}.noiseSize, nb::arg("seed") = 0)
            .def_ro("layer", &Rule::layer);

        using T = PyTerrain;
        nb::class_<T>(
            m, "Terrain",
            "Ground as a grid of heights (#525), x to the right and z towards the camera, drawn with "
            "less detail in the distance: Renderer.draw_terrain in on_render. Rigid bodies "
            "(rigid_body) and capsules (move_capsule) stand on it, and all of them follow "
            "the edits. Everything but the drawing works in headless apps too.")
            .def(
                "__init__",
                [](T* self, int samplesX, int samplesZ, float spacing, const glm::vec3& origin,
                   mge::Application* app) {
                    if (samplesX < 2 || samplesZ < 2 || samplesX > 16385 || samplesZ > 16385 ||
                        !(spacing > 0.0f))
                        throw nb::value_error(
                            "Terrain: 2 to 16385 samples in each direction and a spacing over 0");
                    new (self) T(mge::Heightfield({samplesX, samplesZ}, spacing, origin), app);
                },
                nb::arg("samples_x"), nb::arg("samples_z"), nb::arg("spacing") = 1.0f,
                nb::arg("origin") = glm::vec3(0.0f), nb::arg("app") = nb::none(),
                "Flat. 2049 x 2049 samples with a spacing of 1 are 4 square kilometres; origin is where the "
                "first one is.")
            .def_static(
                "from_png",
                [](const std::string& path, float minHeight, float maxHeight, float spacing,
                   const glm::vec3& origin, mge::Application* app) {
                    const auto bytes = mge::readAssetFile(path);
                    std::string error = "can't read the file";
                    const auto image =
                        bytes ? mge::decodePng(bytes->data(), bytes->size(), &error) : std::nullopt;
                    if (!image) throw EngineError(path + ": " + error);
                    if (image->width() < 2 || image->height() < 2 || !(spacing > 0.0f))
                        throw nb::value_error("Terrain.from_png: at least 2 x 2 and a spacing over 0");
                    return std::make_unique<T>(
                        mge::Heightfield::fromImage(*image, minHeight, maxHeight, spacing, origin), app);
                },
                nb::arg("path"), nb::arg("min_height"), nb::arg("max_height"), nb::arg("spacing") = 1.0f,
                nb::arg("origin") = glm::vec3(0.0f), nb::arg("app") = nb::none(),
                "From the brightness of a PNG, its top row at the lowest z: black is min_height, white "
                "max_height.")
            .def_prop_ro(
                "size", [](const T& t) { return std::pair{t.field()->size().x, t.field()->size().y}; },
                "Samples along x and z.")
            .def_prop_ro("spacing", [](const T& t) { return t.field()->spacing(); })
            .def_prop_rw(
                "origin", [](const T& t) { return t.field()->origin(); },
                [](T& t, const glm::vec3& origin) {
                    t.field()->setOrigin(origin);
                    if (t.splat()) t.makeSplat().setOrigin({origin.x, origin.z});
                },
                "Where the first sample is. Moves everything on it but the bodies made of it: move their "
                "Transform.")
            .def(
                "heights",
                [](const T& t) {
                    const std::vector<float>& h = t.field()->heights();
                    return nb::bytes(reinterpret_cast<const char*>(h.data()), h.size() * sizeof(float));
                },
                "Over the origin, row after row, as 32-bit floats: numpy.frombuffer(t.heights(), 'f4').")
            .def(
                "set_heights",
                [](T& t, nb::handle data) {
                    if (!t.field()->assign(floatsOf(data)))
                        throw nb::value_error("Terrain.set_heights: one number for each sample expected");
                },
                nb::arg("heights"), "A NumPy array of floats, or any sequence of numbers.")
            .def("add_noise", &addNoise, nb::arg("seed") = 0, nb::arg("height") = 20.0f,
                 nb::arg("size") = 200.0f, nb::arg("octaves") = 5, nb::arg("bend") = 0.0f,
                 nb::arg("ridged") = false, nb::arg("sharpness") = 2.0f,
                 "Adds hills to the heights that there are: from -height to height, or ranges of mountains "
                 "from 0 to height with ridged. size: of the largest; bend: how far, in metres, everything "
                 "is pushed around, for less regular shapes.")
            .def(
                "raise_ground",
                [](T& t, float x, float z, float radius, float amount) {
                    t.field()->raise({x, z}, radius, amount);
                },
                nb::arg("x"), nb::arg("z"), nb::arg("radius"), nb::arg("amount"),
                "A round brush, strongest in the middle; a negative amount digs. After an edit, wake the "
                "bodies that lie there.")
            .def(
                "flatten",
                [](T& t, float x, float z, float radius, float height, float strength) {
                    t.field()->flatten({x, z}, radius, height, strength);
                },
                nb::arg("x"), nb::arg("z"), nb::arg("radius"), nb::arg("height"), nb::arg("strength") = 1.0f,
                "Towards a height in the world.")
            .def(
                "smooth",
                [](T& t, float x, float z, float radius, float strength) {
                    t.field()->smooth({x, z}, radius, strength);
                },
                nb::arg("x"), nb::arg("z"), nb::arg("radius"), nb::arg("strength") = 0.5f)
            .def(
                "smooth_all", [](T& t, int times) { t.field()->smooth(times); }, nb::arg("times") = 1)
            .def(
                "height_at", [](const T& t, float x, float z) { return t.field()->height(x, z); },
                nb::arg("x"), nb::arg("z"), "In the world; beyond the border as at the border.")
            .def(
                "normal_at", [](const T& t, float x, float z) { return t.field()->normal(x, z); },
                nb::arg("x"), nb::arg("z"))
            .def("raycast", &raycast, nb::arg("origin"), nb::arg("direction"), nb::arg("max_distance"),
                 "(point, normal) of the ground that a ray meets, or None.")
            .def(
                "paint",
                [](T& t, float x, float z, float radius, int layer, float strength) {
                    t.makeSplat().paint({x, z}, radius, validLayer(layer), strength);
                },
                nb::arg("x"), nb::arg("z"), nb::arg("radius"), nb::arg("layer"), nb::arg("strength") = 1.0f,
                "One of the 8 layers takes the place of the others, most in the middle.")
            .def(
                "apply_rules",
                [](T& t, const std::vector<Rule>& rules) {
                    t.makeSplat().apply(*t.field(), rules, t.jobs());
                },
                nb::arg("rules"), "Each rule covers what is there with its layer, one after the other.")
            .def(
                "layer_at",
                [](const T& t, float x, float z) { return t.splat() ? t.splat()->strongest(x, z) : 0; },
                nb::arg("x"), nb::arg("z"), "The layer with the most weight, e.g. for the sound of steps.")
            .def("set_layer", &setLayer, nb::arg("index"), nb::arg("albedo") = nb::none(),
                 nb::arg("normal") = nb::none(), nb::arg("metallic_roughness") = nb::none(),
                 nb::arg("color") = glm::vec3(1.0f), nb::arg("tile_size") = 4.0f, nb::arg("roughness") = 1.0f,
                 nb::arg("metallic") = 0.0f, nb::arg("normal_scale") = 1.0f, nb::arg("triplanar") = false,
                 "What a layer looks like: the textures are copied. tile_size: in the world, for one copy "
                 "of the picture; triplanar: also seen from the sides, for cliffs.")
            .def(
                "set_look",
                [](T& t, float detail, std::uint32_t textureSize, bool pbr, bool receivesDecals,
                   float variation, float variationSize) {
                    if (textureSize < 1 || textureSize > 4096)
                        throw nb::value_error("Terrain.set_look: texture_size is 1 to 4096");
                    mge::TerrainSettings s;
                    s.detail = detail;
                    s.textureSize = textureSize;
                    s.shading = pbr ? mge::Shading::Pbr : mge::Shading::Lambert;
                    s.receivesDecals = receivesDecals;
                    s.variation = std::clamp(variation, 0.0f, 1.0f);
                    s.variationSize = std::max(variationSize, 0.01f);
                    t.setSettings(s);
                },
                nb::arg("detail") = 128.0f, nb::arg("texture_size") = 512, nb::arg("pbr") = false,
                nb::arg("receives_decals") = true, nb::arg("variation") = 0.0f,
                nb::arg("variation_size") = 40.0f,
                "detail: up to how many samples from the camera all are drawn (96 or more). texture_size: of "
                "a layer, only before the first set_layer. variation (0 to 1): brighter and darker patches, "
                "so that one doesn't see the pictures repeat.")
            .def(
                "move_capsule",
                [](const T& t, const glm::vec3& feet, float radius, float height, const glm::vec3& delta,
                   float maxSlope, bool wasGrounded) {
                    if (!(radius > 0.0f)) throw nb::value_error("Terrain.move_capsule: a radius over 0");
                    mge::CapsuleMoveOptions options;
                    options.maxSlopeAngle = maxSlope;
                    options.wasGrounded = wasGrounded;
                    options.allowGroundSnap = delta.y <= 0.0f; // Not in a jump
                    return mge::moveCapsule({feet, radius, std::max(height, 2.0f * radius)}, delta,
                                            *t.collider(), options);
                },
                nb::arg("feet"), nb::arg("radius"), nb::arg("height"), nb::arg("delta"),
                nb::arg("max_slope") = 45.0f, nb::arg("was_grounded") = false,
                "Moves an upright capsule, such as a character, along the ground. was_grounded: after the "
                "last step, so that it stays on the ground downhill. Gravity is part of delta.")
            .def(
                "rigid_body", [](const T& t) { return mge::RigidBody::staticMesh(t.collider()); },
                "A RigidBody of the ground, for an entity with a Transform at 0, 0, 0.");
    }

} // namespace mge::python
