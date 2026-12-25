// NOLINTBEGIN(readability-identifier-naming)
// C API: abilities, effects and tags (#514)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>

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

namespace mge::c_impl {
    void stepAbilities(mge_app& app, float dt) {
        if (app.world && app.abilities) {
            app.abilities->update(app.world->registry(), dt);
        }
    }

    mge::AbilitySystem* abilitySystem(mge_app* app) {
        if (!app || !app->world || !app->app) return nullptr;
        if (!app->abilities) app->abilities = std::make_unique<mge::AbilitySystem>(&app->app->events());
        return app->abilities.get();
    }
} // namespace mge::c_impl

namespace {

    using mge::c_impl::abilitySystem;
    using mge::c_impl::fromEngineEntity;
    using mge::c_impl::toEngineEntity;

    mge::Abilities* abilitiesOf(mge_app* app, mge_entity entity) {
        return app && app->world ? app->world->registry().tryGet<mge::Abilities>(toEngineEntity(entity))
                                 : nullptr;
    }

    // The entity's, made if it has none; null if there is no such entity
    mge::Abilities* getOrAdd(mge_app* app, mge_entity entity) {
        if (!abilitySystem(app)) return nullptr;
        if (mge::Abilities* abilities = abilitiesOf(app, entity)) return abilities;
        mge::Registry& registry = app->world->registry();
        if (!registry.valid(toEngineEntity(entity))) {
            mge::c_impl::setLastError("Abilities: there is no such entity");
            return nullptr;
        }
        return &registry.add<mge::Abilities>(toEngineEntity(entity));
    }

    std::optional<mge::AbilityLibrary> parse(std::string_view json, const std::string& where) {
        std::vector<std::string> errors;
        std::optional<mge::AbilityLibrary> library = mge::parseAbilityText(json, &errors);
        if (!library) {
            std::string message = where;
            for (const std::string& error : errors) message += "\n" + error;
            mge::c_impl::setLastError(message);
        }
        return library;
    }

    int32_t count(std::size_t size) {
        return static_cast<int32_t>(size);
    }

} // namespace

extern "C" {

mge_result mge_abilities_load(mge_app* app, const char* path) {
    mge::AbilitySystem* system = abilitySystem(app);
    if (!system || !path) return MGE_ERROR_INVALID_ARGUMENT;
    const std::optional<std::vector<std::uint8_t>> bytes = mge::readAssetFile(path);
    if (!bytes) {
        mge::c_impl::setLastError(std::string("mge_abilities_load: can't read ") + path);
        return MGE_ERROR_NOT_FOUND;
    }
    std::optional<mge::AbilityLibrary> library =
        parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()}, path);
    if (!library) return MGE_ERROR_INVALID_ARGUMENT;
    system->use(std::move(*library));
    return MGE_OK;
}

mge_result mge_abilities_add(mge_app* app, const char* json) {
    mge::AbilitySystem* system = abilitySystem(app);
    if (!system || !json) return MGE_ERROR_INVALID_ARGUMENT;
    const std::optional<mge::AbilityLibrary> library = parse(json, "mge_abilities_add");
    if (!library) return MGE_ERROR_INVALID_ARGUMENT;
    system->add(*library);
    return MGE_OK;
}

mge_result mge_ability_grant(mge_app* app, mge_entity entity, const char* ability) {
    if (!ability || !*ability) return MGE_ERROR_INVALID_ARGUMENT;
    mge::Abilities* abilities = getOrAdd(app, entity);
    if (!abilities) return MGE_ERROR_INVALID_HANDLE;
    abilities->grant(ability);
    return MGE_OK;
}

mge_result mge_ability_revoke(mge_app* app, mge_entity entity, const char* ability) {
    mge::Abilities* abilities = abilitiesOf(app, entity);
    return abilities && ability && abilities->revoke(ability) ? MGE_OK : MGE_ERROR_NOT_FOUND;
}

int32_t mge_ability_count(mge_app* app, mge_entity entity) {
    const mge::Abilities* abilities = abilitiesOf(app, entity);
    return abilities ? count(abilities->known.size()) : 0;
}

const char* mge_ability_name(mge_app* app, mge_entity entity, int32_t index) {
    if (index < 0 || index >= mge_ability_count(app, entity)) return nullptr;
    return abilitiesOf(app, entity)->known[static_cast<std::size_t>(index)].name.c_str();
}

mge_ability_check mge_ability_cast(mge_app* app, mge_entity entity, const char* ability, mge_entity target) {
    mge::AbilitySystem* system = abilitySystem(app);
    if (!system || !ability) return MGE_ABILITY_UNKNOWN;
    return static_cast<mge_ability_check>(
        system->cast(app->world->registry(), toEngineEntity(entity), ability, toEngineEntity(target)));
}

mge_ability_check mge_ability_can_cast(mge_app* app, mge_entity entity, const char* ability,
                                       mge_entity target) {
    mge::AbilitySystem* system = abilitySystem(app);
    if (!system || !ability) return MGE_ABILITY_UNKNOWN;
    return static_cast<mge_ability_check>(
        system->check(app->world->registry(), toEngineEntity(entity), ability, toEngineEntity(target)));
}

