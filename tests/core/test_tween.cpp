#include <doctest/doctest.h>
#include <mge/core/Application.h>
#include <mge/core/Clock.h>
#include <mge/core/Tween.h>

#include <glm/glm.hpp>

#include <memory>
#include <vector>

using namespace mge;

TEST_CASE("Tween: linear and eased values, exact end and completion callback") {
    int completed = 0;
    Tween<float> tween(10.0f, 20.0f, 1.0f);
    tween.onComplete([&] { completed++; });
    CHECK(tween.value() == 10.0f);
    CHECK(tween.update(0.25f));
    CHECK(tween.value() == doctest::Approx(12.5f));
    CHECK(tween.update(0.5f));
    CHECK(tween.value() == doctest::Approx(17.5f));
    CHECK_FALSE(tween.update(0.5f)); // Overshoot: ends exactly on `to`
    CHECK(tween.value() == 20.0f);
    CHECK(tween.finished());
    CHECK(completed == 1);
    CHECK_FALSE(tween.update(1.0f));
    CHECK(completed == 1);

    Tween<float> eased(0.0f, 1.0f, 2.0f, ease::Ease::InQuad);
    eased.update(1.0f);
    CHECK(eased.value() == doctest::Approx(ease::inQuad(0.5f)));
}

TEST_CASE("Tween: delay holds the start value") {
    Tween<float> tween(1.0f, 2.0f, 1.0f);
    tween.setDelay(0.5f);
    tween.update(0.4f);
    CHECK(tween.value() == 1.0f);
    tween.update(0.6f);
    CHECK(tween.value() == doctest::Approx(1.5f));
}

TEST_CASE("Tween: loops restart or yoyo, and a large dt skips whole plays") {
    Tween<float> restart(0.0f, 1.0f, 1.0f);
    restart.setLoops(3);
    restart.update(1.25f);
    CHECK(restart.value() == doctest::Approx(0.25f));
    CHECK_FALSE(restart.update(5.0f));
    CHECK(restart.value() == 1.0f);

    Tween<float> yoyo(0.0f, 1.0f, 1.0f);
    yoyo.setLoops(2, TweenLoop::Yoyo);
    yoyo.update(1.25f);
    CHECK(yoyo.value() == doctest::Approx(0.75f)); // Second play goes back
    CHECK_FALSE(yoyo.update(1.0f));
    CHECK(yoyo.value() == 0.0f); // Even number of yoyo plays ends where it started

    Tween<float> forever(0.0f, 1.0f, 0.5f);
    forever.setLoops(-1, TweenLoop::Yoyo);
    for (int i = 0; i < 1000; i++) CHECK(forever.update(0.0173f));
    CHECK(forever.value() >= 0.0f);
    CHECK(forever.value() <= 1.0f);
}

TEST_CASE("Tween: vectors and colours, zero duration and restart") {
    Tween<glm::vec2> move({0.0f, 0.0f}, {10.0f, -4.0f}, 2.0f);
    move.update(1.0f);
    CHECK(move.value().x == doctest::Approx(5.0f));
    CHECK(move.value().y == doctest::Approx(-2.0f));

    Tween<glm::vec4> colour(glm::vec4(0.0f), glm::vec4(1.0f), 0.0f);
    CHECK_FALSE(colour.update(0.0f));
    CHECK(colour.value() == glm::vec4(1.0f));
    colour.restart();
    CHECK_FALSE(colour.finished());
    CHECK(colour.value() == glm::vec4(0.0f));
}

TEST_CASE("Tweens: apply callbacks, scaled vs unscaled channels, cancel") {
    Tweens tweens;
    float gameplay = 0.0f;
    float ui = 0.0f;
    tweens.play(Tween<float>(0.0f, 1.0f, 1.0f), [&](const float& v) { gameplay = v; });
    const TweenId uiId =
        tweens.play(Tween<float>(0.0f, 1.0f, 1.0f), [&](const float& v) { ui = v; }, TimeChannel::Unscaled);
    CHECK(tweens.count() == 2);

    tweens.update(0.0f, 0.5f); // Paused gameplay, UI keeps animating
    CHECK(gameplay == 0.0f);
    CHECK(ui == doctest::Approx(0.5f));

    CHECK(tweens.cancel(uiId));
    CHECK_FALSE(tweens.isActive(uiId));
    tweens.update(1.0f, 1.0f);
    CHECK(ui == doctest::Approx(0.5f));
    CHECK(gameplay == 1.0f);
    CHECK(tweens.count() == 0); // Finished ones are removed
}

TEST_CASE("Tweens: callbacks may start and cancel tweens") {
    Tweens tweens;
    std::vector<int> order;
    TweenId second = kInvalidTween;
    Tween<float> first(0.0f, 1.0f, 0.5f);
    first.onComplete([&] {
        order.push_back(1);
        // Chained tween: starts on the next update
        tweens.play(Tween<float>(0.0f, 1.0f, 0.5f).onComplete([&] { order.push_back(3); }));
        tweens.cancel(second);
    });
    tweens.play(std::move(first));
    second = tweens.play(Tween<float>(0.0f, 1.0f, 0.5f).onComplete([&] { order.push_back(2); }));
    tweens.update(0.5f, 0.5f);
    CHECK(order == std::vector<int>{1}); // `second` was cancelled before its turn
    CHECK(tweens.count() == 1);
    tweens.update(0.5f, 0.5f);
    CHECK(order == std::vector<int>{1, 3});
}

TEST_CASE("HitStop: freezes for real time, overlapping stops keep the longest and strongest") {
    HitStop stop;
    CHECK(stop.update(0.016f) == 1.0f);
    stop.trigger(0.05f, 0.2f);
    CHECK(stop.update(0.02f) == doctest::Approx(0.2f));
    stop.trigger(0.01f, 0.0f); // Shorter but stronger
    CHECK(stop.update(0.02f) == 0.0f);
    CHECK(stop.active());
    CHECK(stop.update(0.02f) == 0.0f);
    CHECK_FALSE(stop.active());
    CHECK(stop.update(0.02f, 0.5f) == 0.5f);
}

namespace {
    struct Ping {
        int value = 0;
    };

    class TweenApp : public Application {
    public:
        TweenApp() : Application(makeConfig()) { setClock(std::make_unique<ManualClock>(0.1)); }
        float value = 0.0f;
        int pings = 0;
        int pingsSeenInUpdate = 0;

    protected:
        bool onInit() override {
            tweens().play(Tween<float>(0.0f, 1.0f, 1.0f), [this](const float& v) { value = v; });
            events().subscribe<Ping>([this](const Ping& ping) { pings += ping.value; });
            return true;
        }
        void onUpdate(float) override {
            pingsSeenInUpdate = pings; // Events emitted last frame were delivered before this frame's render
            events().emit(Ping{1});
        }

    private:
        static ApplicationConfig makeConfig() {
            ApplicationConfig config;
            config.headless = true;
            config.maxFrames = 5;
            return config;
        }
    };
}

TEST_CASE("Application drives tweens before onUpdate and dispatches events after it") {
    TweenApp app;
    CHECK(app.run() == 0);
    CHECK(app.value > 0.0f);
    CHECK(app.value <= 1.0f);
    CHECK(app.pings == 5);
    CHECK(app.pingsSeenInUpdate == 4);
}
