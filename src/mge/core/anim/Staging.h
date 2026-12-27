#pragma once

#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Overlay.h>
#include <mge/core/anim/Skeleton.h>
#include <mge/core/ecs/Entity.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/nav/NavMesh.h>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

// Actors that go to their marks (#546): they walk there without sliding their feet, turn to face what they
// have to, and sit down on a bench exactly where it is.
//
//     auto stage = std::make_shared<StageSet>();
//     stage->marks["door"] = {{4, 0, 1}, facing(90)};            // Or MARK_door in a glTF file
//     stage->marks["bench"] = {{0, 0, -2}, facing(0), "sit"};
//     stage->floor = navMesh;                                    // Without one they go straight ahead
//
//     auto moves = std::make_shared<StageMoves>();               // What the character knows, with its clips
//     moves->gaits["walk"] = {"walk"};
//     moves->poses["sit"] = {"sit_down", "sitting", "stand_up"};
//     moves->useClips(model.skins[0].clips, model.skins[0].skeleton);
//     registry.add<Staging>(ana).moves = moves;
//
//     stageWalk(registry, ana, *stage, "bench"); // Stands up if she has to, goes there, turns, sits
//     updateStaging(registry, dt);               // Each frame, before updateSkinnedModels
//
// All that an actor does is a function of the time since it was told to, so a cutscene can go to any moment
// of it. They look along +Z, with y up, and their Transform is that of their feet.
namespace mge {

    class Registry;
    class World;

    glm::quat facing(float yawDegrees); // 0 looks along +Z, 90 along +X
    float yawOf(const glm::quat& rotation);

