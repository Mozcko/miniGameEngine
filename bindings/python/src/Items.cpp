// Items and inventories for Python (#515, headless), mirroring the C API's mge_items_*, mge_item_* and
// mge_inventory_*
#include "App.h"
#include "Common.h"
#include "Ecs.h"
#include "Fx.h"

#include <mge/core/Assets.h>
#include <mge/core/EventBus.h>
#include <mge/core/Json.h>
#include <mge/gameplay/Inventory.h>

#include <algorithm>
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
        mge::ItemLibrary parse(std::string_view json) {
            std::vector<std::string> errors;
            std::optional<mge::ItemLibrary> library = mge::parseItemText(json, &errors);
            if (!library) {
                std::string message = "Items:";
                for (const std::string& error : errors) message += "\n" + error;
                throw nb::value_error(message.c_str());
            }
            return std::move(*library);
        }

        mge::Registry& registry(PyItems& self) {
            return self.app->world().registry();
        }

        mge::Entity engineEntity(const std::optional<PyEntity>& entity) {
            return entity ? entity->toEngine() : mge::kNullEntity;
        }

        std::optional<PyEntity> pyEntity(mge::Entity entity) {
            return entity.isNull() ? std::nullopt : std::optional(PyEntity(entity));
        }

        int amount(std::optional<int> count) {
            return count.value_or(mge::ItemSystem::kAll);
        }

        std::optional<int> place(int slot) {
            return slot < 0 ? std::nullopt : std::optional(slot);
        }
    } // namespace

    PyItems::PyItems(PyApplication* owner)
        : app(owner), system(std::make_unique<mge::ItemSystem>(&owner->events())) {}
    PyItems::~PyItems() = default;
    void PyItems::update() {
        system->update(registry(*this));
    }

    void addItemMethods(nb::class_<mge::Application, PyApplication>& app) {
        app.def_prop_ro(
               "items",
               [](mge::Application& self) -> PyItems& { return static_cast<PyApplication*>(&self)->items(); },
               nb::rv_policy::reference_internal, "What items there are, and what to do with inventories.")
            .def(
                "on_item_event",
                [](mge::Application& self, nb::object callback) {
                    auto* owner = static_cast<PyApplication*>(&self);
                    auto fn = std::make_shared<PyCallback>(std::move(callback));
                    return self.events().subscribe<mge::ItemEvent>([owner, fn](const mge::ItemEvent& event) {
                        nb::gil_scoped_acquire gil;
                        try {
                            fn->fn(event);
                        } catch (nb::python_error& e) {
                            reportCallbackError(owner, e);
                        }
                    });
                },
                nb::arg("callback"),
                "Calls callback(ItemEvent) after on_update for each event; returns the subscription id, "
                "for unsubscribe.");
    }

    void initItems(nb::module_& m) {
        using Kind = mge::ItemEvent::Kind;
        nb::enum_<Kind>(m, "ItemEventKind")
            .value("ADDED", Kind::Added, "Also from another inventory.")
            .value("REMOVED", Kind::Removed)
            .value("EQUIPPED", Kind::Equipped)
            .value("UNEQUIPPED", Kind::Unequipped)
            .value("USED", Kind::Used);

        using Event = mge::ItemEvent;
        nb::class_<Event>(m, "ItemEvent", "See Application.on_item_event.")
            .def_ro("kind", &Event::kind)
            .def_prop_ro("entity", [](const Event& e) { return PyEntity(e.entity); })
            .def_ro("item", &Event::item)
            .def_ro("count", &Event::count)
            .def_ro("slot", &Event::slot, "Where it is, or was. The first one of several.")
            .def_prop_ro("instance", [](const Event& e) { return pyEntity(e.instance); });

        using Item = mge::ItemDef;
        nb::class_<Item>(m, "Item", "See ItemSystem.item.")
            .def_ro("name", &Item::name)
            .def_ro("title", &Item::title, "For the player.")
            .def_ro("description", &Item::description)
            .def_ro("tags", &Item::tags)
            .def_ro("max_stack", &Item::maxStack)
            .def_ro("weight", &Item::weight)
            .def_prop_ro(
                "data",
                [](const Item& item) {
                    return nb::module_::import_("json").attr("loads")(mge::json::write(item.data));
                },
                "What the game wrote in \"data\" in the file: icon, price… None if nothing.");

        using Slot = mge::InventorySlot;
        nb::class_<Slot>(m, "InventorySlot", "See Inventory.slots. False if it's empty.")
            .def_ro("item", &Slot::item)
            .def_ro("count", &Slot::count)
            .def_prop_ro(
                "instance", [](const Slot& s) { return pyEntity(s.instance); },
                "Of one that isn't like the others: ItemSystem.give.")
            .def_ro("name", &Slot::name, "Of an equipment slot.")
            .def_ro("accepts", &Slot::accepts, "The tag that its item must have, \"\" = anything.")
            .def_ro("equips", &Slot::equips)
            .def("__bool__", [](const Slot& s) { return !s.empty(); });

        using Inventory = mge::Inventory;
        nb::class_<Inventory>(
            m, "Inventory",
            "Component: slots with stacks of items, and equipment slots, whose items change "
            "the entity's Attributes. Application.items fills it.")
            .def(
                "__init__",
                [](Inventory* self, int slots) {
                    if (slots < 0) throw nb::value_error("Inventory: slots must be >= 0");
                    new (self) Inventory();
                    if (slots > 0) self->addSlots(slots);
                },
                nb::arg("slots") = 0)
            .def(
                "add_slots",
                [](Inventory& self, int count, const std::string& accepts) {
                    if (count < 1) throw nb::value_error("Inventory.add_slots: count must be >= 1");
                    return self.addSlots(count, accepts);
                },
                nb::arg("count"), nb::arg("accepts") = "",
                "accepts = a tag that the items must have. Returns the place of the first new one.")
            .def(
                "add_equipment",
                [](Inventory& self, const std::string& name, const std::string& accepts) {
                    return self.addEquipment(name, accepts);
                },
                nb::arg("name"), nb::arg("accepts") = "", "Returns its place.")
            .def(
                "find", [](const Inventory& self, const std::string& name) { return place(self.find(name)); },
                nb::arg("name"), "The place of an equipment slot, or None.")
            .def(
                "count", [](const Inventory& self, const std::string& item) { return self.count(item); },
                nb::arg("item"), "Not those in equipment slots.")
            .def_prop_ro(
                "slots", [](const Inventory& self) { return self.slots; }, "As they are now: copies.")
            .def("__len__", [](const Inventory& self) { return self.slots.size(); })
            .def("__getitem__", [](const Inventory& self, int slot) {
                const int size = static_cast<int>(self.slots.size());
                if (slot < 0) slot += size;
                if (slot < 0 || slot >= size) throw nb::index_error("Inventory: no such slot");
                return self.slots[static_cast<std::size_t>(slot)];
            });

        nb::class_<PyItems>(
            m, "ItemSystem",
            "See Application.items. What items are is data: JSON with \"format\": \"mge-items\" "
            "(docs/schemas/items.schema.json, checked by `mge validate`). Slots are places in "
            "Inventory.slots; what isn't there is no error: nothing happens.")
            .def(
                "load",
                [](PyItems& self, const std::string& path) {
                    const std::optional<std::vector<std::uint8_t>> bytes = mge::readAssetFile(path);
                    if (!bytes) throw EngineError("ItemSystem.load: can't read " + path);
                    self.system->use(parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()}));
                },
                nb::arg("path"),
                "The file takes the place of the one before. Loading it again while the game runs changes "
                "the equipment that is on, too.")
            .def(
                "add", [](PyItems& self, const std::string& json) { self.system->add(parse(json)); },
                nb::arg("json"),
                "The same from a string, on top of the file: items of the same name replace those.")
            .def(
                "item",
                [](PyItems& self, const std::string& name) -> std::optional<Item> {
                    const Item* item = self.system->library().item(name);
                    return item ? std::optional(*item) : std::nullopt;
                },
                nb::arg("name"), "What the data says about it, or None.")
            .def(
                "give",
                [](PyItems& self, PyEntity entity, const std::string& item, int count,
                   std::optional<PyEntity> instance) {
                    return self.system->give(registry(self), entity.toEngine(), item, count,
                                             engineEntity(instance));
                },
                nb::arg("entity"), nb::arg("item"), nb::arg("count") = 1, nb::arg("instance") = nb::none(),
                "Returns how many there was room for. instance = one that isn't like the others of its name, "
                "with an entity of the game's for its durability, its enchantments… It doesn't stack.")
            .def(
                "room",
                [](PyItems& self, PyEntity entity, const std::string& item) {
                    return self.system->roomFor(registry(self), entity.toEngine(), item);
                },
                nb::arg("entity"), nb::arg("item"), "As many as give could.")
            .def(
                "take",
                [](PyItems& self, PyEntity entity, const std::string& item, int count) {
                    return self.system->take(registry(self), entity.toEngine(), item, count);
                },
                nb::arg("entity"), nb::arg("item"), nb::arg("count") = 1,
                "Not from equipment slots. Returns how many it had.")
            .def(
                "discard",
                [](PyItems& self, PyEntity entity, int slot, std::optional<int> count) {
                    return self.system->discard(registry(self), entity.toEngine(), slot, amount(count));
                },
                nb::arg("entity"), nb::arg("slot"), nb::arg("count") = nb::none(),
                "None = all of them. Returns how many there were.")
            .def(
                "move",
                [](PyItems& self, PyEntity from, int fromSlot, PyEntity to, int toSlot,
                   std::optional<int> count) {
                    return self.system->move(registry(self), from.toEngine(), fromSlot, to.toEngine(), toSlot,
                                             amount(count));
                },
                nb::arg("source"), nb::arg("source_slot"), nb::arg("target"), nb::arg("target_slot"),
                nb::arg("count") = nb::none(),
                "What a drag & drop does: into an empty slot, onto a stack of the same, or it changes places "
                "with something else. Returns how many moved.")
            .def(
                "split",
                [](PyItems& self, PyEntity entity, int slot, int count) {
                    return place(self.system->split(registry(self), entity.toEngine(), slot, count));
                },
                nb::arg("entity"), nb::arg("slot"), nb::arg("count"),
                "Puts a part of a stack in an empty slot, and returns that, or None.")
            .def(
                "equip",
                [](PyItems& self, PyEntity entity, int slot) {
                    return place(self.system->equip(registry(self), entity.toEngine(), slot));
                },
                nb::arg("entity"), nb::arg("slot"),
                "Into the first equipment slot that accepts it: returns that, or None.")
            .def(
                "unequip",
                [](PyItems& self, PyEntity entity, int slot) {
                    return place(self.system->unequip(registry(self), entity.toEngine(), slot));
                },
                nb::arg("entity"), nb::arg("slot"), "Returns where it went, or None.")
            .def(
                "use",
                [](PyItems& self, PyEntity entity, int slot, std::optional<PyEntity> target) {
                    return self.system->useItem(registry(self), *self.app->abilities().system,
                                                entity.toEngine(), slot, engineEntity(target));
                },
                nb::arg("entity"), nb::arg("slot"), nb::arg("target") = nb::none(),
                "Puts the effects of the item on target (None = on whoever uses it). False, and it isn't "
                "used up, if none could be put.")
            .def(
                "sort",
                [](PyItems& self, PyEntity entity) { self.system->sort(registry(self), entity.toEngine()); },
                nb::arg("entity"), "Joins stacks and puts them in order.")
            .def(
                "weight",
                [](PyItems& self, PyEntity entity) {
                    return self.system->weight(registry(self), entity.toEngine());
                },
                nb::arg("entity"), "Of everything, also what it wears.")
            .def(
                "update", [](PyItems& self) { self.update(); },
                "New data, and inventories from a scene, without a running application.");
    }

} // namespace mge::python
