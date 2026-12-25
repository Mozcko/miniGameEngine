#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/ecs/Entity.h>
#include <mge/gameplay/AbilityData.h>
#include <mge/gameplay/Attributes.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Abilities and effects at work (#514): who can use what and when, and what lasts on whom. What each of them
// does is data (AbilityData.h); costs and changes go to the entity's Attributes. Headless.
//
//   AbilitySystem magic(&app.events());
//   magic.use(app.assets().load<AbilityLibrary>("spells.abilities.json")); // registerAbilityLoader first
//   addAbilitySystem(app.world(), magic);
//   addAttributeSystem(app.world(), &app.events());
//
//   registry.add<Abilities>(hero).grant("fireball");
//   if (magic.cast(registry, hero, "fireball", enemy) == AbilityCheck::Cooldown) { ... }
//   magic.apply(registry, enemy, "burning", hero); // An effect without an ability: a trap, a projectile
//   registry.get<Abilities>(enemy).hasTag("status.burning");
namespace mge {

    class EventBus;
    class Registry;
    class World;

    using EffectId = std::uint32_t;
    inline constexpr EffectId kInvalidEffect = 0;

    struct AbilityState {
        std::string name;
        int used = 0;          // Charges that aren't back yet
        float recharge = 0.0f; // Seconds until the next one is
    };

    // An effect that lasts, on whoever has it
    struct ActiveEffect {
        std::string effect;
        Entity source{}; // Whoever caused it. It may be gone by now
        int stacks = 1;
        float duration = 0.0f; // Seconds. 0 = until it's removed
        float remaining = 0.0f;
        float period = 0.0f;
        float untilNext = 0.0f;              // Seconds until its changes come again
        std::vector<std::string> tags{};     // Of the effect
        std::vector<ModifierId> modifiers{}; // In the Attributes of the entity
        std::vector<float> changes{};        // How much of each change, for one stack
        EffectId id = kInvalidEffect;
    };

    // Component: what an entity can use, what it's using, and what is on it. AbilitySystem adds it to
    // whatever gets an effect that lasts.
    struct Abilities {
        std::vector<AbilityState> known;
        std::vector<ActiveEffect> effects; // The oldest one first
        std::vector<std::string> tags; // Its own ones ("boss", "immune.fire"), besides those of its effects

        std::string casting; // The ability, "" = none
        Entity castTarget{};
        float castTime = 0.0f; // Seconds in all
        float castLeft = 0.0f;

        EffectId lastEffect = kInvalidEffect;

        void grant(std::string_view ability); // Nothing if it's known
        bool revoke(std::string_view ability);
        const AbilityState* find(std::string_view ability) const;
        AbilityState* find(std::string_view ability);

        void addTag(std::string_view tag);
        bool removeTag(std::string_view tag); // An own one
        // An own one or of an effect, that one or a kind of it: hasTag("status") with "status.burning"
        bool hasTag(std::string_view tag) const;

        const ActiveEffect* findEffect(std::string_view effect) const; // The oldest one of that name
    };

    enum class AbilityCheck : std::uint8_t {
        Ok,
        Unknown,  // There is no such ability in the data
        NotKnown, // The entity doesn't have it: Abilities::grant
        Casting,  // Something else, or the same
        Cooldown, // No charge left
        Tags,     // One that it needs isn't there, or one that blocks it is
        Cost,     // Not enough of an attribute
        Target    // It has effects for a target, and there is none
    };

    // For the buttons of a HUD
    struct AbilityStatus {
        AbilityCheck check = AbilityCheck::Unknown; // As if there was a target
        int charges = 0;
        int maxCharges = 0;
        float recharge = 0.0f; // Seconds until the next charge is back, 0 if none is missing
        float cooldown = 0.0f; // How long that takes in all
    };

    // On the event bus
    struct AbilityEvent {
        enum class Kind : std::uint8_t {
            CastStarted,   // With a cast time
            Used,          // Paid for, and its effects are on. Area and projectile abilities start here
            CastCancelled, // `reason`: Ok = AbilitySystem::cancel
            EffectStarted, // Also instant ones
            EffectAgain,   // It came again to somebody who had it
            EffectEnded
        };
        Kind kind = Kind::Used;
        Entity entity{}; // Who uses the ability, or has the effect
        Entity other{};  // The target of the ability, or who caused the effect
        std::string name;
        int stacks = 1;                         // Of the effect
        AbilityCheck reason = AbilityCheck::Ok; // Why the cast was cancelled
    };

    class AbilitySystem {
    public:
        explicit AbilitySystem(EventBus* events = nullptr) : m_events(events) {}

        // What there is. Effects that are on change along with it: hot reload
        void use(AbilityLibrary library);
        void use(Handle<AbilityLibrary> library); // From when it's loaded, and again when its file changes
        void add(const AbilityLibrary& library);  // On top of it, also when that changes
        const AbilityLibrary& library() const { return m_library; }

        // If `user` could use it now
        AbilityCheck check(Registry& registry, Entity user, std::string_view ability,
                           Entity target = kNullEntity) const;
        AbilityStatus status(Registry& registry, Entity user, std::string_view ability) const;
        // Uses it, or starts casting it
        AbilityCheck cast(Registry& registry, Entity user, std::string_view ability,
                          Entity target = kNullEntity);
        bool cancel(Registry& registry, Entity user); // What it's casting, which costs nothing then

        // False if a tag is missing or blocks it, or it's there and doesn't stack
        bool apply(Registry& registry, Entity target, std::string_view effect, Entity source = kNullEntity);
        // They return how many ended
        int remove(Registry& registry, Entity target, std::string_view effect);
        int removeTagged(Registry& registry, Entity target, std::string_view tag); // Those that give that tag
        bool remove(Registry& registry, Entity target, EffectId id);

        // Time goes by: cooldowns, casts and effects. addAbilitySystem does it.
        void update(Registry& registry, float dt);

    private:
        void emit(AbilityEvent event);
        void perform(Registry& registry, Entity user, const AbilityDef& ability, Entity target);
        void change(Registry& registry, Entity entity, const EffectDef& def,
                    const std::vector<float>& amounts, int stacks);
        void refresh(Registry& registry);
        template <typename Which> int end(Registry& registry, Entity target, Which&& which);
        void updateCooldowns(Abilities& abilities, float dt);
        void updateEffects(Registry& registry, Entity entity, Abilities& abilities, float dt);
        // True when it's done
        bool updateCast(Registry& registry, Entity entity, Abilities& abilities, float dt);
        void stopCast(Entity entity, Abilities& abilities, AbilityCheck reason);

        EventBus* m_events = nullptr;
        AbilityLibrary m_library; // In use, with what was added
        AbilityLibrary m_added;
        Handle<AbilityLibrary> m_asset;
        std::uint32_t m_assetVersion = 0;
        bool m_changed = false;     // The library, since the last update
        std::vector<Entity> m_done; // Casts that ended in this step
    };

    // In the Fixed phase. Add it before addAttributeSystem, so that a step tells its own changes
    void addAbilitySystem(World& world, AbilitySystem& system);

} // namespace mge
