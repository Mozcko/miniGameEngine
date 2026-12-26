#pragma once

#include <mge/core/Json.h>
#include <mge/core/ecs/Entity.h>
#include <mge/core/ecs/Registry.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// Component reflection (#208, headless, opt-in): field descriptions that let scenes, prefabs and saves read
// and write components by name. Built-in components are registered by registerCoreComponents (and by modules
// for theirs); games describe their own:
//
//     struct Health { float current = 100; float max = 100; mge::Entity lastAttacker; };
//     MGE_REFLECT(reflection, Health, current, max, lastAttacker);
//
// Supported field types: bool, integers, float, double, enums (as their integer), std::string, glm vec2/3/4,
// ivec2/3/4, quat, mge::Entity (remapped on load), and std::vector of those. Other types: specialize
// mge::FieldCodec<T> (toJson / fromJson).
namespace mge {

    // Entity references while saving (entity → file id) and loading (file id → new entity)
    struct SerialContext {
        std::function<double(Entity)> idOf;     // Save: kNullEntity → −1
        std::function<Entity(double)> entityOf; // Load: unknown / −1 → kNullEntity
    };

    template <typename T, typename = void> struct FieldCodec; // Specialize for custom field types

    namespace serial_detail {
        inline json::Value floats(const float* v, int n) {
            json::Value::Array a;
            for (int i = 0; i < n; ++i) a.emplace_back(static_cast<double>(v[i]));
            return a;
        }
        inline bool readFloats(const json::Value& value, float* out, int n) {
            if (!value.isArray() || value.size() != std::size_t(n)) return false;
            for (int i = 0; i < n; ++i) out[i] = static_cast<float>(value[std::size_t(i)].asNumber(out[i]));
            return true;
        }
    } // namespace serial_detail

    template <typename T>
    struct FieldCodec<T, std::enable_if_t<std::is_arithmetic_v<T> && !std::is_same_v<T, bool>>> {
        static json::Value toJson(const T& v, const SerialContext&) { return static_cast<double>(v); }
        static bool fromJson(const json::Value& j, T& v, const SerialContext&) {
            if (!j.isNumber()) return false;
            v = static_cast<T>(j.asNumber());
            return true;
        }
    };
    template <> struct FieldCodec<bool> {
        static json::Value toJson(const bool& v, const SerialContext&) { return v; }
        static bool fromJson(const json::Value& j, bool& v, const SerialContext&) {
            if (!j.isBool()) return false;
            v = j.asBool();
            return true;
        }
    };
    template <typename T> struct FieldCodec<T, std::enable_if_t<std::is_enum_v<T>>> {
        static json::Value toJson(const T& v, const SerialContext&) {
            return static_cast<double>(static_cast<std::underlying_type_t<T>>(v));
        }
        static bool fromJson(const json::Value& j, T& v, const SerialContext&) {
            if (!j.isNumber()) return false;
            v = static_cast<T>(static_cast<std::underlying_type_t<T>>(j.asNumber()));
            return true;
        }
    };
    template <> struct FieldCodec<std::string> {
        static json::Value toJson(const std::string& v, const SerialContext&) { return v; }
        static bool fromJson(const json::Value& j, std::string& v, const SerialContext&) {
            if (!j.isString()) return false;
            v = j.asString();
            return true;
        }
    };
    template <glm::length_t N, typename S, glm::qualifier Q> struct FieldCodec<glm::vec<N, S, Q>> {
        static json::Value toJson(const glm::vec<N, S, Q>& v, const SerialContext&) {
            json::Value::Array a;
            for (glm::length_t i = 0; i < N; ++i) a.emplace_back(static_cast<double>(v[i]));
            return a;
        }
        static bool fromJson(const json::Value& j, glm::vec<N, S, Q>& v, const SerialContext&) {
            if (!j.isArray() || j.size() != std::size_t(N)) return false;
            for (glm::length_t i = 0; i < N; ++i)
                v[i] = static_cast<S>(j[std::size_t(i)].asNumber(double(v[i])));
            return true;
        }
    };
    // Quaternions as [x, y, z, w]
    template <> struct FieldCodec<glm::quat> {
        static json::Value toJson(const glm::quat& q, const SerialContext&) {
            const float v[4] = {q.x, q.y, q.z, q.w};
            return serial_detail::floats(v, 4);
        }
        static bool fromJson(const json::Value& j, glm::quat& q, const SerialContext&) {
            float v[4] = {q.x, q.y, q.z, q.w};
            if (!serial_detail::readFloats(j, v, 4)) return false;
            q = glm::quat(v[3], v[0], v[1], v[2]);
            return true;
        }
    };
    template <> struct FieldCodec<Entity> {
        static json::Value toJson(const Entity& e, const SerialContext& ctx) {
            return e.isNull() || !ctx.idOf ? -1.0 : ctx.idOf(e);
        }
        static bool fromJson(const json::Value& j, Entity& e, const SerialContext& ctx) {
            if (!j.isNumber()) return false;
            e = (j.asNumber() < 0 || !ctx.entityOf) ? kNullEntity : ctx.entityOf(j.asNumber());
            return true;
        }
    };
    template <typename T> struct FieldCodec<std::vector<T>> {
        static json::Value toJson(const std::vector<T>& v, const SerialContext& ctx) {
            json::Value::Array a;
            for (const T& item : v) a.push_back(FieldCodec<T>::toJson(item, ctx));
            return a;
        }
        static bool fromJson(const json::Value& j, std::vector<T>& v, const SerialContext& ctx) {
            if (!j.isArray()) return false;
            std::vector<T> result(j.size());
            for (std::size_t i = 0; i < j.size(); ++i)
                if (!FieldCodec<T>::fromJson(j[i], result[i], ctx)) return false;
            v = std::move(result);
            return true;
        }
    };

