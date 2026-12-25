// Abilities, effects and tags for Python (#514, headless), mirroring the C API's mge_ability_*, mge_effect_*
// and mge_tag_*
#include "App.h"
#include "Common.h"
#include "Ecs.h"
#include "Fx.h"

#include <mge/core/Assets.h>
#include <mge/core/EventBus.h>
#include <mge/gameplay/Abilities.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        mge::AbilityLibrary parse(std::string_view json) {
            std::vector<std::string> errors;
            std::optional<mge::AbilityLibrary> library = mge::parseAbilityText(json, &errors);
            if (!library) {
                std::string message = "Abilities:";
                for (const std::string& error : errors) message += "\n" + error;
                throw nb::value_error(message.c_str());
            }
            return std::move(*library);
        }

        mge::Registry& registry(PyAbilities& self) {
            return self.app->world().registry();
        }

        mge::Entity engineEntity(const std::optional<PyEntity>& entity) {
            return entity ? entity->toEngine() : mge::kNullEntity;
        }

        std::optional<PyEntity> pyEntity(mge::Entity entity) {
            return entity.isNull() ? std::nullopt : std::optional(PyEntity(entity));
        }
    } // namespace

    PyAbilities::PyAbilities(PyApplication* owner)
        : app(owner), system(std::make_unique<mge::AbilitySystem>(&owner->events())) {}
    PyAbilities::~PyAbilities() = default;
    void PyAbilities::update(float dt) {
        system->update(registry(*this), dt);
    }

    void addAbilityMethods(nb::class_<mge::Application, PyApplication>& app) {
        app.def_prop_ro(
               "abilities",
               [](mge::Application& self) -> PyAbilities& {
                   return static_cast<PyApplication*>(&self)->abilities();
               },
               nb::rv_policy::reference_internal, "What abilities and effects do, and how to use them.")
            .def(
                "on_ability_event",
                [](mge::Application& self, nb::object callback) {
                    auto* owner = static_cast<PyApplication*>(&self);
                    auto fn = std::make_shared<PyCallback>(std::move(callback));
                    return self.events().subscribe<mge::AbilityEvent>(
                        [owner, fn](const mge::AbilityEvent& event) {
                            nb::gil_scoped_acquire gil;
                            try {
                                fn->fn(event);
                            } catch (nb::python_error& e) {
                                reportCallbackError(owner, e);
                            }
                        });
                },
                nb::arg("callback"),
                "Calls callback(AbilityEvent) after on_update for each event; returns the subscription id, "
                "for unsubscribe.");
    }

    void initAbilities(nb::module_& m) {
        using Check = mge::AbilityCheck;
        nb::enum_<Check>(m, "AbilityCheck", "Whether an ability can be used, or why not.")
            .value("OK", Check::Ok)
            .value("UNKNOWN", Check::Unknown, "There is no such ability in the data.")
            .value("NOT_KNOWN", Check::NotKnown, "The entity doesn't have it: Abilities.grant.")
            .value("CASTING", Check::Casting, "Something else, or the same.")
            .value("COOLDOWN", Check::Cooldown, "No charge left.")
            .value("TAGS", Check::Tags, "One that it needs isn't there, or one that blocks it is.")
            .value("COST", Check::Cost, "Not enough of an attribute.")
            .value("NO_TARGET", Check::Target, "It has effects for a target, and there is none.");

        using Kind = mge::AbilityEvent::Kind;
        nb::enum_<Kind>(m, "AbilityEventKind")
            .value("CAST_STARTED", Kind::CastStarted, "With a cast time.")
            .value("USED", Kind::Used, "Paid for, and its effects are on.")
            .value("CAST_CANCELLED", Kind::CastCancelled, "reason: OK = by AbilitySystem.cancel.")
            .value("EFFECT_STARTED", Kind::EffectStarted, "Also instant ones.")
            .value("EFFECT_AGAIN", Kind::EffectAgain, "It came again to somebody who had it.")
            .value("EFFECT_ENDED", Kind::EffectEnded);

        using Event = mge::AbilityEvent;
        nb::class_<Event>(m, "AbilityEvent", "See Application.on_ability_event.")
            .def_ro("kind", &Event::kind)
            .def_prop_ro(
                "entity", [](const Event& e) { return PyEntity(e.entity); },
                "Who uses the ability, or has the effect.")
            .def_prop_ro(
                "other", [](const Event& e) { return pyEntity(e.other); },
                "The target of the ability, or who caused the effect.")
            .def_ro("name", &Event::name)
            .def_ro("stacks", &Event::stacks, "Of the effect.")
            .def_ro("reason", &Event::reason, "Why the cast was cancelled.");

        using Status = mge::AbilityStatus;
        nb::class_<Status>(m, "AbilityStatus", "For the buttons of a HUD.")
            .def_ro("check", &Status::check, "As if there was a target.")
            .def_ro("charges", &Status::charges)
            .def_ro("max_charges", &Status::maxCharges)
            .def_ro("recharge", &Status::recharge,
                    "Seconds until the next charge is back, 0 if none is missing.")
            .def_ro("cooldown", &Status::cooldown, "How long that takes in all.");

        using Effect = mge::ActiveEffect;
        nb::class_<Effect>(m, "ActiveEffect", "See Abilities.effects.")
            .def_ro("id", &Effect::id)
            .def_ro("effect", &Effect::effect)
            .def_prop_ro(
                "source", [](const Effect& e) { return pyEntity(e.source); }, "Who caused it.")
            .def_ro("stacks", &Effect::stacks)
            .def_ro("duration", &Effect::duration, "Seconds. 0 = until it is removed.")
            .def_ro("remaining", &Effect::remaining);

        using Abilities = mge::Abilities;
        nb::class_<Abilities>(
            m, "Abilities",
            "Component: what an entity can use, what it is casting, its tags and the effects "
            "that are on it. Application.abilities adds it to whatever gets an effect that "
            "lasts.")
            .def(nb::init<>())
            .def(
                "grant", [](Abilities& a, const std::string& ability) { a.grant(ability); },
                nb::arg("ability"))
            .def(
                "revoke", [](Abilities& a, const std::string& ability) { return a.revoke(ability); },
                nb::arg("ability"))
            .def_prop_ro(
                "known",
                [](const Abilities& a) {
                    std::vector<std::string> names;
                    for (const mge::AbilityState& state : a.known) names.push_back(state.name);
                    return names;
                },
                "Names, as they were granted.")
            .def_prop_ro(
                "casting",
                [](const Abilities& a) {
                    return a.casting.empty() ? std::nullopt : std::optional(a.casting);
                },
                "The ability, or None.")
            .def_ro("cast_time", &Abilities::castTime, "Seconds in all.")
            .def_ro("cast_left", &Abilities::castLeft)
            .def_prop_ro(
                "effects", [](const Abilities& a) { return a.effects; }, "The oldest one first.")
            .def(
                "add_tag", [](Abilities& a, const std::string& tag) { a.addTag(tag); }, nb::arg("tag"),
                "An own one, words with dots: \"immune.fire\".")
            .def(
                "remove_tag", [](Abilities& a, const std::string& tag) { return a.removeTag(tag); },
                nb::arg("tag"))
            .def(
                "has_tag", [](const Abilities& a, const std::string& tag) { return a.hasTag(tag); },
                nb::arg("tag"),
                "That one or a kind of it, its own or of an effect: \"status\" with \"status.burning\".");

        nb::class_<PyAbilities>(
            m, "AbilitySystem",
            "See Application.abilities. What abilities and effects do is data: JSON with \"format\": "
            "\"mge-abilities\" (docs/schemas/abilities.schema.json, checked by `mge validate`). The "
            "application makes time go by for them in each fixed step, before on_fixed_update.")
            .def(
                "load",
                [](PyAbilities& self, const std::string& path) {
                    const std::optional<std::vector<std::uint8_t>> bytes = mge::readAssetFile(path);
                    if (!bytes) throw EngineError("AbilitySystem.load: can't read " + path);
                    self.system->use(parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()}));
                },
                nb::arg("path"),
                "The file takes the place of the one before. Loading it again while the game runs changes "
                "the effects that are on, too.")
            .def(
                "add", [](PyAbilities& self, const std::string& json) { self.system->add(parse(json)); },
                nb::arg("json"),
                "The same from a string, on top of the file: abilities and effects of the same name replace "
                "those.")
            .def(
                "cast",
                [](PyAbilities& self, PyEntity entity, const std::string& ability,
                   std::optional<PyEntity> target) {
                    return self.system->cast(registry(self), entity.toEngine(), ability,
                                             engineEntity(target));
                },
                nb::arg("entity"), nb::arg("ability"), nb::arg("target") = nb::none(),
                "Uses it, or starts casting it.")
            .def(
                "can_cast",
                [](PyAbilities& self, PyEntity entity, const std::string& ability,
                   std::optional<PyEntity> target) {
                    return self.system->check(registry(self), entity.toEngine(), ability,
                                              engineEntity(target));
                },
                nb::arg("entity"), nb::arg("ability"), nb::arg("target") = nb::none())
            .def(
                "cancel",
                [](PyAbilities& self, PyEntity entity) {
                    return self.system->cancel(registry(self), entity.toEngine());
                },
                nb::arg("entity"), "Stops what it is casting, which costs nothing then.")
            .def(
                "status",
                [](PyAbilities& self, PyEntity entity, const std::string& ability) {
                    return self.system->status(registry(self), entity.toEngine(), ability);
                },
                nb::arg("entity"), nb::arg("ability"))
            .def(
                "apply",
                [](PyAbilities& self, PyEntity target, const std::string& effect,
                   std::optional<PyEntity> source) {
                    return self.system->apply(registry(self), target.toEngine(), effect,
                                              engineEntity(source));
                },
                nb::arg("target"), nb::arg("effect"), nb::arg("source") = nb::none(),
                "An effect without an ability: a trap, a projectile. False if a tag is missing or blocks it, "
                "or it is there and doesn't stack.")
            .def(
                "remove",
                [](PyAbilities& self, PyEntity entity, const std::string& effect) {
                    return self.system->remove(registry(self), entity.toEngine(), effect);
                },
                nb::arg("entity"), nb::arg("effect"), "Returns how many of that name ended.")
            .def(
                "remove_tagged",
                [](PyAbilities& self, PyEntity entity, const std::string& tag) {
                    return self.system->removeTagged(registry(self), entity.toEngine(), tag);
                },
                nb::arg("entity"), nb::arg("tag"), "Those that give that tag or a kind of it.")
            .def(
                "remove_id",
                [](PyAbilities& self, PyEntity entity, mge::EffectId id) {
                    return self.system->remove(registry(self), entity.toEngine(), id);
                },
                nb::arg("entity"), nb::arg("id"))
            .def(
                "update", [](PyAbilities& self, float dt) { self.update(dt); }, nb::arg("dt"),
                "Time goes by, without a running application.");
    }

} // namespace mge::python
