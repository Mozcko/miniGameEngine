#include <mge/core/serial/Reflection.h>

#include <mge/core/2d/Lighting2D.h>
#include <mge/core/Decals.h>
#include <mge/core/ReflectionProbe.h>
#include <mge/core/LocalLights.h>
#include <mge/core/Log.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/nav/NavAgent.h>
#include <mge/core/math/Lod.h>

#include <algorithm>
#include <cstring>

namespace mge {

    json::Value ReflectedType::save(const void* component, const SerialContext& ctx) const {
        json::Value::Object object;
        for (const ReflectedField& field : fields) object[field.name] = field.save(component, ctx);
        return object;
    }

    int ReflectedType::load(void* component, const json::Value& value, const SerialContext& ctx) const {
        int wrong = 0;
        if (!component || !value.isObject()) return static_cast<int>(fields.size());
        for (const ReflectedField& field : fields) {
            if (!value.contains(field.name)) continue;
            if (!field.load(component, value[field.name], ctx)) ++wrong;
        }
        return wrong;
    }

    const ReflectedType* Reflection::find(std::string_view name) const {
        for (const auto& type : m_types)
            if (type->name == name) return type.get();
        return nullptr;
    }

    ReflectedType& Reflection::slot(const std::string& name) {
        for (auto& type : m_types)
            if (type->name == name) return *type;
        m_types.push_back(std::make_unique<ReflectedType>());
        return *m_types.back();
    }

    ReflectedType& Reflection::reflectCustom(const std::string& name) {
        ReflectedType& type = slot(name);
        type = ReflectedType{};
        type.name = name;
        type.custom = true;
        return type;
    }

    // ---- Runtime components ----

    std::size_t runtimeFieldSize(RuntimeFieldType type) {
        switch (type) {
        case RuntimeFieldType::Bool: return 1;
        case RuntimeFieldType::Int32:
        case RuntimeFieldType::UInt32:
        case RuntimeFieldType::Float: return 4;
        case RuntimeFieldType::Int64:
        case RuntimeFieldType::Double:
        case RuntimeFieldType::Vec2:
        case RuntimeFieldType::Entity: return 8;
        case RuntimeFieldType::Vec3: return 12;
        case RuntimeFieldType::Vec4:
        case RuntimeFieldType::Quat: return 16;
        }
        return 0;
    }

    namespace {
        // Reads/writes a T at an unaligned offset through memcpy and its FieldCodec
        template <typename T> ReflectedField rawField(std::string name, std::size_t offset) {
            ReflectedField f;
            f.name = std::move(name);
            f.save = [offset](const void* c, const SerialContext& ctx) {
                T value;
                std::memcpy(&value, static_cast<const unsigned char*>(c) + offset, sizeof(T));
                return FieldCodec<T>::toJson(value, ctx);
            };
            f.load = [offset](void* c, const json::Value& j, const SerialContext& ctx) {
                T value;
                std::memcpy(&value, static_cast<const unsigned char*>(c) + offset, sizeof(T));
                if (!FieldCodec<T>::fromJson(j, value, ctx)) return false;
                std::memcpy(static_cast<unsigned char*>(c) + offset, &value, sizeof(T));
                return true;
            };
            return f;
        }

        Entity unpackEntity(std::uint64_t handle) {
            const auto index = std::uint32_t(handle & 0xffffffffu);
            if (index == Entity::kInvalidIndex) return kNullEntity;
            return Entity{index, std::uint32_t(handle >> 32)};
        }

        std::uint64_t packEntity(Entity e) {
            if (e.isNull()) return ~std::uint64_t(0);
            return (std::uint64_t(e.generation) << 32) | e.index;
        }

        ReflectedField entityField(std::string name, std::size_t offset) {
            ReflectedField f;
            f.name = std::move(name);
            f.save = [offset](const void* c, const SerialContext& ctx) {
                std::uint64_t handle = 0;
                std::memcpy(&handle, static_cast<const unsigned char*>(c) + offset, sizeof(handle));
                return FieldCodec<Entity>::toJson(unpackEntity(handle), ctx);
            };
            f.load = [offset](void* c, const json::Value& j, const SerialContext& ctx) {
                Entity e;
                if (!FieldCodec<Entity>::fromJson(j, e, ctx)) return false;
                const std::uint64_t handle = packEntity(e);
                std::memcpy(static_cast<unsigned char*>(c) + offset, &handle, sizeof(handle));
                return true;
            };
            return f;
        }
    } // namespace

