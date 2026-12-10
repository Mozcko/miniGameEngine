#include <mge/core/serial/Reflection.h>

#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Transform.h>

namespace mge {

    json::Value ReflectedType::save(const void* component, const SerialContext& ctx) const {
        json::Value::Object object;
        for (const ReflectedField& field : fields) object[field.name] = field.save(component, ctx);
        return object;
    }

    int ReflectedType::load(void* component, const json::Value& value, const SerialContext& ctx) const {
        int wrong = 0;
        if (!value.isObject()) return static_cast<int>(fields.size());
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

    void registerCoreComponents(Reflection& reflection) {
        MGE_REFLECT(reflection, Transform, position, rotation, scale);
        MGE_REFLECT(reflection, Parent, entity);
        MGE_REFLECT(reflection, Camera, projection, fovY, nearPlane, farPlane, orthoHeight, pixelSpace,
                    aspect, autoAspect);
    }

} // namespace mge
