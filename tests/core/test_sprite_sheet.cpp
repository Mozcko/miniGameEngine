#include <doctest/doctest.h>
#include <mge/core/2d/SpriteSheet.h>

using namespace mge;

TEST_CASE("SpriteSheet: grid frames and UVs") {
    // 2 px margin, 1 px spacing, 16×16 cells in a 71×37 image → 4 × 2 cells (one more pixel would not fit a
    // 5th)
    const SpriteSheet sheet = SpriteSheet::grid({71, 37}, {16, 16}, -1, {2, 2}, {1, 1});
    REQUIRE(sheet.frameCount() == 8);
    CHECK(sheet.frame(0).position == glm::ivec2(2, 2));
    CHECK(sheet.frame(3).position == glm::ivec2(2 + 3 * 17, 2));
    CHECK(sheet.frame(5).position == glm::ivec2(2 + 17, 19));
    CHECK(SpriteSheet::grid({71, 37}, {16, 16}, 3, {2, 2}, {1, 1}).frameCount() == 3);
    CHECK(SpriteSheet::grid({70, 37}, {16, 16}, -1, {2, 2}, {1, 1}).frameCount() == 6);

    const SpriteSheet plain = SpriteSheet::grid({64, 32}, {16, 16});
    const UvRect uv = plain.uv(4); // Second row, first column
    CHECK(uv.min.x == doctest::Approx(0.0f));
    CHECK(uv.max.x == doctest::Approx(0.25f));
    CHECK(uv.min.y == doctest::Approx(0.0f)); // Bottom row of the image is v = 0
    CHECK(uv.max.y == doctest::Approx(0.5f));
    CHECK(plain.uv(0).max.y == doctest::Approx(1.0f));
}

TEST_CASE("SpriteAnimator: loop, once and ping-pong timing") {
    SpriteAnimation walk{"walk", {4, 5, 6}, {0.1f, 0.2f, 0.1f}, AnimationMode::Loop};
    SpriteAnimator anim;
    CHECK(anim.frame() == -1);
    anim.play(&walk);
    CHECK(anim.frame() == 4);
    anim.update(0.09f);
    CHECK(anim.frame() == 4);
    anim.update(0.02f);
    CHECK(anim.frame() == 5);
    anim.update(0.2f);
    CHECK(anim.frame() == 6);
    anim.update(0.1f);
    CHECK(anim.frame() == 4);          // Wrapped
    anim.update(0.4f * 10.0f + 0.01f); // Ten whole loops later: same place
    CHECK(anim.frame() == 4);
    anim.play(&walk); // Same animation: keeps going
    CHECK(anim.step() == 0);

    SpriteAnimation attack{"attack", {1, 2}, {}, AnimationMode::Once};
    SpriteSheet sheet = SpriteSheet::grid({32, 16}, {16, 16});
    anim.sheet = &sheet;
    anim.play(&attack);
    anim.update(0.15f); // Frame durations from the sheet (0.1 s)
    CHECK(anim.frame() == 2);
    CHECK_FALSE(anim.finished());
    anim.update(1.0f);
    CHECK(anim.finished());
    CHECK(anim.frame() == 2);
    anim.play(&attack, true);
    CHECK_FALSE(anim.finished());
    CHECK(anim.frame() == 1);

    SpriteAnimation bounce{"bounce", {0, 1, 2}, {0.1f, 0.1f, 0.1f}, AnimationMode::PingPong};
    anim.play(&bounce);
    std::vector<int> seen;
    for (int i = 0; i < 7; ++i) {
        seen.push_back(anim.frame());
        anim.update(0.1001f);
    }
    CHECK(seen == std::vector<int>{0, 1, 2, 1, 0, 1, 2});

    anim.speed = 2.0f;
    anim.play(&walk, true);
    anim.update(0.06f);
    CHECK(anim.frame() == 5);
}

TEST_CASE("SpriteSheet: Aseprite JSON (array and hash) with tags") {
    const char* arrayJson = R"({
      "frames": [
        {"filename": "hero 0.ase", "frame": {"x": 0, "y": 0, "w": 16, "h": 24}, "duration": 100},
        {"filename": "hero 1.ase", "frame": {"x": 16, "y": 0, "w": 16, "h": 24}, "duration": 150},
        {"filename": "hero 2.ase", "frame": {"x": 32, "y": 0, "w": 16, "h": 24}, "duration": 100},
        {"filename": "hero 3.ase", "frame": {"x": 48, "y": 0, "w": 16, "h": 24}, "duration": 200}
      ],
      "meta": {"size": {"w": 64, "h": 24}, "frameTags": [
        {"name": "run", "from": 0, "to": 2, "direction": "forward"},
        {"name": "back", "from": 1, "to": 3, "direction": "reverse"},
        {"name": "bob", "from": 0, "to": 1, "direction": "pingpong"},
        {"name": "hit", "from": 3, "to": 3, "direction": "forward", "repeat": "2"}
      ]}
    })";
    std::string error;
    const std::optional<SpriteSheet> sheet = parseAsepriteJson(arrayJson, &error);
    REQUIRE_MESSAGE(sheet, error);
    CHECK(sheet->imageSize() == glm::ivec2(64, 24));
    REQUIRE(sheet->frameCount() == 4);
    CHECK(sheet->frame(1).duration == doctest::Approx(0.15f));
    CHECK(sheet->frameIndex("hero 2.ase") == 2);
    REQUIRE(sheet->animation("run"));
    CHECK(sheet->animation("run")->frames == std::vector<int>{0, 1, 2});
    CHECK(sheet->animation("run")->durations[1] == doctest::Approx(0.15f));
    CHECK(sheet->animation("back")->frames == std::vector<int>{3, 2, 1});
    CHECK(sheet->animation("bob")->mode == AnimationMode::PingPong);
    CHECK(sheet->animation("hit")->frames == std::vector<int>{3, 3});
    CHECK(sheet->animation("hit")->mode == AnimationMode::Once);
    CHECK(sheet->animation("nope") == nullptr);

    // Hash form: keys sorted naturally ("2" before "10")
    std::string hash = R"({"frames": {)";
    for (int i = 0; i < 12; ++i) {
        hash += (i ? "," : "") + std::string("\"f ") + std::to_string(i) + R"(": {"frame": {"x": )" +
                std::to_string(i * 8) + R"(, "y": 0, "w": 8, "h": 8}})";
    }
    hash += R"(}, "meta": {"size": {"w": 96, "h": 8}}})";
    const std::optional<SpriteSheet> hashed = parseAsepriteJson(hash);
    REQUIRE(hashed);
    for (int i = 0; i < 12; ++i) CHECK(hashed->frame(i).position.x == i * 8);

    CHECK_FALSE(parseAsepriteJson("{}", &error));
    CHECK(error == "no \"frames\"");
    CHECK_FALSE(parseAsepriteJson("not json", &error));
    CHECK(error.find("invalid JSON") == 0);
}