    struct StageMark {
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f}; // Where one looks from there: its +Z
        std::string pose{};                         // What one does there, of its StageMoves. Empty: stand
    };

    // A place: its marks, and where one can walk
    struct StageSet {
        std::map<std::string, StageMark, std::less<>> marks;
        std::shared_ptr<const NavMesh> floor; // Null: everywhere, in straight lines

        const StageMark* find(std::string_view name) const; // Also as "MARK_door". Null: unknown
        // From one point to another, both included, following the floor up and down. Empty: there is no way
        std::vector<glm::vec3> way(const glm::vec3& from, const glm::vec3& to) const;
    };

    // How somebody walks, runs or limps
    struct StageGait {
        std::string clip;         // Of both steps; it loops
        float speed = 0.0f;       // Metres per second. 0: that of the clip, if its root moves; if not, 1.4
        float ramp = 0.35f;       // Seconds until it goes at that speed, and to stop
        float turnSpeed = 220.0f; // Degrees per second

        // From StageMoves::useClips
        float duration = 1.0f;
        std::vector<float> travel{}; // How far the root is at each moment of the clip, from its start
    };

    // Something one does at a mark: sit, lean, sleep
    struct StagePose {
        std::string enter;    // A clip. Without one, that of `exit` backwards
        std::string loop;     // While it's there
        std::string exit;     // Also backwards that of `enter`. Without any of them, `loop` fades in and out
        float seconds = 0.0f; // Of enter and exit. 0: those of the clips; if there are none, 0.6
        float approach = -1.0f; // Metres in front of the mark, from where one enters. -1: as far as the clip
                                // goes; if its root doesn't move, 0.45

        // From StageMoves::useClips
        glm::vec3 head{0.0f}; // Where it has its head, from where it has it when it stands: lower, if it sits
        float enterSeconds = 0.6f;
        float exitSeconds = 0.6f;
        float enterLength = 0.0f; // Of the clips that they use, forwards or backwards
        float exitLength = 0.0f;
        std::vector<float> enterTravel{}; // From 0 to 1
        std::vector<float> exitTravel{};
    };

    // What a character knows how to do. Several of them can share it
    struct StageMoves {
        std::map<std::string, StageGait, std::less<>> gaits; // "walk" is the usual one
        std::map<std::string, StagePose, std::less<>> poses;
        std::string idle; // A clip for when it stands. Empty: what its Animator does
        // The joint that takes the body with it in the clips; how it goes along the ground is left to the
        // Transform. Empty: the first root of the skeleton
        std::string root;
        std::string head; // Empty: the joint whose name ends in "head"

        // How long the clips take, and how far they go. `scale`: metres of the world for each of the model
        void useClips(const std::vector<AnimationClip>& clips, const Skeleton& skeleton, float scale = 1.0f);
    };

    // ECS component, on the root of a character. It writes its Transform while it goes somewhere, and what it
    // does with its AnimationOverlay
    class Staging {
    public:
        struct Walk {
            std::string_view gait = "walk";
            float seconds = 0.0f; // To be there after this time, however far it is. 0: as long as it takes
            float shortOf = 0.0f; // Metres before the end: to somebody, and not into them
        };
        std::shared_ptr<const StageMoves> moves;
        float blend = 0.25f; // Seconds from what it was doing

        // What to do now, instead of what it was doing. `at`: where it is. false, and a log: it can't
        bool walk(const StageSet& stage, const Transform& at, std::string_view mark, const Walk& how);
        // To a point, and there it turns to `yaw` (degrees); without one, it stays as it arrives
        bool walk(const StageSet& stage, const Transform& at, const glm::vec3& point,
                  std::optional<float> yaw, const Walk& how);
        void turn(const Transform& at, float yaw, float seconds = 0.0f); // On the spot
        void turn(const Transform& at, const glm::vec3& point, float seconds = 0.0f);
        void stand(const Transform& at);   // Out of its pose
        void place(const StageMark& mark); // At once
        void finish();                     // Of what it's doing now: as if the time had passed
        void letGo(); // Something else moves its Transform from now on. It stays in its pose
        void stop();  // Forgets all of it; its Transform stays where it is

        bool busy() const { return m_ordered && m_time < m_plan.duration; } // It is still on its way
        float secondsLeft() const { return busy() ? m_plan.duration - m_time : 0.0f; }
        const std::string& pose() const; // Which it has taken or is taking. Empty: it stands

        // Somebody else says when it is, each frame: a cutscene. Until release(), or until it is told to do
        // something else
        void hold(float sinceOrder);
        void release();
        bool held() const { return m_held; }
        float sinceOrder() const { return m_time; }

        void advance(float dt);
        // Where it is now. `rest`: where it is when it isn't doing anything
        Transform transformAt(const Transform& rest) const;
        glm::vec3 headOffset() const; // In its axes, from where it is when it stands, by its pose
        void write(AnimationOverlay& overlay) const; // Its clips, instead of those that it had put there

        bool ordered() const { return m_ordered; }

    private:
        friend void updateStaging(Registry& registry, float dt);

        struct Plan {
            glm::vec3 from{0.0f}, start{0.0f}, stop{0.0f}, to{0.0f}; // Leaves a pose, walks, takes another
            std::string exit, enter;                                 // The poses
            std::string gait;
            std::vector<glm::vec3> way; // Between start and stop
            std::vector<float> along;   // How far each of its points is
            float yawFrom = 0.0f, yawTo = 0.0f;
            float exitEnd = 0.0f, turnEnd = 0.0f, walkStart = 0.0f, walkEnd = 0.0f;
            float faceStart = 0.0f, faceEnd = 0.0f; // Turns to how it has to be there
            float enterStart = 0.0f, enterEnd = 0.0f;
            float strides = 0.0f; // Seconds of the clip that it takes
            float ramp = 0.0f, pace = 1.0f;
            bool ahead = true;     // Looks where it goes
            float rate = 1.0f;     // Of its time
            float duration = 0.0f; // In seconds of the game
        };
        struct Moment {
            glm::vec3 position{0.0f};
            float yaw = 0.0f;
            float clip = 0.0f; // Of the gait
            float walk = 0.0f; // How much of it
        };

        void order(Plan plan);
        Plan leave(const Transform& at) const; // The start of all plans
        bool go(const StageSet& stage, const Transform& at, const StageMark& to, bool faces, const Walk& how);
        void schedule(Plan& plan, bool faces, float seconds) const;
        Moment momentOf(const Plan& plan, float time) const;
        void play(const Plan& plan, float time, float weight, AnimationOverlay& overlay) const;
        const StageGait& gaitOf(const Plan& plan) const;
        const StagePose* poseOf(const std::string& name) const;

        Plan m_plan, m_before;
        float m_time = 0.0f;
        float m_beforeTime = 0.0f; // Of the one before, when this one started
        bool m_ordered = false;
        bool m_hadBefore = false;
        bool m_held = false;
        bool m_fresh = false;   // Told or released since the last updateStaging
        bool m_settled = false; // It has arrived: the Transform is of the game again
    };

    // The same, for an entity with a Staging and a Transform. false, and a log: it can't
    bool stageWalk(Registry& registry, Entity actor, const StageSet& stage, std::string_view mark,
                   const Staging::Walk& how = {});
    bool stageWalk(Registry& registry, Entity actor, const StageSet& stage, const glm::vec3& point,
                   std::optional<float> yaw = {}, const Staging::Walk& how = {});
    bool stageTurn(Registry& registry, Entity actor, const glm::vec3& point);
    bool stageStand(Registry& registry, Entity actor);
    bool stagePlace(Registry& registry, Entity actor, const StageSet& stage, std::string_view mark);

    // Moves all of them, except those that somebody holds
    void updateStaging(Registry& registry, float dt);
    void addStagingSystem(World& world); // In the Update phase

} // namespace mge
