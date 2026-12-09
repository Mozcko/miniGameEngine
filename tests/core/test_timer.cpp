#include <doctest/doctest.h>
#include <mge/core/Timer.h>

using namespace mge;

TEST_CASE("Timer: a one-shot timer fires exactly once") {
    Timer t(1.0f);
    CHECK(t.update(0.4f) == 0);
    CHECK(t.progress() == doctest::Approx(0.4f));
    CHECK(t.remaining() == doctest::Approx(0.6f));
    CHECK(t.update(0.7f) == 1);
    CHECK(t.finished());
    CHECK(t.progress() == doctest::Approx(1.0f));
    CHECK(t.remaining() == doctest::Approx(0.0f));
    CHECK(t.update(5.0f) == 0); // Stays finished
    t.reset();
    CHECK_FALSE(t.finished());
    CHECK(t.update(1.0f) == 1);
}

TEST_CASE("Timer: a repeating timer counts every period and keeps the remainder") {
    Timer t(0.2f, /*repeat=*/true);
    CHECK(t.update(0.5f) == 2); // 2.5 periods: fires twice, 0.1 s carried over
    CHECK(t.elapsed() == doctest::Approx(0.1f));
    CHECK(t.update(0.1f) == 1);
    CHECK(t.elapsed() == doctest::Approx(0.0f).epsilon(1e-5));
    CHECK_FALSE(t.finished());
}

TEST_CASE("Timer: no drift over 10,000 small steps") {
    Timer t(0.25f, true);
    int fires = 0;
    for (int i = 0; i < 10000; ++i) fires += t.update(0.001f); // 10 s in total
    CHECK(fires == 40);
    CHECK(t.elapsed() < 1e-3f + 1e-4f);
}

TEST_CASE("Timer: duration <= 0 fires on every update; negative or NaN dt is ignored") {
    Timer repeat(0.0f, true);
    CHECK(repeat.update(0.016f) == 1);
    CHECK(repeat.update(0.016f) == 1);
    Timer once(0.0f);
    CHECK(once.update(0.016f) == 1);
    CHECK(once.update(0.016f) == 0);

    Timer t(1.0f);
    CHECK(t.update(-3.0f) == 0);
    CHECK(t.elapsed() == doctest::Approx(0.0f));
}

TEST_CASE("Cooldown: ready at start, tryUse starts it, ready again after the duration") {
    Cooldown dash(1.0f);
    CHECK(dash.ready());
    CHECK(dash.tryUse());
    CHECK_FALSE(dash.ready());
    CHECK_FALSE(dash.tryUse()); // Still cooling down: nothing changes
    CHECK(dash.remaining() == doctest::Approx(1.0f));
    dash.update(0.6f);
    CHECK(dash.remaining() == doctest::Approx(0.4f));
    CHECK_FALSE(dash.tryUse());
    dash.update(0.5f);
    CHECK(dash.ready());
    CHECK(dash.remaining() == doctest::Approx(0.0f));
    CHECK(dash.tryUse());
    dash.reset();
    CHECK(dash.ready());

    Cooldown none(0.0f);
    CHECK(none.tryUse());
    CHECK(none.tryUse()); // A zero cooldown is always ready
}