    struct ReflectedField {
        std::string name;
        std::function<json::Value(const void* component, const SerialContext&)> save;
        // false if the value has the wrong shape (the field keeps its value)
        std::function<bool(void* component, const json::Value&, const SerialContext&)> load;
    };

    struct ReflectedType {
        std::string name;
        bool runtime = false; // Registered with reflectRuntime (a Registry runtime component, by name)
        bool custom = false;  // Registered with reflectCustom
        std::vector<ReflectedField> fields;
        // Calls fn for every entity that has the component
        std::function<void(Registry&, const std::function<void(Entity, const void*)>&)> each;
        // The entity's component, added (default-constructed) if missing
        std::function<void*(Registry&, Entity)> getOrAdd;
        std::function<const void*(Registry&, Entity)> find;

        json::Value save(const void* component, const SerialContext& ctx) const;
        // Fields missing from `value` keep their current value; unknown ones are ignored. Returns the number
        // of fields that had the wrong shape.
        int load(void* component, const json::Value& value, const SerialContext& ctx) const;
    };

    template <typename T> class ReflectedTypeBuilder {
    public:
        explicit ReflectedTypeBuilder(ReflectedType& type) : m_type(type) {}
        template <typename M> ReflectedTypeBuilder& field(std::string name, M T::* member) {
            ReflectedField f;
            f.name = std::move(name);
            f.save = [member](const void* c, const SerialContext& ctx) {
                return FieldCodec<M>::toJson(static_cast<const T*>(c)->*member, ctx);
            };
            f.load = [member](void* c, const json::Value& j, const SerialContext& ctx) {
                return FieldCodec<M>::fromJson(j, static_cast<T*>(c)->*member, ctx);
            };
            m_type.fields.push_back(std::move(f));
            return *this;
        }
        // One that is read and written with functions: M get(const T&), void set(T&, M)
        template <typename M, typename Get, typename Set>
        ReflectedTypeBuilder& property(std::string name, Get get, Set set) {
            ReflectedField f;
            f.name = std::move(name);
            f.save = [get](const void* c, const SerialContext& ctx) {
                return FieldCodec<M>::toJson(get(*static_cast<const T*>(c)), ctx);
            };
            f.load = [get, set](void* c, const json::Value& j, const SerialContext& ctx) {
                T& component = *static_cast<T*>(c);
                M value = get(component);
                if (!FieldCodec<M>::fromJson(j, value, ctx)) return false;
                set(component, std::move(value));
                return true;
            };
            m_type.fields.push_back(std::move(f));
            return *this;
        }

    private:
        ReflectedType& m_type;
    };

    // Field types of runtime components (C, other languages through the C API): raw memory at an offset.
    // Entity = 64-bit handle as in the C API (low 32 bits index, high 32 bits generation; index 0xFFFFFFFF =
    // null).
    enum class RuntimeFieldType : std::uint8_t {
        Bool,
        Int32,
        UInt32,
        Int64,
        Float,
        Double,
        Vec2,
        Vec3,
        Vec4,
        Quat, // x, y, z, w floats
        Entity
    };
    std::size_t runtimeFieldSize(RuntimeFieldType type);

