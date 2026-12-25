// NOLINTBEGIN(readability-identifier-naming)
// C API: attributes and modifiers (#513)
#include <mge/c/mge_c_internal.h>

#include <mge/gameplay/Attributes.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>

namespace mge::c_impl {
    void stepAttributes(mge_app& app, float dt) {
        if (app.world && app.app) {
            updateAttributes(app.world->registry(), &app.app->events(), dt);
        }
    }
} // namespace mge::c_impl

namespace {

    // C lets any value into an enum, but C++ may not even read one that it doesn't have
    template <typename Enum> int enumValue(const Enum& value) {
        int number = 0;
        static_assert(sizeof(number) == sizeof(value), "C enums are ints");
        std::memcpy(&number, &value, sizeof(number));
        return number;
    }

    // What the caller's struct has, over the defaults that `out` comes with
    template <typename T> bool readStruct(const T& in, T& out, const char* name) {
        if (in.struct_size < sizeof(size_t)) {
            mge::c_impl::setLastError(std::string("Invalid ") + name + ".struct_size: set it to sizeof(" +
                                      name + ")");
            return false;
        }
        std::memcpy(&out, &in, std::min(in.struct_size, sizeof(T)));
        return true;
    }

    template <typename T> mge_result writeStruct(T& full, T* out, const char* name) {
        if (out->struct_size < sizeof(size_t)) {
            mge::c_impl::setLastError(std::string("Set ") + name + ".struct_size first");
            return MGE_ERROR_INVALID_ARGUMENT;
        }
        full.struct_size = std::min(out->struct_size, sizeof(T));
        std::memcpy(out, &full, full.struct_size);
        return MGE_OK;
    }

    std::string text(const char* string) {
        return string ? string : "";
    }

    mge::Attributes* attributesOf(mge_app* app, mge_entity entity) {
        return app && app->world
                   ? app->world->registry().tryGet<mge::Attributes>(mge::c_impl::toEngineEntity(entity))
                   : nullptr;
    }

    // The entity's, made if it has none; null if there is no such entity
    mge::Attributes* getOrAdd(mge_app* app, mge_entity entity) {
        if (mge::Attributes* attributes = attributesOf(app, entity)) return attributes;
        mge::Registry& registry = app->world->registry();
        const mge::Entity e = mge::c_impl::toEngineEntity(entity);
        if (!registry.valid(e)) {
            mge::c_impl::setLastError("Attributes: there is no such entity");
            return nullptr;
        }
        return &registry.add<mge::Attributes>(e);
    }

} // namespace

