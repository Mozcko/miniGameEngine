#include <doctest/doctest.h>
#include <mge/core/Jobs.h>
#include <mge/core/Random.h>
#include <mge/core/math/Geometry.h>
#include <mge/physics/SpatialHash.h>

#include <algorithm>
#include <vector>

using namespace mge;

TEST_CASE("spatialHash: overlapping boxes yield one pair, touching boxes yield one pair, and distant boxes "
          "yield zero") {
    SpatialHash hash(2.0f);
    CHECK(hash.cellSize() == 2.0f);

    std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;

    // Case A: Overlapping boxes
    hash.insert(1, Aabb({0.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 2.0f}));
    hash.insert(2, Aabb({1.0f, 1.0f, 1.0f}, {3.0f, 3.0f, 3.0f}));
    CHECK(hash.size() == 2);

    hash.computePairs(pairs);
    CHECK(pairs.size() == 1);
    CHECK(pairs[0] == std::make_pair(1u, 2u));

    // Case B: Boxes touching on a face (sharing x = 2.0)
    hash.clear();
    CHECK(hash.size() == 0);
    hash.insert(10, Aabb({0.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 2.0f}));
    hash.insert(20, Aabb({2.0f, 0.0f, 0.0f}, {4.0f, 2.0f, 2.0f}));
    hash.computePairs(pairs);
    CHECK(pairs.size() == 1);
    CHECK(pairs[0] == std::make_pair(10u, 20u));

    // Case C: Distant boxes
    hash.clear();
    hash.insert(100, Aabb({0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}));
    hash.insert(200, Aabb({10.0f, 10.0f, 10.0f}, {11.0f, 11.0f, 11.0f}));
    hash.computePairs(pairs);
    CHECK(pairs.empty());
}

TEST_CASE("spatialHash: boxes spanning multiple cells do not produce duplicate pairs") {
    SpatialHash hash(2.0f);

    // Large box spanning multiple cells (from -4 to +4 on each axis = 4x4x4 = 64 cells)
    hash.insert(1, Aabb({-4.0f, -4.0f, -4.0f}, {4.0f, 4.0f, 4.0f}));
    // Small box contained inside it
    hash.insert(2, Aabb({0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}));

    std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
    hash.computePairs(pairs);

    // Must contain the pair exactly once
    CHECK(pairs.size() == 1);
    CHECK(pairs[0] == std::make_pair(1u, 2u));
}

TEST_CASE("spatialHash: negative coordinates work correctly in computePairs and query") {
    SpatialHash hash(2.0f);

    hash.insert(5, Aabb({-10.0f, -10.0f, -10.0f}, {-8.0f, -8.0f, -8.0f}));
    hash.insert(6, Aabb({-9.0f, -9.0f, -9.0f}, {-7.0f, -7.0f, -7.0f}));
    hash.insert(7, Aabb({-25.0f, -25.0f, -25.0f}, {-24.0f, -24.0f, -24.0f}));

    std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
    hash.computePairs(pairs);
    CHECK(pairs.size() == 1);
    CHECK(pairs[0] == std::make_pair(5u, 6u));

    std::vector<std::uint32_t> ids;
    hash.query(Aabb({-9.5f, -9.5f, -9.5f}, {-8.5f, -8.5f, -8.5f}), ids);
    CHECK(ids.size() == 2);
    CHECK(ids[0] == 5u);
    CHECK(ids[1] == 6u);

    hash.query(Aabb({-24.5f, -24.5f, -24.5f}, {-23.5f, -23.5f, -23.5f}), ids);
    CHECK(ids.size() == 1);
    CHECK(ids[0] == 7u);
}

TEST_CASE("spatialHash: box spanning more than 8 cells per axis works correctly") {
    SpatialHash hash(1.0f);

    // 12-unit box along X (spans 12 cells along X)
    hash.insert(1, Aabb({0.0f, 0.0f, 0.0f}, {12.0f, 1.0f, 1.0f}));
    // Box touching the far end
    hash.insert(2, Aabb({11.5f, 0.5f, 0.5f}, {13.0f, 1.5f, 1.5f}));

    std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
    hash.computePairs(pairs);
    CHECK(pairs.size() == 1);
    CHECK(pairs[0] == std::make_pair(1u, 2u));

    std::vector<std::uint32_t> ids;
    hash.query(Aabb({5.0f, 0.0f, 0.0f}, {6.0f, 1.0f, 1.0f}), ids);
    CHECK(ids.size() == 1);
    CHECK(ids[0] == 1u);
}

