// Catapult example (#222): the arm throws the stone downrange into the crate tower
#include <doctest/doctest.h>
#include <examples/catapult/Catapult.h>

#include <algorithm>

TEST_CASE("Catapult: the arm rests until fired, then throws the stone into the tower") {
    catapult::Scene scene;
    for (int i = 0; i < 60; ++i) scene.step();
    const float rest = scene.armAngle();
    CHECK(rest > 0.4f);
    CHECK(scene.stoneRange() < -1.0f); // Still in the cup behind the pivot
    CHECK(scene.cratesKnocked() == 0);

    scene.fire();
    float highest = 0.0f;
    float landing = 0.0f; // Range where the stone first comes down below 1 m after its apex
    for (int i = 0; i < 60 * 6; ++i) {
        scene.step();
        const float y = scene.physics().position(scene.stone()).y;
        highest = std::max(highest, y);
        if (landing == 0.0f && highest > 3.0f && y < 1.0f) landing = scene.stoneRange();
    }
    MESSAGE("landing ", landing, " m, apex ", highest, " m, crates ", scene.cratesKnocked());
    CHECK(scene.armAngle() < 0.0f);    // Swung over
    CHECK(highest > 5.0f);             // Flew
    CHECK(landing > 20.0f);            // Came down downrange, at the tower
    CHECK(scene.cratesKnocked() >= 3); // Hit the tower

    scene.reset();
    CHECK_FALSE(scene.fired());
    CHECK(scene.cratesKnocked() == 0);
}
