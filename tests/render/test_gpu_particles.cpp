// Particles on the GPU (#522): the same rules as on the CPU, collisions with the scene, sorting, the picture
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/GpuParticles.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    constexpr float kStep = 1.0f / 60.0f;

    CameraMatrices cameraAt(const glm::vec3& eye, const glm::vec3& target, float aspect = 1.0f) {
        return viewCamera(glm::lookAt(eye, target, glm::vec3(0, 1, 0)),
                          glm::perspectiveRH_ZO(glm::radians(50.0f), aspect, 0.1f, 60.0f));
    }

    // Steps an emitter without anything to see
    void run(GpuDevice& device, GpuParticleRenderer& renderer, GpuParticleEmitter& emitter, int steps,
             const glm::vec3& origin = glm::vec3(0.0f),
             const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f), int stepsPerFrame = 2) {
        for (int i = 0; i < steps; i++) {
            emitter.update(kStep, origin, rotation);
            if ((i + 1) % stepsPerFrame != 0 && i + 1 != steps) continue;
            CommandBuffer cmd = device.acquireCommandBuffer();
            renderer.simulate(cmd, emitter);
            cmd.submit();
        }
    }

    struct Statistics {
        glm::vec3 mean{0.0f}, spread{0.0f}, velocity{0.0f};
        float age = 0.0f, life = 0.0f, size = 0.0f, rotation = 0.0f;
    };

    Statistics statistics(const Particle* particles, std::size_t count) {
        Statistics s;
        const float part = 1.0f / float(std::max<std::size_t>(count, 1));
        for (std::size_t i = 0; i < count; i++) {
            const Particle& p = particles[i];
            s.mean += p.position * part;
            s.velocity += p.velocity * part;
            s.age += p.age * part;
            s.life += p.life * part;
            s.size += p.size * part;
            s.rotation += p.rotation * part;
        }
        for (std::size_t i = 0; i < count; i++) {
            const glm::vec3 d = particles[i].position - s.mean;
            s.spread += d * d * part;
        }
        s.spread = glm::sqrt(s.spread);
        return s;
    }

    void checkNear(const glm::vec3& a, const glm::vec3& b, float tolerance) {
        CAPTURE(a.x);
        CAPTURE(a.y);
        CAPTURE(a.z);
        CAPTURE(b.x);
        CAPTURE(b.y);
        CAPTURE(b.z);
        CHECK(glm::distance(a, b) < tolerance);
    }

    Lighting ambient() {
        Lighting lighting = Lighting::unlit();
        lighting.skyAmbient = lighting.groundAmbient = glm::vec3(1.0f);
        return lighting;
    }
} // namespace

