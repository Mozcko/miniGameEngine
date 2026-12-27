// Overlays, gestures, faces and mouths of model instances for Python (#541-#545), like the C API's Acting.cpp
#include "ModelInstance.h"

#include <mge/core/anim/Attention.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/anim/Face.h>
#include <mge/core/anim/LipSync.h>
#include <mge/core/anim/SpringBones.h>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        struct PyVisemes {
            std::shared_ptr<const mge::VisemeTrack> track;
        };

        PyVisemes visemesOr(std::optional<mge::VisemeTrack> track, const std::string& error) {
            if (!track) throw EngineError("VisemeTrack: " + error);
            return {std::make_shared<const mge::VisemeTrack>(std::move(*track))};
        }

        template <typename T> T& obtain(const PyModelInstance& self) {
            mge::Registry& registry = self.liveRegistry();
            T* component = registry.tryGet<T>(self.root());
            return component ? *component : registry.add<T>(self.root());
        }
        template <typename T> T* find(const PyModelInstance& self) {
            return self.liveRegistry().tryGet<T>(self.root());
        }

        mge::Attention& attentionOf(const PyModelInstance& self) {
            auto* attention = find<mge::Attention>(self);
            if (!attention) throw EngineError("It has no attention: call set_attention");
            return *attention;
        }

        void addGestures(const PyModelInstance& self, std::optional<mge::GestureLibrary> library,
                         const std::string& error) {
            if (!library) throw EngineError("Gestures: " + error);
            auto& gestures = obtain<mge::BodyGestures>(self);
            if (const auto* clips = mge::clipsBelow(self.liveRegistry(), self.root()))
                library->useClips(*clips);
            for (auto& [name, gesture] : library->gestures)
                gestures.library.gestures[name] = std::move(gesture);
        }

        void setFace(const PyModelInstance& self, std::optional<mge::FaceRig> rig, const std::string& error) {
            if (!rig) throw EngineError("Face: " + error);
            obtain<mge::LipSync>(self).shapes = rig->visemes;
            obtain<mge::Face>(self).rig = std::move(*rig);
        }

        void bindOverlay(nb::class_<PyModelInstance>& instance) {
            instance
                .def(
                    "clear_overlay",
                    [](const PyModelInstance& self) {
                        if (auto* overlay = find<mge::AnimationOverlay>(self))
                            overlay->clear(mge::OverlaySource::Game);
                    },
                    "The overlay_* calls stay until this one: each frame, clear and say again where each "
                    "clip "
                    "is.")
                .def(
                    "overlay_clip",
                    [](const PyModelInstance& self, const std::string& clip, float time, bool loop,
                       float weight, const std::string& joint, mge::LayerBlend blend) {
                        const auto* clips = mge::clipsBelow(self.liveRegistry(), self.root());
                        if (!clips || std::none_of(clips->begin(), clips->end(),
                                                   [&](const auto& known) { return known.name == clip; }))
                            throw nb::key_error(("Unknown clip: " + clip).c_str());
                        obtain<mge::AnimationOverlay>(self).play(
                            {clip, time, loop, weight, joint, mge::OverlaySource::Game, blend});
                    },
                    nb::arg("clip"), nb::arg("time"), nb::arg("loop") = true, nb::arg("weight") = 1.0f,
                    nb::arg("joint") = "", nb::arg("blend") = mge::LayerBlend::Replace,
                    "A clip over the animation, now at `time` seconds. joint: only this one and those below.")
                .def(
                    "overlay_morph",
                    [](const PyModelInstance& self, const std::string& target, float value, float weight) {
                        obtain<mge::AnimationOverlay>(self).set(target, value, weight,
                                                                mge::OverlaySource::Game);
                    },
                    nb::arg("target"), nb::arg("value"), nb::arg("weight") = 1.0f, "A morph target.")
                .def(
                    "overlay_turn",
                    [](const PyModelInstance& self, const std::string& joint, const glm::vec3& degrees) {
                        obtain<mge::AnimationOverlay>(self).turn(joint, mge::turnFromDegrees(degrees), 1.0f,
                                                                 mge::OverlaySource::Game, true);
                    },
                    nb::arg("joint"), nb::arg("degrees"),
                    "Turns a joint a little more, around the axes of the character: x nods, y turns, z "
                    "tilts.");
        }

        void bindGestures(nb::class_<PyModelInstance>& instance) {
            instance
                .def(
                    "load_gestures",
                    [](const PyModelInstance& self, const std::string& path) {
                        addGestures(self, mge::GestureLibrary::load(path), "can't read " + path);
                    },
                    nb::arg("path"),
                    "Adds those of a .gestures.json, relative to the asset root, also in packs. Raises "
                    "EngineError.")
                .def(
                    "parse_gestures",
                    [](const PyModelInstance& self, const std::string& json) {
                        std::string error;
                        auto library = mge::GestureLibrary::parse(json, &error);
                        addGestures(self, std::move(library), error);
                    },
                    nb::arg("json"), "The same from its text.")
                .def(
                    "basic_gestures",
                    [](const PyModelInstance& self, const std::string& head, const std::string& left,
                       const std::string& right) {
                        addGestures(self, mge::GestureLibrary::basic(head, left, right), {});
                    },
                    nb::arg("head"), nb::arg("shoulder_left") = "", nb::arg("shoulder_right") = "",
                    "For any skeleton: 'nod', 'shake' and 'tilt' with the head, 'shrug' with the shoulders.")
                .def(
                    "gesture",
                    [](const PyModelInstance& self, const std::string& name, float weight, float start) {
                        auto* gestures = find<mge::BodyGestures>(self);
                        if (!gestures || !gestures->library.find(name) ||
                            !gestures->play(name, weight, start))
                            throw nb::key_error(("Unknown gesture: " + name).c_str());
                    },
                    nb::arg("name"), nb::arg("weight") = 1.0f, nb::arg("start") = 0.0f,
                    "A short movement over whatever it is doing. start: seconds of it that have passed. "
                    "Raises "
                    "KeyError.")
                .def(
                    "stop_gesture",
                    [](const PyModelInstance& self, const std::string& name) {
                        if (auto* gestures = find<mge::BodyGestures>(self)) gestures->stop(name);
                    },
                    nb::arg("name") = "", "Without a name: all of them.")
                .def(
                    "is_gesturing",
                    [](const PyModelInstance& self, const std::string& name) {
                        const auto* gestures = find<mge::BodyGestures>(self);
                        return gestures && gestures->playing(name);
                    },
                    nb::arg("name") = "", "Without a name: any of them.");
        }

        void bindFace(nb::class_<PyModelInstance>& instance) {
            const mge::Face plain;
            instance
                .def(
                    "load_face",
                    [](const PyModelInstance& self, const std::string& path) {
                        setFace(self, mge::FaceRig::load(path), "can't read " + path);
                    },
                    nb::arg("path"),
                    "What its face has, and the shapes of its mouth: a .face.json, relative to the asset "
                    "root, "
                    "also in packs. Raises EngineError.")
                .def(
                    "parse_face",
                    [](const PyModelInstance& self, const std::string& json) {
                        std::string error;
                        auto rig = mge::FaceRig::parse(json, &error);
                        setFace(self, std::move(rig), error);
                    },
                    nb::arg("json"), "The same from its text.")
                .def(
                    "face_from_model",
                    [](const PyModelInstance& self) {
                        auto rig = mge::FaceRig::forTargets(
                            mge::morphTargetsBelow(self.liveRegistry(), self.root()));
                        if (rig.emotions.empty() && rig.visemes.empty())
                            throw EngineError("The model doesn't have the morph targets of ARKit or Oculus");
                        setFace(self, std::move(rig), {});
                    },
                    "From its morph targets, with the names of ARKit or Oculus. Raises EngineError.")
                .def(
                    "feel",
                    [](const PyModelInstance& self, const std::string& emotion, float intensity,
                       float seconds) {
                        if (!obtain<mge::Face>(self).feel(emotion, intensity, seconds))
                            throw nb::key_error(("Unknown emotion: " + emotion).c_str());
                    },
                    nb::arg("emotion") = "", nb::arg("intensity") = 1.0f, nb::arg("seconds") = 0.35f,
                    "Goes there from what it feels now. Without one: no emotion. Raises KeyError.")
                .def(
                    "emotion",
                    [](const PyModelInstance& self, const std::string& name) {
                        if (const auto* face = find<mge::Face>(self))
                            for (const mge::EmotionWeight& item : face->mix())
                                if (item.emotion == name) return item.weight;
                        return 0.0f;
                    },
                    nb::arg("name"), "How much of it, now.")
                .def("blink",
                     [](const PyModelInstance& self) {
                         if (auto* face = find<mge::Face>(self)) face->blink();
                     })
                .def_prop_ro(
                    "lids",
                    [](const PyModelInstance& self) {
                        const auto* face = find<mge::Face>(self);
                        return face ? face->lids() : 0.0f;
                    },
                    "1: closed.")
                .def(
                    "look",
                    [](const PyModelInstance& self, float left, float up) {
                        if (auto* face = find<mge::Face>(self)) face->gaze = {left, up};
                    },
                    nb::arg("left"), nb::arg("up"), "The eyes, in degrees.")
                .def(
                    "set_idle_face",
                    [](const PyModelInstance& self, float blinkEvery, float glanceEvery, float glanceDegrees,
                       std::uint32_t seed) {
                        auto& face = obtain<mge::Face>(self);
                        face.blinkEvery = blinkEvery;
                        face.glanceEvery = glanceEvery;
                        face.glanceDegrees = glanceDegrees;
                        face.seed = seed;
                    },
                    nb::arg("blink_every") = plain.blinkEvery, nb::arg("glance_every") = plain.glanceEvery,
                    nb::arg("glance_degrees") = plain.glanceDegrees, nb::arg("seed") = 0,
                    "Blinks and small jumps of the eyes: seconds between them, more or less; 0: none. seed: "
                    "0 = "
                    "another one for each character.");
        }

        struct PyAttentionSettings {
            glm::vec3 eyes{0.0f};
            glm::vec2 reach{0.0f}, eyesLimit{0.0f};
            float headSeconds = 0.0f, eyesSeconds = 0.0f, strength = 1.0f;
        };

        void bindAttention(nb::module_& m, nb::class_<PyModelInstance>& instance) {
            nb::class_<PyAttentionSettings>(m, "AttentionSettings",
                                            "See ModelInstance.attention_settings. Angles in degrees: to the "
                                            "sides, and up or down.")
                .def_rw("eyes", &PyAttentionSettings::eyes,
                        "From the origin of the character; where others look at, too.")
                .def_rw("reach", &PyAttentionSettings::reach, "Beyond, it doesn't look.")
                .def_rw("eyes_limit", &PyAttentionSettings::eyesLimit)
                .def_rw("head_seconds", &PyAttentionSettings::headSeconds, "To get there, more or less.")
                .def_rw("eyes_seconds", &PyAttentionSettings::eyesSeconds)
                .def_rw("strength", &PyAttentionSettings::strength, "Of all of it: 0 to 1.");
            instance
                .def(
                    "set_attention",
                    [](const PyModelInstance& self, const std::string& head) {
                        const mge::Skeleton* skeleton = mge::skeletonBelow(self.liveRegistry(), self.root());
                        if (!head.empty() && (!skeleton || skeleton->find(head) < 0))
                            throw nb::key_error(("Unknown joint: " + head).c_str());
                        obtain<mge::Attention>(self) =
                            skeleton ? mge::Attention::forSkeleton(*skeleton, head) : mge::Attention();
                    },
                    nb::arg("head") = "",
                    "It can look at things: the eyes first, then the head, and the back a little. head: the "
                    "joint; without it, the one whose name ends in 'head', and if there is none only the "
                    "eyes "
                    "look. Raises KeyError.")
                .def(
                    "look_at",
                    [](const PyModelInstance& self, const std::string& name, std::optional<PyEntity> target,
                       std::optional<glm::vec3> point, float priority, float weight) {
                        if (name.empty() || (!target && !point))
                            throw nb::value_error("look_at: it needs a name, and a target or a point");
                        mge::AttentionTarget wanted{name, mge::kNullEntity, point, priority, weight};
                        if (target) {
                            wanted.entity = target->toEngine();
                            if (wanted.entity == self.root())
                                throw nb::value_error("look_at: a character can't look at itself");
                            if (!self.liveRegistry().valid(wanted.entity))
                                throw EngineError("look_at: the target is gone");
                        }
                        obtain<mge::Attention>(self).look(std::move(wanted));
                    },
                    nb::arg("name"), nb::arg("target") = nb::none(), nb::arg("point") = nb::none(),
                    nb::arg("priority") = 0.0f, nb::arg("weight") = 1.0f,
                    "It looks at the target with the highest priority that it can see without turning "
                    "around. "
                    "name: who wants it; each one has one target, so call it again to change it. target: an "
                    "entity, in its eyes if it has an attention, too, or at `point` from it, in its axes; "
                    "without one, at `point` in the world.")
                .def(
                    "look_away",
                    [](const PyModelInstance& self, const std::string& name) {
                        if (auto* attention = find<mge::Attention>(self)) attention->forget(name);
                    },
                    nb::arg("name") = "", "Forgets that target. Without a name: all of them.")
                .def_prop_ro(
                    "attention_target",
                    [](const PyModelInstance& self) -> std::optional<std::string> {
                        const auto* attention = find<mge::Attention>(self);
                        const mge::AttentionTarget* target = attention ? attention->target() : nullptr;
                        if (!target) return std::nullopt;
                        return target->name;
                    },
                    "The name of the one that it looks at now, or None.")
                .def_prop_ro(
                    "attention_gaze",
                    [](const PyModelInstance& self) {
                        const auto* attention = find<mge::Attention>(self);
                        const mge::Gaze head = attention ? attention->headGaze() : mge::Gaze{};
                        const mge::Gaze eyes = attention ? attention->eyesGaze() : mge::Gaze{};
                        return std::make_tuple(head.degrees, eyes.degrees, head.weight);
                    },
                    "(head, eyes, weight): where they want to be now, in degrees to its left and up, and how "
                    "much of the head's (0: what the animation says).")
                .def(
                    "set_attention_joint",
                    [](const PyModelInstance& self, const std::string& joint, float share, float sides,
                       float up) {
                        if (share < 0.0f || sides < 0.0f || up < 0.0f)
                            throw nb::value_error("set_attention_joint: it can't be negative");
                        for (mge::Attention::Part& part : attentionOf(self).parts)
                            if (part.joint == joint) {
                                part.share = share;
                                part.limit = {sides, up};
                                return;
                            }
                        throw nb::key_error(("It doesn't turn " + joint).c_str());
                    },
                    nb::arg("joint"), nb::arg("share"), nb::arg("sides"), nb::arg("up"),
                    "How much a joint turns: its share of what is left to turn, against those after it, and "
                    "its limit in degrees to the sides, and up or down. share 0: it doesn't. Raises "
                    "KeyError.")
                .def_prop_rw(
                    "attention_settings",
                    [](const PyModelInstance& self) {
                        const mge::Attention& a = attentionOf(self);
                        return PyAttentionSettings{a.from,        a.reach,       a.eyesLimit,
                                                   a.headSeconds, a.eyesSeconds, a.strength};
                    },
                    [](const PyModelInstance& self, const PyAttentionSettings& settings) {
                        mge::Attention& a = attentionOf(self);
                        if (glm::any(glm::lessThan(settings.reach, glm::vec2(0.0f))) ||
                            glm::any(glm::lessThan(settings.eyesLimit, glm::vec2(0.0f))))
                            throw nb::value_error("attention_settings: a limit is negative");
                        a.from = settings.eyes;
                        a.reach = settings.reach;
                        a.eyesLimit = settings.eyesLimit;
                        a.headSeconds = settings.headSeconds;
                        a.eyesSeconds = settings.eyesSeconds;
                        a.strength = settings.strength;
                    },
                    "A copy: change it and assign it. Raises EngineError before set_attention or look_at.");
        }

        const mge::Skeleton& skeletonWith(const PyModelInstance& self, const std::string& joint) {
            const mge::Skeleton* skeleton = mge::skeletonBelow(self.liveRegistry(), self.root());
            if (!skeleton || skeleton->find(joint) < 0)
                throw nb::key_error(("Unknown joint: " + joint).c_str());
            return *skeleton;
        }

        void bindSprings(nb::module_& m, nb::class_<PyModelInstance>& instance) {
            nb::class_<mge::SpringChain>(m, "SpringChain",
                                         "How hair or cloth moves; see ModelInstance.add_spring.")
                .def(nb::init<>())
                .def_rw("stiffness", &mge::SpringChain::stiffness,
                        "Swings per second: less is softer, and comes later.")
                .def_rw("damping", &mge::SpringChain::damping,
                        "0: it goes on swinging; 1: it goes back without that.")
                .def_rw("gravity", &mge::SpringChain::gravity,
                        "Of 9.81. The pose in the file of the model is how it hangs.")
                .def_rw("air", &mge::SpringChain::air,
                        "How much it is held back when the character runs, and moved by the wind.")
                .def_rw("radius", &mge::SpringChain::radius, "Against the colliders, in units of the model.")
                .def_rw("max_degrees", &mge::SpringChain::maxDegrees,
                        "Of each joint, from where the animation has it.");
            instance
                .def(
                    "add_spring",
                    [](const PyModelInstance& self, const std::string& joint, mge::SpringChain chain) {
                        skeletonWith(self, joint);
                        chain.joint = joint;
                        obtain<mge::SpringBones>(self).setChain(std::move(chain));
                    },
                    nb::arg("joint"), nb::arg("chain") = mge::SpringChain(),
                    "This joint and all those below it move by themselves: hair, tails, ears, skirts. Again: "
                    "changes it. Raises KeyError.")
                .def(
                    "add_springs",
                    [](const PyModelInstance& self, const std::string& name, const mge::SpringChain& chain) {
                        const mge::Skeleton* skeleton = mge::skeletonBelow(self.liveRegistry(), self.root());
                        if (!skeleton || name.empty()) return 0;
                        return obtain<mge::SpringBones>(self).addChains(*skeleton, name, chain);
                    },
                    nb::arg("name"), nb::arg("chain") = mge::SpringChain(),
                    "One for each of the highest joints whose names have this in them, such as 'hair'. "
                    "Returns how many.")
                .def(
                    "add_spring_collider",
                    [](const PyModelInstance& self, const glm::vec3& a, float radius,
                       std::optional<glm::vec3> b, const std::string& joint) {
                        if (radius < 0.0f)
                            throw nb::value_error("add_spring_collider: the radius is negative");
                        if (!joint.empty()) skeletonWith(self, joint);
                        obtain<mge::SpringBones>(self).colliders.push_back({joint, a, b.value_or(a), radius});
                    },
                    nb::arg("a"), nb::arg("radius"), nb::arg("b") = nb::none(), nb::arg("joint") = "",
                    "A part of the body that they don't go through: a sphere at a, or a capsule from a to b, "
                    "in the axes of the joint, or of the model. Raises KeyError.")
                .def(
                    "add_spring_bone_collider",
                    [](const PyModelInstance& self, const std::string& start, const std::string& end,
                       float radius) {
                        if (radius < 0.0f)
                            throw nb::value_error("add_spring_bone_collider: the radius is negative");
                        skeletonWith(self, start);
                        const mge::Skeleton& skeleton = skeletonWith(self, end);
                        obtain<mge::SpringBones>(self).colliders.push_back(
                            mge::SpringCollider::between(skeleton, start, end, radius));
                    },
                    nb::arg("start"), nb::arg("end"), nb::arg("radius"),
                    "The same from a joint to another, such as 'neck' and 'head'. Raises KeyError.")
                .def(
                    "set_springs",
                    [](const PyModelInstance& self, const glm::vec3& wind, float strength) {
                        auto* springs = find<mge::SpringBones>(self);
                        if (!springs) throw EngineError("It has no springs: call add_spring");
                        springs->wind = wind;
                        springs->strength = std::clamp(strength, 0.0f, 1.0f);
                    },
                    nb::arg("wind") = glm::vec3(0.0f), nb::arg("strength") = 1.0f,
                    "wind: metres per second, in the world. strength 0: what the animation says. Raises "
                    "EngineError.")
                .def(
                    "reset_springs",
                    [](const PyModelInstance& self) {
                        if (auto* springs = find<mge::SpringBones>(self)) springs->reset();
                    },
                    "Again from the animation: at a cut.")
                .def(
                    "clear_springs",
                    [](const PyModelInstance& self) {
                        if (find<mge::SpringBones>(self))
                            self.liveRegistry().remove<mge::SpringBones>(self.root());
                    },
                    "No springs anymore.")
                .def(
                    "joint",
                    [](const PyModelInstance& self, const std::string& name) {
                        return mge::jointPlace(self.liveRegistry(), self.root(), name);
                    },
                    nb::arg("name"),
                    "Where it is in the world, as it was last drawn: for what it holds. None: it has no such "
                    "joint, or hasn't moved yet.");
        }

        void bindMouth(nb::class_<PyModelInstance>& instance) {
            instance
                .def(
                    "speak",
                    [](const PyModelInstance& self, const PyVisemes& visemes, float start) {
                        auto& lips = obtain<mge::LipSync>(self);
                        if (lips.shapes.empty())
                            lips.shapes = mge::VisemeSet::forTargets(
                                mge::morphTargetsBelow(self.liveRegistry(), self.root()));
                        lips.speak(visemes.track, start);
                    },
                    nb::arg("track"), nb::arg("start") = 0.0f,
                    "Moves the mouth. start: seconds of it that have passed.")
                .def(
                    "follow_voice",
                    [](const PyModelInstance& self, float seconds) {
                        if (auto* lips = find<mge::LipSync>(self)) lips->follow(seconds);
                    },
                    nb::arg("seconds"),
                    "Each frame, with the time of the audio, so that they don't drift apart.")
                .def(
                    "voice_level",
                    [](const PyModelInstance& self, float level) {
                        obtain<mge::LipSync>(self).setLevel(level);
                    },
                    nb::arg("level"),
                    "Without a track: the mouth opens with the loudness of the voice, 0 to 1. Each frame.")
                .def("stop_speaking",
                     [](const PyModelInstance& self) {
                         if (auto* lips = find<mge::LipSync>(self)) lips->stop();
                     })
                .def_prop_ro("is_speaking",
                             [](const PyModelInstance& self) {
                                 const auto* lips = find<mge::LipSync>(self);
                                 return lips && lips->speaking();
                             })
                .def(
                    "viseme",
                    [](const PyModelInstance& self, const std::string& name) {
                        const auto which = mge::findViseme(name);
                        if (!which) throw nb::key_error(("Unknown viseme: " + name).c_str());
                        const auto* lips = find<mge::LipSync>(self);
                        return lips ? lips->weights()[*which] : 0.0f;
                    },
                    nb::arg("name"), "How much of it ('PP', 'aa'...), now.");
        }
    } // namespace

    void bindActing(nb::module_& m, nb::class_<PyModelInstance>& instance) {
        nb::enum_<mge::LayerBlend>(m, "LayerBlend", "How a clip goes over what is below.")
            .value("REPLACE", mge::LayerBlend::Replace, "Instead of it, as much as the weight says.")
            .value("ADDITIVE", mge::LayerBlend::Additive, "On top: what it changes from its first frame.")
            .value("ADDITIVE_FROM_REST", mge::LayerBlend::AdditiveFromRest,
                   "On top: what it changes from the rest pose of the skeleton.");
        nb::class_<PyVisemes>(m, "VisemeTrack", "What a mouth does during a voice; see ModelInstance.speak.")
            .def_static(
                "load",
                [](const std::string& path) {
                    return visemesOr(mge::VisemeTrack::load(path), "can't read " + path);
                },
                nb::arg("path"),
                "Made with `mge lipsync voice.ogg`, Rhubarb or Amazon Polly. Relative to the asset root, "
                "also in "
                "packs. Raises EngineError.")
            .def_static(
                "parse",
                [](const std::string& text) {
                    std::string error;
                    auto track = mge::VisemeTrack::parse(text, &error);
                    return visemesOr(std::move(track), error);
                },
                nb::arg("text"), "The same from its text.")
            .def_static(
                "from_text",
                [](const std::string& text, float seconds, const std::string& language) {
                    return visemesOr(mge::visemesFromText(text, seconds, language), {});
                },
                nb::arg("text"), nb::arg("seconds") = 0.0f, nb::arg("language") = "en",
                "Guessed from what is said, in English ('en') or Spanish ('es'). seconds 0: as long as it "
                "takes "
                "to say it.")
            .def_prop_ro("duration", [](const PyVisemes& self) { return self.track->duration; })
            .def_prop_ro(
                "keys",
                [](const PyVisemes& self) {
                    std::vector<std::tuple<float, std::string, float>> keys;
                    for (const mge::VisemeKey& key : self.track->keys)
                        keys.emplace_back(key.time, mge::visemeName(key.viseme), key.weight);
                    return keys;
                },
                "(seconds, viseme, weight) of each.");
        bindOverlay(instance);
        bindGestures(instance);
        bindFace(instance);
        bindAttention(m, instance);
        bindSprings(m, instance);
        bindMouth(instance);
    }

} // namespace mge::python
