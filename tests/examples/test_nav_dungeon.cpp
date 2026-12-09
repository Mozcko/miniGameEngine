#include <doctest/doctest.h>
#include <examples/nav_dungeon/DungeonLogic.h>

#include <glm/gtc/matrix_transform.hpp>

using namespace navdungeon;

namespace {

    glm::vec3 centerOf(const Layout& layout, std::size_t room) {
        const glm::ivec2 c = layout.roomCenters[room];
        return {static_cast<float>(c.x) + 0.5f, 0.0f, static_cast<float>(c.y) + 0.5f};
    }

    float distanceToMesh(const mge::NavMesh& mesh, const glm::vec3& p) {
        const mge::NavPoint q = mesh.findNearest(p, 1.0f);
        return q.valid() ? glm::distance(q.position, p) : 1e9f;
    }

} // namespace

TEST_CASE("Layout: rooms are carved and all connected on the navmesh") {
    const Layout layout = generateLayout(7);
    REQUIRE(layout.roomCenters.size() >= 4);
    const mge::MeshData level = buildDungeonMesh(layout);
    CHECK(level.validate().empty());
    const mge::NavMesh mesh = mge::NavMesh::build(level.positions, level.indices);
    for (std::size_t i = 0; i < layout.roomCenters.size(); ++i) {
        CHECK(layout.isFloor(layout.roomCenters[i].x, layout.roomCenters[i].y));
        const mge::NavPath path = mesh.findPath(centerOf(layout, 0), centerOf(layout, i));
        REQUIRE(path.found());
        for (const glm::vec3& p : path.points) CHECK(p.y == doctest::Approx(0.0f)); // Floor, not wall tops
    }
    // Same seed, same dungeon
    CHECK(generateLayout(7).floor == layout.floor);
    CHECK(generateLayout(8).floor != layout.floor);
}

TEST_CASE("Sim: enemies reach a standing player and stay on the navmesh") {
    const Layout layout = generateLayout(7);
    const mge::MeshData level = buildDungeonMesh(layout);
    SimSettings settings;
    settings.enemyCount = 6;
    DungeonSim sim(level, centerOf(layout, 0), 42u, settings);
    REQUIRE(sim.valid());
    sim.setAutopilot(false);
    REQUIRE(sim.enemies().size() == 6);
    for (const Enemy& e : sim.enemies()) CHECK(glm::distance(e.position, sim.playerPosition()) >= 4.0f);

    const glm::vec3 player = sim.playerPosition();
    for (int i = 0; i < 60 * 30; ++i) {
        sim.step(1.0f / 60.0f);
        if (i % 30 == 0) {
            for (const Enemy& e : sim.enemies()) CHECK(distanceToMesh(sim.navMesh(), e.position) < 1e-3f);
        }
    }
    CHECK(sim.playerPosition() == player);
    CHECK(sim.catches() >= 6); // Every enemy got there at least once in 30 s
}

TEST_CASE("Sim: player movement slides along walls and is deterministic") {
    const Layout layout = generateLayout(7);
    const mge::MeshData level = buildDungeonMesh(layout);
    DungeonSim a(level, centerOf(layout, 0), 9u);
    DungeonSim b(level, centerOf(layout, 0), 9u);
    for (int i = 0; i < 600; ++i) {
        // Push diagonally into walls for a while, then idle (autopilot)
        const glm::vec2 input = i < 300 ? glm::vec2(1.0f, -1.0f) : glm::vec2(0.0f);
        a.step(1.0f / 60.0f, input);
        b.step(1.0f / 60.0f, input);
        CHECK(distanceToMesh(a.navMesh(), a.playerPosition()) < 1e-3f);
    }
    CHECK(a.playerPosition() == b.playerPosition());
    CHECK(a.catches() == b.catches());
    for (std::size_t i = 0; i < a.enemies().size(); ++i) {
        CHECK(a.enemies()[i].position == b.enemies()[i].position);
    }
}

TEST_CASE("glTF levels: node transforms and material colours are applied") {
    mge::GltfModel model;
    mge::GltfMesh mesh;
    mge::GltfPrimitive primitive;
    // A 10×10 floor quad
    primitive.mesh.addVertex({0, 0, 0}, {0, 1, 0});
    primitive.mesh.addVertex({0, 0, 10}, {0, 1, 0});
    primitive.mesh.addVertex({10, 0, 10}, {0, 1, 0});
    primitive.mesh.addVertex({10, 0, 0}, {0, 1, 0});
    primitive.mesh.addQuad(0, 1, 2, 3);
    primitive.materialIndex = 0;
    mesh.primitives.push_back(primitive);
    model.meshes.push_back(mesh);
    mge::GltfMaterial material;
    material.baseColorFactor = {0.5f, 0.25f, 1.0f, 1.0f};
    model.materials.push_back(material);
    mge::GltfNode root;
    root.transform.position = {100.0f, 2.0f, 0.0f};
    root.children = {1};
    mge::GltfNode child;
    child.transform.position = {0.0f, 1.0f, 0.0f};
    child.meshIndex = 0;
    model.nodes = {root, child};
    model.scenes.push_back({"", {0}});
    model.defaultScene = 0;

    const mge::MeshData flat = flattenGltf(model);
    REQUIRE(flat.positions.size() == 4);
    CHECK(flat.positions[2] == glm::vec3(110.0f, 3.0f, 10.0f));
    CHECK(flat.colors[0] == glm::vec4(0.5f, 0.25f, 1.0f, 1.0f));
    CHECK(flat.indices.size() == 6);

    DungeonSim sim(flat, {105.0f, 5.0f, 5.0f}, 1u, SimSettings{});
    REQUIRE(sim.valid());
    CHECK(sim.playerPosition().y == doctest::Approx(3.0f));
    CHECK_FALSE(DungeonSim(flat, {0.0f, 0.0f, 0.0f}, 1u).valid()); // Start far from every triangle
}