TEST_CASE("GpuParticles: they start, fly and die like those of the CPU (#522)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuParticleRenderer renderer(gpu.device(), kFormat);
    REQUIRE(renderer.valid());
    ParticleEmitterDesc desc;
    desc.capacity = 20000;
    desc.rate = 9000.0f;
    desc.lifeMin = 0.5f;
    desc.lifeMax = 1.5f;
    desc.speedMin = 2.0f;
    desc.speedMax = 5.0f;
    desc.sizeMin = 0.1f;
    desc.sizeMax = 0.4f;
    desc.spinMin = -1.0f;
    desc.spinMax = 3.0f;
    desc.drag = 0.7f;
    desc.direction = {1.0f, 2.0f, 0.5f};
    desc.radius = 1.5f;
    desc.boxHalfExtents = {2.0f, 0.5f, 1.0f};
    SUBCASE("point") {
        desc.shape = EmitterShape::Point;
    }
    SUBCASE("sphere") {
        desc.shape = EmitterShape::Sphere;
    }
    SUBCASE("cone") {
        desc.shape = EmitterShape::Cone;
    }
    SUBCASE("box, in the space of the emitter") {
        desc.shape = EmitterShape::Box;
        desc.worldSpace = false;
    }
    const glm::vec3 origin(3.0f, 1.0f, -2.0f);
    const glm::quat rotation = glm::angleAxis(0.8f, glm::normalize(glm::vec3(1.0f, 0.3f, 0.2f)));
    ParticleEmitter cpu(desc);
    for (int i = 0; i < 100; i++) cpu.update(kStep, origin, rotation);
    GpuParticleEmitter emitter(gpu.device(), desc);
    REQUIRE(emitter.valid());
    run(gpu.device(), renderer, emitter, 100, origin, rotation, 3);
    CHECK(emitter.dropped() == 0);
    CHECK(emitter.emitting());
    const std::vector<Particle> alive = renderer.read(emitter);
    CHECK(alive.size() <= emitter.aliveAtMost());
    CHECK(double(alive.size()) == doctest::Approx(double(cpu.aliveCount())).epsilon(0.03));
    for (const Particle& p : alive) {
        if (p.life < 0.5f || p.life > 1.5f || p.size < 0.1f || p.size > 0.4f || p.age > p.life ||
            p.spin < -1.0f || p.spin > 3.0f)
            FAIL_CHECK("Out of range: life ", p.life, ", size ", p.size, ", age ", p.age, ", spin ", p.spin);
    }
    const Statistics a = statistics(cpu.particles(), cpu.aliveCount());
    const Statistics b = statistics(alive.data(), alive.size());
    checkNear(a.mean, b.mean, 0.1f);
    checkNear(a.spread, b.spread, 0.1f);
    checkNear(a.velocity, b.velocity, 0.15f);
    CHECK(a.age == doctest::Approx(b.age).epsilon(0.05));
    CHECK(a.life == doctest::Approx(b.life).epsilon(0.05));
    CHECK(a.size == doctest::Approx(b.size).epsilon(0.05));
    CHECK(a.rotation == doctest::Approx(b.rotation).epsilon(0.05));

    // The same again, whatever the frame rate, and others with another seed
    GpuParticleEmitter again(gpu.device(), desc);
    run(gpu.device(), renderer, again, 100, origin, rotation, 1);
    const std::vector<Particle> same = renderer.read(again);
    REQUIRE(same.size() == alive.size());
    int moved = 0;
    for (std::size_t i = 0; i < same.size(); i++) moved += same[i].position != alive[i].position;
    CHECK(moved == 0);
    desc.seed = 2;
    GpuParticleEmitter other(gpu.device(), desc);
    run(gpu.device(), renderer, other, 100, origin, rotation, 1);
    CHECK(renderer.read(other).front().position != alive.front().position);
}

TEST_CASE("GpuParticles: in the space of the emitter they go along with it (#522)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuParticleRenderer renderer(gpu.device(), kFormat);
    ParticleEmitterDesc desc = particles::fire();
    const glm::vec3 origin(3.0f, 1.0f, -2.0f);
    const glm::quat rotation = glm::angleAxis(0.8f, glm::normalize(glm::vec3(1.0f, 0.3f, 0.2f)));
    GpuParticleEmitter world(gpu.device(), desc);
    desc.worldSpace = false;
    GpuParticleEmitter local(gpu.device(), desc);
    run(gpu.device(), renderer, world, 60, origin, rotation);
    run(gpu.device(), renderer, local, 60, origin, rotation);
    const std::vector<Particle> a = renderer.read(world), b = renderer.read(local);
    REQUIRE(a.size() > 20);
    REQUIRE(a.size() == b.size());
    float farthest = 0.0f;
    for (std::size_t i = 0; i < a.size(); i++)
        farthest = std::max(farthest, glm::distance(a[i].position, origin + rotation * b[i].position));
    CHECK(farthest < 1e-3f);
}

