#pragma once

#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Animator.h>
#include <mge/core/anim/Skeleton.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/type_precision.hpp>

namespace mge {

    class JobSystem;
    class Registry;
    class World;

    // Characters made of pieces of a picture on a skeleton (#534). A Rig2D is what an artist or the code
    // makes (bones, pieces, clips; one for all characters that look like it), a RigPlayer2D is one of them
    // moving, and drawRig2D (mge_graphics) puts it on a Batch2D. The bones are the Skeleton of 3D models, so
    // AnimationClip, Animator and blendPoses work with them.
    //
    // Pixels with y down, as in Batch2D; angles in radians, clockwise on the screen; a bone points along its
    // own x. 2D places and turns are a mat3x2: `m * glm::vec3(point, 1)`.

    glm::quat rotationFromAngle2D(float angle); // Transform::rotation of a joint
    float angleFromRotation2D(const glm::quat& rotation);
    glm::mat3x2 affine2D(const glm::vec2& position, float angle, const glm::vec2& scale = glm::vec2(1.0f));
    glm::mat3x2 combine2D(const glm::mat3x2& outer, const glm::mat3x2& inner); // inner first
    glm::mat3x2 inverse2D(const glm::mat3x2& matrix); // Of one that flattens everything: all zeros
    inline glm::vec2 transformPoint2D(const glm::mat3x2& matrix, const glm::vec2& point) {
        return matrix * glm::vec3(point, 1.0f);
    }

    // A picture cut from the texture: a rectangle or a mesh. On one bone (that of its slot; `vertices` in the
    // bone's space), or, when it has `binds`, bending with up to four per vertex (`vertices` where they are
    // when the skeleton rests)
    struct RigPiece2D {
        struct Bind {
            int joint = 0;
            glm::mat3x2 inverse{1.0f}; // From the rig's space to the joint's, at rest
        };

        std::string name;
        std::vector<glm::vec2> vertices;
        std::vector<glm::vec2> uvs;         // As in Texture2D: v up, (0, 0) = bottom-left of the image
        std::vector<std::uint16_t> indices; // Triangles
        std::vector<Bind> binds;
        std::vector<glm::u8vec4> influences; // Per vertex: indices in `binds`...
        std::vector<glm::vec4> weights;      // ...and how much of each (they add up to 1)

        // A rectangle of `size` pixels. `pivot` is the place in it (0..1, y down) that `place` puts in the
        // bone's space. The uvs as those of a sprite (SpriteSheet::uv)
        static RigPiece2D image(std::string name, const glm::vec2& size, const glm::vec2& uvMin,
                                const glm::vec2& uvMax, const glm::vec2& pivot = glm::vec2(0.5f),
                                const glm::mat3x2& place = glm::mat3x2(1.0f));
        bool skinned() const { return !binds.empty(); }
    };

    // A place of the character that shows one piece at a time (a hand: open, fist, holding a sword)
    struct RigSlot2D {
        std::string name;
        int joint = 0;
        glm::vec4 color{1.0f};
        int shown = 0; // At rest: number in the slot's list of pieces, -1 = nothing
    };

    // Which pieces each slot has to choose from. What a skin leaves empty comes from the first one
    struct RigSkin2D {
        std::string name;
        std::vector<std::vector<int>> pieces; // By slot; indices in Rig2D::pieces, -1 = nothing
    };

    // A joint that turns to reach for a point, after the clips
    struct RigGoal2D {
        int joint = -1;
        glm::vec2 target{0.0f};   // In the rig's space
        int targetJoint = -1;     // Its place instead of `target`
        bool twoBones = false;    // Its parent turns too, so that its tip gets there (an arm, a leg)
        bool bendPositive = true; // Which way that elbow or knee goes
        float weight = 1.0f;
        // Without twoBones: what goes to the target, as an angle from the bone (the eyes of a head whose bone
        // points up), and how far it may turn from where the clips have it
        float facing = 0.0f;
        float maxTurn = 3.14159265f;
    };

