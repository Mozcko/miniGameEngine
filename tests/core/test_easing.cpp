#include <doctest/doctest.h>
#include <mge/core/math/Easing.h>

#include <string>
#include <utility>

using namespace mge;

namespace {
    using EaseFn = float (*)(float);

    struct NamedCurve {
        const char* name;
        ease::Ease id;
        EaseFn fn;
    };

    const NamedCurve kCurves[] = {
        {"linear", ease::Ease::Linear, ease::linear},
        {"inQuad", ease::Ease::InQuad, ease::inQuad},
        {"outQuad", ease::Ease::OutQuad, ease::outQuad},
        {"inOutQuad", ease::Ease::InOutQuad, ease::inOutQuad},
        {"inCubic", ease::Ease::InCubic, ease::inCubic},
        {"outCubic", ease::Ease::OutCubic, ease::outCubic},
        {"inOutCubic", ease::Ease::InOutCubic, ease::inOutCubic},
        {"inSine", ease::Ease::InSine, ease::inSine},
        {"outSine", ease::Ease::OutSine, ease::outSine},
        {"inOutSine", ease::Ease::InOutSine, ease::inOutSine},
        {"inExpo", ease::Ease::InExpo, ease::inExpo},
        {"outExpo", ease::Ease::OutExpo, ease::outExpo},
        {"inOutExpo", ease::Ease::InOutExpo, ease::inOutExpo},
        {"inBack", ease::Ease::InBack, ease::inBack},
        {"outBack", ease::Ease::OutBack, ease::outBack},
        {"inOutBack", ease::Ease::InOutBack, ease::inOutBack},
        {"inElastic", ease::Ease::InElastic, ease::inElastic},
        {"outElastic", ease::Ease::OutElastic, ease::outElastic},
        {"inBounce", ease::Ease::InBounce, ease::inBounce},
        {"outBounce", ease::Ease::OutBounce, ease::outBounce},
        {"inOutBounce", ease::Ease::InOutBounce, ease::inOutBounce},
    };
}

TEST_CASE("Easing: every curve starts at 0 and ends at 1") {
    for (const NamedCurve& c : kCurves) {
        CAPTURE(c.name);
        CHECK(c.fn(0.0f) == doctest::Approx(0.0f).epsilon(1e-5));
        CHECK(c.fn(1.0f) == doctest::Approx(1.0f).epsilon(1e-5));
    }
}

TEST_CASE("Easing: in-out curves pass through 0.5 at the midpoint") {
    for (const NamedCurve& c : kCurves) {
        const std::string name = c.name;
        if (name.rfind("inOut", 0) != 0 && name != "linear") continue;
        CAPTURE(c.name);
        CHECK(c.fn(0.5f) == doctest::Approx(0.5f).epsilon(1e-5));
    }
}

TEST_CASE("Easing: out curves mirror in curves (outX(t) == 1 - inX(1 - t))") {
    const std::pair<EaseFn, EaseFn> pairs[] = {
        {ease::inQuad, ease::outQuad},     {ease::inCubic, ease::outCubic},
        {ease::inSine, ease::outSine},     {ease::inExpo, ease::outExpo},
        {ease::inBack, ease::outBack},     {ease::inElastic, ease::outElastic},
        {ease::inBounce, ease::outBounce},
    };
    for (const auto& [in, out] : pairs) {
        for (int i = 0; i <= 20; ++i) {
            const float t = static_cast<float>(i) / 20.0f;
            CAPTURE(t);
            CHECK(out(t) == doctest::Approx(1.0f - in(1.0f - t)).epsilon(1e-4));
        }
    }
}

TEST_CASE("Easing: apply matches the direct call and clamps t") {
    for (const NamedCurve& c : kCurves) {
        CAPTURE(c.name);
        for (int i = 0; i <= 10; ++i) {
            const float t = static_cast<float>(i) / 10.0f;
            CHECK(ease::apply(c.id, t) == doctest::Approx(c.fn(t)));
        }
        CHECK(ease::apply(c.id, -2.0f) == doctest::Approx(c.fn(0.0f)));
        CHECK(ease::apply(c.id, 3.0f) == doctest::Approx(c.fn(1.0f)));
    }
}

TEST_CASE("Easing: shape checks (monotonic quads, overshooting back, staying-in-range bounce)") {
    float prev = 0.0f;
    for (int i = 1; i <= 100; ++i) {
        const float v = ease::inOutCubic(static_cast<float>(i) / 100.0f);
        CHECK(v >= prev);
        prev = v;
    }
    CHECK(ease::inBack(0.2f) < 0.0f);  // Pulls back before moving forward
    CHECK(ease::outBack(0.8f) > 1.0f); // Overshoots before settling
    for (int i = 0; i <= 100; ++i) {
        const float v = ease::outBounce(static_cast<float>(i) / 100.0f);
        CHECK(v >= -1e-5f);
        CHECK(v <= 1.0f + 1e-5f);
    }
}
