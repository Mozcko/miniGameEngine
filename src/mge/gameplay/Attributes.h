#pragma once

#include <mge/core/ecs/Entity.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

// Attributes and modifiers (#513): health, strength, speed… as numbers with a name, and what changes them for
// a while or until it is taken off (a sword, a potion, a curse). Headless.
//
//   Attributes& stats = registry.add<Attributes>(hero);
//   stats.define({"maxHealth", 100.0f});
//   stats.define({"health", 100.0f, 0.0f, Attribute::kNoLimit, "maxHealth"}); // From 0 to maxHealth
//   stats.define({"strength", 10.0f});
//   stats.addModifier({"strength", ModifierOp::Add, 5.0f, 0.0f, "sword"}); // Until it is removed
//   stats.addModifier({"strength", ModifierOp::Percent, 0.2f, 10.0f, "potion"}); // +20 % for 10 s
//   stats.value("strength");        // (10 + 5) * 1.2 = 18
//   stats.change("health", -30.0f); // Damage: moves the base value
//   stats.removeModifiers("sword");
//
// How a value comes about, always in this order:
//   1. base + the sum of every Add
//   2. × (1 + the sum of every Percent), so two of +20 % make +40 %; not under 0
//   3. × each Multiply, so two of ×1.2 make ×1.44
//   4. An Override replaces all of that: the one with the highest priority, and of those the last one added
//   5. Not over `max` or the value of the attribute `maxFrom`, and then not under `min`
// Nothing else depends on the order in which modifiers were added.
namespace mge {

    class EventBus;
    class Registry;
    class World;

    enum class ModifierOp : std::uint8_t {
        Add,
        Percent,
        Multiply,
        Override
    };

    using ModifierId = std::uint32_t;
    inline constexpr ModifierId kInvalidModifier = 0;

    struct Attribute {
        static constexpr float kNoLimit = std::numeric_limits<float>::infinity();

        std::string name;
        float base = 0.0f;
        float min = -kNoLimit;
        float max = kNoLimit;
        std::string maxFrom{}; // The value of this other attribute is also a maximum ("" = none)
    };

    struct AttributeModifier {
        std::string attribute; // It may be one that is defined later, or never
        ModifierOp op = ModifierOp::Add;
        float value = 0.0f;               // Percent: 0.2 = +20 %
        float duration = 0.0f;            // Seconds. 0 = until it is removed
        std::string source{};             // What it comes from, to remove all of its modifiers at once
        int priority = 0;                 // Between overrides
        float remaining = 0.0f;           // Set by addModifier to `duration`
        ModifierId id = kInvalidModifier; // Set by addModifier
    };

    // Component
    class Attributes {
    public:
        // Adds the attribute, or replaces the one of that name (its modifiers stay). False without a name or
        // with a base that isn't a number.
        bool define(Attribute attribute);
        bool remove(std::string_view name);
        bool has(std::string_view name) const { return find(name) >= 0; }
        // Place in attributes(), for value(int), that saves looking for the name. -1 if there is none
        int find(std::string_view name) const;
        const std::vector<Attribute>& attributes() const { return m_attributes; } // As defined

        // With its modifiers. `missing` if there is no such attribute
        float value(std::string_view name, float missing = 0.0f) const;
        float value(int index) const { return m_values[static_cast<std::size_t>(index)].now; }
        // Without them
        float base(std::string_view name, float missing = 0.0f) const;

        // Both keep the base within the limits. False, or 0, if there is no such attribute.
        bool setBase(std::string_view name, float base);
        // Damage, healing, experience… Returns how much of `by` there was room for
        float change(std::string_view name, float by);

        // kInvalidModifier without an attribute, or with a value or a duration that makes no sense
        ModifierId addModifier(AttributeModifier modifier);
        bool removeModifier(ModifierId id);
        int removeModifiers(std::string_view source); // How many there were
        // Changes one that is there: its value, and how long it still lasts (0 = until it is removed)
        bool updateModifier(ModifierId id, float value, float remaining);
        const AttributeModifier* modifier(ModifierId id) const;
        const std::vector<AttributeModifier>& modifiers() const { return m_modifiers; } // As added

        // Time goes by: modifiers whose time is over go away. addAttributeSystem does it.
        void update(float dt);

        // Calls fn(attribute, before, after) for each value that isn't what it was at the last call. Not for
        // an attribute that is new since then, or was loaded. `fn` must not change this component.
        template <typename Fn> void reportChanges(Fn&& fn) {
            if (!m_unreported) {
                return;
            }
            m_unreported = false;
            for (std::size_t i = 0; i < m_attributes.size(); ++i) {
                Value& value = m_values[i];
                if (value.known && value.reported != value.now) {
                    fn(m_attributes[i], value.reported, value.now);
                }
                value.known = true;
                value.reported = value.now;
            }
        }

        // For saves (registerGameplayComponents)
        ModifierId lastModifier() const { return m_lastModifier; }
        void setLastModifier(ModifierId id) { m_lastModifier = id > m_lastModifier ? id : m_lastModifier; }
        void restoreAttributes(std::vector<Attribute> attributes);
        void restoreModifiers(std::vector<AttributeModifier> modifiers);

    private:
        struct Value {
            float now = 0.0f;
            float reported = 0.0f;
            bool known = false; // `reported` counts
            // While they are worked out
            float add = 0.0f;
            float percent = 0.0f;
            float multiply = 1.0f;
            bool replaced = false;
            float replacement = 0.0f;
            int priority = 0;
        };
        void refresh();
        float limited(std::size_t index, float value, std::size_t depth) const;
        float raw(std::size_t index) const;

        std::vector<Attribute> m_attributes;
        std::vector<Value> m_values; // One for each attribute
        std::vector<AttributeModifier> m_modifiers;
        ModifierId m_lastModifier = kInvalidModifier;
        bool m_unreported = false;
    };

    // On the event bus, for each value that changed during a fixed step or since the one before
    struct AttributeChanged {
        Entity entity;
        std::string attribute;
        float before = 0.0f;
        float after = 0.0f;
    };

    // A step of every Attributes component. `events` may be null.
    void updateAttributes(Registry& registry, EventBus* events, float dt);
    // The same as a system in the Fixed phase: addAttributeSystem(app.world(), &app.events())
    void addAttributeSystem(World& world, EventBus* events = nullptr);

} // namespace mge