TEST_CASE("GpuParticles: bursts, a full pool, the end and a moved origin (#522)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    GpuParticleRenderer renderer(device, kFormat);
    ParticleEmitterDesc desc;
    desc.capacity = 100;
    desc.rate = 0.0f;
    desc.burstCount = 60;
    desc.lifeMin = desc.lifeMax = 0.5f;
    desc.gravity = glm::vec3(0.0f);
    desc.speedMin = desc.speedMax = 0.0f;
    GpuParticleEmitter emitter(device, desc);
    run(device, renderer, emitter, 1);
    CHECK_FALSE(emitter.emitting()); // One burst
    CHECK_FALSE(emitter.finished());
    CHECK(emitter.aliveAtMost() == 60);
    CHECK(renderer.read(emitter).size() == 60);

    emitter.burst(70, {5.0f, 0.0f, 0.0f}); // 40 fit
    CHECK(emitter.dropped() == 30);
    emitter.burst(1);
    emitter.burst(0);
    emitter.burst(-5);
    CHECK(emitter.dropped() == 31);
    run(device, renderer, emitter, 1);
    emitter.shiftOrigin({1.0f, 2.0f, 0.0f});
    run(device, renderer, emitter, 1);
    std::vector<Particle> alive = renderer.read(emitter);
    REQUIRE(alive.size() == 100);
    checkNear(alive.front().position, {-1.0f, -2.0f, 0.0f}, 1e-5f);
    checkNear(alive.back().position, {4.0f, -2.0f, 0.0f}, 1e-5f);

    run(device, renderer, emitter, 40);
    CHECK(emitter.finished());
    CHECK(renderer.read(emitter).empty());

    // Around the end of the ring, many times, with nothing drawn for a while
    desc.burstCount = 0;
    desc.rate = 150.0f;
    GpuParticleEmitter ring(device, desc);
    run(device, renderer, ring, 400, glm::vec3(0.0f), glm::quat(1, 0, 0, 0), 90);
    CHECK(ring.dropped() == 0);
    alive = renderer.read(ring);
    CHECK(alive.size() >= 70);
    CHECK(alive.size() <= ring.aliveAtMost());
    desc.gravity = {0.0f, 60.0f, 0.0f}; // For the living ones too
    desc.capacity = 7;
    ring.setDesc(desc);
    CHECK(ring.desc().capacity == 100);
    run(device, renderer, ring, 1);
    CHECK(renderer.read(ring).front().velocity.y == doctest::Approx(1.0f));
    ring.stop();
    ring.clear();
    CHECK(ring.finished());
    ring.play();
    run(device, renderer, ring, 10);
    CHECK(renderer.read(ring).size() == 25);
    CHECK_FALSE(GpuParticleEmitter().valid());
}

