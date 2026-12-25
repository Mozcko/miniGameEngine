#include <mge/gameplay/Abilities.h>

#include <mge/core/EventBus.h>
#include <mge/core/Log.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace mge {

    namespace {
        // Of a step: what has less time left than this is over (as in Attributes)
        constexpr float kLastBit = 0.1f;

        // `abilities` may be null: no tags
        bool tagsAllow(const Abilities* abilities, const std::vector<std::string>& needs,
                       const std::vector<std::string>& blockedBy) {
            const auto has = [abilities](const std::string& tag) {
                return abilities && abilities->hasTag(tag);
            };
            return std::all_of(needs.begin(), needs.end(), has) &&
                   std::none_of(blockedBy.begin(), blockedBy.end(), has);
        }

        bool canPay(const Attributes* attributes, const AbilityDef& ability) {
            return std::all_of(ability.costs.begin(), ability.costs.end(), [attributes](const auto& cost) {
                return cost.second <= 0.0f || (attributes && attributes->value(cost.first) >= cost.second);
            });
        }

        std::vector<float> amountsOf(Registry& registry, const EffectDef& def, Entity source) {
            const Attributes* attributes =
                registry.valid(source) ? registry.tryGet<Attributes>(source) : nullptr;
            std::vector<float> amounts;
            amounts.reserve(def.changes.size());
            for (const EffectChange& change : def.changes) {
                const bool more = attributes && !change.from.empty();
                amounts.push_back(change.by + (more ? change.times * attributes->value(change.from) : 0.0f));
            }
            return amounts;
        }

        float stacked(const AttributeModifier& modifier, int stacks) {
            switch (modifier.op) {
            case ModifierOp::Multiply: return std::pow(modifier.value, static_cast<float>(stacks));
            case ModifierOp::Override: return modifier.value;
            case ModifierOp::Add:
            case ModifierOp::Percent: break;
            }
            return modifier.value * static_cast<float>(stacks);
        }

        void removeModifiers(Attributes* attributes, ActiveEffect& effect) {
            for (const ModifierId id : effect.modifiers) {
                if (attributes) {
                    attributes->removeModifier(id);
                }
            }
            effect.modifiers.clear();
        }

        void addModifiers(Attributes* attributes, const EffectDef& def, ActiveEffect& effect) {
            removeModifiers(attributes, effect);
            for (const AttributeModifier& modifier : def.modifiers) {
                if (attributes) {
                    AttributeModifier added = modifier;
                    added.value = stacked(modifier, effect.stacks);
                    added.source = def.name;
                    added.duration = 0.0f; // The effect keeps the time
                    effect.modifiers.push_back(attributes->addModifier(std::move(added)));
                }
            }
        }
    } // namespace

    // --- Abilities ---

    void Abilities::grant(std::string_view ability) {
        if (!ability.empty() && !find(ability)) {
            known.push_back({std::string(ability)});
        }
    }

    bool Abilities::revoke(std::string_view ability) {
        const auto found = std::find_if(known.begin(), known.end(), [ability](const AbilityState& state) {
            return state.name == ability;
        });
        if (found == known.end()) {
            return false;
        }
        known.erase(found);
        return true;
    }

    const AbilityState* Abilities::find(std::string_view ability) const {
        for (const AbilityState& state : known) {
            if (state.name == ability) {
                return &state;
            }
        }
        return nullptr;
    }

    AbilityState* Abilities::find(std::string_view ability) {
        return const_cast<AbilityState*>(std::as_const(*this).find(ability));
    }

    void Abilities::addTag(std::string_view tag) {
        if (!tag.empty() && std::find(tags.begin(), tags.end(), tag) == tags.end()) {
            tags.emplace_back(tag);
        }
    }

    bool Abilities::removeTag(std::string_view tag) {
        const auto found = std::find(tags.begin(), tags.end(), tag);
        if (found == tags.end()) {
            return false;
        }
        tags.erase(found);
        return true;
    }

    bool Abilities::hasTag(std::string_view tag) const {
        const auto matches = [tag](const std::string& own) { return tagMatches(own, tag); };
        return std::any_of(tags.begin(), tags.end(), matches) ||
               std::any_of(effects.begin(), effects.end(), [&matches](const ActiveEffect& effect) {
                   return std::any_of(effect.tags.begin(), effect.tags.end(), matches);
               });
    }

    const ActiveEffect* Abilities::findEffect(std::string_view effect) const {
        for (const ActiveEffect& active : effects) {
            if (active.effect == effect) {
                return &active;
            }
        }
        return nullptr;
    }

    // --- AbilitySystem: the data ---

    void AbilitySystem::use(AbilityLibrary library) {
        m_library = std::move(library);
        m_library.merge(m_added);
        m_changed = true;
    }

    void AbilitySystem::use(Handle<AbilityLibrary> library) {
        m_asset = std::move(library);
        m_assetVersion = 0;
    }

    void AbilitySystem::add(const AbilityLibrary& library) {
        m_added.merge(library);
        m_library.merge(library);
        m_changed = true;
    }

    // What is on follows the new data
    void AbilitySystem::refresh(Registry& registry) {
        registry.each<Abilities>([&](Entity entity, Abilities& abilities) {
            Attributes* attributes = registry.tryGet<Attributes>(entity);
            end(registry, entity, [this](const ActiveEffect& effect) {
                const EffectDef* def = m_library.effect(effect.effect);
                return !def || !def->lasts();
            });
            for (ActiveEffect& effect : abilities.effects) {
                const EffectDef& def = *m_library.effect(effect.effect);
                const bool lasted = effect.duration <= 0.0f;
                effect.duration = def.permanent ? 0.0f : def.duration;
                effect.remaining = lasted ? effect.duration : std::min(effect.remaining, effect.duration);
                effect.untilNext = effect.period > 0.0f ? std::min(effect.untilNext, def.period) : def.period;
                effect.period = def.period;
                effect.tags = def.tags;
                effect.changes = amountsOf(registry, def, effect.source);
                if (def.maxStacks > 0) {
                    effect.stacks = std::min(effect.stacks, def.maxStacks);
                }
                addModifiers(attributes, def, effect);
            }
        });
    }

    // --- Using abilities ---

    AbilityCheck AbilitySystem::check(Registry& registry, Entity user, std::string_view ability,
                                      Entity target) const {
        const AbilityDef* def = m_library.ability(ability);
        if (!def) {
            return AbilityCheck::Unknown;
        }
        const Abilities* abilities = registry.valid(user) ? registry.tryGet<Abilities>(user) : nullptr;
        const AbilityState* state = abilities ? abilities->find(ability) : nullptr;
        if (!state) {
            return AbilityCheck::NotKnown;
        }
        if (!abilities->casting.empty()) {
            return AbilityCheck::Casting;
        }
        if (state->used >= def->charges) {
            return AbilityCheck::Cooldown;
        }
        if (!tagsAllow(abilities, def->needs, def->blockedBy)) {
            return AbilityCheck::Tags;
        }
        if (!canPay(registry.tryGet<Attributes>(user), *def)) {
            return AbilityCheck::Cost;
        }
        if (!def->effects.empty() && !registry.valid(target)) {
            return AbilityCheck::Target;
        }
        return AbilityCheck::Ok;
    }

    AbilityStatus AbilitySystem::status(Registry& registry, Entity user, std::string_view ability) const {
        AbilityStatus status;
        status.check = check(registry, user, ability, user);
        const AbilityDef* def = m_library.ability(ability);
        const Abilities* abilities = registry.valid(user) ? registry.tryGet<Abilities>(user) : nullptr;
        const AbilityState* state = abilities ? abilities->find(ability) : nullptr;
        if (def && state) {
            status.maxCharges = def->charges;
            status.charges = std::max(def->charges - state->used, 0);
            status.recharge = state->used > 0 ? state->recharge : 0.0f;
            status.cooldown = def->cooldown;
        }
        return status;
    }

    AbilityCheck AbilitySystem::cast(Registry& registry, Entity user, std::string_view ability,
                                     Entity target) {
        const AbilityCheck result = check(registry, user, ability, target);
        if (result != AbilityCheck::Ok) {
            return result;
        }
        const AbilityDef& def = *m_library.ability(ability);
        if (def.castTime <= 0.0f) {
            perform(registry, user, def, target);
            return result;
        }
        Abilities& abilities = registry.get<Abilities>(user);
        abilities.casting = def.name;
        abilities.castTarget = target;
        abilities.castTime = def.castTime;
        abilities.castLeft = def.castTime;
        emit({AbilityEvent::Kind::CastStarted, user, target, def.name});
        return result;
    }

    bool AbilitySystem::cancel(Registry& registry, Entity user) {
        Abilities* abilities = registry.valid(user) ? registry.tryGet<Abilities>(user) : nullptr;
        if (!abilities || abilities->casting.empty()) {
            return false;
        }
        stopCast(user, *abilities, AbilityCheck::Ok);
        return true;
    }

    void AbilitySystem::stopCast(Entity entity, Abilities& abilities, AbilityCheck reason) {
        emit({AbilityEvent::Kind::CastCancelled, entity, abilities.castTarget, abilities.casting, 1, reason});
        abilities.casting.clear();
        abilities.castTarget = kNullEntity;
        abilities.castLeft = 0.0f;
    }

    void AbilitySystem::perform(Registry& registry, Entity user, const AbilityDef& ability, Entity target) {
        if (Attributes* attributes = registry.tryGet<Attributes>(user)) {
            for (const auto& cost : ability.costs) {
                attributes->change(cost.first, -cost.second);
            }
        }
        if (ability.cooldown > 0.0f) {
            AbilityState& state = *registry.get<Abilities>(user).find(ability.name);
            if (state.used++ == 0) {
                state.recharge = ability.cooldown;
            }
        }
        emit({AbilityEvent::Kind::Used, user, target, ability.name});
        // They may add an Abilities to the target, which moves the others: no reference to one from here on
        for (const std::string& effect : ability.selfEffects) {
            apply(registry, user, effect, user);
        }
        for (const std::string& effect : ability.effects) {
            apply(registry, target, effect, user);
        }
    }

    // --- Effects ---

    bool AbilitySystem::apply(Registry& registry, Entity target, std::string_view effect, Entity source) {
        const EffectDef* def = m_library.effect(effect);
        if (!def) {
            MGE_LOG_WARN("Gameplay", "AbilitySystem::apply: there is no effect \"", effect, "\"");
            return false;
        }
        if (!registry.valid(target)) {
            return false;
        }
        Abilities* abilities = registry.tryGet<Abilities>(target);
        if (!tagsAllow(abilities, def->needs, def->blockedBy)) {
            return false;
        }
        const ActiveEffect* before = abilities ? abilities->findEffect(effect) : nullptr;
        if (before && def->stacking == EffectStacking::Ignore) {
            return false;
        }
        for (const std::string& tag : def->removes) {
            removeTagged(registry, target, tag);
        }
        std::vector<float> amounts = amountsOf(registry, *def, source);
        if (!def->lasts()) {
            emit({AbilityEvent::Kind::EffectStarted, target, source, def->name});
            change(registry, target, *def, amounts, 1);
            return true;
        }

        if (!abilities) {
            abilities = &registry.add<Abilities>(target);
        }
        const auto same = [def](const ActiveEffect& active) { return active.effect == def->name; };
        auto found = std::find_if(abilities->effects.begin(), abilities->effects.end(), same);
        if (def->stacking == EffectStacking::Separate) {
            const auto count = std::count_if(abilities->effects.begin(), abilities->effects.end(), same);
            if (def->maxStacks > 0 && count >= def->maxStacks) {
                remove(registry, target, found->id); // The oldest one makes room
            }
            found = abilities->effects.end();
        }
        const bool again = found != abilities->effects.end();
        if (!again) {
            ActiveEffect started;
            started.effect = def->name;
            started.period = def->period;
            started.untilNext = def->period;
            started.tags = def->tags;
            started.id = ++abilities->lastEffect;
            abilities->effects.push_back(std::move(started));
            found = abilities->effects.end() - 1;
        } else if (def->stacking == EffectStacking::Stack &&
                   (def->maxStacks == 0 || found->stacks < def->maxStacks)) {
            ++found->stacks;
        }
        found->source = source;
        found->duration = def->permanent ? 0.0f : def->duration;
        found->remaining = found->duration;
        found->changes = std::move(amounts);
        addModifiers(registry.tryGet<Attributes>(target), *def, *found);
        emit({again ? AbilityEvent::Kind::EffectAgain : AbilityEvent::Kind::EffectStarted, target, source,
              def->name, found->stacks});
        if (def->period <= 0.0f) {
            change(registry, target, *def, found->changes, 1);
        }
        return true;
    }

    void AbilitySystem::change(Registry& registry, Entity entity, const EffectDef& def,
                               const std::vector<float>& amounts, int stacks) {
        Attributes* attributes = registry.tryGet<Attributes>(entity);
        for (std::size_t i = 0; attributes && i < def.changes.size() && i < amounts.size(); ++i) {
            attributes->change(def.changes[i].attribute, amounts[i] * static_cast<float>(stacks));
        }
    }

    template <typename Which> int AbilitySystem::end(Registry& registry, Entity target, Which&& which) {
        Abilities* abilities = registry.valid(target) ? registry.tryGet<Abilities>(target) : nullptr;
        if (!abilities) {
            return 0;
        }
        int count = 0;
        for (std::size_t i = 0; i < abilities->effects.size();) {
            ActiveEffect& effect = abilities->effects[i];
            if (!which(std::as_const(effect))) {
                ++i;
                continue;
            }
            removeModifiers(registry.tryGet<Attributes>(target), effect);
            emit({AbilityEvent::Kind::EffectEnded, target, effect.source, effect.effect, effect.stacks});
            abilities->effects.erase(abilities->effects.begin() + static_cast<std::ptrdiff_t>(i));
            ++count;
        }
        return count;
    }

    int AbilitySystem::remove(Registry& registry, Entity target, std::string_view effect) {
        return end(registry, target,
                   [effect](const ActiveEffect& active) { return active.effect == effect; });
    }

    int AbilitySystem::removeTagged(Registry& registry, Entity target, std::string_view tag) {
        return end(registry, target, [tag](const ActiveEffect& active) {
            return std::any_of(active.tags.begin(), active.tags.end(),
                               [tag](const std::string& own) { return tagMatches(own, tag); });
        });
    }

    bool AbilitySystem::remove(Registry& registry, Entity target, EffectId id) {
        return end(registry, target, [id](const ActiveEffect& active) { return active.id == id; }) > 0;
    }

    // --- Time ---

    void AbilitySystem::updateCooldowns(Abilities& abilities, float dt) {
        for (AbilityState& state : abilities.known) {
            if (state.used <= 0) {
                continue;
            }
            state.recharge -= dt;
            if (state.recharge >= dt * kLastBit) {
                continue;
            }
            const AbilityDef* def = m_library.ability(state.name);
            state.used = std::min(state.used, def ? def->charges : 1);
            // More than one may be back after a long step
            while (state.used > 0 && state.recharge < dt * kLastBit) {
                --state.used;
                state.recharge += def ? def->cooldown : 0.0f;
            }
            if (state.used == 0) {
                state.recharge = 0.0f;
            }
        }
    }

    void AbilitySystem::updateEffects(Registry& registry, Entity entity, Abilities& abilities, float dt) {
        bool over = false;
        for (ActiveEffect& effect : abilities.effects) {
            float lived = dt;
            if (effect.duration > 0.0f) {
                if (effect.remaining - dt < dt * kLastBit) {
                    lived = effect.remaining;
                    effect.remaining = 0.0f;
                    over = true;
                } else {
                    effect.remaining -= dt;
                }
            }
            if (effect.period <= 0.0f) {
                continue;
            }
            // The limits are for what comes from code or a broken save: this has to come to an end
            const float period = std::max(effect.period, kShortestPeriod);
            effect.untilNext = std::max(effect.untilNext, 0.0f) - lived;
            const EffectDef* def =
                effect.untilNext < dt * kLastBit ? m_library.effect(effect.effect) : nullptr;
            while (effect.untilNext < dt * kLastBit) {
                if (def) {
                    change(registry, entity, *def, effect.changes, effect.stacks);
                }
                effect.untilNext += period;
            }
        }
        if (over) {
            end(registry, entity, [](const ActiveEffect& effect) {
                return effect.duration > 0.0f && effect.remaining <= 0.0f;
            });
        }
    }

    bool AbilitySystem::updateCast(Registry& registry, Entity entity, Abilities& abilities, float dt) {
        const AbilityDef* def = m_library.ability(abilities.casting);
        if (!def || !abilities.find(abilities.casting)) {
            stopCast(entity, abilities, def ? AbilityCheck::NotKnown : AbilityCheck::Unknown);
        } else if (!tagsAllow(&abilities, def->needs, def->blockedBy)) {
            stopCast(entity, abilities, AbilityCheck::Tags);
        } else if (!abilities.castTarget.isNull() && !registry.valid(abilities.castTarget)) {
            stopCast(entity, abilities, AbilityCheck::Target);
        } else {
            abilities.castLeft = std::max(abilities.castLeft - dt, 0.0f);
            return abilities.castLeft < dt * kLastBit;
        }
        return false;
    }

    void AbilitySystem::update(Registry& registry, float dt) {
        if (m_asset.ready() && m_asset.version() != m_assetVersion) {
            m_assetVersion = m_asset.version();
            use(*m_asset);
        }
        if (m_changed) {
            m_changed = false;
            refresh(registry);
        }
        if (dt <= 0.0f) {
            return;
        }
        m_done.clear();
        registry.each<Abilities>([&](Entity entity, Abilities& abilities) {
            updateCooldowns(abilities, dt);
            updateEffects(registry, entity, abilities, dt);
            if (!abilities.casting.empty() && updateCast(registry, entity, abilities, dt)) {
                m_done.push_back(entity);
            }
        });
        // What they do may add components, or stop another one of these
        for (const Entity entity : m_done) {
            Abilities& abilities = registry.get<Abilities>(entity);
            const std::string ability = std::move(abilities.casting);
            const Entity target = abilities.castTarget;
            abilities.casting.clear();
            const AbilityCheck result = check(registry, entity, ability, target);
            if (result == AbilityCheck::Ok) {
                abilities.castTarget = kNullEntity;
                perform(registry, entity, *m_library.ability(ability), target);
            } else {
                abilities.casting = ability;
                stopCast(entity, abilities, result);
            }
        }
    }

    void AbilitySystem::emit(AbilityEvent event) {
        if (m_events) {
            m_events->emit(std::move(event));
        }
    }

    void addAbilitySystem(World& world, AbilitySystem& system) {
        world.addSystem(SystemPhase::Fixed, "AbilitySystem",
                        [&system](World& w, float dt) { system.update(w.registry(), dt); });
    }

} // namespace mge
