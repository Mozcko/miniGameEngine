#include <examples/last_train/People.h>

#include <mge/procgen/MeshOps.h>
#include <mge/procgen/Primitives.h>
#include <mge/procgen/Sdf.h>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace last_train {

    namespace {

        namespace sdf = mge::sdf;

        // --- The skeleton: where each joint is when they stand straight. Without rotations, so all of them
        // turn around the axes of the model: x to bend, y to turn, z to lean
        struct Bone {
            const char* name;
            int parent;
            glm::vec3 at;
        };
        enum JointIndex : int {
            Hips,
            Spine,
            Chest,
            Neck,
            Head,
            EyeL,
            EyeR,
            Hair1,
            Hair2,
            Hair3,
            ShoulderL,
            ArmL,
            ForearmL,
            HandL,
            ShoulderR,
            ArmR,
            ForearmR,
            HandR,
            ThighL,
            ShinL,
            FootL,
            ThighR,
            ShinR,
            FootR,
            JointCount
        };
        constexpr std::array<Bone, JointCount> kBones = {{{"hips", -1, {0.0f, 0.95f, 0.0f}},
                                                          {"spine", Hips, {0.0f, 1.08f, 0.0f}},
                                                          {"chest", Spine, {0.0f, 1.25f, 0.0f}},
                                                          {"neck", Chest, {0.0f, 1.46f, -0.005f}},
                                                          {"head", Neck, {0.0f, 1.55f, 0.005f}},
                                                          {"eye_l", Head, {0.042f, 1.662f, 0.0905f}},
                                                          {"eye_r", Head, {-0.042f, 1.662f, 0.0905f}},
                                                          {"hair1", Head, {0.0f, 1.71f, -0.13f}},
                                                          {"hair2", Hair1, {0.0f, 1.6f, -0.17f}},
                                                          {"hair3", Hair2, {0.0f, 1.49f, -0.175f}},
                                                          {"shoulder_l", Chest, {0.06f, 1.41f, 0.0f}},
                                                          {"arm_l", ShoulderL, {0.185f, 1.4f, 0.0f}},
                                                          {"forearm_l", ArmL, {0.195f, 1.13f, 0.0f}},
                                                          {"hand_l", ForearmL, {0.2f, 0.89f, 0.0f}},
                                                          {"shoulder_r", Chest, {-0.06f, 1.41f, 0.0f}},
                                                          {"arm_r", ShoulderR, {-0.185f, 1.4f, 0.0f}},
                                                          {"forearm_r", ArmR, {-0.195f, 1.13f, 0.0f}},
                                                          {"hand_r", ForearmR, {-0.2f, 0.89f, 0.0f}},
                                                          {"thigh_l", Hips, {0.09f, 0.91f, 0.0f}},
                                                          {"shin_l", ThighL, {0.095f, 0.5f, 0.0f}},
                                                          {"foot_l", ShinL, {0.095f, 0.09f, -0.01f}},
                                                          {"thigh_r", Hips, {-0.09f, 0.91f, 0.0f}},
                                                          {"shin_r", ThighR, {-0.095f, 0.5f, 0.0f}},
                                                          {"foot_r", ShinR, {-0.095f, 0.09f, -0.01f}}}};

        using Weights = std::array<std::pair<int, float>, 4>; // Joint and weight
        Weights on(int joint) {
            return {{{joint, 1.0f}, {0, 0.0f}, {0, 0.0f}, {0, 0.0f}}};
        }
        Weights between(int a, int b, float t) {
            return {{{a, 1.0f - t}, {b, t}, {0, 0.0f}, {0, 0.0f}}};
        }
        float smooth(float from, float to, float x) {
            const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        // --- Meshes of parts on joints
        struct Part {
            mge::GltfPrimitive out;

            void add(const mge::MeshData& mesh, const std::function<Weights(const glm::vec3&)>& weigh) {
                mge::appendMesh(out.mesh, mesh);
                for (const glm::vec3& position : mesh.positions) {
                    glm::u16vec4 joints(0);
                    glm::vec4 weights(0.0f);
                    const Weights w = weigh(position);
                    for (int i = 0; i < 4; ++i) {
                        joints[i] = static_cast<std::uint16_t>(w[std::size_t(i)].first);
                        weights[i] = w[std::size_t(i)].second;
                    }
                    out.joints.push_back(joints);
                    out.weights.push_back(weights);
                }
            }
            void add(const mge::MeshData& mesh, int joint) {
                add(mesh, [joint](const glm::vec3&) { return on(joint); });
            }
        };

        struct Ring {
            glm::vec3 center;
            float a, b; // Radii along the axes of the tube
        };
        // Rings in planes along two axes, with rounded ends
        mge::MeshData tube(std::vector<Ring> rings, const glm::vec3& color, glm::vec3 a = {1, 0, 0},
                           const glm::vec3& b = {0, 0, 1}, int sides = 20) {
            const auto end = [](const Ring& last, const Ring& next) { // Three smaller rings
                std::vector<Ring> cap;
                const glm::vec3 out = glm::normalize(last.center - next.center);
                for (const float angle : {30.0f, 60.0f, 86.0f}) {
                    const float r = std::cos(glm::radians(angle));
                    cap.push_back(
                        {last.center + out * std::sin(glm::radians(angle)) * std::min(last.a, last.b),
                         last.a * r, last.b * r});
                }
                return cap;
            };
            const std::vector<Ring> bottom = end(rings.front(), rings[1]),
                                    top = end(rings.back(), rings[rings.size() - 2]);
            rings.insert(rings.begin(), bottom.rbegin(), bottom.rend());
            rings.insert(rings.end(), top.begin(), top.end());
            if (glm::dot(glm::cross(a, b), rings.back().center - rings.front().center) < 0.0f) a = -a;

            mge::MeshData mesh;
            for (const Ring& ring : rings)
                for (int i = 0; i < sides; ++i) {
                    const float angle = glm::two_pi<float>() * float(i) / float(sides);
                    mesh.addVertex(ring.center + a * (std::cos(angle) * ring.a) +
                                       b * (std::sin(angle) * ring.b),
                                   glm::vec3(0.0f), glm::vec4(color, 1.0f));
                }
            const auto n = static_cast<std::uint32_t>(sides);
            for (std::uint32_t r = 0; r + 1 < rings.size(); ++r)
                for (std::uint32_t i = 0; i < n; ++i) {
                    const std::uint32_t j = (i + 1) % n;
                    mesh.addQuad(r * n + i, r * n + j, (r + 1) * n + j, (r + 1) * n + i);
                }
            mge::recomputeNormals(mesh, mge::NormalMode::Smooth);
            return mesh;
        }

        mge::MeshData ellipsoid(const glm::vec3& center, const glm::vec3& radii, const glm::vec3& color) {
            mge::MeshData mesh = mge::primitives::icosphere(1.0f, 2, glm::vec4(color, 1.0f));
            mge::transformMesh(mesh, glm::scale(glm::translate(glm::mat4(1.0f), center), radii));
            return mesh;
        }

        sdf::Sdf ellipsoidSdf(const glm::vec3& center, const glm::vec3& radii) {
            return [center, radii](const glm::vec3& p) {
                const glm::vec3 q = p - center;
                const float k0 = glm::length(q / radii), k1 = glm::length(q / (radii * radii));
                return k1 > 1e-6f ? k0 * (k0 - 1.0f) / k1 : -std::min({radii.x, radii.y, radii.z});
            };
        }

        // --- The body
        mge::GltfPrimitive body(const PersonDesc& d) {
            Part part;
            const float wide = d.shoulders;
            const auto trunk = [](const glm::vec3& p) {
                return p.y < 1.15f ? between(Hips, Spine, smooth(0.98f, 1.1f, p.y))
                                   : between(Spine, Chest, smooth(1.17f, 1.3f, p.y));
            };
            part.add(tube({{{0, 0.86f, 0}, 0.135f, 0.1f},
                           {{0, 0.95f, 0}, 0.15f, 0.108f},
                           {{0, 1.02f, 0}, 0.142f, 0.1f},
                           {{0, 1.1f, 0}, 0.13f, 0.095f},
                           {{0, 1.2f, 0.004f}, 0.142f * wide, 0.104f},
                           {{0, 1.3f, 0.004f}, 0.16f * wide, 0.11f},
                           {{0, 1.38f, 0}, 0.158f * wide, 0.1f},
                           {{0, 1.43f, -0.004f}, 0.12f * wide, 0.082f},
                           {{0, 1.465f, -0.006f}, 0.07f, 0.064f}},
                          d.top, {1, 0, 0}, {0, 0, 1}, 28),
                     trunk);
            if (d.longCoat) { // Buttoned
                part.add(tube({{{0.012f, 0.98f, 0.104f}, 0.003f, 0.004f},
                               {{0.012f, 1.1f, 0.094f}, 0.003f, 0.004f},
                               {{0.012f, 1.2f, 0.107f}, 0.003f, 0.004f},
                               {{0.012f, 1.3f, 0.113f}, 0.003f, 0.004f},
                               {{0.01f, 1.4f, 0.093f}, 0.003f, 0.004f}},
                              d.top * 0.3f, {1, 0, 0}, {0, 0, 1}, 8),
                         trunk);
                for (const auto& [y, z] : {std::pair{1.06f, 0.098f}, std::pair{1.15f, 0.101f},
                                           std::pair{1.24f, 0.11f}, std::pair{1.33f, 0.108f}})
                    part.add(
                        ellipsoid({-0.022f, y, z}, {0.011f, 0.011f, 0.006f}, glm::vec3(0.1f, 0.06f, 0.05f)),
                        trunk);
            } else { // Open over a shirt
                part.add(tube({{{0, 1.16f, 0.1f}, 0.008f, 0.014f},
                               {{0, 1.24f, 0.109f}, 0.022f, 0.014f},
                               {{0, 1.32f, 0.111f}, 0.034f, 0.013f},
                               {{0, 1.39f, 0.095f}, 0.04f, 0.016f},
                               {{0, 1.44f, 0.066f}, 0.045f, 0.014f}},
                              d.collar, {1, 0, 0}, {0, 0, 1}, 16),
                         trunk);
            }
            part.add(tube({{{0, 1.445f, -0.004f}, 0.062f, 0.06f}, {{0, 1.49f, -0.002f}, 0.058f, 0.056f}},
                          d.collar),
                     Chest);
            part.add(tube({{{0, 1.44f, -0.004f}, 0.05f, 0.05f},
                           {{0, 1.5f, 0.0f}, 0.049f, 0.049f},
                           {{0, 1.58f, 0.008f}, 0.05f, 0.052f}},
                          d.skin * 0.93f),
                     [](const glm::vec3& p) { return between(Neck, Head, smooth(1.5f, 1.57f, p.y)); });
            // What hangs from the waist goes with the legs
            std::vector<Ring> skirt = {{{0, 1.0f, 0}, 0.155f, 0.115f}, {{0, 0.9f, 0}, 0.175f, 0.135f}};
            if (d.longCoat)
                skirt.insert(skirt.end(), {{{0, 0.8f, 0}, 0.19f, 0.15f},
                                           {{0, 0.7f, 0}, 0.202f, 0.16f},
                                           {{0, 0.6f, 0}, 0.21f, 0.165f}});
            else
                skirt.push_back({{0, 0.84f, 0}, 0.18f, 0.14f});
            part.add(tube(skirt, d.top * 0.94f, {1, 0, 0}, {0, 0, 1}, 28), [](const glm::vec3& p) {
                const float down = 0.92f * smooth(0.98f, 0.72f, p.y);
                const float left = smooth(-0.07f, 0.07f, p.x);
                return Weights{
                    {{Hips, 1.0f - down}, {ThighL, down * left}, {ThighR, down * (1.0f - left)}, {0, 0.0f}}};
            });
            for (const float side : {1.0f, -1.0f}) {
                const bool left = side > 0.0f;
                const int shoulder = left ? ShoulderL : ShoulderR, arm = shoulder + 1, forearm = arm + 1,
                          hand = arm + 2, thigh = left ? ThighL : ThighR, shin = thigh + 1, foot = thigh + 2;
                const float x = 0.17f * (0.55f + 0.45f * wide);
                part.add(tube({{{side * x, 1.395f, 0}, 0.056f, 0.062f},
                               {{side * 0.185f, 1.34f, 0}, 0.052f, 0.058f},
                               {{side * 0.19f, 1.24f, 0}, 0.045f, 0.05f},
                               {{side * 0.195f, 1.17f, 0}, 0.042f, 0.045f},
                               {{side * 0.195f, 1.13f, 0}, 0.041f, 0.044f},
                               {{side * 0.196f, 1.09f, 0}, 0.04f, 0.043f},
                               {{side * 0.198f, 1.0f, 0}, 0.036f, 0.038f},
                               {{side * 0.2f, 0.915f, 0}, 0.034f, 0.036f}},
                              d.top * 1.04f),
                         [=](const glm::vec3& p) {
                             if (p.y > 1.25f)
                                 return between(arm, shoulder, 0.35f * smooth(1.36f, 1.45f, p.y));
                             return between(forearm, arm, smooth(1.08f, 1.18f, p.y));
                         });
                // The hand, with its fingers a little bent
                part.add(ellipsoid({side * 0.202f, 0.852f, 0.004f}, {0.016f, 0.045f, 0.036f}, d.skin), hand);
                for (int i = 0; i < 4; ++i) {
                    const float z = 0.03f - 0.018f * float(i), length = i == 0 || i == 3 ? 0.058f : 0.07f;
                    part.add(tube({{{side * 0.202f, 0.825f, z}, 0.0085f, 0.0085f},
                                   {{side * 0.2f, 0.825f - length * 0.5f, z * 1.05f}, 0.008f, 0.008f},
                                   {{side * 0.19f, 0.825f - length, z}, 0.0065f, 0.0065f}},
                                  d.skin, {1, 0, 0}, {0, 0, 1}, 8),
                             hand);
                }
                part.add(tube({{{side * 0.2f, 0.87f, 0.03f}, 0.011f, 0.012f},
                               {{side * 0.196f, 0.84f, 0.052f}, 0.01f, 0.01f},
                               {{side * 0.19f, 0.81f, 0.058f}, 0.008f, 0.008f}},
                              d.skin, {1, 0, 0}, {0, 0, 1}, 8),
                         hand);
                part.add(tube({{{side * 0.08f, 0.9f, 0}, 0.078f, 0.092f},
                               {{side * 0.09f, 0.75f, 0}, 0.073f, 0.082f},
                               {{side * 0.094f, 0.58f, 0}, 0.06f, 0.066f},
                               {{side * 0.095f, 0.5f, 0}, 0.056f, 0.061f},
                               {{side * 0.095f, 0.42f, 0}, 0.054f, 0.059f},
                               {{side * 0.095f, 0.25f, -0.004f}, 0.05f, 0.054f},
                               {{side * 0.095f, 0.1f, -0.008f}, 0.047f, 0.05f}},
                              d.trousers),
                         [=](const glm::vec3& p) {
                             if (p.y > 0.7f) return between(thigh, Hips, 0.5f * smooth(0.86f, 0.98f, p.y));
                             return between(shin, thigh, smooth(0.43f, 0.57f, p.y));
                         });
                part.add(tube({{{side * 0.095f, 0.05f, -0.05f}, 0.036f, 0.045f},
                               {{side * 0.095f, 0.05f, 0.02f}, 0.041f, 0.046f},
                               {{side * 0.098f, 0.038f, 0.11f}, 0.043f, 0.032f},
                               {{side * 0.1f, 0.032f, 0.155f}, 0.036f, 0.026f}},
                              d.shoes, {1, 0, 0}, {0, 1, 0}),
                         foot);
            }
            return part.out;
        }

        // --- The face
        enum Target : int {
            Blink,
            Squint,
            BrowUp,
            BrowDown,
            BrowSad,
            JawOpen,
            Smile,
            Frown,
            Wide,
            Round,
            TargetCount
        };
        constexpr std::array<const char*, TargetCount> kTargets = {
            "blink", "squint", "browUp", "browDown", "browSad", "jawOpen", "smile", "frown", "wide", "round"};
        using Expression = std::array<float, TargetCount>;

        // A part of the face is made from an expression. The targets are what each one moves of the neutral
        // one
        void addFeature(Part& face, int joint, const std::function<mge::MeshData(const Expression&)>& make) {
            const mge::MeshData neutral = make({});
            for (std::size_t t = 0; t < TargetCount; ++t) {
                Expression one{};
                one[t] = 1.0f;
                const mge::MeshData moved = make(one);
                mge::MorphTarget& target = face.out.targets[t];
                for (std::size_t i = 0; i < neutral.positions.size(); ++i) {
                    target.positions.push_back(moved.positions[i] - neutral.positions[i]);
                    target.normals.push_back(moved.normals[i] - neutral.normals[i]);
                }
            }
            face.add(neutral, joint);
        }

        sdf::Sdf headSdf() {
            sdf::Sdf head = ellipsoidSdf({0, 1.69f, -0.008f}, {0.104f, 0.122f, 0.122f});
            head = sdf::opSmoothUnion(head, ellipsoidSdf({0, 1.6f, 0.03f}, {0.074f, 0.082f, 0.078f}), 0.05f);
            for (const float side : {1.0f, -1.0f}) {
                head = sdf::opSmoothUnion( // Cheeks
                    head, ellipsoidSdf({side * 0.05f, 1.62f, 0.06f}, {0.035f, 0.03f, 0.04f}), 0.03f);
                head = sdf::opSmoothSubtract( // Sockets
                    head, ellipsoidSdf({side * 0.043f, 1.664f, 0.125f}, {0.03f, 0.018f, 0.025f}), 0.02f);
                head = sdf::opSmoothUnion(
                    head, ellipsoidSdf({side * 0.105f, 1.645f, -0.012f}, {0.013f, 0.031f, 0.021f}), 0.008f);
            }
            head = sdf::opSmoothUnion( // Nose
                head, ellipsoidSdf({0, 1.655f, 0.108f}, {0.01f, 0.034f, 0.014f}), 0.014f);
            return sdf::opSmoothUnion(head, ellipsoidSdf({0, 1.632f, 0.118f}, {0.016f, 0.012f, 0.018f}),
                                      0.012f);
        }

        // How far to the front the skin is
        float skinAt(const sdf::Sdf& head, float x, float y) {
            float z = 0.3f;
            for (int i = 0; i < 64; ++i) z -= head({x, y, z}) * 0.8f;
            return z;
        }

        mge::MeshData eyeball(const glm::vec3& center, const PersonDesc& d) {
            struct Band {
                float angle; // From the pupil
                glm::vec3 color;
            };
            const glm::vec3 white(0.9f, 0.88f, 0.85f), black(0.01f);
            const std::array<Band, 10> bands = {{{0.5f, black},
                                                 {12.0f, black},
                                                 {12.0f, d.eyes * 1.3f},
                                                 {24.0f, d.eyes},
                                                 {24.0f, d.eyes * 0.3f},
                                                 {28.0f, d.eyes * 0.3f},
                                                 {28.0f, white},
                                                 {50.0f, white},
                                                 {80.0f, white * 0.9f},
                                                 {110.0f, white * 0.8f}}};
            mge::MeshData mesh;
            constexpr int kSides = 24;
            for (const Band& band : bands)
                for (int i = 0; i < kSides; ++i) {
                    const float turn = glm::two_pi<float>() * float(i) / kSides, a = glm::radians(band.angle);
                    const glm::vec3 n(std::sin(a) * std::cos(turn), std::sin(a) * std::sin(turn),
                                      std::cos(a));
                    mesh.addVertex(center + n * 0.0245f, n, glm::vec4(band.color, 1.0f));
                }
            for (std::uint32_t r = 0; r + 1 < bands.size(); ++r)
                for (std::uint32_t i = 0; i < kSides; ++i) {
                    const std::uint32_t j = (i + 1) % kSides;
                    mesh.addQuad(r * kSides + i, (r + 1) * kSides + i, (r + 1) * kSides + j, r * kSides + j);
                }
            return mesh;
        }

        // A piece of a sphere around the eye, from its edge (degrees up from the middle) to the skin
        mge::MeshData eyelid(const glm::vec3& eye, float edge, bool upper, const PersonDesc& d) {
            mge::MeshData mesh;
            constexpr int kColumns = 14, kRows = 7;
            const float back = upper ? 105.0f : -95.0f;
            for (int r = 0; r <= kRows; ++r)
                for (int c = 0; c <= kColumns; ++c) {
                    const float side = -1.0f + 2.0f * float(c) / kColumns;
                    const float corner = 1.0f - side * side; // The edges meet at the corners
                    const float from = -6.0f + (edge + 6.0f) * std::sqrt(std::max(corner, 0.0f));
                    // The first two rows are the lashes
                    const float t = r == 0 ? 0.0f : float(r - 1) / float(kRows - 1);
                    const float up = glm::radians(from + (back - from) * t);
                    const float turn = glm::radians(side * 88.0f);
                    const glm::vec3 n(std::sin(turn), std::cos(turn) * std::sin(up),
                                      std::cos(turn) * std::cos(up));
                    const glm::vec3 color = r > 0 ? d.skin * 0.86f : d.hair * (upper ? 0.5f : 1.5f);
                    const float lash = upper && r == 0 ? 0.0295f : 0.0268f;
                    mesh.addVertex(eye + n * lash, n, glm::vec4(color, 1.0f));
                }
            for (std::uint32_t r = 0; r < kRows; ++r)
                for (std::uint32_t c = 0; c < kColumns; ++c) {
                    const std::uint32_t i = r * (kColumns + 1) + c, above = i + kColumns + 1;
                    if (upper)
                        mesh.addQuad(i, i + 1, above + 1, above);
                    else
                        mesh.addQuad(i, above, above + 1, i + 1);
                }
            return mesh;
        }

        mge::MeshData brow(float side, const Expression& e, const sdf::Sdf& head, const PersonDesc& d) {
            std::vector<Ring> rings;
            for (int i = 0; i <= 5; ++i) {
                const float t = float(i) / 5.0f; // From the nose outwards
                glm::vec3 at(side * (0.018f + 0.056f * t),
                             1.701f + 0.007f * std::sin(0.4f + t * 2.6f) - 0.004f * t, 0.0f);
                at.y += 0.014f * e[BrowUp] - (0.013f - 0.012f * t) * e[BrowDown] +
                        (0.015f - 0.022f * t) * e[BrowSad];
                at.x -= side * (0.005f - 0.003f * t) * (e[BrowDown] + 0.6f * e[BrowSad]);
                at.z = skinAt(head, at.x, at.y) + 0.001f;
                const float thick = (d.longCoat ? 0.0038f : 0.0056f) * (1.0f - 0.55f * t);
                rings.push_back({at, thick, 0.004f});
            }
            return tube(rings, d.hair, {0, 1, 0}, {0, 0, 1}, 8);
        }

        // Lips, and what is between them
        mge::MeshData mouth(const Expression& e, const sdf::Sdf& head, const PersonDesc& d) {
            constexpr int kPoints = 13;
            const float width = 0.027f + 0.007f * e[Wide] + 0.006f * e[Smile] - 0.011f * e[Round];
            const float open = 0.026f * e[JawOpen] + 0.012f * e[Round];
            const float forward = 0.009f * e[Round];
            std::vector<glm::vec3> upper, lower;
            for (int i = 0; i < kPoints; ++i) {
                const float s = -1.0f + 2.0f * float(i) / (kPoints - 1);
                const float middle = 1.0f - s * s;
                const float x = width * s;
                const float y = 1.5905f + (0.011f * e[Smile] - 0.01f * e[Frown]) * (1.0f - middle) +
                                0.002f * e[Frown] * middle;
                const float z = skinAt(head, x, y) + forward * (0.4f + 0.6f * middle);
                upper.push_back({x, y + 0.2f * open * middle, z});
                lower.push_back({x, y - open * std::sqrt(middle), z - 0.25f * open * middle});
            }
            mge::MeshData mesh;
            // Dark, with the upper teeth
            for (int i = 0; i < kPoints; ++i) {
                const std::size_t p = std::size_t(i);
                const float s = -1.0f + 2.0f * float(i) / (kPoints - 1);
                const glm::vec3 front(0.0f, 0.0f, 0.0022f);
                const glm::vec3 teeth = upper[p] + (lower[p] - upper[p]) * 0.38f;
                const glm::vec4 ivory(glm::vec3(0.78f, 0.75f, 0.7f) * (1.0f - 0.5f * s * s), 1.0f),
                    dark(0.09f, 0.02f, 0.02f, 1.0f);
                for (const auto& [at, color] : {std::pair{upper[p], ivory}, std::pair{teeth, ivory},
                                                std::pair{teeth, dark}, std::pair{lower[p], dark}})
                    mesh.addVertex(at + front, {0, 0, 1}, color);
            }
            for (std::uint32_t i = 0; i + 1 < kPoints; ++i)
                for (const std::uint32_t row : {0u, 2u})
                    mesh.addQuad(i * 4 + row, i * 4 + row + 1, i * 4 + row + 5, i * 4 + row + 4);
            const auto lip = [&](const std::vector<glm::vec3>& points, float up, float thick, float shade) {
                std::vector<Ring> rings;
                for (int i = 0; i < kPoints; ++i) {
                    const float s = -1.0f + 2.0f * float(i) / (kPoints - 1);
                    const float r = thick * (0.35f + 0.65f * std::sqrt(1.0f - s * s));
                    rings.push_back({points[std::size_t(i)] + glm::vec3(0, up * r, 0.0012f), r, 0.0045f});
                }
                mge::appendMesh(mesh, tube(rings, d.lips * shade, {0, 1, 0}, {0, 0, 1}, 8));
            };
            lip(upper, 0.85f, 0.0036f, 0.9f);
            lip(lower, -0.85f, 0.0046f, 1.05f);
            return mesh;
        }

        mge::GltfPrimitive face(const PersonDesc& d) {
            Part part;
            part.out.targets.resize(TargetCount);
            const sdf::Sdf head = headSdf();
            const mge::MeshData skull = sdf::surfaceNets(
                head, mge::Aabb({-0.14f, 1.49f, -0.16f}, {0.14f, 1.84f, 0.17f}), 58, glm::vec4(d.skin, 1.0f));
            addFeature(part, Head, [&](const Expression& e) {
                mge::MeshData mesh = skull;
                for (std::size_t i = 0; i < mesh.positions.size(); ++i) {
                    glm::vec3& p = mesh.positions[i];
                    const float side = p.x < 0.0f ? -1.0f : 1.0f;
                    // The chin goes down and back; cheeks rise with a smile
                    const float chin = smooth(1.595f, 1.565f, p.y) * smooth(-0.03f, 0.05f, p.z);
                    const float cheek = std::exp(-glm::dot(p - glm::vec3(side * 0.055f, 1.62f, 0.09f),
                                                           p - glm::vec3(side * 0.055f, 1.62f, 0.09f)) /
                                                 0.0008f);
                    p += glm::vec3(0, -0.024f, -0.008f) * chin * e[JawOpen];
                    p += glm::vec3(side * 0.003f, 0.006f, 0.005f) * cheek * (e[Smile] + 0.6f * e[Squint]);
                    if (glm::length(glm::vec2(p.x, p.y - 1.6f)) < 0.07f && p.z > 0.05f) // Rosy
                        mesh.colors[i] *= glm::vec4(1.0f, 1.0f - 0.12f * cheek, 1.0f - 0.1f * cheek, 1.0f);
                }
                return mesh;
            });
            for (const float side : {1.0f, -1.0f}) {
                const int joint = side > 0.0f ? EyeL : EyeR;
                const glm::vec3 eye = kBones[std::size_t(joint)].at;
                addFeature(part, joint, [&](const Expression&) { return eyeball(eye, d); });
                addFeature(part, Head, [&](const Expression& e) {
                    return eyelid(eye, 17.0f - 29.0f * e[Blink] - 9.0f * e[Squint] + 7.0f * e[BrowUp], true,
                                  d);
                });
                addFeature(part, Head, [&](const Expression& e) {
                    return eyelid(eye, -24.0f + 11.0f * e[Blink] + 10.0f * e[Squint] + 5.0f * e[Smile], false,
                                  d);
                });
                addFeature(part, Head, [&](const Expression& e) { return brow(side, e, head, d); });
            }
            addFeature(part, Head, [&](const Expression& e) { return mouth(e, head, d); });

            // Hair: a larger skull without the face
            const float deep = d.ponytail ? 0.116f : 0.112f;
            sdf::Sdf hair = ellipsoidSdf({0, 1.698f, -0.018f}, {deep, 0.131f, 0.13f});
            const sdf::Sdf front = d.ponytail ? ellipsoidSdf({0.012f, 1.61f, 0.13f}, {0.094f, 0.135f, 0.118f})
                                              : ellipsoidSdf({0, 1.6f, 0.14f}, {0.105f, 0.152f, 0.13f});
            hair = sdf::opSmoothSubtract(hair, front, 0.012f);
            hair = sdf::opSmoothSubtract( // Above the neck
                hair, ellipsoidSdf({0, 1.53f, -0.02f}, {0.15f, 0.075f, d.ponytail ? 0.09f : 0.2f}), 0.02f);
            for (const float side : {1.0f, -1.0f})
                hair = sdf::opSmoothSubtract(
                    hair, ellipsoidSdf({side * 0.12f, 1.64f, 0.0f}, {0.04f, 0.04f, 0.03f}), 0.01f);
            const mge::MeshData cut = sdf::surfaceNets(
                hair, mge::Aabb({-0.14f, 1.52f, -0.17f}, {0.14f, 1.85f, 0.14f}), 50, glm::vec4(d.hair, 1.0f));
            addFeature(part, Head, [&](const Expression&) { return cut; });
            if (d.ponytail) {
                const mge::MeshData tail = tube({{{0, 1.735f, -0.125f}, 0.022f, 0.022f},
                                                 {{0, 1.715f, -0.155f}, 0.03f, 0.028f},
                                                 {{0, 1.66f, -0.172f}, 0.036f, 0.031f},
                                                 {{0, 1.58f, -0.178f}, 0.035f, 0.028f},
                                                 {{0, 1.5f, -0.18f}, 0.028f, 0.022f},
                                                 {{0, 1.42f, -0.176f}, 0.016f, 0.013f},
                                                 {{0, 1.37f, -0.17f}, 0.006f, 0.005f}},
                                                d.hair * 1.15f, {1, 0, 0}, {0, 0, 1}, 14);
                part.add(tail, [](const glm::vec3& p) {
                    if (p.y > 1.6f) return between(Hair2, Hair1, smooth(1.57f, 1.65f, p.y));
                    return between(Hair3, Hair2, smooth(1.45f, 1.53f, p.y));
                });
                for (mge::MorphTarget& target : part.out.targets) {
                    target.positions.resize(part.out.mesh.vertexCount());
                    target.normals.resize(part.out.mesh.vertexCount());
                }
            }
            return part.out;
        }

        // --- Clips: poses of a moment, in degrees around x, y and z
        struct Posed {
            std::array<glm::vec3, JointCount> turn{};
            glm::vec3 hips{0.0f}; // Moved from where they are when standing
        };
        Posed mix(const Posed& a, const Posed& b, float t) {
            Posed out;
            for (std::size_t i = 0; i < out.turn.size(); ++i) out.turn[i] = glm::mix(a.turn[i], b.turn[i], t);
            out.hips = glm::mix(a.hips, b.hips, t);
            return out;
        }
        float wave(float t, float period, float phase = 0.0f) {
            return std::sin(glm::two_pi<float>() * (t / period + phase));
        }
        // Left and right, mirrored
        void both(Posed& pose, int left, int right, const glm::vec3& degrees) {
            pose.turn[std::size_t(left)] += degrees;
            pose.turn[std::size_t(right)] += glm::vec3(degrees.x, -degrees.y, -degrees.z);
        }

        Posed standing(float t) { // All loops of 4 seconds breathe the same
            Posed p;
            p.turn[Spine] = {1.0f + 0.6f * wave(t, 4.0f), 0.0f, 0.5f * wave(t, 4.0f, 0.25f)};
            p.turn[Chest] = {-1.2f * wave(t, 4.0f), 0.0f, 0.0f};
            p.turn[Neck] = {4.0f, 0.0f, 0.0f};
            p.turn[Head] = {-3.0f + 0.6f * wave(t, 4.0f, 0.1f), 0.0f, 0.0f};
            both(p, ArmL, ArmR, {2.0f, 0.0f, 7.0f + 0.8f * wave(t, 4.0f)});
            both(p, ForearmL, ForearmR, {-14.0f, 0.0f, -3.0f});
            p.hips.y = -0.003f + 0.003f * wave(t, 4.0f);
            return p;
        }
        Posed sitting(float t) {
            Posed p = standing(t);
            p.hips += glm::vec3(0.0f, -0.4f, 0.0f);
            both(p, ThighL, ThighR, {-84.0f, 0.0f, 3.0f});
            both(p, ShinL, ShinR, {80.0f, 0.0f, 0.0f});
            both(p, FootL, FootR, {4.0f, 0.0f, 0.0f});
            p.turn[Spine].x += 7.0f;
            p.turn[Neck].x += 5.0f;
            both(p, ArmL, ArmR, {-22.0f, 0.0f, 2.0f}); // Hands on the lap
            both(p, ForearmL, ForearmR, {-46.0f, -30.0f, 0.0f});
            return p;
        }
        Posed standingUp(float t) {
            Posed p = mix(sitting(0.0f), standing(0.0f), smooth(0.25f, 1.3f, t));
            const float lean = std::sin(glm::pi<float>() * smooth(0.0f, 1.15f, t));
            p.turn[Hips].x += 26.0f * lean;
            p.turn[Neck].x -= 14.0f * lean;
            both(p, ThighL, ThighR, {-26.0f * lean, 0.0f, 0.0f});
            both(p, ArmL, ArmR, {10.0f * lean, 0.0f, 0.0f});
            return p;
        }
        Posed walking(float t) { // A second for both steps
            Posed p;
            for (const int side : {0, 1}) {
                const float phase = side == 0 ? 0.0f : 0.5f;
                const std::size_t thigh = side == 0 ? ThighL : ThighR, arm = side == 0 ? ArmL : ArmR;
                const float swing = wave(t, 1.0f, phase);
                p.turn[thigh].x = -4.0f - 24.0f * swing;
                // The knee bends while the leg goes forwards
                p.turn[thigh + 1].x =
                    6.0f + 44.0f * std::pow(std::max(wave(t, 1.0f, phase + 0.2f), 0.0f), 1.5f);
                p.turn[thigh + 2].x = -p.turn[thigh].x * 0.3f - p.turn[thigh + 1].x * 0.25f;
                p.turn[arm] = {20.0f * swing, 0.0f, side == 0 ? 6.0f : -6.0f};
                p.turn[arm + 1].x = -20.0f - 8.0f * swing;
            }
            p.turn[Hips].y = 5.0f * wave(t, 1.0f);
            p.turn[Chest].y = -9.0f * wave(t, 1.0f);
            p.turn[Head].y = 4.0f * wave(t, 1.0f);
            p.turn[Spine].x = 4.0f;
            p.hips.y = -0.022f + 0.014f * wave(t, 0.5f, 0.1f);
            return p;
        }
        Posed waving(float t) {
            const float up = smooth(0.0f, 0.45f, t) * smooth(2.4f, 1.9f, t);
            Posed p = standing(0.0f), raised = p;
            raised.turn[ArmR] = {-30.0f, 0.0f, -62.0f};
            raised.turn[ForearmR] = {-30.0f, 0.0f, -78.0f + 16.0f * wave(t, 0.55f)};
            raised.turn[HandR] = {0.0f, 0.0f, 10.0f * wave(t, 0.55f, -0.15f)};
            raised.turn[Head].z = 4.0f;
            return mix(p, raised, up);
        }
        Posed nodding(float t) {
            Posed p = standing(0.0f);
            const float fade = smooth(0.0f, 0.15f, t) * smooth(1.0f, 0.8f, t);
            p.turn[Head].x += 9.0f * fade * std::max(wave(t, 0.5f, -0.05f), -0.3f);
            p.turn[Neck].x += 3.0f * fade * std::max(wave(t, 0.5f, -0.1f), -0.3f);
            return p;
        }

        void addClip(mge::GltfModel& model, const char* name, float duration, int keys,
                     const std::function<Posed(float)>& pose) {
            mge::GltfAnimation out;
            out.name = name;
            out.channels.resize(std::size_t(JointCount) + 1);
            for (std::size_t j = 0; j < out.channels.size(); ++j) {
                out.channels[j].node = j < JointCount ? static_cast<int>(j) : int(Hips);
                out.channels[j].path =
                    j < JointCount ? mge::GltfAnimationPath::Rotation : mge::GltfAnimationPath::Translation;
            }
            for (int k = 0; k <= keys; ++k) {
                const float t = duration * float(k) / float(keys);
                const Posed p = pose(t);
                for (std::size_t j = 0; j < JointCount; ++j) {
                    const glm::quat q(glm::radians(p.turn[j]));
                    out.channels[j].times.push_back(t);
                    out.channels[j].values.push_back({q.x, q.y, q.z, q.w});
                }
                out.channels.back().times.push_back(t);
                out.channels.back().values.push_back(glm::vec4(kBones[Hips].at + p.hips, 0.0f));
            }
            model.animations.push_back(std::move(out));
        }

    } // namespace

    mge::GltfModel person(const PersonDesc& desc) {
        mge::GltfModel model;
        mge::GltfSkin skin;
        skin.name = "person";
        for (std::size_t j = 0; j < JointCount; ++j) {
            const Bone& bone = kBones[j];
            mge::GltfNode node;
            node.name = bone.name;
            node.transform.position =
                bone.parent < 0 ? bone.at : bone.at - kBones[std::size_t(bone.parent)].at;
            model.nodes.push_back(node);
            if (bone.parent >= 0)
                model.nodes[std::size_t(bone.parent)].children.push_back(static_cast<int>(j));
            skin.joints.push_back(static_cast<int>(j));
            skin.inverseBindMatrices.push_back(glm::translate(glm::mat4(1.0f), -bone.at));
        }
        model.skins.push_back(skin);

        mge::GltfMaterial cloth;
        cloth.metallicFactor = 0.0f;
        cloth.roughnessFactor = 0.85f;
        mge::GltfMaterial complexion = cloth;
        complexion.roughnessFactor = 0.55f;
        model.materials = {cloth, complexion};
        mge::GltfScene scene;
        scene.rootNodes.push_back(Hips);
        for (const bool head : {false, true}) {
            mge::GltfMesh mesh;
            mesh.name = head ? "face" : "body";
            mesh.primitives.push_back(head ? face(desc) : body(desc));
            mesh.primitives[0].materialIndex = head ? 1 : 0;
            if (head) {
                mesh.targetNames.assign(kTargets.begin(), kTargets.end());
                mesh.weights.assign(TargetCount, 0.0f);
            }
            mge::GltfNode node;
            node.name = mesh.name;
            node.meshIndex = static_cast<int>(model.meshes.size());
            node.skinIndex = 0;
            scene.rootNodes.push_back(static_cast<int>(model.nodes.size()));
            model.nodes.push_back(node);
            model.meshes.push_back(std::move(mesh));
        }
        model.scenes.push_back(scene);
        model.defaultScene = 0;

        addClip(model, "idle", 4.0f, 16, standing);
        addClip(model, "sit", 4.0f, 16, sitting);
        addClip(model, "stand_up", 1.4f, 14, standingUp);
        addClip(model, "walk", 1.0f, 20, walking);
        addClip(model, "wave", 2.4f, 36, waving);
        addClip(model, "nod", 1.0f, 20, nodding);
        return model;
    }

} // namespace last_train