    RuntimeTypeBuilder& RuntimeTypeBuilder::field(std::string name, RuntimeFieldType type,
                                                  std::size_t offset) {
        ReflectedField f;
        switch (type) {
        case RuntimeFieldType::Bool: f = rawField<bool>(name, offset); break;
        case RuntimeFieldType::Int32: f = rawField<std::int32_t>(name, offset); break;
        case RuntimeFieldType::UInt32: f = rawField<std::uint32_t>(name, offset); break;
        case RuntimeFieldType::Int64: f = rawField<std::int64_t>(name, offset); break;
        case RuntimeFieldType::Float: f = rawField<float>(name, offset); break;
        case RuntimeFieldType::Double: f = rawField<double>(name, offset); break;
        case RuntimeFieldType::Vec2: f = rawField<glm::vec2>(name, offset); break;
        case RuntimeFieldType::Vec3: f = rawField<glm::vec3>(name, offset); break;
        case RuntimeFieldType::Vec4: f = rawField<glm::vec4>(name, offset); break;
        case RuntimeFieldType::Quat: f = rawField<glm::quat>(name, offset); break;
        case RuntimeFieldType::Entity: f = entityField(name, offset); break;
        }
        m_extent = std::max(m_extent, offset + runtimeFieldSize(type));
        for (ReflectedField& existing : m_type.fields)
            if (existing.name == f.name) {
                existing = std::move(f);
                return *this;
            }
        m_type.fields.push_back(std::move(f));
        return *this;
    }

    RuntimeTypeBuilder Reflection::reflectRuntime(const std::string& name) {
        ReflectedType& type = slot(name);
        std::size_t* extent = nullptr;
        for (auto& entry : m_runtimeExtents)
            if (entry.first == name) extent = entry.second.get();
        if (!type.runtime || !extent) {
            type = ReflectedType{};
            type.name = name;
            type.runtime = true;
            if (!extent) {
                m_runtimeExtents.emplace_back(name, std::make_unique<std::size_t>(0));
                extent = m_runtimeExtents.back().second.get();
            }
            *extent = 0;
            const std::size_t* needed = extent;
            // The registry's component of this name, if it is large enough for the described fields
            auto resolve = [name, needed](const Registry& registry) -> ComponentTypeId {
                const ComponentTypeId id = registry.findRuntimeComponent(name);
                if (id == kInvalidComponentType) return id;
                const RuntimeComponentInfo* info = registry.runtimeComponentInfo(id);
                if (!info || info->size < *needed) {
                    MGE_LOG_ERROR("Serial", "runtime component \"", name, "\" is ", info ? info->size : 0,
                                  " bytes, its reflected fields need ", *needed);
                    return kInvalidComponentType;
                }
                return id;
            };
            type.each = [resolve](Registry& registry, const std::function<void(Entity, const void*)>& fn) {
                const ComponentTypeId id = resolve(registry);
                if (id == kInvalidComponentType) return;
                registry.eachRaw(&id, 1, [&](Entity e, void** components) { fn(e, components[0]); });
            };
            type.getOrAdd = [resolve](Registry& registry, Entity e) -> void* {
                const ComponentTypeId id = resolve(registry);
                if (id == kInvalidComponentType) return nullptr;
                if (void* existing = registry.getRaw(e, id)) return existing;
                return registry.addRaw(e, id);
            };
            type.find = [resolve](Registry& registry, Entity e) -> const void* {
                const ComponentTypeId id = resolve(registry);
                return id == kInvalidComponentType ? nullptr : registry.getRaw(e, id);
            };
        }
        return RuntimeTypeBuilder(type, *extent);
    }

    void registerCoreComponents(Reflection& reflection) {
        MGE_REFLECT(reflection, Transform, position, rotation, scale);
        MGE_REFLECT(reflection, Parent, entity);
        MGE_REFLECT(reflection, Camera, projection, fovY, nearPlane, farPlane, orthoHeight, pixelSpace,
                    aspect, autoAspect);
        MGE_REFLECT(reflection, LodGroup, screenSizes, center, radius, hysteresis, cullScreenSize);
        MGE_REFLECT(reflection, NavAgent, maxSpeed, maxAccel, radius, separationStrength, velocity, active);
        MGE_REFLECT(reflection, PointLight, color, intensity, range, enabled, castsShadow);
        MGE_REFLECT(reflection, SpotLight, color, intensity, range, innerAngle, outerAngle, enabled,
                    castsShadow);
        MGE_REFLECT(reflection, Light2D, color, intensity, range, height, innerAngle, outerAngle, softness,
                    castsShadow, enabled);
        MGE_REFLECT(reflection, Occluder2D, points, closed, enabled);
        MGE_REFLECT(reflection, Decal, material, size, color, maxAngle, order, lifetime, fade, age, enabled);
        MGE_REFLECT(reflection, ReflectionProbe, size, offset, blend, intensity, diffuse, boxProjection,
                    enabled, layers, revision);
    }

} // namespace mge
