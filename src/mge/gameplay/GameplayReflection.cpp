#include <mge/gameplay/GameplayReflection.h>

#include <mge/core/serial/Reflection.h>
#include <mge/gameplay/Abilities.h>
#include <mge/gameplay/Attributes.h>
#include <mge/gameplay/FogOfWar.h>
#include <mge/gameplay/GroupOrders.h>
#include <mge/gameplay/Inventory.h>
#include <mge/gameplay/Selection.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace mge {

    namespace {
        constexpr std::array<const char*, 4> kOpNames{"add", "percent", "multiply", "override"};

        // Calls visit(name, member, default value)
        template <typename T, typename Visit>
        std::enable_if_t<std::is_same_v<std::remove_const_t<T>, Attribute>> eachField(T& attribute,
                                                                                      Visit&& visit) {
            const Attribute plain;
            visit("name", attribute.name, plain.name);
            visit("base", attribute.base, plain.base);
            visit("min", attribute.min, plain.min);
            visit("max", attribute.max, plain.max);
            visit("maxFrom", attribute.maxFrom, plain.maxFrom);
        }
        template <typename T, typename Visit>
        std::enable_if_t<std::is_same_v<std::remove_const_t<T>, AttributeModifier>> eachField(T& modifier,
                                                                                              Visit&& visit) {
            const AttributeModifier plain;
            visit("attribute", modifier.attribute, plain.attribute);
            visit("op", modifier.op, plain.op);
            visit("value", modifier.value, plain.value);
            visit("duration", modifier.duration, plain.duration);
            visit("remaining", modifier.remaining, plain.remaining);
            visit("source", modifier.source, plain.source);
            visit("priority", modifier.priority, plain.priority);
            visit("id", modifier.id, plain.id);
        }
        template <typename T, typename Visit>
        std::enable_if_t<std::is_same_v<std::remove_const_t<T>, AbilityState>> eachField(T& state,
                                                                                         Visit&& visit) {
            const AbilityState plain;
            visit("name", state.name, plain.name);
            visit("used", state.used, plain.used);
            visit("recharge", state.recharge, plain.recharge);
        }
        template <typename T, typename Visit>
        std::enable_if_t<std::is_same_v<std::remove_const_t<T>, ActiveEffect>> eachField(T& effect,
                                                                                         Visit&& visit) {
            const ActiveEffect plain;
            visit("effect", effect.effect, plain.effect);
            visit("source", effect.source, plain.source);
            visit("stacks", effect.stacks, plain.stacks);
            visit("duration", effect.duration, plain.duration);
            visit("remaining", effect.remaining, plain.remaining);
            visit("period", effect.period, plain.period);
            visit("untilNext", effect.untilNext, plain.untilNext);
            visit("tags", effect.tags, plain.tags);
            visit("modifiers", effect.modifiers, plain.modifiers);
            visit("changes", effect.changes, plain.changes);
            visit("id", effect.id, plain.id);
        }
        template <typename T, typename Visit>
        std::enable_if_t<std::is_same_v<std::remove_const_t<T>, InventorySlot>> eachField(T& slot,
                                                                                          Visit&& visit) {
            const InventorySlot plain;
            visit("item", slot.item, plain.item);
            visit("count", slot.count, plain.count);
            visit("instance", slot.instance, plain.instance);
            visit("name", slot.name, plain.name);
            visit("accepts", slot.accepts, plain.accepts);
            visit("equips", slot.equips, plain.equips);
            visit("modifiers", slot.modifiers, plain.modifiers);
        }
        template <typename T, typename Visit>
        std::enable_if_t<std::is_same_v<std::remove_const_t<T>, UnitMove>> eachField(T& move, Visit&& visit) {
            const UnitMove plain;
            visit("goal", move.goal, plain.goal);
            visit("place", move.place, plain.place);
            visit("pace", move.pace, plain.pace);
        }

        // An object with the fields that don't have their default value
        template <typename T> struct SparseCodec {
            static json::Value toJson(const T& object, const SerialContext& context) {
                json::Value value = json::Value::Object{};
                eachField(object, [&](const char* name, const auto& field, const auto& plain) {
                    if (field != plain) {
                        value.object()[name] =
                            FieldCodec<std::decay_t<decltype(field)>>::toJson(field, context);
                    }
                });
                return value;
            }
            static bool fromJson(const json::Value& value, T& object, const SerialContext& context) {
                if (!value.isObject()) {
                    return false;
                }
                bool good = true;
                eachField(object, [&](const char* name, auto& field, const auto&) {
                    const auto saved = value.asObject().find(name);
                    if (saved != value.asObject().end()) {
                        using Codec = FieldCodec<std::decay_t<decltype(field)>>;
                        good = Codec::fromJson(saved->second, field, context) && good;
                    }
                });
                return good;
            }
        };
    } // namespace

    template <> struct FieldCodec<ModifierOp> {
        static json::Value toJson(const ModifierOp& op, const SerialContext&) {
            return std::string(kOpNames[static_cast<std::size_t>(op)]);
        }
        static bool fromJson(const json::Value& value, ModifierOp& op, const SerialContext&) {
            for (std::size_t i = 0; value.isString() && i < kOpNames.size(); ++i) {
                if (value.asString() == kOpNames[i]) {
                    op = static_cast<ModifierOp>(i);
                    return true;
                }
            }
            return false;
        }
    };
    template <> struct FieldCodec<Attribute> : SparseCodec<Attribute> {};
    template <> struct FieldCodec<AttributeModifier> : SparseCodec<AttributeModifier> {};
    template <> struct FieldCodec<AbilityState> : SparseCodec<AbilityState> {};
    template <> struct FieldCodec<ActiveEffect> : SparseCodec<ActiveEffect> {};
    template <> struct FieldCodec<InventorySlot> : SparseCodec<InventorySlot> {};
    template <> struct FieldCodec<UnitMove> : SparseCodec<UnitMove> {};

    void registerGameplayComponents(Reflection& reflection) {
        reflection.reflect<Attributes>("Attributes")
            .property<std::vector<Attribute>>(
                "attributes", [](const Attributes& a) { return a.attributes(); },
                [](Attributes& a, std::vector<Attribute> all) { a.restoreAttributes(std::move(all)); })
            .property<std::vector<AttributeModifier>>(
                "modifiers", [](const Attributes& a) { return a.modifiers(); },
                [](Attributes& a, std::vector<AttributeModifier> all) { a.restoreModifiers(std::move(all)); })
            // So that a modifier that the game forgot to forget isn't taken for a new one
            .property<ModifierId>(
                "lastModifier", [](const Attributes& a) { return a.lastModifier(); },
                [](Attributes& a, ModifierId id) { a.setLastModifier(id); });
        MGE_REFLECT(reflection, Abilities, known, effects, tags, casting, castTarget, castTime, castLeft,
                    lastEffect);
        reflection.reflect<Inventory>("Inventory")
            .property<std::vector<InventorySlot>>(
                "slots", [](const Inventory& inventory) { return inventory.slots; },
                [](Inventory& inventory, std::vector<InventorySlot> slots) {
                    inventory.slots = std::move(slots);
                    inventory.changed = true;
                });
        MGE_REFLECT(reflection, FogViewer, radius, team, eyeHeight);
        MGE_REFLECT(reflection, Selectable, radius, team, kind, priority); // Not whether it is selected
        MGE_REFLECT(reflection, UnitOrders, moves, hold, hasPost, post);
    }

} // namespace mge