    // What a clip does besides moving joints
    struct RigTracks2D {
        struct Pieces {
            int slot = 0;
            std::vector<float> times;
            std::vector<int> shown; // Number in the slot's list, -1 = nothing
        };
        struct Colors {
            int slot = 0;
            std::vector<float> times;
            std::vector<glm::vec4> colors;
        };
        struct Deform {
            int piece = 0;
            std::vector<float> times;
            std::vector<glm::vec2>
                offsets; // Added to the vertices; as many as those per key, one key after another
        };
        struct Order {
            std::vector<float> times;
            std::vector<std::uint16_t> slots; // All of them per key, back to front
        };

        bool loop = true;
        float fadeIn = 0.0f; // Seconds, when the one who plays it doesn't say
        std::vector<Pieces> pieces;
        std::vector<Colors> colors;
        std::vector<Deform> deforms;
        Order order;
        std::vector<AnimatorEventMarker> events;
    };

    struct RigPose2D;

    struct Rig2D {
        std::string name;
        std::string texture; // Path of its picture, if it came from a file
        Skeleton skeleton;
        std::vector<float> lengths;   // Of each joint's bone, along its x
        std::vector<RigSlot2D> slots; // Back to front
        std::vector<RigPiece2D> pieces;
        std::vector<RigSkin2D> skins; // The first one is the usual one
        std::vector<RigGoal2D> goals; // Always there, in this order
        std::vector<AnimationClip> clips;
        std::vector<RigTracks2D> tracks; // As many as clips
        int defaultClip = -1;

        // Call it once everything is in. Fills what was left out (a skin, tracks), and says no, and why, when
        // an index points to nothing: a rig that passes is safe to play and draw.
        bool finish(std::string* error = nullptr);

        int findSlot(std::string_view slotName) const; // -1 if unknown, all of them
        int findSkin(std::string_view skinName) const;
        int findClip(std::string_view clipName) const;
        int findPiece(std::string_view pieceName) const;
        int pieceOf(int skin, int slot, int shown) const; // Index in `pieces`, -1 = nothing
        int deformStart(int piece) const; // Where its offsets are in RigPose2D::deform, -1 = never deformed

        void restPose(int skin, RigPose2D& out) const; // Reuses the memory of `out`

    private:
        std::vector<int> m_deformStarts;
        std::size_t m_deformCount = 0;
    };

    struct RigPose2D {
        Pose joints;
        std::vector<int> pieces;          // By slot: index in Rig2D::pieces, -1 = nothing
        std::vector<glm::vec4> colors;    // By slot
        std::vector<std::uint16_t> order; // Slots, back to front
        std::vector<glm::vec2> deform;    // See Rig2D::deformStart
    };

    // What the clip has something to say about, at `time`; the rest of `pose` stays
    void sampleRig(const Rig2D& rig, int clip, float time, bool loop, int skin, RigPose2D& pose);
    // `pose` moves towards `over`. Joints, colours and shapes little by little; pieces and their order change
    // half way. `mask`: one factor per joint (maskFromJoint), empty = all of them
    void blendRigPoses(const Rig2D& rig, RigPose2D& pose, const RigPose2D& over, float weight,
                       const std::vector<float>& mask = {});
    // The pose of an Animator whose AnimatorState::clip are clips of the rig
    void evaluateRigAnimator(const Animator& animator, const Rig2D& rig, int skin, RigPose2D& pose);
    void applyRigGoal(const Rig2D& rig, const RigGoal2D& goal, Pose& pose);

    // Each joint's place in the rig's space
    void rigJointMatrices(const Rig2D& rig, const Pose& pose, std::vector<glm::mat3x2>& out);
    // The vertices of what a slot shows (nothing: empty). `place`: where the character is
    void rigSlotVertices(const Rig2D& rig, const RigPose2D& pose, const std::vector<glm::mat3x2>& joints,
                         int slot, const glm::mat3x2& place, std::vector<glm::vec2>& out);

    struct RigPlay2D {
        int layer = 0;      // Above 0: over what the lower ones do, only what the clip moves
        float fade = -1.0f; // Seconds to blend in; below 0: what the clip says, or 0.15
        float speed = 1.0f;
        int loop = -1;          // 1 or 0; -1: what the clip says
        std::string_view joint; // Only this joint and those after it (empty: all)
        bool restart = false;   // Even if it is already playing
    };

