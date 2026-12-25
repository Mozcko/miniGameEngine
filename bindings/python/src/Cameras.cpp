// Camera rigs for Python (#383): ThirdPersonCamera, ChaseCamera and Camera2D, mirroring the C API's camera
// functions.
#include "App.h"

#include <mge/core/Camera2D.h>
#include <mge/core/ChaseCamera.h>
#include <mge/core/ThirdPersonCamera.h>
#include <mge/core/ecs/Transform.h>

#include <glm/gtc/matrix_transform.hpp>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        template <typename Rig> glm::mat4 viewOf(const Rig& rig) {
            mge::Transform transform;
            rig.apply(transform);
            return glm::inverse(glm::translate(glm::mat4(1.0f), transform.position) *
                                glm::mat4_cast(transform.rotation));
        }

        float aspectOf(const PyApplication& app) {
            const glm::vec2 viewport(app.viewport());
            return viewport.y > 0.0f ? viewport.x / viewport.y : 16.0f / 9.0f;
        }

        // Writes the entity's Transform, if there's one to write
        template <typename Rig>
        void applyTo(const Rig& rig, PyApplication& app, const std::optional<PyEntity>& entity) {
            if (!entity || entity->isNull()) return;
            mge::Registry& registry = app.world().registry();
            const mge::Entity e = entity->toEngine();
            if (!registry.valid(e)) return;
            if (!registry.has<mge::Transform>(e)) registry.add<mge::Transform>(e);
            rig.apply(registry.get<mge::Transform>(e));
        }

        void applyThirdPerson(const mge::ThirdPersonCamera& camera, mge::Application& baseApp,
                              std::optional<PyEntity> entity) {
            auto& app = static_cast<PyApplication&>(baseApp);
            app.scene().setView(viewOf(camera));
            if (app.scene().projection() == glm::mat4(1.0f)) {
                // No projection yet: a 60° perspective matching the window
                app.scene().setProjection(
                    glm::perspectiveRH_ZO(glm::radians(60.0f), aspectOf(app), 0.1f, 500.0f));
            }
            applyTo(camera, app, entity);
        }

        void applyChase(const mge::ChaseCamera& camera, mge::Application& baseApp,
                        std::optional<PyEntity> entity) {
            auto& app = static_cast<PyApplication&>(baseApp);
            app.scene().setView(viewOf(camera));
            app.scene().setProjection(
                glm::perspectiveRH_ZO(glm::radians(camera.fov()), aspectOf(app), 0.1f, 1000.0f));
            applyTo(camera, app, entity);
        }

        void initChaseCamera(nb::module_& m) {
            using Config = mge::ChaseCameraConfig;
            using Camera = mge::ChaseCamera;
            nb::class_<Config>(m, "ChaseConfig")
                .def(nb::init<>())
                .def_rw("distance", &Config::distance, "Behind the target.")
                .def_rw("height", &Config::height, "Over it.")
                .def_rw("look_height", &Config::lookHeight, "Of the point it looks at, over the target.")
                .def_rw("look_ahead", &Config::lookAhead, "And how far in front of it.")
                .def_rw("turn_smoothing", &Config::turnSmoothing, "1/s; <= 0 snaps.")
                .def_rw("height_smoothing", &Config::heightSmoothing, "1/s: less = bumps are seen less.")
                .def_rw("follow_velocity", &Config::followVelocity,
                        "0 = looks where the target points, 1 = where it goes.")
                .def_rw("slope", &Config::slope, "How much it goes along with hills, 0..1.")
                .def_rw("fov", &Config::fov, "Degrees, vertical.")
                .def_rw("fast_fov", &Config::fastFov, "At fast_speed.")
                .def_rw("fast_distance", &Config::fastDistance, "Farther at fast_speed.")
                .def_rw("fast_speed", &Config::fastSpeed, "m/s.")
                .def_rw("speed_smoothing", &Config::speedSmoothing);

            nb::class_<Camera>(m, "ChaseCamera")
                .def(nb::init<const Config&>(), nb::arg("config") = Config{},
                     "Follows a vehicle from behind: it turns after it with some delay, and sees farther the "
                     "faster it goes.")
                .def("update", &Camera::update, nb::arg("dt"), nb::arg("position"), nb::arg("rotation"),
                     nb::arg("velocity"), "Follows a target that points to its local -z; dt <= 0 freezes it.")
                .def("snap", &Camera::snap, nb::arg("position"), nb::arg("rotation"),
                     "Behind the target at once.")
                .def_prop_rw("look_back", &Camera::lookBack, &Camera::setLookBack,
                             "Looks at the target from the front, to see what comes behind.")
                .def_prop_ro("position", [](const Camera& c) { return c.position(); })
                .def_prop_ro("look_direction", [](const Camera& c) { return c.lookDirection(); })
                .def_prop_ro("fov", &Camera::fov, "Degrees, vertical.")
                .def("view", &viewOf<Camera>, "The view matrix.")
                .def("apply", &applyChase, nb::arg("app"), nb::arg("entity") = nb::none(),
                     "Sets the app's view matrix and a perspective with its field of view; optionally "
                     "writes an entity's Transform.")
                .def_prop_rw(
                    "config", [](Camera& c) { return c.config(); },
                    [](Camera& c, const Config& config) { c.config() = config; });
        }
    } // namespace

    void initCameras(nb::module_& m) {
        using Config = mge::ThirdPersonCameraConfig;
        nb::class_<Config>(m, "ThirdPersonConfig")
            .def(nb::init<>())
            .def_rw("pivot_offset", &Config::pivotOffset)
            .def_rw("shoulder_offset", &Config::shoulderOffset)
            .def_rw("distance", &Config::distance)
            .def_rw("min_distance", &Config::minDistance)
            .def_rw("max_distance", &Config::maxDistance)
            .def_rw("min_pitch", &Config::minPitch)
            .def_rw("max_pitch", &Config::maxPitch)
            .def_rw("sensitivity", &Config::sensitivity)
            .def_rw("zoom_speed", &Config::zoomSpeed)
            .def_rw("invert_y", &Config::invertY)
            .def_rw("follow_smoothing", &Config::followSmoothing)
            .def_rw("rotation_smoothing", &Config::rotationSmoothing)
            .def_rw("zoom_smoothing", &Config::zoomSmoothing);

        nb::class_<mge::ThirdPersonCamera>(m, "ThirdPersonCamera")
            .def(nb::init<const Config&, float, float>(), nb::arg("config") = Config{},
                 nb::arg("yaw_degrees") = -90.0f, nb::arg("pitch_degrees") = -15.0f,
                 "Orbit camera following a target; yaw -90 looks towards -Z.")
            .def(
                "update",
                [](mge::ThirdPersonCamera& c, float dt, const glm::vec3& target, float lookX, float lookY,
                   float zoom) { c.update(dt, target, mge::ThirdPersonCameraInput{lookX, lookY, zoom}); },
                nb::arg("dt"), nb::arg("target"), nb::arg("look_x") = 0.0f, nb::arg("look_y") = 0.0f,
                nb::arg("zoom") = 0.0f,
                "Follows target with look deltas (e.g. mouse pixels) and zoom (+ in); dt <= 0 freezes it.")
            .def("snap", &mge::ThirdPersonCamera::snap, nb::arg("target"))
            .def_prop_ro("position", [](const mge::ThirdPersonCamera& c) { return c.position(); })
            .def_prop_ro("look_direction", [](const mge::ThirdPersonCamera& c) { return c.lookDirection(); })
            .def_prop_ro("yaw", &mge::ThirdPersonCamera::yaw)
            .def_prop_ro("pitch", &mge::ThirdPersonCamera::pitch)
            .def("flat_forward", &mge::ThirdPersonCamera::flatForward,
                 "Horizontal forward on XZ (move the character relative to the view).")
            .def("right", &mge::ThirdPersonCamera::right)
            .def("view", &viewOf<mge::ThirdPersonCamera>, "The view matrix.")
            .def("apply", &applyThirdPerson, nb::arg("app"), nb::arg("entity") = nb::none(),
                 "Sets the app's view matrix (and a 60° projection if none was set); optionally writes an "
                 "entity's Transform.")
            .def(
                "set_angles",
                [](mge::ThirdPersonCamera& c, float yaw, float pitch) { c.setAngles(yaw, pitch); },
                nb::arg("yaw_degrees"), nb::arg("pitch_degrees"))
            .def(
                "set_distance", [](mge::ThirdPersonCamera& c, float d) { c.setDistance(d); },
                nb::arg("distance"))
            .def_prop_rw(
                "config", [](mge::ThirdPersonCamera& c) { return c.config(); },
                [](mge::ThirdPersonCamera& c, const Config& config) { c.config() = config; });

        initChaseCamera(m);

        nb::class_<mge::Camera2D>(m, "Camera2D")
            .def(
                "__init__",
                [](mge::Camera2D* self, float width, float height) {
                    new (self) mge::Camera2D();
                    if (width > 0.0f && height > 0.0f) self->viewport = glm::vec2(width, height);
                },
                nb::arg("viewport_width") = 1280.0f, nb::arg("viewport_height") = 720.0f,
                "2D camera in world units: position = view centre, zoom = screen pixels per unit, y down.")
            .def_rw("position", &mge::Camera2D::position)
            .def_rw("zoom", &mge::Camera2D::zoom)
            .def_rw("rotation", &mge::Camera2D::rotation)
            .def_rw("viewport", &mge::Camera2D::viewport)
            .def_rw("deadzone_half_size", &mge::Camera2D::deadzoneHalfSize)
            .def_rw("follow_half_life", &mge::Camera2D::followHalfLife)
            .def_rw("pixel_perfect", &mge::Camera2D::pixelPerfect)
            .def(
                "set_viewport",
                [](mge::Camera2D& c, float w, float h) {
                    if (w > 0.0f && h > 0.0f) c.viewport = glm::vec2(w, h);
                },
                nb::arg("width"), nb::arg("height"))
            .def(
                "set_follow",
                [](mge::Camera2D& c, float halfWidth, float halfHeight, float halfLife) {
                    c.deadzoneHalfSize = glm::max(glm::vec2(halfWidth, halfHeight), glm::vec2(0.0f));
                    c.followHalfLife = std::max(halfLife, 0.0f);
                },
                nb::arg("deadzone_half_width"), nb::arg("deadzone_half_height"), nb::arg("half_life"),
                "follow() moves only when the target leaves the deadzone, then catches up (0 = snap).")
            .def(
                "set_bounds",
                [](mge::Camera2D& c, bool enabled, float minX, float minY, float maxX, float maxY) {
                    c.clampToBounds = enabled;
                    c.bounds.min = glm::vec2(minX, minY);
                    c.bounds.max = glm::vec2(maxX, maxY);
                },
                nb::arg("enabled"), nb::arg("min_x") = 0.0f, nb::arg("min_y") = 0.0f, nb::arg("max_x") = 0.0f,
                nb::arg("max_y") = 0.0f)
            .def("follow", &mge::Camera2D::follow, nb::arg("target"), nb::arg("dt"))
            .def("shake", &mge::Camera2D::shake, nb::arg("intensity"), nb::arg("duration"),
                 nb::arg("seed") = 1u)
            .def("update", &mge::Camera2D::update, nb::arg("dt"), "Advances the shake.")
            .def_prop_ro("shaking", &mge::Camera2D::shaking)
            .def("world_to_screen", &mge::Camera2D::worldToScreen, nb::arg("point"))
            .def("screen_to_world", &mge::Camera2D::screenToWorld, nb::arg("point"));
    }

} // namespace mge::python