TEST_CASE("Render: sorted from far to near, as many as they are (#522)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer meshes(device, kFormat);
    GpuParticleRenderer renderer(device, kFormat);
    const CameraMatrices camera = cameraAt({4.0f, 3.0f, 9.0f}, {0.0f, 1.0f, 0.0f});
    const CameraMatrices behind = cameraAt({-4.0f, 1.0f, -9.0f}, {0.0f, 1.0f, 0.0f});
    for (const int count : {2, 3, 127, 1000, 1024, 1025, 2049, 5000, 40000}) {
        CAPTURE(count);
        ParticleEmitterDesc desc = particles::smoke();
        desc.capacity = std::uint32_t(count) + 7;
        desc.rate = 0.0f;
        desc.burstCount = count;
        desc.shape = EmitterShape::Box;
        desc.boxHalfExtents = glm::vec3(3.0f);
        desc.worldSpace = count % 2 == 0;
        // Some of them are dead by then
        desc.lifeMin = 0.1f;
        desc.lifeMax = 1.0f;
        GpuParticleEmitter emitter(device, desc);
        const glm::vec3 origin(0.5f, 1.0f, 0.0f);
        const glm::quat turned = glm::angleAxis(1.0f, glm::vec3(0, 1, 0));
        for (int i = 0; i < 20; i++) emitter.update(kStep, origin, turned);
        GpuTexture target = device.createRenderTarget(32, 32);
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(meshes.begin(cmd, target.get(), 32, 32, glm::vec4(0.0f)));
        meshes.setCamera(behind.viewProjection, behind.position);
        renderer.draw(meshes, emitter, behind); // For each camera anew
        meshes.setCamera(camera.viewProjection, camera.position);
        renderer.draw(meshes, emitter, camera);
        meshes.end();
        cmd.submitAndWait();
        const std::vector<Particle> alive = renderer.read(emitter), sorted = renderer.read(emitter, true);
        CHECK(alive.size() >= std::size_t(count) / 2);
        REQUIRE(sorted.size() == alive.size());
        int wrong = 0;
        glm::dvec3 sum(0.0), sortedSum(0.0);
        for (std::size_t i = 0; i < sorted.size(); i++) {
            const auto away = [&](const Particle& p) {
                return glm::distance(desc.worldSpace ? p.position : origin + turned * p.position,
                                     camera.position);
            };
            if (i > 0 && away(sorted[i]) > away(sorted[i - 1]) + 1e-4f) wrong++;
            sum += glm::dvec3(alive[i].position);
            sortedSum += glm::dvec3(sorted[i].position);
        }
        CHECK(wrong == 0);
        CHECK(glm::distance(sum, sortedSum) < 1e-6 * count); // Nobody twice
    }
}

