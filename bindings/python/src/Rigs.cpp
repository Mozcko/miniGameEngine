// 2D characters on skeletons for Python (#534), like the C API's Rigs.cpp
#include "App.h"
#include "RenderSetup.h"

#include <mge/core/2d/DragonBones.h>
#include <mge/graphics/RigDraw.h>

#include <nanobind/stl/optional.h>
#include <nanobind/stl/pair.h>
#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        struct PyRig {
            std::shared_ptr<const mge::Rig2D> rig;
        };

        struct PyRigPlace {
            glm::vec2 position{0.0f};
            float rotation = 0.0f;
            glm::vec2 scale{1.0f};
            glm::vec4 tint{1.0f};
            bool nearest = false;
            std::shared_ptr<PyTexture2D> normalMap;

            glm::mat3x2 matrix() const { return mge::affine2D(position, rotation, scale); }
        };

        // KeyError, as in a dict: a name that isn't in the file is a mistake of the program
        void require(bool found, const char* what, const std::string& name) {
            if (!found)
                throw nb::key_error((std::string("the rig has no ") + what + " '" + name + "'").c_str());
        }

        template <typename T> std::vector<std::string> namesOf(const std::vector<T>& items) {
            std::vector<std::string> names;
            names.reserve(items.size());
            for (const T& item : items) names.push_back(item.name);
            return names;
        }

        bool hasJoint(const mge::RigPlayer2D& player, const std::string& joint) {
            return player.rig().skeleton.find(joint) >= 0;
        }
    } // namespace

    void initRigs(nb::module_& m) {
        nb::class_<PyRig>(
            m, "Rig",
            "A 2D character made in DragonBones: bones, pictures, meshes, skins and clips. One for "
            "all who look like it; each of them is a RigPlayer. Pixels with y down, angles in "
            "radians, clockwise.")
            .def_static(
                "load",
                [](const std::string& path, const std::string& armature) {
                    std::optional<mge::Rig2D> rig = mge::loadRig2D(path, armature);
                    if (!rig) throw EngineError("Can't read rig " + path);
                    return PyRig{std::make_shared<const mge::Rig2D>(std::move(*rig))};
                },
                nb::arg("path"), nb::arg("armature") = "",
                "hero_ske.json, with hero_tex.json next to it. Relative to the asset root, also in packs. "
                "armature: which one of the file; empty: the first. Raises EngineError.")
            .def_static(
                "parse",
                [](const std::string& skeleton, const std::string& atlas, const std::string& armature) {
                    std::string error;
                    std::optional<mge::Rig2D> rig = mge::parseDragonBones(skeleton, atlas, armature, &error);
                    if (!rig) throw EngineError("Rig.parse: " + error);
                    return PyRig{std::make_shared<const mge::Rig2D>(std::move(*rig))};
                },
                nb::arg("skeleton"), nb::arg("atlas") = "", nb::arg("armature") = "",
                "The two files as text; atlas can be inside the first one. Raises EngineError.")
            .def_prop_ro(
                "texture", [](const PyRig& self) { return self.rig->texture; },
                "The path of its picture, for Texture2D.load; empty without one.")
            .def_prop_ro("clips", [](const PyRig& self) { return namesOf(self.rig->clips); })
            .def_prop_ro("skins", [](const PyRig& self) { return namesOf(self.rig->skins); })
            .def_prop_ro("slots", [](const PyRig& self) { return namesOf(self.rig->slots); })
            .def(
                "clip_duration",
                [](const PyRig& self, const std::string& clip) {
                    const int index = self.rig->findClip(clip);
                    require(index >= 0, "clip", clip);
                    return self.rig->clips[static_cast<std::size_t>(index)].duration;
                },
                nb::arg("clip"), "Seconds.");

        nb::class_<PyRigPlace>(m, "RigPlace", "Where a rig is drawn, and how.")
            .def(
                "__init__",
                [](PyRigPlace* self, const glm::vec2& position, float rotation, const glm::vec2& scale,
                   const glm::vec4& tint, bool nearest, std::shared_ptr<PyTexture2D> normalMap) {
                    new (self) PyRigPlace{position, rotation, scale, tint, nearest, std::move(normalMap)};
                },
                nb::arg("position") = glm::vec2(0.0f), nb::arg("rotation") = 0.0f,
                nb::arg("scale") = glm::vec2(1.0f), nb::arg("tint") = glm::vec4(1.0f),
                nb::arg("nearest") = false, nb::arg("normal_map").none() = nb::none(),
                "position: of the rig's origin, in logical pixels. scale: Vec2(-1, 1) looks the other way.")
            .def_rw("position", &PyRigPlace::position)
            .def_rw("rotation", &PyRigPlace::rotation)
            .def_rw("scale", &PyRigPlace::scale)
            .def_rw("tint", &PyRigPlace::tint)
            .def_rw("nearest", &PyRigPlace::nearest)
            .def_rw("normal_map", &PyRigPlace::normalMap, nb::arg().none())
            .def(
                "to_local",
                [](const PyRigPlace& self, const glm::vec2& point) {
                    return mge::transformPoint2D(mge::inverse2D(self.matrix()), point);
                },
                nb::arg("point"), "From logical pixels to the rig's space, for RigPlayer.set_goal.");

        nb::class_<mge::RigPlayer2D>(m, "RigPlayer",
                                     "One character: its clips play in layers, each blending into the next.")
            .def(
                "__init__",
                [](mge::RigPlayer2D* self, const PyRig& rig) { new (self) mge::RigPlayer2D(rig.rig); },
                nb::arg("rig"), "Playing the default clip of the file, if any.")
            .def("update", &mge::RigPlayer2D::update, nb::arg("dt"),
                 "Each frame, with the time since the last one.")
            .def(
                "play",
                [](mge::RigPlayer2D& self, const std::string& clip, int layer, float fade, float speed,
                   std::optional<bool> loop, const std::string& joint, bool restart) {
                    require(self.rig().findClip(clip) >= 0, "clip", clip);
                    require(joint.empty() || hasJoint(self, joint), "joint", joint);
                    mge::RigPlay2D options;
                    options.layer = layer;
                    options.fade = fade;
                    options.speed = speed;
                    options.loop = loop ? int(*loop) : -1;
                    options.joint = joint;
                    options.restart = restart;
                    if (!self.play(clip, options)) throw nb::value_error("layer: from 0 to 255");
                },
                nb::arg("clip"), nb::arg("layer") = 0, nb::arg("fade") = -1.0f, nb::arg("speed") = 1.0f,
                nb::arg("loop").none() = nb::none(), nb::arg("joint") = "", nb::arg("restart") = false,
                "One that is already playing goes on. layer: above 0, over what the lower ones do, only what "
                "the "
                "clip moves, until it ends. fade: seconds to blend in; below 0, what the clip says or 0.15. "
                "loop: "
                "None = what the clip says. joint: only it and those after it. Raises KeyError.")
            .def("stop", &mge::RigPlayer2D::stop, nb::arg("layer") = 0, nb::arg("fade") = 0.15f)
            .def("set_speed", &mge::RigPlayer2D::setSpeed, nb::arg("speed"), nb::arg("layer") = 0)
            .def("set_time", &mge::RigPlayer2D::setTime, nb::arg("seconds"), nb::arg("layer") = 0)
            .def(
                "clip",
                [](const mge::RigPlayer2D& self, int layer) -> std::optional<std::string> {
                    const int clip = self.clip(layer);
                    if (clip < 0) return std::nullopt;
                    return self.rig().clips[static_cast<std::size_t>(clip)].name;
                },
                nb::arg("layer") = 0, "The one that is playing, or None.")
            .def("time", &mge::RigPlayer2D::time, nb::arg("layer") = 0)
            .def("finished", &mge::RigPlayer2D::finished, nb::arg("layer") = 0,
                 "A one-shot clip at its end, or no clip.")
            .def(
                "set_skin",
                [](mge::RigPlayer2D& self, const std::string& skin) {
                    require(self.setSkin(skin), "skin", skin);
                },
                nb::arg("skin"), "Seen from the next update on. Raises KeyError.")
            .def(
                "set_piece",
                [](mge::RigPlayer2D& self, const std::string& slot, const std::optional<std::string>& piece) {
                    require(self.rig().findSlot(slot) >= 0, "slot", slot);
                    if (piece)
                        require(self.setPiece(slot, *piece), "piece", *piece);
                    else
                        self.clearPiece(slot);
                },
                nb::arg("slot"), nb::arg("piece").none(),
                "Any piece of the rig instead of what the clips show there; \"\": nothing, None: what the "
                "clips "
                "show again. Raises KeyError.")
            .def(
                "set_color",
                [](mge::RigPlayer2D& self, const std::string& slot, const glm::vec4& color) {
                    require(self.setColor(slot, color), "slot", slot);
                },
                nb::arg("slot"), nb::arg("color"),
                "On top of the clips' colour (multiplied). Raises KeyError.")
            .def(
                "set_goal",
                [](mge::RigPlayer2D& self, const std::string& joint, const glm::vec2& target, bool twoBones,
                   bool bendPositive, float weight, float facing, float maxTurn) {
                    require(hasJoint(self, joint), "joint", joint);
                    mge::RigGoal2D goal;
                    goal.target = target;
                    goal.twoBones = twoBones;
                    goal.bendPositive = bendPositive;
                    goal.weight = weight;
                    goal.facing = facing;
                    goal.maxTurn = maxTurn;
                    self.setGoal(joint, goal);
                },
                nb::arg("joint"), nb::arg("target"), nb::arg("two_bones") = false,
                nb::arg("bend_positive") = true, nb::arg("weight") = 1.0f, nb::arg("facing") = 0.0f,
                nb::arg("max_turn") = mge::RigGoal2D{}.maxTurn,
                "The joint turns to a point of the rig's space (RigPlace.to_local) in every update, after "
                "the "
                "clips: a head that looks, an arm that reaches. two_bones: its parent turns too, so that the "
                "tip "
                "gets there; bend_positive: which way that elbow goes. facing: what looks there, as an angle "
                "from "
                "the bone; max_turn: how far from where the clips have it. Raises KeyError.")
            .def(
                "clear_goal", [](mge::RigPlayer2D& self, const std::string& joint) { self.clearGoal(joint); },
                nb::arg("joint"))
            .def_prop_ro(
                "events", [](const mge::RigPlayer2D& self) { return self.events(); },
                "Markers that the clips passed in the last update.")
            .def(
                "fired",
                [](const mge::RigPlayer2D& self, const std::string& event) { return self.fired(event); },
                nb::arg("event"))
            .def(
                "joint",
                [](const mge::RigPlayer2D& self, const std::string& joint, const PyRigPlace* place) {
                    require(hasJoint(self, joint), "joint", joint);
                    const glm::mat3x2 matrix =
                        place ? place->matrix() : mge::affine2D(glm::vec2(0), 0, glm::vec2(1));
                    return std::make_pair(
                        glm::vec2(mge::transformPoint2D(matrix, self.jointMatrix(joint)[2])),
                        glm::vec2(mge::transformPoint2D(matrix, self.jointTip(joint))));
                },
                nb::arg("joint"), nb::arg("place").none() = nb::none(),
                "Where it and the far end of its bone are, for what it holds; without place, in the rig's "
                "space. "
                "Raises KeyError.");
    }

    void addRigMethods(nb::class_<PyRenderer>& cls) {
        cls.def(
            "draw_rig",
            [](PyRenderer& r, const std::shared_ptr<PyTexture2D>& texture, const mge::RigPlayer2D& player,
               const PyRigPlace& place) {
                if (!texture || texture->state() != AssetState::Ready) return; // Still loading, or it failed
                const std::shared_ptr<PyTexture2D>& normals = place.normalMap;
                if (!texture->isAlive() ||
                    (normals && !normals->isAlive() && normals->state() == AssetState::Ready))
                    throw EngineError("Cannot draw inert texture: GPU resource was released at shutdown");
                mge::Renderer2D* ui = r.app().uiRenderer();
                if (!ui) return; // Headless
                mge::RigDraw draw;
                draw.position = place.position;
                draw.rotation = place.rotation;
                draw.scale = place.scale;
                draw.tint = place.tint;
                draw.nearest = place.nearest;
                if (normals && normals->isAlive()) draw.normalMap = &normals->texture();
                mge::drawRig2D(*ui, &texture->texture(), player, draw);
            },
            nb::arg("texture"), nb::arg("player"), nb::arg("place"),
            "In on_render, in the same batches as draw_sprite. texture: the one of Rig.texture.");
    }

} // namespace mge::python
