// Several cameras in one frame (#528): parts of the screen, windows and mirrors
#include <doctest/doctest.h>

#include <mge/core/View.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/math/ShadowCascades.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <limits>
#include <vector>

using namespace mge;

namespace {
    glm::vec3 toNdc(const CameraMatrices& camera, const glm::vec3& p) {
        const glm::vec4 clip = camera.viewProjection * glm::vec4(p, 1.0f);
        return glm::vec3(clip) / clip.w;
    }

    void checkNear(const glm::vec3& a, const glm::vec3& b) {
        CAPTURE(a.x);
        CAPTURE(a.y);
        CAPTURE(a.z);
        CHECK(glm::distance(a, b) < 1e-4f);
    }
} // namespace

TEST_CASE("View: split screen covers every pixel once, whatever the size (#528)") {
    for (const SplitLayout layout : {SplitLayout::Columns, SplitLayout::Rows}) {
        for (int count = 1; count <= 9; count++) {
            const glm::uvec2 size(101, 67);
            std::vector<int> covered(std::size_t(size.x) * size.y);
            for (int i = 0; i < count; i++) {
                const PixelRect r = pixelRect(splitScreen(count, i, layout), size);
                CHECK(r.width >= 20);
                CHECK(r.height >= 20);
                for (std::uint32_t y = r.y; y < r.y + r.height; y++)
                    for (std::uint32_t x = r.x; x < r.x + r.width; x++) covered[y * size.x + x]++;
            }
            CAPTURE(count);
            bool once = true;
            for (const int times : covered) once = once && times == 1;
            CHECK(once);
        }
    }
}

TEST_CASE("View: split screen layouts (#528)") {
    const auto at = [](int count, int index, SplitLayout layout) {
        const PixelRect r = pixelRect(splitScreen(count, index, layout), {120, 80});
        return glm::ivec4(r.x, r.y, r.width, r.height);
    };
    CHECK(at(1, 0, SplitLayout::Columns) == glm::ivec4(0, 0, 120, 80));
    CHECK(at(2, 1, SplitLayout::Columns) == glm::ivec4(60, 0, 60, 80));
    CHECK(at(2, 1, SplitLayout::Rows) == glm::ivec4(0, 40, 120, 40));
    CHECK(at(3, 1, SplitLayout::Columns) == glm::ivec4(60, 0, 60, 40));
    CHECK(at(3, 2, SplitLayout::Columns) == glm::ivec4(0, 40, 120, 40)); // Stretched
    CHECK(at(3, 2, SplitLayout::Rows) == glm::ivec4(60, 0, 60, 80));
    CHECK(at(4, 3, SplitLayout::Columns) == glm::ivec4(60, 40, 60, 40));
    CHECK(at(5, 4, SplitLayout::Columns) == glm::ivec4(60, 40, 60, 40));
    // Out of range
    CHECK(at(2, 2, SplitLayout::Columns) == glm::ivec4(0, 0, 120, 80));
    CHECK(at(2, -1, SplitLayout::Columns) == glm::ivec4(0, 0, 120, 80));
}

TEST_CASE("View: pixelRect stays inside of the image and is never empty (#528)") {
    const auto at = [](const ViewRect& rect) {
        const PixelRect r = pixelRect(rect, {100, 50});
        return glm::ivec4(r.x, r.y, r.width, r.height);
    };
    CHECK(at({0.25f, 0.5f, 0.5f, 0.25f}) == glm::ivec4(25, 25, 50, 13));
    CHECK(at({-1.0f, 0.5f, 5.0f, 5.0f}) == glm::ivec4(0, 25, 100, 25));
    CHECK(at({2.0f, 2.0f, 1.0f, 1.0f}) == glm::ivec4(99, 49, 1, 1));
    CHECK(at({0.5f, 0.5f, 0.0f, -1.0f}) == glm::ivec4(50, 25, 1, 1));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(at({nan, 0.0f, 1.0f, nan}) == glm::ivec4(0, 0, 100, 50));
    CHECK(pixelRect({}, {0, 0}).size() == glm::uvec2(0));
}

