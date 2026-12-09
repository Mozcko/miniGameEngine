#include <doctest/doctest.h>
#include <mge/core/Camera2D.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>

using namespace mge;

namespace {
    Camera2D makeCamera() {
        Camera2D cam;
        cam.viewport = {800.0f, 600.0f};
        cam.position = {100.0f, 50.0f};
        return cam;
    }
}

TEST_CASE("Camera2D: the view centre maps to the screen centre; round trip with zoom and rotation") {
    Camera2D cam = makeCamera();
    CHECK(cam.worldToScreen(cam.position).x == doctest::Approx(400.0f));
    CHECK(cam.worldToScreen(cam.position).y == doctest::Approx(300.0f));

    cam.zoom = 2.5f;
    cam.rotation = 0.7f;
    for (const glm::vec2 p : {glm::vec2(0.0f), glm::vec2(130.0f, -20.0f), glm::vec2(-55.5f, 300.25f)}) {
        const glm::vec2 back = cam.screenToWorld(cam.worldToScreen(p));
        CHECK(back.x == doctest::Approx(p.x).epsilon(1e-4));
        CHECK(back.y == doctest::Approx(p.y).epsilon(1e-4));
    }
}

TEST_CASE("Camera2D: zoom scales distances; visible bounds match the viewport") {
    Camera2D cam = makeCamera();
    cam.zoom = 2.0f;
    const glm::vec2 a = cam.worldToScreen({100.0f, 50.0f});
    const glm::vec2 b = cam.worldToScreen({110.0f, 50.0f});
    CHECK(b.x - a.x == doctest::Approx(20.0f)); // 10 world units = 20 pixels at zoom 2
    const Rect2 view = cam.visibleBounds();
    CHECK(view.size().x == doctest::Approx(400.0f)); // 800 px / 2
    CHECK(view.size().y == doctest::Approx(300.0f));
    CHECK(view.center().x == doctest::Approx(100.0f));
}

TEST_CASE("Camera2D: a target inside the deadzone does not move the camera; outside it is followed") {
    Camera2D cam = makeCamera();
    cam.deadzoneHalfSize = {40.0f, 30.0f};
    cam.followHalfLife = 0.0f; // Snap, to check the deadzone edges exactly
    cam.follow({130.0f, 70.0f}, 1.0f / 60.0f);
    CHECK(cam.position == glm::vec2(100.0f, 50.0f));
    cam.follow({200.0f, 50.0f}, 1.0f / 60.0f);
    CHECK(cam.position.x == doctest::Approx(160.0f)); // Target sits on the deadzone's right edge
    CHECK(cam.position.y == doctest::Approx(50.0f));
}

TEST_CASE("Camera2D: follow smoothing is frame-rate independent") {
    const auto run = [](float fps) {
        Camera2D cam = makeCamera();
        cam.followHalfLife = 0.2f;
        const int frames = static_cast<int>(fps); // 1 second
        for (int i = 0; i < frames; ++i) cam.follow({500.0f, 50.0f}, 1.0f / fps);
        return cam.position.x;
    };
    CHECK(run(30.0f) == doctest::Approx(run(144.0f)).epsilon(1e-3));
}

TEST_CASE("Camera2D: never shows outside the bounds, and centres a small level") {
    Camera2D cam = makeCamera(); // View: 800 x 600 world units at zoom 1
    cam.clampToBounds = true;
    cam.bounds = {{0.0f, 0.0f}, {2000.0f, 1000.0f}};
    cam.followHalfLife = 0.0f;
    cam.follow({-500.0f, -500.0f}, 1.0f / 60.0f);
    CHECK(cam.visibleBounds().min.x >= -1e-3f);
    CHECK(cam.visibleBounds().min.y >= -1e-3f);
    cam.follow({5000.0f, 5000.0f}, 1.0f / 60.0f);
    CHECK(cam.visibleBounds().max.x <= 2000.0f + 1e-3f);
    CHECK(cam.visibleBounds().max.y <= 1000.0f + 1e-3f);

    cam.bounds = {{0.0f, 0.0f}, {300.0f, 200.0f}}; // Smaller than the view
    cam.applyBounds();
    CHECK(cam.position.x == doctest::Approx(150.0f));
    CHECK(cam.position.y == doctest::Approx(100.0f));
}

TEST_CASE("Camera2D: shake is smooth, deterministic per seed and returns to 0") {
    Camera2D a = makeCamera();
    Camera2D b = makeCamera();
    a.shake(8.0f, 0.5f, 42u);
    b.shake(8.0f, 0.5f, 42u);
    float maxOffset = 0.0f;
    for (int i = 0; i < 30; ++i) {
        a.update(1.0f / 60.0f);
        b.update(1.0f / 60.0f);
        CHECK(a.shakeOffset() == b.shakeOffset()); // Same seed, same shake
        CHECK(glm::length(a.shakeOffset()) <= 8.0f * std::sqrt(2.0f));
        maxOffset = std::max(maxOffset, glm::length(a.shakeOffset()));
    }
    CHECK(maxOffset > 0.5f);

    // Smooth, not white noise: at 1000 updates per second consecutive offsets stay close
    Camera2D fine = makeCamera();
    fine.shake(8.0f, 0.5f, 42u);
    glm::vec2 last(0.0f);
    for (int i = 0; i < 100; ++i) {
        fine.update(0.001f);
        if (i > 0) CHECK(glm::length(fine.shakeOffset() - last) < 1.0f);
        last = fine.shakeOffset();
    }
    for (int i = 0; i < 10; ++i) a.update(1.0f / 60.0f);
    CHECK_FALSE(a.shaking());
    CHECK(a.shakeOffset() == glm::vec2(0.0f));

    Camera2D c = makeCamera();
    c.shake(8.0f, 0.5f, 7u);
    c.update(1.0f / 60.0f);
    a.shake(8.0f, 0.5f, 42u);
    a.update(1.0f / 60.0f);
    CHECK(c.shakeOffset() != a.shakeOffset()); // Different seed, different shake
}

TEST_CASE("Camera2D: pixelPerfect snaps the view to whole screen pixels") {
    Camera2D cam = makeCamera();
    cam.zoom = 3.0f;
    cam.position = {10.123f, 20.456f};
    cam.pixelPerfect = true;
    const glm::vec2 s = cam.worldToScreen({0.0f, 0.0f});
    CHECK(s.x == doctest::Approx(std::round(s.x)).epsilon(1e-4));
    CHECK(s.y == doctest::Approx(std::round(s.y)).epsilon(1e-4));
}
