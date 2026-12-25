// Scenes, floating origin and cell streaming for Python (#383): mirrors mge_scene_*, mge_component_add_field,
// mge_floating_origin_* and mge_cell_streamer_* of the C API.
#include "Ecs.h"

#include <mge/core/Json.h>
#include <mge/core/serial/Scene.h>
#include <mge/core/world/FloatingOrigin.h>
#include <mge/core/world/WorldPartition.h>
#include <mge/gameplay/GameplayReflection.h>
#include <mge/physics/PhysicsReflection.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;

    // Loads scene cells around a focus through a Python loader and destroys the distant ones
    class PyCellStreamer : public WorldUser {
    public:
        PyCellStreamer(PyWorld& world, std::shared_ptr<mge::FloatingOrigin> origin, nb::object loader,
                       const mge::PartitionSettings& settings)
            : m_world(&world), m_origin(std::move(origin)), m_loader(std::move(loader)) {
            // No JobSystem: the loader runs on the calling (Python) thread
            m_streamer = std::make_unique<mge::CellStreamer>(
                world.registry(), world.reflection(), *m_origin, settings,
                [this](const mge::CellCoord& cell) { return loadCell(cell); });
            world.addUser(this);
        }
        ~PyCellStreamer() override {
            if (m_world) m_world->removeUser(this);
        }
        PyCellStreamer(const PyCellStreamer&) = delete;
        PyCellStreamer& operator=(const PyCellStreamer&) = delete;

        void update(const glm::vec3& focus) { step(focus, false); }
        void flush(const glm::vec3& focus) { step(focus, true); }

        mge::CellStreamer::Stats stats() const {
            return m_streamer ? m_streamer->stats() : mge::CellStreamer::Stats{};
        }
        std::optional<std::vector<PyEntity>> cellEntities(int x, int y, int z) const {
            const std::vector<mge::Entity>* entities =
                m_streamer ? m_streamer->cellEntities(mge::CellCoord{x, y, z}) : nullptr;
            if (!entities) return std::nullopt;
            std::vector<PyEntity> out;
            out.reserve(entities->size());
            for (const mge::Entity e : *entities) out.emplace_back(e);
            return out;
        }

        // The world is gone (or was cleared): nothing left to stream into
        void close() override {
            m_world = nullptr;
            if (m_busy) return; // Cleared from the loader: step() finishes the job
            m_streamer.reset();
            m_loader.reset();
        }

    private:
        void step(const glm::vec3& focus, bool flush) {
            if (!m_streamer) return;
            if (m_busy) throw EngineError("CellStreamer: update() called from its own loader");
            const std::size_t unloaded = m_streamer->stats().unloaded;
            m_busy = true;
            if (flush)
                m_streamer->flush(focus);
            else
                m_streamer->update(focus);
            m_busy = false;
            if (!m_world)
                close();
            else if (m_streamer->stats().unloaded != unloaded)
                m_world->purgeDead();
            if (m_error) {
                nb::python_error error = std::move(*m_error);
                m_error.reset();
                throw error;
            }
        }

        // An exception must not leave the streamer half updated: the cell stays empty and update() raises it
        std::optional<mge::json::Value> loadCell(const mge::CellCoord& cell) {
            if (m_error) return std::nullopt;
            try {
                nb::object scene = m_loader(cell.x, cell.y, cell.z);
                if (scene.is_none()) return std::nullopt;
                if (!nb::isinstance<nb::str>(scene))
                    scene = nb::module_::import_("json").attr("dumps")(scene);
                mge::json::ParseResult parsed = mge::json::parse(nb::cast<std::string>(scene));
                if (parsed) return std::move(parsed.value);
                MGE_LOG_WARN("Python", "Cell (", cell.x, ", ", cell.y, ", ", cell.z, "): invalid JSON (",
                             parsed.error, ")");
            } catch (nb::python_error& e) {
                m_error = std::make_unique<nb::python_error>(std::move(e));
            }
            return std::nullopt;
        }

        PyWorld* m_world = nullptr;
        std::shared_ptr<mge::FloatingOrigin> m_origin;
        nb::object m_loader;
        std::unique_ptr<mge::CellStreamer> m_streamer;
        std::unique_ptr<nb::python_error> m_error;
        bool m_busy = false;
    };

    namespace {
        // The type of a component field, taken from its default value
        enum class FieldKind : std::uint8_t {
            Plain, // None, lists, tuples and dicts of plain values
            Bool,
            Int,
            Float,
            Str,
            Vec2,
            Vec3,
            Vec4,
            Quat,
            Entity
        };

        FieldKind kindOf(nb::handle value) {
            if (nb::isinstance<nb::bool_>(value)) return FieldKind::Bool; // Before int: bool is an int
            if (nb::isinstance<nb::int_>(value)) return FieldKind::Int;
            if (nb::isinstance<nb::float_>(value)) return FieldKind::Float;
            if (nb::isinstance<nb::str>(value)) return FieldKind::Str;
            if (nb::isinstance<glm::vec2>(value)) return FieldKind::Vec2;
            if (nb::isinstance<glm::vec3>(value)) return FieldKind::Vec3;
            if (nb::isinstance<glm::vec4>(value)) return FieldKind::Vec4;
            if (nb::isinstance<glm::quat>(value)) return FieldKind::Quat;
            if (nb::isinstance<PyEntity>(value)) return FieldKind::Entity;
            return FieldKind::Plain;
        }

        constexpr double kMaxExactInteger = 9007199254740992.0; // 2^53: JSON numbers are doubles

        mge::json::Value plainToJson(nb::handle value, const std::string& where) {
            switch (kindOf(value)) {
            case FieldKind::Bool: return nb::cast<bool>(value);
            case FieldKind::Int:
            case FieldKind::Float: {
                const double number = PyFloat_AsDouble(value.ptr());
                if (PyErr_Occurred()) throw nb::python_error();
                if (kindOf(value) == FieldKind::Int && std::abs(number) > kMaxExactInteger)
                    throw nb::value_error((where + ": integers beyond 2^53 can't be saved exactly").c_str());
                return number;
            }
            case FieldKind::Str: return nb::cast<std::string>(value);
            default: break;
            }
            if (value.is_none()) return nullptr;
            if (nb::isinstance<nb::list>(value) || nb::isinstance<nb::tuple>(value)) {
                mge::json::Value::Array out;
                for (nb::handle item : nb::borrow<nb::iterable>(value))
                    out.push_back(plainToJson(item, where));
                return out;
            }
            if (nb::isinstance<nb::dict>(value)) {
                mge::json::Value::Object out;
                for (auto [key, item] : nb::borrow<nb::dict>(value)) {
                    if (!nb::isinstance<nb::str>(key))
                        throw nb::type_error((where + ": dict keys must be strings").c_str());
                    out[nb::cast<std::string>(key)] = plainToJson(item, where);
                }
                return out;
            }
            throw nb::type_error((where + ": can't save a value of type " +
                                  nb::cast<std::string>(nb::str(value.type().attr("__name__"))) +
                                  " here (vectors, quaternions and entities need a default value of the same "
                                  "type, directly in the field)")
                                     .c_str());
        }

        nb::object numberToPython(double number) {
            if (number == std::floor(number) && std::abs(number) <= kMaxExactInteger)
                return nb::int_(static_cast<std::int64_t>(number));
            return nb::float_(number);
        }

        nb::object plainFromJson(const mge::json::Value& value) {
            switch (value.type()) {
            case mge::json::Value::Type::Bool: return nb::bool_(value.asBool());
            case mge::json::Value::Type::Number: return numberToPython(value.asNumber());
            case mge::json::Value::Type::String: return nb::cast(value.asString());
            case mge::json::Value::Type::Array: {
                nb::list out;
                for (const mge::json::Value& item : value.asArray()) out.append(plainFromJson(item));
                return out;
            }
            case mge::json::Value::Type::Object: {
                nb::dict out;
                for (const auto& [key, item] : value.asObject()) out[key.c_str()] = plainFromJson(item);
                return out;
            }
            case mge::json::Value::Type::Null: break;
            }
            return nb::none();
        }

        template <typename T>
        nb::object codecFromJson(const mge::json::Value& value, const mge::SerialContext& ctx) {
            T out{};
            return mge::FieldCodec<T>::fromJson(value, out, ctx) ? nb::cast(out) : nb::object();
        }

        mge::json::Value fieldToJson(nb::handle value, FieldKind kind, const std::string& where,
                                     const mge::SerialContext& ctx) {
            if (kindOf(value) == kind) {
                switch (kind) {
                case FieldKind::Vec2:
                    return mge::FieldCodec<glm::vec2>::toJson(nb::cast<glm::vec2>(value), ctx);
                case FieldKind::Vec3:
                    return mge::FieldCodec<glm::vec3>::toJson(nb::cast<glm::vec3>(value), ctx);
                case FieldKind::Vec4:
                    return mge::FieldCodec<glm::vec4>::toJson(nb::cast<glm::vec4>(value), ctx);
                case FieldKind::Quat:
                    return mge::FieldCodec<glm::quat>::toJson(nb::cast<glm::quat>(value), ctx);
                case FieldKind::Entity:
                    return mge::FieldCodec<mge::Entity>::toJson(nb::cast<PyEntity>(value).toEngine(), ctx);
                default: break;
                }
            }
            return plainToJson(value, where);
        }

        // An invalid object when the value doesn't fit the field (it keeps its default)
        nb::object fieldFromJson(const mge::json::Value& value, FieldKind kind,
                                 const mge::SerialContext& ctx) {
            switch (kind) {
            case FieldKind::Bool:
                return value.isBool() ? nb::object(nb::bool_(value.asBool())) : nb::object();
            case FieldKind::Int: return value.isNumber() ? numberToPython(value.asNumber()) : nb::object();
            case FieldKind::Float:
                return value.isNumber() ? nb::object(nb::float_(value.asNumber())) : nb::object();
            case FieldKind::Str: return value.isString() ? nb::cast(value.asString()) : nb::object();
            case FieldKind::Vec2: return codecFromJson<glm::vec2>(value, ctx);
            case FieldKind::Vec3: return codecFromJson<glm::vec3>(value, ctx);
            case FieldKind::Vec4: return codecFromJson<glm::vec4>(value, ctx);
            case FieldKind::Quat: return codecFromJson<glm::quat>(value, ctx);
            case FieldKind::Entity: {
                mge::Entity entity;
                if (!mge::FieldCodec<mge::Entity>::fromJson(value, entity, ctx)) return nb::object();
                return nb::cast(PyEntity(entity));
            }
            case FieldKind::Plain: break;
            }
            return plainFromJson(value);
        }

        std::filesystem::path pathOf(const nb::object& path) {
            // str or os.PathLike
            return std::filesystem::u8path(
                nb::cast<std::string>(nb::module_::import_("os").attr("fspath")(path)));
        }

        mge::json::Value parseScene(const std::string& text, const std::string& where) {
            mge::json::ParseResult parsed = mge::json::parse(text);
            if (!parsed) throw EngineError(where + ": invalid JSON (" + parsed.error + ")");
            return std::move(*parsed.value);
        }

        void saveSceneFile(PyWorld& world, const nb::object& path) {
            const std::string text =
                mge::json::write(mge::saveScene(world.registry(), world.reflection()), 2);
            // Atomic, like mge_scene_save: write a temporary file next to it, then rename over the target
            const std::filesystem::path target = pathOf(path);
            std::filesystem::path temp = target;
            temp += ".tmp";
            {
                std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                out << text;
                out.close();
                if (!out) throw EngineError("World.save_scene: cannot write " + temp.u8string());
            }
            std::error_code error;
            std::filesystem::rename(temp, target, error);
            if (error) {
                std::filesystem::remove(temp, error);
                throw EngineError("World.save_scene: cannot replace " + target.u8string());
            }
        }

        using DoubleTriple = std::tuple<double, double, double>;
        DoubleTriple tripleOf(const glm::dvec3& v) {
            return {v.x, v.y, v.z};
        }
    } // namespace

    // --- PyWorld: scenes ---

    mge::Reflection& PyWorld::reflection() {
        if (!m_reflection) {
            m_reflection = std::make_unique<mge::Reflection>();
            mge::registerCoreComponents(*m_reflection);
            mge::registerPhysicsComponents(*m_reflection);
            mge::registerGameplayComponents(*m_reflection);
        }
        return *m_reflection;
    }

    void PyWorld::registerComponent(nb::object cls, nb::object name, nb::object factory) {
        if (!PyType_Check(cls.ptr())) throw nb::type_error("World.register_component: expected a class");
        const std::string typeName =
            nb::cast<std::string>(name.is_none() ? nb::object(cls.attr("__name__")) : name);
        const nb::object make = factory.is_none() ? cls : factory;
        // A default instance: names the fields and gives their types
        const nb::object probe = make();
        if (!probe.type().is(cls))
            throw nb::type_error(
                "World.register_component: the factory must return an instance of the class");
        auto* typeObj = reinterpret_cast<PyTypeObject*>(cls.ptr());

        std::vector<mge::ReflectedField> fields;
        for (nb::handle key : nb::module_::import_("builtins").attr("vars")(probe)) {
            const auto field = nb::cast<std::string>(key);
            if (field.empty() || field[0] == '_') continue; // Private state isn't saved
            const FieldKind kind = kindOf(probe.attr(field.c_str()));
            const std::string where = typeName + "." + field;
            mge::ReflectedField reflected;
            reflected.name = field;
            reflected.save = [field, kind, where](const void* component, const mge::SerialContext& ctx) {
                const nb::handle self(static_cast<PyObject*>(const_cast<void*>(component)));
                const nb::object value = self.attr(field.c_str());
                return fieldToJson(value, kind, where, ctx);
            };
            reflected.load = [field, kind](void* component, const mge::json::Value& json,
                                           const mge::SerialContext& ctx) {
                const nb::object value = fieldFromJson(json, kind, ctx);
                if (!value.is_valid()) return false;
                nb::setattr(nb::handle(static_cast<PyObject*>(component)), field.c_str(), value);
                return true;
            };
            fields.push_back(std::move(reflected));
        }

        if (const mge::ReflectedType* existing = reflection().find(typeName); existing && !existing->custom)
            throw nb::value_error("World.register_component: that name belongs to a built-in component");
        mge::ReflectedType& type = reflection().reflectCustom(typeName);
        type.fields = std::move(fields);
        const auto componentOf = [this, typeObj](mge::Entity e) -> void* {
            const auto it = m_pyComponents.find(entityToId(e));
            if (it == m_pyComponents.end()) return nullptr;
            const auto found = it->second.find(typeObj);
            return found == it->second.end() ? nullptr : found->second.ptr();
        };
        type.each = [this, componentOf](mge::Registry& registry,
                                        const std::function<void(mge::Entity, const void*)>& fn) {
            for (const auto& entry : m_pyComponents) {
                const mge::Entity e = idToEntity(entry.first);
                if (!registry.valid(e)) continue;
                if (const void* component = componentOf(e)) fn(e, component);
            }
        };
        type.find = [componentOf](mge::Registry&, mge::Entity e) -> const void* { return componentOf(e); };
        // `make` is a class or a function: this keeps it alive as long as the world's registration
        type.getOrAdd = [this, componentOf, make](mge::Registry&, mge::Entity e) -> void* {
            if (void* existing = componentOf(e)) return existing;
            try {
                add(PyEntity(e), make());
            } catch (nb::python_error& error) {
                error.discard_as_unraisable("World.register_component factory");
                return nullptr; // loadScene skips the component with a warning
            }
            return componentOf(e);
        };
    }

    std::vector<PyEntity> PyWorld::loadScene(const mge::json::Value& scene) {
        const mge::SceneLoadResult result = mge::loadScene(registry(), reflection(), scene);
        if (!result) throw EngineError("World.load_scene: " + result.error);
        std::vector<PyEntity> out;
        out.reserve(result.entities.size());
        for (const mge::Entity e : result.entities) out.emplace_back(e);
        return out;
    }

    void PyWorld::removeUser(WorldUser* user) {
        m_users.erase(std::remove(m_users.begin(), m_users.end(), user), m_users.end());
    }

    void PyWorld::closeUsers() {
        for (WorldUser* user : std::exchange(m_users, {})) user->close();
    }

    mge::Registry& registryOf(nb::handle world) {
        return nb::cast<PyWorld&>(world).registry();
    }
    mge::Entity entityOf(nb::handle entity) {
        return nb::cast<PyEntity>(entity).toEngine();
    }

    void PyWorld::purgeDead() {
        for (auto it = m_pyComponents.begin(); it != m_pyComponents.end();)
            it = registry().valid(idToEntity(it->first)) ? std::next(it) : m_pyComponents.erase(it);
    }

    void addSceneMethods(nb::class_<PyWorld>& cls) {
        cls.def(
               "register_component", &PyWorld::registerComponent, nb::arg("cls"),
               nb::arg("name") = nb::none(), nb::arg("factory") = nb::none(),
               "Makes a Python component class part of scenes and streamed cells, under `name` (default: the "
               "class name). factory() builds a default instance (default: the class itself); its public "
               "attributes are the saved fields and their values give the types.")
            .def("save_scene", &saveSceneFile, nb::arg("path"),
                 "Saves every entity with registered components as mge-scene JSON (atomic replace).")
            .def(
                "load_scene",
                [](PyWorld& world, const nb::object& path) {
                    std::ifstream in(pathOf(path), std::ios::binary);
                    if (!in) throw EngineError("World.load_scene: cannot open the file");
                    std::stringstream buffer;
                    buffer << in.rdbuf();
                    return world.loadScene(parseScene(buffer.str(), "World.load_scene"));
                },
                nb::arg("path"), "Adds a scene file's entities to the world and returns them, in file order.")
            .def(
                "scene_to_json",
                [](PyWorld& world) {
                    return mge::json::write(mge::saveScene(world.registry(), world.reflection()), 2);
                },
                "The scene as text (what save_scene writes).")
            .def(
                "scene_from_json",
                [](PyWorld& world, const std::string& text) {
                    return world.loadScene(parseScene(text, "World.scene_from_json"));
                },
                nb::arg("text"), "Adds the entities of a scene given as text and returns them.");
    }

    void initWorlds(nb::module_& m) {
        nb::class_<mge::FloatingOrigin>(m, "FloatingOrigin")
            .def(
                "__init__",
                [](mge::FloatingOrigin* self, double threshold, double granularity) {
                    if (!(threshold > 0.0) || !(granularity > 0.0))
                        throw nb::value_error("FloatingOrigin: threshold and granularity must be > 0");
                    new (self) mge::FloatingOrigin(threshold, granularity);
                },
                nb::arg("threshold") = 512.0, nb::arg("granularity") = 64.0,
                "World position = origin (double) + local (float). Rebases when the focus is farther than "
                "threshold; the origin snaps to granularity.")
            .def(
                "update",
                [](mge::FloatingOrigin& origin, const glm::vec3& focus,
                   PyWorld* world) -> std::optional<glm::vec3> {
                    return world ? origin.update(world->registry(), focus) : origin.update(focus);
                },
                nb::arg("focus"), nb::arg("world") = nb::none(),
                "Moves the origin when focus (local) passed the threshold, shifting the world's root "
                "Transforms. Returns the shift to subtract from your own local positions, or None.")
            .def_prop_ro(
                "origin", [](const mge::FloatingOrigin& origin) { return tripleOf(origin.origin()); },
                "The origin's world position as (x, y, z) doubles.")
            .def(
                "to_world",
                [](const mge::FloatingOrigin& origin, const glm::vec3& local) {
                    return tripleOf(origin.toWorld(local));
                },
                nb::arg("local"), "Local position -> world (x, y, z) doubles.")
            .def(
                "to_local",
                [](const mge::FloatingOrigin& origin, const DoubleTriple& world) {
                    return origin.toLocal({std::get<0>(world), std::get<1>(world), std::get<2>(world)});
                },
                nb::arg("world"), "World (x, y, z) -> local Vec3.")
            .def_prop_ro("rebase_count", &mge::FloatingOrigin::rebaseCount);

        const mge::PartitionSettings defaults;
        nb::class_<PyCellStreamer>(m, "CellStreamer")
            .def(
                "__init__",
                [](PyCellStreamer* self, PyWorld& world, std::shared_ptr<mge::FloatingOrigin> origin,
                   nb::callable loader, double cellSize, double loadRadius, double unloadRadius,
                   bool vertical, int maxLoadsPerUpdate) {
                    if (!origin) throw nb::type_error("CellStreamer: origin is required");
                    if (!(cellSize > 0.0) || !(loadRadius > 0.0) || maxLoadsPerUpdate <= 0)
                        throw nb::value_error(
                            "CellStreamer: cell_size, load_radius and max_loads_per_update must be > 0");
                    mge::PartitionSettings settings;
                    settings.cellSize = cellSize;
                    settings.loadRadius = loadRadius;
                    settings.unloadRadius = std::max(unloadRadius, loadRadius);
                    settings.vertical = vertical;
                    settings.maxLoadsPerUpdate = maxLoadsPerUpdate;
                    new (self) PyCellStreamer(world, std::move(origin), std::move(loader), settings);
                },
                nb::arg("world"), nb::arg("origin"), nb::arg("loader"),
                nb::arg("cell_size") = defaults.cellSize, nb::arg("load_radius") = defaults.loadRadius,
                nb::arg("unload_radius") = defaults.unloadRadius, nb::arg("vertical") = defaults.vertical,
                nb::arg("max_loads_per_update") = defaults.maxLoadsPerUpdate,
                "Streams scene cells around a focus. loader(x, y, z) returns the cell's scene (JSON text or "
                "a "
                "dict, positions relative to the cell's minimum corner) or None for an empty cell.")
            .def("update", &PyCellStreamer::update, nb::arg("focus"),
                 "Unloads distant cells and loads up to max_loads_per_update new ones around focus (local); "
                 "they appear in the world on the next update.")
            .def("flush", &PyCellStreamer::flush, nb::arg("focus"),
                 "Loads every cell wanted around focus now (loading screens, teleports).")
            .def("cell_entities", &PyCellStreamer::cellEntities, nb::arg("x"), nb::arg("y"), nb::arg("z"),
                 "Entities of a resident cell, or None when it isn't resident.")
            .def_prop_ro("resident_count", [](const PyCellStreamer& s) { return s.stats().loaded; })
            .def_prop_ro("entity_count", [](const PyCellStreamer& s) { return s.stats().entities; });
    }

} // namespace mge::python