bool mge_ability_cancel(mge_app* app, mge_entity entity) {
    mge::AbilitySystem* system = abilitySystem(app);
    return system && system->cancel(app->world->registry(), toEngineEntity(entity));
}

const char* mge_ability_casting(mge_app* app, mge_entity entity, float* out_time, float* out_left) {
    const mge::Abilities* abilities = abilitiesOf(app, entity);
    const bool casting = abilities && !abilities->casting.empty();
    if (out_time) *out_time = casting ? abilities->castTime : 0.0f;
    if (out_left) *out_left = casting ? abilities->castLeft : 0.0f;
    return casting ? abilities->casting.c_str() : nullptr;
}

mge_result mge_ability_get_status(mge_app* app, mge_entity entity, const char* ability,
                                  mge_ability_status* out_status) {
    mge::AbilitySystem* system = abilitySystem(app);
    if (!system || !ability || !out_status) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::AbilityStatus status = system->status(app->world->registry(), toEngineEntity(entity), ability);
    mge_ability_status full{};
    full.check = static_cast<mge_ability_check>(status.check);
    full.charges = status.charges;
    full.max_charges = status.maxCharges;
    full.recharge = status.recharge;
    full.cooldown = status.cooldown;
    return mge::c_impl::writeStruct(full, out_status, "out_status");
}

bool mge_effect_apply(mge_app* app, mge_entity target, const char* effect, mge_entity source) {
    mge::AbilitySystem* system = abilitySystem(app);
    return system && effect &&
           system->apply(app->world->registry(), toEngineEntity(target), effect, toEngineEntity(source));
}

int32_t mge_effect_remove(mge_app* app, mge_entity entity, const char* effect) {
    mge::AbilitySystem* system = abilitySystem(app);
    return system && effect ? system->remove(app->world->registry(), toEngineEntity(entity), effect) : 0;
}

int32_t mge_effect_remove_tagged(mge_app* app, mge_entity entity, const char* tag) {
    mge::AbilitySystem* system = abilitySystem(app);
    return system && tag ? system->removeTagged(app->world->registry(), toEngineEntity(entity), tag) : 0;
}

bool mge_effect_remove_id(mge_app* app, mge_entity entity, uint32_t id) {
    mge::AbilitySystem* system = abilitySystem(app);
    return system && system->remove(app->world->registry(), toEngineEntity(entity), id);
}

int32_t mge_effect_count(mge_app* app, mge_entity entity) {
    const mge::Abilities* abilities = abilitiesOf(app, entity);
    return abilities ? count(abilities->effects.size()) : 0;
}

mge_result mge_effect_get(mge_app* app, mge_entity entity, int32_t index, mge_active_effect* out_effect) {
    if (!out_effect) return MGE_ERROR_INVALID_ARGUMENT;
    if (index < 0 || index >= mge_effect_count(app, entity)) return MGE_ERROR_NOT_FOUND;
    const mge::ActiveEffect& effect = abilitiesOf(app, entity)->effects[static_cast<std::size_t>(index)];
    mge_active_effect full{};
    full.id = effect.id;
    full.effect = effect.effect.c_str();
    full.source = fromEngineEntity(effect.source);
    full.stacks = effect.stacks;
    full.duration = effect.duration;
    full.remaining = effect.remaining;
    return mge::c_impl::writeStruct(full, out_effect, "out_effect");
}

mge_result mge_tag_add(mge_app* app, mge_entity entity, const char* tag) {
    if (!tag || !*tag) return MGE_ERROR_INVALID_ARGUMENT;
    mge::Abilities* abilities = getOrAdd(app, entity);
    if (!abilities) return MGE_ERROR_INVALID_HANDLE;
    abilities->addTag(tag);
    return MGE_OK;
}

bool mge_tag_remove(mge_app* app, mge_entity entity, const char* tag) {
    mge::Abilities* abilities = abilitiesOf(app, entity);
    return abilities && tag && abilities->removeTag(tag);
}

bool mge_tag_has(mge_app* app, mge_entity entity, const char* tag) {
    const mge::Abilities* abilities = abilitiesOf(app, entity);
    return abilities && tag && abilities->hasTag(tag);
}

mge_subscription mge_abilities_on_event(mge_app* app, mge_ability_fn fn, void* user_data) {
    if (!abilitySystem(app) || !fn) return 0;
    return app->app->events().subscribe<mge::AbilityEvent>([fn, user_data](const mge::AbilityEvent& event) {
        mge_ability_event out{};
        out.kind = static_cast<mge_ability_event_kind>(event.kind);
        out.entity = fromEngineEntity(event.entity);
        out.other = fromEngineEntity(event.other);
        out.name = event.name.c_str();
        out.stacks = event.stacks;
        out.reason = static_cast<mge_ability_check>(event.reason);
        fn(&out, user_data);
    });
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