    class RuntimeTypeBuilder {
    public:
        explicit RuntimeTypeBuilder(ReflectedType& type, std::size_t& extent)
            : m_type(type), m_extent(extent) {}
        // Adds (or replaces) a field at `offset` bytes into the component
        RuntimeTypeBuilder& field(std::string name, RuntimeFieldType type, std::size_t offset);

    private:
        ReflectedType& m_type;
        std::size_t& m_extent;
    };

    class Reflection {
    public:
        // Registers (or replaces) component T under `name` (the name used in files)
        template <typename T> ReflectedTypeBuilder<T> reflect(std::string name) {
            static_assert(std::is_default_constructible_v<T>,
                          "reflected components must be default-constructible");
            ReflectedType& type = slot(name);
            type = ReflectedType{};
            type.name = std::move(name);
            type.each = [](Registry& registry, const std::function<void(Entity, const void*)>& fn) {
                registry.each<T>([&](Entity e, T& c) { fn(e, &c); });
            };
            type.getOrAdd = [](Registry& registry, Entity e) -> void* {
                if (T* existing = registry.tryGet<T>(e)) return existing;
                return &registry.add<T>(e);
            };
            type.find = [](Registry& registry, Entity e) -> const void* { return registry.tryGet<T>(e); };
            return ReflectedTypeBuilder<T>(type);
        }
        // A runtime component (Registry::registerRuntimeComponent) described by raw field offsets (#208).
        // Looked up by name in each registry; components smaller than the described fields are skipped with
        // an error. Calling it again for the same name keeps the fields added so far.
        RuntimeTypeBuilder reflectRuntime(const std::string& name);
        // A component stored outside the Registry's typed pools (language bindings): returns the empty entry
        // registered (or replaced) under `name`; the caller fills in each/getOrAdd/find and the fields
        ReflectedType& reflectCustom(const std::string& name);
        const ReflectedType* find(std::string_view name) const;
        const std::vector<std::unique_ptr<ReflectedType>>& types() const { return m_types; }

    private:
        ReflectedType& slot(const std::string& name);
        std::vector<std::unique_ptr<ReflectedType>> m_types; // Registration order = save order
        std::vector<std::pair<std::string, std::unique_ptr<std::size_t>>>
            m_runtimeExtents; // Bytes the fields need
    };

    // Transform, Parent, Camera, LodGroup, NavAgent, PointLight, SpotLight and Decal
    void registerCoreComponents(Reflection& reflection);

} // namespace mge

// MGE_REFLECT(reflection, Type, field1, field2, …): up to 16 fields, named as the members
#define MGE_DETAIL_REFLECT_FIELD(Type, member) .field(#member, &Type::member)
#define MGE_DETAIL_REFLECT_EXPAND(x) x
#define MGE_DETAIL_REFLECT_1(T, a) MGE_DETAIL_REFLECT_FIELD(T, a)
#define MGE_DETAIL_REFLECT_2(T, a, ...)                                                                      \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_1(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_3(T, a, ...)                                                                      \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_2(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_4(T, a, ...)                                                                      \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_3(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_5(T, a, ...)                                                                      \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_4(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_6(T, a, ...)                                                                      \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_5(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_7(T, a, ...)                                                                      \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_6(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_8(T, a, ...)                                                                      \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_7(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_9(T, a, ...)                                                                      \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_8(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_10(T, a, ...)                                                                     \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_9(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_11(T, a, ...)                                                                     \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_10(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_12(T, a, ...)                                                                     \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_11(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_13(T, a, ...)                                                                     \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_12(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_14(T, a, ...)                                                                     \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_13(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_15(T, a, ...)                                                                     \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_14(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_16(T, a, ...)                                                                     \
    MGE_DETAIL_REFLECT_FIELD(T, a) MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_15(T, __VA_ARGS__))
#define MGE_DETAIL_REFLECT_COUNT(_1, _2, _3, _4, _5, _6, _7, _8, _9, _10, _11, _12, _13, _14, _15, _16, N,   \
                                 ...)                                                                        \
    MGE_DETAIL_REFLECT_##N
#define MGE_DETAIL_REFLECT_PICK(...)                                                                         \
    MGE_DETAIL_REFLECT_EXPAND(                                                                               \
        MGE_DETAIL_REFLECT_COUNT(__VA_ARGS__, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0))
#define MGE_REFLECT(reflection, Type, ...)                                                                   \
    (reflection)                                                                                             \
        .template reflect<Type>(#Type)                                                                       \
            MGE_DETAIL_REFLECT_EXPAND(MGE_DETAIL_REFLECT_PICK(__VA_ARGS__)(Type, __VA_ARGS__))