TEST_CASE("Render: GPU particles land on what the camera saw (#522)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer meshes(device, kFormat);
    GpuParticleRenderer renderer(device, kFormat);
    constexpr std::uint32_t kSize = 200;
    const GpuMesh floor = device.uploadMesh(primitives::plane(30.0f, 30.0f, 1, 1, glm::vec4(1.0f)));
    const GpuMesh box = device.uploadMesh(primitives::box(glm::vec3(2.0f), glm::vec4(1.0f)));
    const CameraMatrices camera = cameraAt({0.0f, 5.0f, 9.0f}, {0.0f, 0.5f, 0.0f}, 2.0f);
    ParticleEmitterDesc desc = particles::rain();
    desc.capacity = 4000;
    desc.rate = 2000.0f;
    desc.boxHalfExtents = {2.5f, 0.5f, 2.5f};
    desc.lifeMin = desc.lifeMax = 1.5f;
    desc.gravity = {0.0f, -20.0f, 0.0f};
    GpuParticleEmitter emitter(device, desc);
    emitter.collision.enabled = true;
    bool dies = false, right = false;
    SUBCASE("and bounce") {}
    SUBCASE("and end there") {
        dies = true;
    }
    SUBCASE("in a part of the window") {
        right = true;
    }
    emitter.collision.dies = dies;
    GpuTexture target = device.createRenderTarget(kSize * 2, kSize);
    for (int frame = 0; frame < 80; frame++) {
        emitter.update(kStep, {0.0f, 6.0f, 0.0f});
        CommandBuffer cmd = device.acquireCommandBuffer();
        renderer.simulate(cmd, emitter, &meshes.sceneDepth());
        REQUIRE(meshes.begin(cmd, target.get(), kSize * 2, kSize, glm::vec4(0.0f)));
        const CameraMatrices view = right ? cameraAt({0.0f, 5.0f, 9.0f}, {0.0f, 0.5f, 0.0f}) : camera;
        if (right) meshes.setViewport({kSize, 0, kSize, kSize});
        meshes.setCamera(view.viewProjection, view.position);
        meshes.draw(floor, glm::mat4(1.0f));
        meshes.draw(box, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
        meshes.end();
        cmd.submit();
    }
    REQUIRE(meshes.sceneDepth());
    CHECK(meshes.sceneDepth().rect.x == (right ? kSize : 0));
    const std::vector<Particle> alive = renderer.read(emitter);
    int below = 0, front = 0, onBox = 0, onFloor = 0, up = 0;
    for (const Particle& p : alive) {
        const bool overBox = std::abs(p.position.x) < 0.9f && std::abs(p.position.z) < 0.9f;
        if (overBox && p.position.y > 1.9f && p.position.y < 2.2f) onBox++;
        if (!overBox && std::abs(p.position.y) < 0.2f) onFloor++;
        if (p.velocity.y > 0.2f) up++;
        // Where the camera sees the floor: behind the box they fall through what it doesn't see
        if (p.position.z < 1.0f) continue;
        front++;
        if (p.position.y < -0.1f) below++;
    }
    CHECK(front > 150);
    CHECK(below <= front / 100); // Less than a pixel from the foot of the box
    if (dies) {
        CHECK(alive.size() < emitter.aliveAtMost() * 2 / 3);
        CHECK(up == 0);
    } else {
        CHECK(alive.size() == emitter.aliveAtMost());
        CHECK(onBox > 100);
        CHECK(onFloor > 300);
        CHECK(up > 100);
    }

    // Without the scene, all of them fall
    GpuParticleEmitter falling(device, desc);
    run(device, renderer, falling, 80, {0.0f, 6.0f, 0.0f});
    int fallen = 0;
    for (const Particle& p : renderer.read(falling)) fallen += p.position.y < -1.0f;
    CHECK(fallen > 1000);
}

TEST_CASE("Render: GPU particles look like those of the CPU (#522)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer meshes(device, kFormat);
    ParticleRenderer cpuRenderer(device, kFormat);
    GpuParticleRenderer gpuRenderer(device, kFormat);
    constexpr std::uint32_t kSize = 128;
    const CameraMatrices camera = cameraAt({1.0f, 1.5f, 6.0f}, {0.0f, 1.0f, 0.0f});
    // Without anything random but their rotation, which a round dot doesn't show
    ParticleEmitterDesc desc = particles::fire();
    desc.shape = EmitterShape::Point;
    desc.coneAngle = 0.0f;
    desc.rate = 30.0f;
    desc.direction = {0.4f, 1.0f, 0.2f};
    desc.speedMin = desc.speedMax = 2.0f;
    desc.sizeMin = desc.sizeMax = 0.6f;
    desc.lifeMin = desc.lifeMax = 1.0f;
    desc.blend = ParticleBlend::Alpha;
    SUBCASE("alpha") {}
    SUBCASE("additive") {
        desc.blend = ParticleBlend::Additive;
    }
    SUBCASE("in the space of the emitter") {
        desc.worldSpace = false;
    }
    const glm::vec3 origin(-0.5f, 0.2f, 0.0f);
    const glm::quat rotation = glm::angleAxis(0.4f, glm::vec3(0, 0, 1));
    ParticleEmitter cpu(desc);
    GpuParticleEmitter onGpu(device, desc);
    for (int i = 0; i < 90; i++) {
        cpu.update(kStep, origin, rotation);
        run(device, gpuRenderer, onGpu, 1, origin, rotation);
    }
    onGpu.update(0.0f, origin, rotation); // Left to draw()
    const auto picture = [&](bool useGpu) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(meshes.begin(cmd, target.get(), kSize, kSize, {0.1f, 0.1f, 0.2f, 1.0f}));
        meshes.setCamera(camera.viewProjection, camera.position);
        if (useGpu) {
            gpuRenderer.draw(meshes, onGpu, camera); // Also does its steps
        } else {
            const glm::mat4 toWorld = glm::inverse(camera.view);
            cpuRenderer.add(cpu, camera.position, glm::vec3(toWorld[0]), glm::vec3(toWorld[1]));
            cpuRenderer.flush(meshes);
        }
        meshes.end();
        cmd.submitAndWait();
        return device.downloadTexture(target, kSize, kSize);
    };
    const std::vector<std::uint8_t> a = picture(false), b = picture(true);
    REQUIRE(a.size() == b.size());
    int most = 0, lit = 0;
    for (std::size_t i = 0; i < a.size(); i += 4) {
        lit += a[i] > 60;
        for (std::size_t c = 0; c < 3; c++) most = std::max(most, std::abs(int(a[i + c]) - int(b[i + c])));
    }
    CHECK(lit > 200);
    CHECK(most <= 12);
}

