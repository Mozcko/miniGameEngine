#include <examples/last_train/Station.h>

#include <mge/core/Random.h>
#include <mge/procgen/MeshOps.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace last_train {

    namespace {
        void box(mge::MeshData& mesh, const glm::vec3& low, const glm::vec3& high, const glm::vec3& color) {
            mge::MeshData part = mge::primitives::box(high - low, glm::vec4(color, 1.0f));
            mge::transformMesh(part, glm::translate(glm::mat4(1.0f), (low + high) * 0.5f));
            mge::appendMesh(mesh, part);
        }
        // Upright, or along an axis
        void rod(mge::MeshData& mesh, const glm::vec3& from, const glm::vec3& to, float radius,
                 const glm::vec3& color) {
            mge::MeshData part =
                mge::primitives::cylinder(radius, glm::length(to - from), 12, true, glm::vec4(color, 1.0f));
            const glm::vec3 along = glm::normalize(to - from);
            glm::mat4 model = glm::translate(glm::mat4(1.0f), (from + to) * 0.5f);
            if (along.x > 0.9f) model = glm::rotate(model, glm::half_pi<float>(), glm::vec3(0, 0, 1));
            if (along.z > 0.9f) model = glm::rotate(model, glm::half_pi<float>(), glm::vec3(1, 0, 0));
            mge::transformMesh(part, model);
            mge::appendMesh(mesh, part);
        }
    } // namespace

    Station station() {
        Station s;
        mge::Pcg32 random(1955);
        const glm::vec3 iron(0.09f, 0.12f, 0.12f), brick(0.2f, 0.115f, 0.09f), oak(0.33f, 0.19f, 0.1f);
        // Slabs, the yellow line, the edge and the ground of the rails
        for (int x = -20; x < 20; ++x)
            for (int z = 0; z < 3; ++z) {
                const float shade = 0.2f + 0.05f * random.nextFloat01();
                const glm::vec3 low(float(x) * 1.3f, -0.3f, -3.0f + 1.3f * float(z));
                box(s.solid, low + glm::vec3(0.008f, 0, 0.008f), low + glm::vec3(1.292f, 0.3f, 1.292f),
                    glm::vec3(shade * 1.02f, shade, shade * 0.96f));
            }
        box(s.solid, {-26.0f, -0.3f, -3.0f}, {26.0f, -0.012f, 0.9f}, glm::vec3(0.07f));
        box(s.solid, {-26.0f, -0.3f, 0.9f}, {26.0f, 0.004f, 1.0f}, {0.75f, 0.55f, 0.1f});
        box(s.solid, {-26.0f, -1.1f, 1.0f}, {26.0f, 0.0f, 1.4f}, glm::vec3(0.27f));
        box(s.solid, {-60.0f, -1.4f, 1.4f}, {60.0f, -1.1f, 9.0f}, {0.11f, 0.1f, 0.095f});
        for (int i = -50; i < 50; ++i)
            box(s.solid, {float(i) * 0.7f, -1.1f, 1.75f}, {float(i) * 0.7f + 0.24f, -1.02f, 4.1f},
                {0.13f, 0.09f, 0.07f});
        for (const float z : {2.2f, 3.64f})
            box(s.metal, {-60.0f, -1.02f, z - 0.035f}, {60.0f, -0.9f, z + 0.035f}, glm::vec3(0.35f));

        // The wall: bricks, a base, posters and a dark window
        for (int row = 0; row < 26; ++row)
            for (int i = -40; i < 40; ++i) {
                const float shade = 0.75f + 0.4f * random.nextFloat01();
                const float x = float(i) * 0.5f + (row % 2 == 0 ? 0.0f : 0.25f),
                            y = 0.5f + 0.15f * float(row);
                box(s.solid, {x + 0.008f, y + 0.008f, -3.1f}, {x + 0.492f, y + 0.142f, -3.0f}, brick * shade);
            }
        box(s.solid, {-20.5f, 0.0f, -3.3f}, {20.5f, 4.5f, -3.012f}, {0.13f, 0.11f, 0.1f});
        box(s.solid, {-20.5f, 0.0f, -3.05f}, {20.5f, 0.5f, -2.95f}, glm::vec3(0.16f, 0.2f, 0.18f));
        const auto poster = [&](float x, const glm::vec3& paper, const glm::vec3& ink) {
            box(s.solid, {x, 1.05f, -3.0f}, {x + 0.9f, 2.35f, -2.96f}, glm::vec3(0.05f));
            box(s.solid, {x + 0.05f, 1.1f, -2.97f}, {x + 0.85f, 2.3f, -2.95f}, paper);
            mge::MeshData sun = mge::primitives::cylinder(0.2f, 0.012f, 24, true, glm::vec4(ink, 1.0f));
            mge::transformMesh(sun, glm::rotate(glm::translate(glm::mat4(1.0f), {x + 0.45f, 1.85f, -2.948f}),
                                                glm::half_pi<float>(), glm::vec3(1, 0, 0)));
            mge::appendMesh(s.solid, sun);
            for (int i = 0; i < 4; ++i)
                box(s.solid, {x + 0.12f, 1.2f + 0.08f * float(i), -2.96f},
                    {x + 0.78f - 0.1f * float(i % 3), 1.235f + 0.08f * float(i), -2.944f}, ink);
        };
        poster(-3.9f, {0.6f, 0.5f, 0.34f}, {0.5f, 0.14f, 0.08f});
        poster(2.2f, {0.24f, 0.36f, 0.4f}, {0.75f, 0.68f, 0.45f});

        // The bench
        for (const float x : {-0.75f, 0.35f, 1.45f}) {
            box(s.metal, {x - 0.025f, 0.0f, -2.72f}, {x + 0.025f, 0.42f, -2.66f}, iron);
            box(s.metal, {x - 0.025f, 0.0f, -2.24f}, {x + 0.025f, 0.42f, -2.18f}, iron);
            box(s.metal, {x - 0.025f, 0.38f, -2.72f}, {x + 0.025f, 0.42f, -2.18f}, iron);
            box(s.metal, {x - 0.025f, 0.4f, -2.72f}, {x + 0.025f, 0.95f, -2.68f}, iron);
        }
        for (int i = 0; i < 4; ++i)
            box(s.solid, {-0.85f, 0.42f, -2.66f + 0.135f * float(i)},
                {1.55f, 0.455f, -2.55f + 0.135f * float(i)}, oak);
        for (int i = 0; i < 3; ++i)
            box(s.solid, {-0.85f, 0.58f + 0.13f * float(i), -2.68f},
                {1.55f, 0.68f + 0.13f * float(i), -2.65f}, oak);

        // The roof on its pillars, with a lamp at each one
        box(s.solid, {-20.5f, 3.75f, -3.3f}, {20.5f, 3.9f, 0.6f}, {0.12f, 0.13f, 0.13f});
        box(s.metal, {-20.5f, 3.55f, 0.45f}, {20.5f, 3.9f, 0.6f}, iron);
        for (const glm::vec3& lamp : kLamps) {
            const float x = lamp.x + 1.6f;
            rod(s.metal, {x, 0.0f, 0.25f}, {x, 3.75f, 0.25f}, 0.07f, iron);
            rod(s.metal, {x, 0.0f, 0.25f}, {x, 0.4f, 0.25f}, 0.12f, iron);
            box(s.metal, {x - 0.05f, 3.4f, -3.0f}, {x + 0.05f, 3.6f, 0.45f}, iron);
            rod(s.metal, lamp + glm::vec3(0, 0.05f, 0), {lamp.x, 3.75f, lamp.z}, 0.015f, iron);
            mge::MeshData shade = mge::primitives::cone(0.26f, 0.2f, 24, glm::vec4(iron, 1.0f));
            mge::transformMesh(shade, glm::translate(glm::mat4(1.0f), lamp + glm::vec3(0, 0.12f, 0)));
            mge::appendMesh(s.metal, shade);
            mge::MeshData bulb = mge::primitives::icosphere(0.07f, 2);
            mge::transformMesh(bulb, glm::translate(glm::mat4(1.0f), lamp - glm::vec3(0, 0.02f, 0)));
            mge::appendMesh(s.glow, bulb);
        }

        // A clock with two faces, at five to twelve
        const glm::vec3 clock(-1.6f, 2.75f, -1.5f);
        rod(s.metal, clock + glm::vec3(0, 0.3f, 0), {clock.x, 3.75f, clock.z}, 0.02f, iron);
        rod(s.metal, clock - glm::vec3(0.07f, 0, 0), clock + glm::vec3(0.07f, 0, 0), 0.32f, iron);
        rod(s.glow, clock - glm::vec3(0.075f, 0, 0), clock + glm::vec3(0.075f, 0, 0), 0.285f,
            glm::vec3(0.8f));
        for (const float side : {-1.0f, 1.0f}) {
            const auto hand = [&](float turns, float length, float width) {
                mge::MeshData part =
                    mge::primitives::box({0.008f, length, width}, glm::vec4(glm::vec3(0.02f), 1.0f));
                glm::mat4 model = glm::translate(glm::mat4(1.0f), clock + glm::vec3(side * 0.082f, 0, 0));
                model = glm::rotate(model, side * turns * glm::two_pi<float>(), glm::vec3(1, 0, 0));
                mge::transformMesh(part, glm::translate(model, {0, length * 0.45f, 0}));
                mge::appendMesh(s.metal, part);
            };
            hand(11.0f / 12.0f, 0.24f, 0.018f);
            hand(11.92f / 12.0f, 0.15f, 0.028f);
            for (int i = 0; i < 12; ++i) {
                const float a = glm::two_pi<float>() * float(i) / 12.0f;
                const glm::vec3 at =
                    clock + glm::vec3(side * 0.08f, 0.24f * std::cos(a), 0.24f * std::sin(a));
                box(s.metal, at - glm::vec3(0.003f, 0.01f, 0.01f), at + glm::vec3(0.003f, 0.01f, 0.01f),
                    glm::vec3(0.02f));
            }
        }
        return s;
    }

    mge::MeshData suitcase() {
        mge::MeshData mesh;
        box(mesh, {-0.1f, 0.03f, -0.34f}, {0.1f, 0.53f, 0.34f}, {0.34f, 0.12f, 0.08f});
        for (const float z : {-0.2f, 0.16f})
            box(mesh, {-0.108f, 0.025f, z}, {0.108f, 0.536f, z + 0.05f}, {0.16f, 0.07f, 0.04f});
        box(mesh, {-0.02f, 0.53f, -0.1f}, {0.02f, 0.57f, 0.1f}, glm::vec3(0.05f));
        return mesh;
    }

    Train train() {
        Train t;
        const glm::vec3 green(0.07f, 0.2f, 0.16f), cream(0.62f, 0.56f, 0.42f), iron(0.06f);
        const float front = -4.0f, back = front + kTrainLength;
        constexpr float kSide = 1.5f, kFar = 4.3f;
        // The side to the platform, with an open door at x = 0 and windows
        const auto side = [&](float x0, float x1, float y0, float y1, const glm::vec3& color) {
            box(t.body, {x0, y0, kSide}, {x1, y1, kSide + 0.08f}, color);
        };
        for (const auto& [x0, x1] : {std::pair{front, -0.55f}, std::pair{0.55f, back}}) {
            side(x0, x1, -0.3f, 0.95f, green);
            side(x0, x1, 0.95f, 1.05f, cream);
            side(x0, x1, 2.0f, 2.75f, green);
        }
        side(-0.55f, 0.55f, 2.2f, 2.75f, green);
        side(-0.6f, 0.6f, -0.3f, -0.02f, green);
        for (float x = front; x < back - 0.5f; x += 1.55f) {
            const float x1 = std::min(x + 0.35f, back);
            if (x1 < -0.55f || x > 0.55f) side(x, x1, 1.05f, 2.0f, green);
        }
        for (const float x : {-0.6f, 0.55f}) // Its frame, a bit out of the wall
            box(t.body, {x, 0.0f, kSide - 0.015f}, {x + 0.05f, 2.2f, kSide + 0.095f}, cream);
        box(t.body, {front, -0.3f, kFar - 0.08f}, {back, 2.75f, kFar}, green);
        box(t.body, {front, -0.3f, kSide}, {back, -0.02f, kFar}, iron);
        box(t.body, {front - 0.05f, 2.7f, kSide - 0.08f}, {back + 0.05f, 2.9f, kFar + 0.08f},
            {0.2f, 0.2f, 0.2f});
        box(t.body, {front, -0.3f, kSide}, {front + 0.08f, 2.75f, kFar}, green);
        box(t.body, {back - 0.08f, -0.3f, kSide}, {back, 2.75f, kFar}, green);
        box(t.body, {front - 0.03f, 1.0f, kSide + 0.1f}, {front, 1.12f, kFar - 0.1f}, cream);
        box(t.body, {front - 0.02f, 1.35f, kSide + 0.35f}, {front, 2.2f, kFar - 0.35f}, {0.12f, 0.1f, 0.06f});
        for (const float z : {kSide + 0.45f, kFar - 0.45f}) {
            mge::MeshData light = mge::primitives::icosphere(0.13f, 2, glm::vec4(glm::vec3(4.0f), 1.0f));
            mge::transformMesh(light, glm::translate(glm::mat4(1.0f), {front - 0.02f, 0.55f, z}));
            mge::appendMesh(t.glow, light);
        }
        // Inside: warm walls, seats and lights along the ceiling
        box(t.body, {front + 0.1f, 0.0f, kFar - 0.12f}, {back - 0.1f, 2.7f, kFar - 0.09f},
            {0.5f, 0.36f, 0.2f});
        box(t.glow, {front + 0.3f, 2.62f, 2.7f}, {back - 0.3f, 2.68f, 3.1f}, glm::vec3(1.0f));
        for (float x = 1.4f; x < back - 0.8f; x += 1.55f)
            for (const float z : {1.75f, 3.45f})
                box(t.body, {x, 0.0f, z}, {x + 0.16f, 1.25f, z + 0.75f}, {0.4f, 0.1f, 0.07f});
        for (float x = front + 1.2f; x < back; x += 2.1f)
            rod(t.body, {x, -0.62f, kSide + 0.15f}, {x, -0.62f, kFar - 0.15f}, 0.4f, iron);
        return t;
    }

} // namespace last_train
