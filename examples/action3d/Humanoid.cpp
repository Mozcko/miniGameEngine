#include "Humanoid.h"

#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>

namespace action3d {

    namespace {
        // Bones: index in the skin, node index, parent node, local position
        constexpr int kHips = 0, kSpine = 1, kHead = 2, kArmL = 3, kArmR = 4, kLegL = 5, kLegR = 6,
                      kSword = 7, kBoneCount = 8;
        constexpr int kFirstBoneNode = 1; // Node 0 is the armature

        glm::vec4 quat(const glm::vec3& axis, float degrees) {
            const glm::quat q = glm::angleAxis(glm::radians(degrees), glm::normalize(axis));
            return {q.x, q.y, q.z, q.w};
        }

        struct ClipBuilder {
            mge::GltfAnimation anim;
            void rotation(int bone, std::vector<float> times, const glm::vec3& axis,
                          std::vector<float> degrees) {
                mge::GltfAnimationChannel c;
                c.node = kFirstBoneNode + bone;
                c.path = mge::GltfAnimationPath::Rotation;
                c.times = std::move(times);
                for (float d : degrees) c.values.push_back(quat(axis, d));
                anim.channels.push_back(std::move(c));
            }
            void translation(int bone, std::vector<float> times, std::vector<glm::vec3> positions) {
                mge::GltfAnimationChannel c;
                c.node = kFirstBoneNode + bone;
                c.path = mge::GltfAnimationPath::Translation;
                c.times = std::move(times);
                for (const glm::vec3& p : positions) c.values.emplace_back(p, 0.0f);
                anim.channels.push_back(std::move(c));
            }
        };
    } // namespace