TEST_CASE("Render: a blizzard on the GPU, with fire and smoke (#522)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer meshes(device, kFormat);
    GpuParticleRenderer renderer(device, kFormat);
    constexpr std::uint32_t kWidth = 256, kHeight = 160;
    const GpuMesh floor = device.uploadMesh(primitives::plane(30.0f, 30.0f, 1, 1, {0.2f, 0.22f, 0.3f, 1.0f}));
    const GpuMesh box = device.uploadMesh(primitives::box(glm::vec3(1.5f), {0.4f, 0.3f, 0.25f, 1.0f}));
    const CameraMatrices camera = cameraAt({0.0f, 3.0f, 9.0f}, {0.0f, 1.2f, 0.0f}, 1.6f);
    ParticleEmitterDesc snowing;
    snowing.capacity = 20000;
    snowing.rate = 8000.0f;
    snowing.shape = EmitterShape::Box;
    snowing.boxHalfExtents = {7.0f, 0.5f, 6.0f};
    snowing.direction = {0.5f, -1.0f, 0.0f};
    snowing.speedMin = 3.0f;
    snowing.speedMax = 5.0f;
    snowing.lifeMin = 2.0f;
    snowing.lifeMax = 2.4f;
    snowing.sizeMin = 0.03f;
    snowing.sizeMax = 0.07f;
    snowing.gravity = {0.0f, -1.0f, 0.0f};
    snowing.colorOverLife = ParticleGradient::constant({0.9f, 0.95f, 1.0f, 0.9f});
    GpuParticleEmitter snow(device, snowing);
    snow.collision.enabled = true;
    snow.collision.bounce = 0.0f;
    snow.collision.friction = 1.0f;
    GpuParticleEmitter fire(device, particles::fire());
    GpuParticleEmitter smoke(device, particles::smoke());
    GpuTexture target = device.createRenderTarget(kWidth, kHeight);
    for (int frame = 0; frame < 60; frame++) {
        for (int step = 0; step < 2; step++) {
            snow.update(kStep, {-1.0f, 7.0f, 0.0f});
            fire.update(kStep, {2.5f, 0.2f, 1.0f});
            smoke.update(kStep, {2.5f, 1.0f, 1.0f});
        }
        CommandBuffer cmd = device.acquireCommandBuffer();
        renderer.simulate(cmd, snow, &meshes.sceneDepth());
        renderer.simulate(cmd, fire);
        renderer.simulate(cmd, smoke);
        REQUIRE(meshes.begin(cmd, target.get(), kWidth, kHeight, {0.05f, 0.06f, 0.1f, 1.0f}));
        meshes.setCamera(camera.viewProjection, camera.position);
        meshes.setLighting(ambient());
        meshes.draw(floor, glm::mat4(1.0f));
        meshes.draw(box, glm::translate(glm::mat4(1.0f), glm::vec3(-1.5f, 0.75f, 0.0f)));
        if (frame == 59) {
            renderer.draw(meshes, smoke, camera);
            renderer.draw(meshes, fire, camera);
            renderer.draw(meshes, snow, camera);
        }
        meshes.end();
        cmd.submit();
    }
    CHECK(snow.aliveAtMost() > 15000);
    const auto golden = mge_test::compareWithGolden(
        "gpu_particles", {kWidth, kHeight, device.downloadTexture(target, kWidth, kHeight)});
    CHECK_MESSAGE(golden.passed, golden.message);
}
