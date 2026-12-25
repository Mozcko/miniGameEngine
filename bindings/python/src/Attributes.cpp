// Attributes and modifiers for Python (#513, headless), mirroring the C API's mge_attributes_*
#include "App.h"
#include "Common.h"
#include "Ecs.h"
#include "Fx.h"

#include <mge/core/EventBus.h>
#include <mge/gameplay/Attributes.h>

#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        void define(mge::Attributes& attributes, std::string name, float base, std::optional<float> min,
                    std::optional<float> max, std::string maxFrom) {
            constexpr float kNone = mge::Attribute::kNoLimit;
            if (!attributes.define(
                    {std::move(name), base, min.value_or(-kNone), max.value_or(kNone), std::move(maxFrom)})) {
                throw nb::value_error(
                    "Attributes.define: it needs a name, and a base and limits that are numbers");
            }
        }

        std::size_t existing(const mge::Attributes& attributes, const std::string& name) {
            const int index = attributes.find(name);
            if (index < 0) throw nb::key_error(name.c_str());
            return static_cast<std::size_t>(index);
        }

        mge::ModifierId addModifier(mge::Attributes& attributes, std::string attribute, mge::ModifierOp op,
                                    float value, float duration, std::string source, int priority) {
            mge::AttributeModifier modifier{std::move(attribute), op, value, duration, std::move(source)};
            modifier.priority = priority;
            const mge::ModifierId id = attributes.addModifier(std::move(modifier));
            if (id == mge::kInvalidModifier) {
                throw nb::value_error("Attributes.add_modifier: it needs an attribute, and a value and a "
                                      "duration that are numbers");
            }
            return id;
        }
    } // namespace

    void addAttributeMethods(nb::class_<mge::Application, PyApplication>& app) {
        app.def(
            "on_attribute_change",
            [](mge::Application& self, nb::object callback) {
                auto* owner = static_cast<PyApplication*>(&self);
                auto fn = std::make_shared<PyCallback>(std::move(callback));
                return self.events().subscribe<mge::AttributeChanged>(
                    [owner, fn](const mge::AttributeChanged& change) {
                        nb::gil_scoped_acquire gil;
                        try {
                            fn->fn(PyEntity(change.entity), change.attribute, change.before, change.after);
                        } catch (nb::python_error& e) {
                            reportCallbackError(owner, e);
                        }
                    });
            },
            nb::arg("callback"),
            "Calls callback(entity, attribute, before, after) after on_update for each value that changed, "
            "once however often it did; returns the subscription id, for unsubscribe.");
    }

    void initAttributes(nb::module_& m) {
        nb::enum_<mge::ModifierOp>(m, "ModifierOp",
                                   "A value is (base + every ADD) * (1 + every PERCENT) * each MULTIPLY; an "
                                   "OVERRIDE replaces all of that; then come the limits.")
            .value("ADD", mge::ModifierOp::Add)
            .value("PERCENT", mge::ModifierOp::Percent, "0.2 = +20 %. Two of them make +40 %.")
            .value("MULTIPLY", mge::ModifierOp::Multiply)
            .value("OVERRIDE", mge::ModifierOp::Override,
                   "The one with the highest priority wins, and of those the last one added.");

        using Attribute = mge::Attribute;
        nb::class_<Attribute>(m, "Attribute", "See Attributes.attributes.")
            .def_ro("name", &Attribute::name)
            .def_ro("base", &Attribute::base)
            .def_ro("min", &Attribute::min, "-inf = none.")
            .def_ro("max", &Attribute::max, "inf = none.")
            .def_ro("max_from", &Attribute::maxFrom,
                    "The value of this other attribute is also a maximum. \"\" = none.");

        using Modifier = mge::AttributeModifier;
        nb::class_<Modifier>(m, "AttributeModifier", "See Attributes.modifiers.")
            .def_ro("id", &Modifier::id)
            .def_ro("attribute", &Modifier::attribute)
            .def_ro("op", &Modifier::op)
            .def_ro("value", &Modifier::value)
            .def_ro("duration", &Modifier::duration, "Seconds. 0 = until it is removed.")
            .def_ro("remaining", &Modifier::remaining, "Seconds.")
            .def_ro("source", &Modifier::source)
            .def_ro("priority", &Modifier::priority);

        using Attributes = mge::Attributes;
        nb::class_<Attributes>(
            m, "Attributes",
            "Component: health, strength, speed... as numbers with a name, and what changes them for a while "
            "or until it is taken off. The application takes time off the modifiers in each fixed step, "
            "before on_fixed_update; without one, call update.")
            .def(nb::init<>())
            .def("define", &define, nb::arg("name"), nb::arg("base") = 0.0f, nb::arg("min") = nb::none(),
                 nb::arg("max") = nb::none(), nb::arg("max_from") = "",
                 "Adds an attribute, or replaces the one of that name. max_from: the value of that other "
                 "attribute is also a maximum.")
            .def(
                "remove", [](Attributes& a, const std::string& name) { return a.remove(name); },
                nb::arg("name"))
            .def(
                "__contains__", [](const Attributes& a, const std::string& name) { return a.has(name); },
                nb::arg("name"))
            .def("__len__", [](const Attributes& a) { return a.attributes().size(); })
            .def(
                "__getitem__",
                [](const Attributes& a, const std::string& name) {
                    return a.value(static_cast<int>(existing(a, name)));
                },
                nb::arg("name"), "Its value, with the modifiers.")
            .def(
                "value",
                [](const Attributes& a, const std::string& name, float missing) {
                    return a.value(name, missing);
                },
                nb::arg("name"), nb::arg("missing") = 0.0f,
                "With the modifiers; `missing` if there is no such attribute.")
            .def(
                "base",
                [](const Attributes& a, const std::string& name) {
                    return a.attributes()[existing(a, name)].base;
                },
                nb::arg("name"), "Without the modifiers.")
            .def(
                "set_base",
                [](Attributes& a, const std::string& name, float base) {
                    existing(a, name);
                    if (!a.setBase(name, base)) throw nb::value_error("Attributes.set_base: not a number");
                },
                nb::arg("name"), nb::arg("base"), "The base stays within the limits.")
            .def(
                "change",
                [](Attributes& a, const std::string& name, float by) {
                    existing(a, name);
                    return a.change(name, by);
                },
                nb::arg("name"), nb::arg("by"),
                "Damage, healing, experience... Moves the base, and returns how much of `by` there was room "
                "for.")
            .def("add_modifier", &addModifier, nb::arg("attribute"), nb::arg("op"), nb::arg("value"),
                 nb::arg("duration") = 0.0f, nb::arg("source") = "", nb::arg("priority") = 0,
                 "Returns its id. The attribute may be one that is defined later, or never. duration in "
                 "seconds, 0 = until it is removed. source = what it comes from, to remove all of its "
                 "modifiers at once. priority: between overrides.")
            .def("remove_modifier", &Attributes::removeModifier, nb::arg("id"))
            .def(
                "remove_modifiers",
                [](Attributes& a, const std::string& source) { return a.removeModifiers(source); },
                nb::arg("source"), "Returns how many came from that source.")
            .def("update_modifier", &Attributes::updateModifier, nb::arg("id"), nb::arg("value"),
                 nb::arg("remaining"),
                 "Its value, and how long it still lasts (0 = until it is removed). False if there is no "
                 "such modifier.")
            .def("update", &Attributes::update, nb::arg("dt"), "Time goes by.")
            .def_prop_ro(
                "attributes", [](const Attributes& a) { return a.attributes(); }, "As defined.")
            .def_prop_ro("modifiers", [](const Attributes& a) { return a.modifiers(); }, "As added.");
    }

} // namespace mge::python