    // One character: a component, or a member of whatever draws it. Clips play in layers, each blending into
    // the next: `play("run")`, and on top `play("wave", {1})`, which leaves by itself at its end.
    class RigPlayer2D {
    public:
        RigPlayer2D() = default;
        explicit RigPlayer2D(std::shared_ptr<const Rig2D> rig); // Starts with its default clip, if any

        bool valid() const { return static_cast<bool>(m_rig); }
        const Rig2D& rig() const { return *m_rig; }
        const std::shared_ptr<const Rig2D>& sharedRig() const { return m_rig; }

        // false: there is no such clip. One that is already playing goes on (its speed is set)
        bool play(std::string_view clip, const RigPlay2D& options = {});
        bool play(int clip, const RigPlay2D& options = {});
        void stop(int layer = 0, float fade = 0.15f);

        int clip(int layer = 0) const; // The one that is coming in, -1 = none
        bool playing(std::string_view clip, int layer = 0) const;
        float time(int layer = 0) const; // Seconds; of a looping clip in this turn of it
        void setTime(float seconds, int layer = 0);
        void setSpeed(float speed, int layer = 0);
        // Nothing left to play: a one-shot clip at its end, or no clip at all
        bool finished(int layer = 0) const;

        bool setSkin(std::string_view skin);
        int skin() const { return m_skin; }
        // Instead of what the clips show there: any piece of the rig, "" = nothing. clearPiece gives it back
        bool setPiece(std::string_view slot, std::string_view piece);
        void clearPiece(std::string_view slot);
        bool setColor(std::string_view slot, const glm::vec4& color); // On top of the clips' (multiplied)

        // Turns a joint to a point of the rig's space every update: a head that looks, an arm that reaches.
        // One goal per joint; `goal.joint` is filled from the name
        bool setGoal(std::string_view joint, RigGoal2D goal);
        void clearGoal(std::string_view joint);

        void update(float dt);
        const std::vector<std::string>& events() const { return m_events; } // Of the last update
        bool fired(std::string_view event) const;

        const RigPose2D& pose() const { return m_pose; }
        const std::vector<glm::mat3x2>& joints() const { return m_joints; } // In the rig's space
        // In the rig's space; combine2D(place, ...) for the screen. Unknown: identity
        glm::mat3x2 jointMatrix(std::string_view joint) const;
        glm::vec2 jointTip(std::string_view joint) const; // The far end of the bone

    private:
        struct Playing {
            int clip = -1;
            float time = 0.0f;
            float speed = 1.0f;
            bool loop = true;
            float weight = 1.0f; // Over the ones before it
            float fade = 0.0f;   // Seconds from 0 to 1
            bool begun = false;  // The markers at 0 have been told
        };
        struct Layer {
            std::vector<Playing> clips; // The last one is coming in
            std::vector<float> mask;
            int maskJoint = -1;
            float weight = 1.0f; // Of all of it, over the layers below
            float rate = 0.0f;   // Per second: coming in or leaving
        };
        struct Override {
            int slot = 0;
            bool hasPiece = false;
            int piece = -1;
            glm::vec4 color{1.0f};
        };

        const Playing* top(int layer) const;
        Playing* top(int layer);
        Override& overrideOf(int slot);
        void advance(Playing& playing, float dt, bool tell);
        void evaluate();

        std::shared_ptr<const Rig2D> m_rig;
        std::vector<Layer> m_layers;
        std::vector<Override> m_overrides;
        std::vector<RigGoal2D> m_goals;
        std::vector<std::string> m_events;
        RigPose2D m_pose;
        RigPose2D m_below; // What the layers under this one do
        RigPose2D m_sample;
        std::vector<glm::mat3x2> m_joints;
        int m_skin = 0;
    };

    // Every RigPlayer2D of the registry; the same result for any number of threads
    void updateRigPlayers2D(Registry& registry, float dt, JobSystem* jobs = nullptr);
    void addRig2DSystem(World& world); // In the Update phase

} // namespace mge