    mge::GltfModel buildHumanoid(const HumanoidStyle& style) {
        const float w = style.bulk;
        // Bind pose (model space, character facing +z)
        const std::array<glm::vec3, kBoneCount> joint = {{{0, 1.0f, 0},
                                                          {0, 1.25f, 0},
                                                          {0, 1.6f, 0},
                                                          {-0.28f * w, 1.55f, 0},
                                                          {0.28f * w, 1.55f, 0},
                                                          {-0.12f * w, 1.0f, 0},
                                                          {0.12f * w, 1.0f, 0},
                                                          {0.3f * w, 1.0f, 0.05f}}};
        const std::array<int, kBoneCount> parent = {-1, kHips, kSpine, kSpine, kSpine, kHips, kHips, kArmR};

        mge::GltfPrimitive prim;
        auto part = [&](int bone, const glm::vec3& center, const glm::vec3& size, const glm::vec4& color) {
            mge::MeshData box = mge::primitives::box(size, color);
            const std::size_t first = prim.mesh.positions.size();
            for (glm::vec3& p : box.positions) p += center;
            const auto base = static_cast<std::uint32_t>(first);
            prim.mesh.positions.insert(prim.mesh.positions.end(), box.positions.begin(), box.positions.end());
            prim.mesh.normals.insert(prim.mesh.normals.end(), box.normals.begin(), box.normals.end());
            prim.mesh.colors.insert(prim.mesh.colors.end(), box.colors.begin(), box.colors.end());
            prim.mesh.uvs.insert(prim.mesh.uvs.end(), box.uvs.begin(), box.uvs.end());
            for (std::uint32_t i : box.indices) prim.mesh.indices.push_back(base + i);
            for (std::size_t i = 0; i < box.positions.size(); ++i) {
                prim.joints.emplace_back(std::uint16_t(bone), 0, 0, 0);
                prim.weights.emplace_back(1.0f, 0.0f, 0.0f, 0.0f);
            }
        };
        part(kHips, {0, 1.0f, 0}, {0.36f * w, 0.2f, 0.22f * w}, style.legs);
        part(kSpine, {0, 1.38f, 0}, {0.42f * w, 0.44f, 0.24f * w}, style.body);
        part(kHead, {0, 1.74f, 0}, {0.26f, 0.28f, 0.26f}, style.skin);
        part(kHead, {0, 1.72f, 0.13f}, {0.18f, 0.06f, 0.02f}, glm::vec4(0.1f, 0.1f, 0.12f, 1.0f)); // Eyes
        part(kArmL, {-0.32f * w, 1.28f, 0}, {0.12f * w, 0.56f, 0.12f * w}, style.body);
        part(kArmR, {0.32f * w, 1.28f, 0}, {0.12f * w, 0.56f, 0.12f * w}, style.body);
        part(kLegL, {-0.12f * w, 0.5f, 0}, {0.15f * w, 0.98f, 0.16f * w}, style.legs);
        part(kLegR, {0.12f * w, 0.5f, 0}, {0.15f * w, 0.98f, 0.16f * w}, style.legs);
        part(kSword, {0.32f * w, 1.0f, 0.5f}, {0.05f, 0.05f, 0.85f}, style.blade);
        part(kSword, {0.32f * w, 1.0f, 0.1f}, {0.2f, 0.05f, 0.05f},
             glm::vec4(0.4f, 0.3f, 0.15f, 1.0f)); // Guard

        mge::GltfModel model;
        mge::GltfMesh mesh;
        mesh.primitives.push_back(std::move(prim));
        model.meshes.push_back(std::move(mesh));
        model.nodes.resize(kFirstBoneNode + kBoneCount + 1);
        model.nodes[0].name = "Character";
        mge::GltfSkin skin;
        for (int b = 0; b < kBoneCount; ++b) {
            mge::GltfNode& node = model.nodes[std::size_t(kFirstBoneNode + b)];
            node.transform.position =
                parent[std::size_t(b)] < 0
                    ? joint[std::size_t(b)]
                    : joint[std::size_t(b)] - joint[std::size_t(parent[std::size_t(b)])];
            const int parentNode = parent[std::size_t(b)] < 0 ? 0 : kFirstBoneNode + parent[std::size_t(b)];
            model.nodes[std::size_t(parentNode)].children.push_back(kFirstBoneNode + b);
            skin.joints.push_back(kFirstBoneNode + b);
            skin.inverseBindMatrices.push_back(
                glm::inverse(glm::translate(glm::mat4(1.0f), joint[std::size_t(b)])));
        }
        const int meshNode = kFirstBoneNode + kBoneCount;
        model.nodes[std::size_t(meshNode)].name = "Body";
        model.nodes[std::size_t(meshNode)].meshIndex = 0;
        model.nodes[std::size_t(meshNode)].skinIndex = 0;
        model.nodes[0].children.push_back(meshNode);
        model.skins.push_back(skin);

        const glm::vec3 x{1, 0, 0}, y{0, 1, 0};
        std::array<ClipBuilder, kClipCount> clips;
        // Idle: breathing
        clips[kIdle].rotation(kSpine, {0.0f, 1.0f, 2.0f}, x, {0.0f, 3.0f, 0.0f});
        clips[kIdle].rotation(kArmL, {0.0f, 1.0f, 2.0f}, x, {0.0f, -4.0f, 0.0f});
        clips[kIdle].rotation(kArmR, {0.0f, 1.0f, 2.0f}, x, {-10.0f, -14.0f, -10.0f});
        // Run: legs and arms swing, leaning forward
        clips[kRun].rotation(kLegL, {0.0f, 0.3f, 0.6f}, x, {-35.0f, 35.0f, -35.0f});
        clips[kRun].rotation(kLegR, {0.0f, 0.3f, 0.6f}, x, {35.0f, -35.0f, 35.0f});
        clips[kRun].rotation(kArmL, {0.0f, 0.3f, 0.6f}, x, {30.0f, -30.0f, 30.0f});
        clips[kRun].rotation(kArmR, {0.0f, 0.3f, 0.6f}, x, {-40.0f, -10.0f, -40.0f});
        clips[kRun].rotation(kSpine, {0.0f, 0.6f}, x, {10.0f, 10.0f});
        clips[kRun].translation(kHips, {0.0f, 0.15f, 0.3f, 0.45f, 0.6f},
                                {{0, 1.0f, 0}, {0, 1.05f, 0}, {0, 1.0f, 0}, {0, 1.05f, 0}, {0, 1.0f, 0}});
        // Roll: a forward flip, low to the ground
        clips[kRoll].rotation(kHips, {0.0f, 0.15f, 0.3f, 0.45f, 0.6f}, x,
                              {0.0f, 90.0f, 180.0f, 270.0f, 360.0f});
        clips[kRoll].translation(kHips, {0.0f, 0.3f, 0.6f}, {{0, 1.0f, 0}, {0, 0.45f, 0}, {0, 1.0f, 0}});
        clips[kRoll].rotation(kLegL, {0.0f, 0.3f, 0.6f}, x, {0.0f, -80.0f, 0.0f});
        clips[kRoll].rotation(kLegR, {0.0f, 0.3f, 0.6f}, x, {0.0f, -80.0f, 0.0f});
        // Light attack: raise (to 0.15 s), slash through the hit window (0.15–0.3 s), recover
        clips[kLight].rotation(kArmR, {0.0f, 0.15f, 0.3f, 0.55f}, x, {-10.0f, -120.0f, 30.0f, -10.0f});
        clips[kLight].rotation(kSpine, {0.0f, 0.15f, 0.3f, 0.55f}, y, {0.0f, 20.0f, -25.0f, 0.0f});
        // Heavy attack: big windup (to 0.45 s), slam through 0.45–0.65 s
        clips[kHeavy].rotation(kArmR, {0.0f, 0.45f, 0.65f, 1.0f}, x, {-10.0f, -170.0f, 50.0f, -10.0f});
        clips[kHeavy].rotation(kArmL, {0.0f, 0.45f, 0.65f, 1.0f}, x, {0.0f, -120.0f, 30.0f, 0.0f});
        clips[kHeavy].rotation(kSpine, {0.0f, 0.45f, 0.65f, 1.0f}, x, {0.0f, -15.0f, 30.0f, 0.0f});
        // Hit: knocked back
        clips[kHit].rotation(kSpine, {0.0f, 0.1f, 0.4f}, x, {0.0f, -25.0f, 0.0f});
        clips[kHit].rotation(kHead, {0.0f, 0.1f, 0.4f}, x, {0.0f, -20.0f, 0.0f});
        // Death: falls backwards
        clips[kDeath].rotation(kHips, {0.0f, 0.6f, 1.2f}, x, {0.0f, -60.0f, -90.0f});
        clips[kDeath].translation(kHips, {0.0f, 0.6f, 1.2f}, {{0, 1.0f, 0}, {0, 0.6f, 0}, {0, 0.25f, 0}});
        const char* names[kClipCount] = {"Idle", "Run", "Roll", "Light", "Heavy", "Hit", "Death"};
        for (int c = 0; c < kClipCount; ++c) {
            clips[std::size_t(c)].anim.name = names[c];
            model.animations.push_back(std::move(clips[std::size_t(c)].anim));
        }
        mge::GltfScene scene;
        scene.rootNodes = {0};
        model.scenes.push_back(scene);
        model.defaultScene = 0;
        return model;
    }

} // namespace action3d