extern "C" {

void mge_attribute_default(mge_attribute* attribute) {
    if (!attribute) return;
    std::memset(attribute, 0, sizeof(*attribute));
    attribute->struct_size = sizeof(*attribute);
    attribute->min = -mge::Attribute::kNoLimit;
    attribute->max = mge::Attribute::kNoLimit;
}

void mge_modifier_default(mge_modifier* modifier) {
    if (!modifier) return;
    std::memset(modifier, 0, sizeof(*modifier));
    modifier->struct_size = sizeof(*modifier);
}

mge_result mge_attributes_define(mge_app* app, mge_entity entity, const mge_attribute* attribute) {
    if (!app || !app->world || !attribute) return MGE_ERROR_INVALID_ARGUMENT;
    mge_attribute full;
    mge_attribute_default(&full);
    if (!readStruct(*attribute, full, "mge_attribute")) return MGE_ERROR_INVALID_ARGUMENT;
    mge::Attributes* attributes = getOrAdd(app, entity);
    if (!attributes) return MGE_ERROR_INVALID_HANDLE;
    if (!attributes->define({text(full.name), full.base, full.min, full.max, text(full.max_from)})) {
        mge::c_impl::setLastError("mge_attributes_define: it needs a name, and a base and limits that are "
                                  "numbers");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    return MGE_OK;
}

mge_result mge_attributes_remove(mge_app* app, mge_entity entity, const char* name) {
    mge::Attributes* attributes = attributesOf(app, entity);
    if (!attributes) return MGE_ERROR_NOT_FOUND;
    if (name) return attributes->remove(name) ? MGE_OK : MGE_ERROR_NOT_FOUND;
    app->world->registry().remove<mge::Attributes>(mge::c_impl::toEngineEntity(entity));
    return MGE_OK;
}

int32_t mge_attributes_count(mge_app* app, mge_entity entity) {
    const mge::Attributes* attributes = attributesOf(app, entity);
    return attributes ? static_cast<int32_t>(attributes->attributes().size()) : 0;
}

mge_result mge_attributes_get(mge_app* app, mge_entity entity, int32_t index, mge_attribute* out_attribute) {
    if (!out_attribute) return MGE_ERROR_INVALID_ARGUMENT;
    if (index < 0 || index >= mge_attributes_count(app, entity)) return MGE_ERROR_NOT_FOUND;
    const mge::Attribute& attribute =
        attributesOf(app, entity)->attributes()[static_cast<std::size_t>(index)];
    mge_attribute full;
    mge_attribute_default(&full);
    full.name = attribute.name.c_str();
    full.base = attribute.base;
    full.min = attribute.min;
    full.max = attribute.max;
    full.max_from = attribute.maxFrom.empty() ? nullptr : attribute.maxFrom.c_str();
    return writeStruct(full, out_attribute, "out_attribute");
}

float mge_attributes_value(mge_app* app, mge_entity entity, const char* name, float missing) {
    const mge::Attributes* attributes = attributesOf(app, entity);
    return attributes && name ? attributes->value(name, missing) : missing;
}

float mge_attributes_base(mge_app* app, mge_entity entity, const char* name, float missing) {
    const mge::Attributes* attributes = attributesOf(app, entity);
    return attributes && name ? attributes->base(name, missing) : missing;
}

mge_result mge_attributes_set_base(mge_app* app, mge_entity entity, const char* name, float base) {
    if (!name || !std::isfinite(base)) return MGE_ERROR_INVALID_ARGUMENT;
    mge::Attributes* attributes = attributesOf(app, entity);
    return attributes && attributes->setBase(name, base) ? MGE_OK : MGE_ERROR_NOT_FOUND;
}

mge_result mge_attributes_change(mge_app* app, mge_entity entity, const char* name, float by,
                                 float* out_changed) {
    if (out_changed) *out_changed = 0.0f;
    if (!name || !std::isfinite(by)) return MGE_ERROR_INVALID_ARGUMENT;
    mge::Attributes* attributes = attributesOf(app, entity);
    if (!attributes || !attributes->has(name)) return MGE_ERROR_NOT_FOUND;
    const float changed = attributes->change(name, by);
    if (out_changed) *out_changed = changed;
    return MGE_OK;
}

mge_modifier_id mge_attributes_add_modifier(mge_app* app, mge_entity entity, const mge_modifier* modifier) {
    if (!app || !app->world || !modifier) return MGE_INVALID_MODIFIER;
    mge_modifier full;
    mge_modifier_default(&full);
    if (!readStruct(*modifier, full, "mge_modifier")) return MGE_INVALID_MODIFIER;
    const int op = enumValue(full.op);
    if (op < MGE_MODIFIER_ADD || op > MGE_MODIFIER_OVERRIDE) {
        mge::c_impl::setLastError("mge_attributes_add_modifier: there is no such op");
        return MGE_INVALID_MODIFIER;
    }
    mge::Attributes* attributes = getOrAdd(app, entity);
    if (!attributes) return MGE_INVALID_MODIFIER;
    mge::AttributeModifier added{text(full.attribute), static_cast<mge::ModifierOp>(op), full.value,
                                 full.duration, text(full.source)};
    added.priority = full.priority;
    const mge::ModifierId id = attributes->addModifier(std::move(added));
    if (id == mge::kInvalidModifier) {
        mge::c_impl::setLastError("mge_attributes_add_modifier: it needs an attribute, and a value and a "
                                  "duration that are numbers");
    }
    return id;
}

mge_result mge_attributes_remove_modifier(mge_app* app, mge_entity entity, mge_modifier_id id) {
    mge::Attributes* attributes = attributesOf(app, entity);
    return attributes && attributes->removeModifier(id) ? MGE_OK : MGE_ERROR_NOT_FOUND;
}

int32_t mge_attributes_remove_modifiers(mge_app* app, mge_entity entity, const char* source) {
    mge::Attributes* attributes = attributesOf(app, entity);
    return attributes && source ? attributes->removeModifiers(source) : 0;
}

mge_result mge_attributes_update_modifier(mge_app* app, mge_entity entity, mge_modifier_id id, float value,
                                          float remaining) {
    mge::Attributes* attributes = attributesOf(app, entity);
    if (!attributes || !attributes->modifier(id)) return MGE_ERROR_NOT_FOUND;
    return attributes->updateModifier(id, value, remaining) ? MGE_OK : MGE_ERROR_INVALID_ARGUMENT;
}

int32_t mge_attributes_modifier_count(mge_app* app, mge_entity entity) {
    const mge::Attributes* attributes = attributesOf(app, entity);
    return attributes ? static_cast<int32_t>(attributes->modifiers().size()) : 0;
}

mge_result mge_attributes_get_modifier(mge_app* app, mge_entity entity, int32_t index,
                                       mge_modifier* out_modifier) {
    if (!out_modifier) return MGE_ERROR_INVALID_ARGUMENT;
    if (index < 0 || index >= mge_attributes_modifier_count(app, entity)) return MGE_ERROR_NOT_FOUND;
    const mge::AttributeModifier& modifier =
        attributesOf(app, entity)->modifiers()[static_cast<std::size_t>(index)];
    mge_modifier full;
    mge_modifier_default(&full);
    full.attribute = modifier.attribute.c_str();
    full.op = static_cast<mge_modifier_op>(modifier.op);
    full.value = modifier.value;
    full.duration = modifier.duration;
    full.source = modifier.source.empty() ? nullptr : modifier.source.c_str();
    full.priority = modifier.priority;
    full.remaining = modifier.remaining;
    full.id = modifier.id;
    return writeStruct(full, out_modifier, "out_modifier");
}

mge_subscription mge_attributes_on_change(mge_app* app, mge_attribute_fn fn, void* user_data) {
    if (!app || !app->app || !fn) return 0;
    return app->app->events().subscribe<mge::AttributeChanged>(
        [fn, user_data](const mge::AttributeChanged& change) {
            fn(mge::c_impl::fromEngineEntity(change.entity), change.attribute.c_str(), change.before,
               change.after, user_data);
        });
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