TEST_CASE("View: the camera of an entity gets the aspect of its part of the screen (#528)") {
    Registry registry;
    const Entity entity = registry.create();
    CHECK_FALSE(viewCamera(registry, entity, {100, 100}));
    Camera camera;
    camera.aspect = 3.0f;
    registry.add<Camera>(entity, camera);
    CHECK_FALSE(viewCamera(registry, entity, {100, 100})); // Nowhere
    Transform transform;
    transform.position = {1.0f, 2.0f, 3.0f};
    registry.add<Transform>(entity, transform);

    const std::optional<CameraMatrices> half = viewCamera(registry, entity, {50, 100});
    REQUIRE(half);
    checkNear(half->position, {1.0f, 2.0f, 3.0f});
    CHECK(half->projection[1][1] / half->projection[0][0] == doctest::Approx(0.5f));
    CHECK(registry.get<Camera>(entity).aspect == 3.0f); // The component stays as it is
    registry.get<Camera>(entity).autoAspect = false;
    const std::optional<CameraMatrices> fixed = viewCamera(registry, entity, {50, 100});
    REQUIRE(fixed);
    CHECK(fixed->projection[1][1] / fixed->projection[0][0] == doctest::Approx(3.0f));

    WorldTransform world;
    world.matrix = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 9.0f, 0.0f));
    registry.add<WorldTransform>(entity, world);
    checkNear(viewCamera(registry, entity, {50, 100})->position, {0.0f, 9.0f, 0.0f});
}

TEST_CASE("View: a window's image fits exactly into the window (#528)") {
    ViewWindow window;
    window.center = {2.0f, 1.0f, -3.0f};
    const glm::mat3 turn(glm::rotate(glm::mat4(1.0f), 0.7f, glm::normalize(glm::vec3(1, 2, 3))));
    window.right = turn * glm::vec3(1.5f, 0.0f, 0.0f);
    window.up = turn * glm::vec3(0.0f, 0.8f, 0.0f);
    const glm::vec3 eye = window.center + turn * glm::vec3(0.6f, -1.1f, 2.0f);

    const std::optional<CameraMatrices> camera = windowCamera(eye, window, 50.0f);
    REQUIRE(camera);
    checkNear(camera->position, eye);
    checkNear(glm::vec3(glm::inverse(camera->view)[3]), eye);
    checkNear(toNdc(*camera, window.center), {0.0f, 0.0f, 0.0f});
    checkNear(toNdc(*camera, window.center + window.right), {1.0f, 0.0f, 0.0f});
    checkNear(toNdc(*camera, window.center - window.right + window.up), {-1.0f, 1.0f, 0.0f});
    // What is on the line from the eye through a point of the window is seen at that point
    const glm::vec3 point = window.center + 0.3f * window.right - 0.6f * window.up;
    const glm::vec3 behind = toNdc(*camera, eye + 4.0f * (point - eye));
    CHECK(behind.x == doctest::Approx(0.3f).epsilon(1e-3));
    CHECK(behind.y == doctest::Approx(-0.6f).epsilon(1e-3));
    CHECK(behind.z > 0.0f);
    CHECK(behind.z < 1.0f);
    CHECK(toNdc(*camera, window.center - 50.0f * window.normal()).z == doctest::Approx(1.0f));
    CHECK(camera->frustum.intersects(Aabb{point - glm::vec3(0.1f), point + glm::vec3(0.1f)}));
    const glm::vec3 beside = window.center - 5.0f * window.normal() + 20.0f * window.right;
    CHECK_FALSE(camera->frustum.intersects(Aabb{beside - glm::vec3(0.1f), beside + glm::vec3(0.1f)}));

    CHECK_FALSE(windowCamera(window.center - window.normal(), window)); // From behind
    CHECK_FALSE(windowCamera(window.center, window));                   // In it
    CHECK_FALSE(windowCamera(eye, {window.center, window.right, 2.0f * window.right}));
    CHECK_FALSE(windowCamera(eye, {window.center, window.right, window.right + 1e-6f * window.up}));
}

