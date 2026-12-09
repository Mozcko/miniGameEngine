#include <doctest/doctest.h>
#include <mge/core/Sequence.h>

#include <string>
#include <vector>

using namespace mge;

TEST_CASE("Sequence: steps run in order and waits carry leftover time") {
    std::vector<std::string> log;
    Sequence seq;
    seq.call([&] { log.push_back("a"); }).wait(1.0f).call([&] { log.push_back("b"); }).wait(0.5f).call([&] {
        log.push_back("c");
    });
    CHECK(seq.update(0.6f));
    CHECK(log == std::vector<std::string>{"a"});
    CHECK(seq.update(0.6f)); // 1.2 s: b ran, 0.2 s already into the second wait
    CHECK(log == std::vector<std::string>{"a", "b"});
    CHECK_FALSE(seq.update(0.3f)); // 1.5 s
    CHECK(log == std::vector<std::string>{"a", "b", "c"});
    CHECK(seq.finished());
    CHECK_FALSE(seq.update(1.0f));
    CHECK(log.size() == 3);
}

TEST_CASE("Sequence: a single large update runs every due step") {
    int calls = 0;
    Sequence seq;
    seq.wait(0.1f).call([&] { calls++; }).wait(0.1f).call([&] { calls++; });
    CHECK_FALSE(seq.update(10.0f));
    CHECK(calls == 2);
}

TEST_CASE("Sequence: waitUntil blocks until the condition holds") {
    bool ready = false;
    int calls = 0;
    Sequence seq;
    seq.waitUntil([&] { return ready; }).call([&] { calls++; });
    CHECK(seq.update(1.0f));
    CHECK(seq.update(1.0f));
    CHECK(calls == 0);
    ready = true;
    CHECK_FALSE(seq.update(0.0f));
    CHECK(calls == 1);
}

TEST_CASE("Sequence: during reports progress and always ends at 1") {
    std::vector<float> values;
    Sequence seq;
    seq.during(1.0f, [&](float t) { values.push_back(t); });
    seq.update(0.25f);
    seq.update(0.5f);
    seq.update(2.0f);
    REQUIRE(values.size() == 3);
    CHECK(values[0] == doctest::Approx(0.25f));
    CHECK(values[1] == doctest::Approx(0.75f));
    CHECK(values[2] == 1.0f);
    CHECK(seq.finished());
}

TEST_CASE("Sequence: custom steps get the dt until they report done") {
    float total = 0.0f;
    Sequence seq;
    seq.step([&](float dt) {
        total += dt;
        return total >= 1.0f;
    });
    CHECK(seq.update(0.5f));
    CHECK_FALSE(seq.update(0.5f));
    CHECK(total == doctest::Approx(1.0f));
}

TEST_CASE("Sequence: loops wrap with leftover time, instant-only loops do not hang") {
    int ticks = 0;
    Sequence seq;
    seq.wait(0.1f).call([&] { ticks++; }).setLoop(true);
    CHECK(seq.update(0.35f));
    CHECK(ticks == 3);
    seq.stop();
    CHECK(seq.finished());

    int spins = 0;
    Sequence instant;
    instant.call([&] { spins++; }).setLoop(true);
    CHECK(instant.update(1.0f));
    CHECK(spins == 1);
    CHECK(instant.update(1.0f));
    CHECK(spins == 2);

    seq.restart();
    CHECK(seq.currentStep() == 0);
}
