#include <doctest/doctest.h>

#include <mge/core/Application.h>
#include <mge/core/FrameLimiter.h>

using mge::FrameLimiter;

TEST_CASE("FrameLimiter: unlimited never waits") {
    FrameLimiter limiter;
    CHECK_FALSE(limiter.limited());
    CHECK(limiter.nextFrameAt(1.0) == doctest::Approx(1.0));
    limiter.setMaxFps(-5.0);
    CHECK_FALSE(limiter.limited());
    CHECK(limiter.maxFps() == 0.0);
}

TEST_CASE("FrameLimiter: frames are spaced by the period, on average") {
    FrameLimiter limiter;
    limiter.setMaxFps(100.0); // 10 ms
    CHECK(limiter.limited());
    // First frame: no history, ends now
    CHECK(limiter.nextFrameAt(0.000) == doctest::Approx(0.000));
    // A 3 ms frame waits until 10 ms
    CHECK(limiter.nextFrameAt(0.003) == doctest::Approx(0.010));
    // A frame that overshot its slot slightly (woke at 10.4 ms, worked 4 ms) still aims at 20 ms: no drift
    CHECK(limiter.nextFrameAt(0.0144) == doctest::Approx(0.020));
    // A late frame (35 ms) doesn't wait, and the next ones don't burst to catch up
    CHECK(limiter.nextFrameAt(0.035) == doctest::Approx(0.035));
    CHECK(limiter.nextFrameAt(0.036) == doctest::Approx(0.045));
}

TEST_CASE("FrameLimiter: a new rate starts fresh") {
    FrameLimiter limiter;
    limiter.setMaxFps(30.0);
    limiter.nextFrameAt(0.0);
    limiter.setMaxFps(60.0);
    CHECK(limiter.nextFrameAt(0.5) == doctest::Approx(0.5));
    CHECK(limiter.nextFrameAt(0.501) == doctest::Approx(0.5 + 1.0 / 60.0));
}

TEST_CASE("FrameLimiter: waitUntil reaches the moment") {
    const double target = mge::steadySeconds() + 0.004;
    mge::waitUntil(target);
    CHECK(mge::steadySeconds() >= target);
    mge::waitUntil(target - 1.0); // In the past: returns at once
}

namespace {
    class CappedApp : public mge::Application {
    public:
        using mge::Application::Application;
    };
} // namespace

TEST_CASE("Application: maxFps caps the frame rate") {
    mge::ApplicationConfig config;
    config.headless = true;
    config.maxFrames = 6;
    config.maxFps = 100.0;
    CappedApp app(config);
    CHECK(app.maxFps() == doctest::Approx(100.0));
    const double start = mge::steadySeconds();
    app.run();
    // 6 frames at 100 FPS: the last 5 each wait for their 10 ms slot
    CHECK(mge::steadySeconds() - start >= 0.045);
    app.setMaxFps(0.0);
    CHECK(app.maxFps() == 0.0);
}
