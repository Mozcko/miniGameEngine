// Characters that go to their marks for Python (#546), like the C API's Staging.cpp
#include "ModelInstance.h"

#include <mge/core/anim/Staging.h>
#include <mge/core/nav/NavMesh.h>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        struct Acting {
            mge::Staging& staging;
            const mge::Transform& at;
        };
        Acting actingOf(const PyModelInstance& self) {
            mge::Registry& registry = self.liveRegistry();
            auto* staging = registry.tryGet<mge::Staging>(self.root());
            const auto* at = registry.tryGet<mge::Transform>(self.root());
            if (!staging || !at) throw EngineError("It has no staging: call set_staging");
            return {*staging, *at};
        }
        mge::Staging* find(const PyModelInstance& self) {
            return self.liveRegistry().tryGet<mge::Staging>(self.root());
        }

        void checkClip(const PyModelInstance& self, const std::string& name) {
            if (name.empty()) return;
            const auto* clips = mge::clipsBelow(self.liveRegistry(), self.root());
            if (!clips || std::none_of(clips->begin(), clips->end(),
                                       [&](const mge::AnimationClip& clip) { return clip.name == name; }))
                throw nb::key_error(("Unknown clip: " + name).c_str());
        }

        // What it knows, and something else
        template <typename Change> void learn(const PyModelInstance& self, Change change) {
            const Acting acting = actingOf(self);
            const auto& known = acting.staging.moves;
            auto moves =
                known ? std::make_shared<mge::StageMoves>(*known) : std::make_shared<mge::StageMoves>();
            change(*moves);
            const auto* clips = mge::clipsBelow(self.liveRegistry(), self.root());
            const mge::Skeleton* skeleton = mge::skeletonBelow(self.liveRegistry(), self.root());
            if (clips && skeleton) moves->useClips(*clips, *skeleton, acting.at.scale.z);
            acting.staging.moves = std::move(moves);
        }

        const mge::StageMark& markOf(const mge::StageSet& stage, const std::string& name) {
            const mge::StageMark* mark = stage.find(name);
            if (!mark) throw nb::key_error(("Unknown mark: " + name).c_str());
            return *mark;
        }

        mge::Staging::Walk walkOf(const Acting& acting, const std::string& gait, float seconds,
                                  float shortOf) {
            const auto& gaits = acting.staging.moves->gaits;
            if (gaits.find(gait) == gaits.end()) throw nb::key_error(("Unknown gait: " + gait).c_str());
            if (!(seconds >= 0.0f) || !(shortOf >= 0.0f)) throw nb::value_error("walk: it can't be negative");
            mge::Staging::Walk how;
            how.gait = gait;
            how.seconds = seconds;
            how.shortOf = shortOf;
            return how;
        }
    } // namespace

    void bindStaging(nb::module_& m, nb::class_<PyModelInstance>& instance) {
        nb::class_<mge::StageSet>(m, "StageSet",
                                  "The marks of a scene, and its floor; see ModelInstance.walk_to_mark.")
            .def(nb::init<>())
            .def(
                "set_mark",
                [](mge::StageSet& self, const std::string& name, const glm::vec3& position, float yaw,
                   const std::string& pose) {
                    if (name.empty()) throw nb::value_error("set_mark: it needs a name");
                    self.marks[name] = {position, mge::facing(yaw), pose};
                },
                nb::arg("name"), nb::arg("position"), nb::arg("yaw") = 0.0f, nb::arg("pose") = "",
                "Adds it, or changes the one with that name. yaw: to where one looks from there, in degrees: "
                "0 "
                "along +Z, 90 along +X. pose: what one does there, of set_staging_pose.")
            .def(
                "set_floor",
                [](mge::StageSet& self, const mge::NavMesh* floor) {
                    self.floor = floor ? std::make_shared<const mge::NavMesh>(*floor) : nullptr;
                },
                nb::arg("floor").none(),
                "Where one can walk, which it copies. None: everywhere, in straight lines.");
        instance
            .def(
                "set_staging",
                [](const PyModelInstance& self, const std::string& idle, const std::string& root) {
                    mge::Registry& registry = self.liveRegistry();
                    const mge::Skeleton* skeleton = mge::skeletonBelow(registry, self.root());
                    if (!root.empty() && (!skeleton || skeleton->find(root) < 0))
                        throw nb::key_error(("Unknown joint: " + root).c_str());
                    checkClip(self, idle);
                    if (auto* staging = find(self))
                        *staging = {};
                    else
                        registry.add<mge::Staging>(self.root());
                    learn(self, [&](mge::StageMoves& moves) {
                        moves.idle = idle;
                        moves.root = root;
                    });
                },
                nb::arg("idle") = "", nb::arg("root") = "",
                "It can go to marks. idle: a clip for when it stands; without it, its animation goes on. "
                "root: "
                "the joint that takes the body with it in the clips; without it, the first one. Raises "
                "KeyError.")
            .def(
                "set_gait",
                [](const PyModelInstance& self, const std::string& name, const std::string& clip,
                   float speed) {
                    if (name.empty() || !(speed >= 0.0f)) throw nb::value_error("set_gait: invalid argument");
                    checkClip(self, clip);
                    learn(self, [&](mge::StageMoves& moves) {
                        mge::StageGait gait;
                        gait.clip = clip;
                        gait.speed = speed;
                        moves.gaits[name] = std::move(gait);
                    });
                },
                nb::arg("name"), nb::arg("clip") = "", nb::arg("speed") = 0.0f,
                "A way to walk; 'walk' is the usual one. clip: of both steps. speed: metres per second; 0: "
                "that of the clip, if its root moves, or 1.4.")
            .def(
                "set_staging_pose",
                [](const PyModelInstance& self, const std::string& name, const std::string& enter,
                   const std::string& loop, const std::string& exit, float approach) {
                    if (name.empty()) throw nb::value_error("set_staging_pose: it needs a name");
                    for (const std::string* clip : {&enter, &loop, &exit}) checkClip(self, *clip);
                    learn(self, [&](mge::StageMoves& moves) {
                        mge::StagePose pose;
                        pose.enter = enter;
                        pose.loop = loop;
                        pose.exit = exit;
                        pose.approach = approach;
                        moves.poses[name] = std::move(pose);
                    });
                },
                nb::arg("name"), nb::arg("enter") = "", nb::arg("loop") = "", nb::arg("exit") = "",
                nb::arg("approach") = -1.0f,
                "Something it does at a mark, such as 'sit'. Clips: to get there, meanwhile, and to leave; "
                "without enter or exit, the other one backwards. approach: metres in front of the mark, from "
                "where it enters; < 0: as far as the clip goes, or 0.45.")
            .def(
                "walk_to_mark",
                [](const PyModelInstance& self, const mge::StageSet& stage, const std::string& mark,
                   const std::string& gait, float seconds) {
                    const Acting acting = actingOf(self);
                    markOf(stage, mark);
                    if (!acting.staging.walk(stage, acting.at, mark, walkOf(acting, gait, seconds, 0.0f)))
                        throw EngineError("There is no way to " + mark);
                },
                nb::arg("stage"), nb::arg("mark"), nb::arg("gait") = "walk", nb::arg("seconds") = 0.0f,
                "Goes there, instead of what it was doing: it leaves its pose, turns, walks, and takes the "
                "pose of the mark. seconds: to be there after them; 0: as long as it takes. Raises KeyError, "
                "or EngineError when there is no way.")
            .def(
                "walk_to",
                [](const PyModelInstance& self, const glm::vec3& point, const mge::StageSet* stage,
                   std::optional<float> yaw, float shortOf, const std::string& gait, float seconds) {
                    const Acting acting = actingOf(self);
                    const mge::Staging::Walk how = walkOf(acting, gait, seconds, shortOf);
                    if (!acting.staging.walk(stage ? *stage : mge::StageSet{}, acting.at, point, yaw, how))
                        throw EngineError("There is no way to it");
                },
                nb::arg("point"), nb::arg("stage") = nb::none(), nb::arg("yaw") = nb::none(),
                nb::arg("short_of") = 0.0f, nb::arg("gait") = "walk", nb::arg("seconds") = 0.0f,
                "The same to a point. yaw: how it stands there; None: as it arrives. short_of: metres before "
                "the point, to go to somebody and not into them.")
            .def(
                "turn_to",
                [](const PyModelInstance& self, const glm::vec3& point, float seconds) {
                    const Acting acting = actingOf(self);
                    acting.staging.turn(acting.at, point, seconds);
                },
                nb::arg("point"), nb::arg("seconds") = 0.0f, "On the spot. seconds 0: as long as it takes.")
            .def(
                "stand",
                [](const PyModelInstance& self) {
                    const Acting acting = actingOf(self);
                    acting.staging.stand(acting.at);
                },
                "Leaves its pose.")
            .def(
                "place_at_mark",
                [](const PyModelInstance& self, const mge::StageSet& stage, const std::string& mark) {
                    actingOf(self).staging.place(markOf(stage, mark));
                },
                nb::arg("stage"), nb::arg("mark"), "It is there at once. Raises KeyError.")
            .def(
                "finish_staging",
                [](const PyModelInstance& self) {
                    if (auto* staging = find(self)) staging->finish();
                },
                "As if the time had passed.")
            .def(
                "stop_staging",
                [](const PyModelInstance& self) {
                    if (auto* staging = find(self)) staging->stop();
                },
                "Where it is; it leaves its pose, too.")
            .def_prop_ro(
                "staging_seconds_left",
                [](const PyModelInstance& self) {
                    const auto* staging = find(self);
                    return staging ? staging->secondsLeft() : 0.0f;
                },
                "Until it is there and has turned or sat down. 0: it isn't going anywhere.")
            .def_prop_ro(
                "staging_pose",
                [](const PyModelInstance& self) -> std::optional<std::string> {
                    const auto* staging = find(self);
                    if (!staging || staging->pose().empty()) return std::nullopt;
                    return staging->pose();
                },
                "The pose that it has or is taking, or None.");
    }

} // namespace mge::python