TEST_CASE("View: a mirror shows a point where its reflection is (#528)") {
    ViewWindow mirror;
    mirror.center = {0.0f, 1.0f, 0.0f};
    mirror.right = {1.0f, 0.0f, 0.0f};
    mirror.up = {0.0f, 1.0f, 0.0f};
    checkNear(mirror.normal(), {0.0f, 0.0f, 1.0f});
    const glm::vec3 eye(0.4f, 1.5f, 3.0f);
    const std::optional<CameraMatrices> camera = mirrorCamera(eye, mirror);
    REQUIRE(camera);
    checkNear(camera->position, {0.4f, 1.5f, -3.0f});

    const glm::vec3 point(-0.8f, 0.3f, 2.0f);
    const glm::vec3 reflection(point.x, point.y, -point.z);
    const glm::vec3 seenAt = eye + (reflection - eye) * (eye.z / (eye.z - reflection.z)); // On the glass
    const glm::vec3 ndc = toNdc(*camera, point);
    CHECK(-ndc.x == doctest::Approx(seenAt.x - mirror.center.x)); // Left and right are swapped
    CHECK(ndc.y == doctest::Approx(seenAt.y - mirror.center.y));
    CHECK(ndc.z > 0.0f);
    CHECK(toNdc(*camera, {0.0f, 1.0f, -0.5f}).z < 0.0f); // Behind the glass: left out

    CHECK_FALSE(mirrorCamera({0.0f, 1.0f, -1.0f}, mirror));
}

TEST_CASE("View: shadow cascades cover what any camera sees (#528)") {
    ShadowSettings settings;
    settings.cascadeCount = 2;
    settings.maxDistance = 30.0f;
    const glm::mat4 view = glm::lookAt(glm::vec3(3, 8, 10), glm::vec3(0), glm::vec3(0, 1, 0));
    const std::vector<CameraMatrices> cameras = {
        viewCamera(view, glm::perspectiveRH_ZO(1.0f, 1.5f, 0.1f, 100.0f)),
        viewCamera(view, glm::orthoRH_ZO(-12.0f, 4.0f, -3.0f, 9.0f, 0.5f, 100.0f)),
        *mirrorCamera({2.0f, 1.0f, 40.0f}, {{0.0f, 2.0f, 0.0f}, {3.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}})};
    for (std::size_t c = 0; c < cameras.size(); c++) {
        CAPTURE(c);
        const CameraMatrices& camera = cameras[c];
        const ShadowCascades cascades = computeShadowCascades(camera, {-0.4f, -1.0f, -0.3f}, settings);
        const float nearPlane = c == 0 ? 0.1f : c == 1 ? 0.5f : 40.0f;
        CHECK(cascades.cascades[0].splitNear == doctest::Approx(nearPlane));
        CHECK(cascades.cascades[1].splitFar == doctest::Approx(nearPlane + 30.0f));
        const glm::mat4 inverse = glm::inverse(camera.viewProjection);
        for (int i = 0; i < cascades.count; i++) {
            const ShadowCascade& cascade = cascades.cascades[std::size_t(i)];
            for (const float distance : {cascade.splitNear, cascade.splitFar}) {
                const glm::vec4 clip = camera.projection * glm::vec4(0.0f, 0.0f, -distance, 1.0f);
                for (const float x : {-1.0f, 1.0f}) {
                    for (const float y : {-1.0f, 1.0f}) {
                        glm::vec4 corner = inverse * glm::vec4(x, y, clip.z / clip.w, 1.0f);
                        corner /= corner.w;
                        const glm::vec3 inLight(cascade.viewProjection * corner);
                        CHECK(std::abs(inLight.x) < 1.001f);
                        CHECK(std::abs(inLight.y) < 1.001f);
                    }
                }
            }
        }
    }
    // The same as before for the usual camera, but for the near plane
    const ShadowCascades before =
        computeShadowCascades(view, 1.0f, 1.5f, 0.1f, {-0.4f, -1.0f, -0.3f}, settings);
    settings.maxDistance -= 0.1f;
    const ShadowCascades now = computeShadowCascades(cameras[0], {-0.4f, -1.0f, -0.3f}, settings);
    CHECK(now.cascades[1].texelSize == doctest::Approx(before.cascades[1].texelSize));
}