TEST_CASE("spatialHash: randomized test of 200 boxes against brute force (computePairs, query, clear, "
          "and reinsert)") {
    Pcg32 rng(42ull);
    constexpr std::size_t kBoxCount = 200;

    struct TestBox {
        std::uint32_t id = 0;
        Aabb box;
    };
    std::vector<TestBox> testBoxes;
    testBoxes.reserve(kBoxCount);

    SpatialHash hash(2.0f);

    for (std::uint32_t i = 0; i < kBoxCount; ++i) {
        const glm::vec3 pos(-50.0f + rng.nextFloat01() * 100.0f, -50.0f + rng.nextFloat01() * 100.0f,
                            -50.0f + rng.nextFloat01() * 100.0f);
        const glm::vec3 size(0.1f + rng.nextFloat01() * 2.9f, 0.1f + rng.nextFloat01() * 2.9f,
                             0.1f + rng.nextFloat01() * 2.9f);
        const Aabb box(pos, pos + size);
        testBoxes.push_back({i + 1, box});
        hash.insert(i + 1, box);
    }

    CHECK(hash.size() == kBoxCount);

    // 1. Brute-force O(n^2) pairs
    std::vector<std::pair<std::uint32_t, std::uint32_t>> bruteForcePairs;
    for (std::size_t i = 0; i < testBoxes.size(); ++i) {
        for (std::size_t j = i + 1; j < testBoxes.size(); ++j) {
            if (testBoxes[i].box.intersects(testBoxes[j].box)) {
                bruteForcePairs.emplace_back(std::min(testBoxes[i].id, testBoxes[j].id),
                                             std::max(testBoxes[i].id, testBoxes[j].id));
            }
        }
    }
    std::sort(bruteForcePairs.begin(), bruteForcePairs.end());
    bruteForcePairs.erase(std::unique(bruteForcePairs.begin(), bruteForcePairs.end()), bruteForcePairs.end());

    std::vector<std::pair<std::uint32_t, std::uint32_t>> hashPairs;
    hash.computePairs(hashPairs);

    // computePairs matches the brute-force list exactly
    CHECK(hashPairs == bruteForcePairs);

    // 2. query() matches brute force across multiple random queries
    for (int q = 0; q < 50; ++q) {
        const glm::vec3 qPos(-50.0f + rng.nextFloat01() * 100.0f, -50.0f + rng.nextFloat01() * 100.0f,
                             -50.0f + rng.nextFloat01() * 100.0f);
        const glm::vec3 qSize(0.1f + rng.nextFloat01() * 4.0f, 0.1f + rng.nextFloat01() * 4.0f,
                              0.1f + rng.nextFloat01() * 4.0f);
        const Aabb qBox(qPos, qPos + qSize);

        std::vector<std::uint32_t> bruteForceIds;
        for (const auto& item : testBoxes) {
            if (item.box.intersects(qBox)) {
                bruteForceIds.push_back(item.id);
            }
        }
        std::sort(bruteForceIds.begin(), bruteForceIds.end());
        bruteForceIds.erase(std::unique(bruteForceIds.begin(), bruteForceIds.end()), bruteForceIds.end());

        std::vector<std::uint32_t> hashIds;
        hash.query(qBox, hashIds);

        CHECK(hashIds == bruteForceIds);
    }

    // 3. clear() and reinsert produces the exact same result
    hash.clear();
    CHECK(hash.size() == 0);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> clearedPairs;
    hash.computePairs(clearedPairs);
    CHECK(clearedPairs.empty());

    for (const auto& item : testBoxes) {
        hash.insert(item.id, item.box);
    }
    CHECK(hash.size() == kBoxCount);

    std::vector<std::pair<std::uint32_t, std::uint32_t>> reinsertedPairs;
    hash.computePairs(reinsertedPairs);
    CHECK(reinsertedPairs == bruteForcePairs);
}

TEST_CASE("spatialHash: the same pairs with several threads (#497)") {
    JobSystem jobs(3);
    Pcg32 rng(5);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> serial, parallel;
    // Few boxes, many, and all in the same few cells: cells larger than a block
    for (const auto& [count, extent] : {std::pair(50, 5.0f), std::pair(8000, 40.0f), std::pair(3000, 3.0f)}) {
        SpatialHash a(2.0f), b(2.0f);
        for (int i = 0; i < count; ++i) {
            const glm::vec3 center =
                glm::vec3(rng.nextFloat01(), rng.nextFloat01(), rng.nextFloat01()) * extent;
            const Aabb box = Aabb::fromCenterExtents(center, glm::vec3(0.1f + 0.5f * rng.nextFloat01()));
            a.insert(static_cast<std::uint32_t>(i), box);
            b.insert(static_cast<std::uint32_t>(i), box);
        }
        a.computePairs(serial);
        b.computePairs(parallel, &jobs);
        CHECK(serial.size() > 10);
        CHECK(serial == parallel);
    }
}
