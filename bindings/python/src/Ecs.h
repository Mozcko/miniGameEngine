#pragma once

#include "Common.h"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace mge::python {

    inline uint64_t entityToId(const mge::Entity& e) {
        if (e.isNull()) return 0xFFFFFFFFFFFFFFFFULL;
        return (static_cast<uint64_t>(e.generation) << 32) | static_cast<uint64_t>(e.index);
    }

    inline mge::Entity idToEntity(uint64_t id) {
        if (id == 0xFFFFFFFFFFFFFFFFULL) return mge::kNullEntity;
        return mge::Entity{static_cast<std::uint32_t>(id & 0xFFFFFFFFu),
                           static_cast<std::uint32_t>(id >> 32)};
    }

    struct PyEntity {
        uint64_t id = 0xFFFFFFFFFFFFFFFFULL;

        PyEntity() = default;
        explicit PyEntity(uint64_t entityId) : id(entityId) {}
        explicit PyEntity(const mge::Entity& e) : id(entityToId(e)) {}

        uint32_t index() const { return static_cast<uint32_t>(id & 0xFFFFFFFFu); }
        uint32_t generation() const { return static_cast<uint32_t>(id >> 32); }
        bool isNull() const { return id == 0xFFFFFFFFFFFFFFFFULL; }
        mge::Entity toEngine() const { return idToEntity(id); }

        bool operator==(const PyEntity& other) const { return id == other.id; }
        bool operator!=(const PyEntity& other) const { return id != other.id; }
    };

    // Keeps using a World from C++ (cell streamers, replication): closed when the world is cleared or goes
    // away, because it holds it by raw pointer (a reference would be a cycle the garbage collector can't see)
    class WorldUser {
    public:
        virtual ~WorldUser() = default;
        virtual void close() = 0;
    };

    class PyWorld {
    public:
        PyWorld();
        explicit PyWorld(mge::World* world);
        ~PyWorld();

        mge::World& engineWorld() { return *m_worldRef; }
        const mge::World& engineWorld() const { return *m_worldRef; }
        mge::Registry& registry() { return m_worldRef->registry(); }
        const mge::Registry& registry() const { return m_worldRef->registry(); }

        PyEntity create();
        void destroy(PyEntity entity);
        bool isAlive(PyEntity entity) const;

        void add(PyEntity entity, nanobind::object comp);
        bool has(PyEntity entity, nanobind::object compType) const;
        nanobind::object get(PyEntity entity, nanobind::object compType);
        void remove(PyEntity entity, nanobind::object compType);

        nanobind::object each(nanobind::args args);
        void addSystem(nanobind::object phase, const std::string& name, nanobind::object fn);
        void clear();

        // Scenes and large worlds (Worlds.cpp)
        mge::Reflection& reflection(); // Built-in components + registerComponent()'s Python classes
        void registerComponent(nanobind::object cls, nanobind::object name, nanobind::object factory);
        std::vector<PyEntity> loadScene(const mge::json::Value& scene);
        void addUser(WorldUser* user) { m_users.push_back(user); }
        void removeUser(WorldUser* user);
        // Drops the Python components of entities destroyed by the engine (unloaded cells, replication)
        void purgeDead();

    private:
        void closeUsers();

        std::unique_ptr<mge::World> m_ownedWorld;
        mge::World* m_worldRef = nullptr;
        std::unordered_map<uint64_t, std::unordered_map<PyTypeObject*, nanobind::object>> m_pyComponents;
        std::vector<std::shared_ptr<nanobind::object>> m_pySystems;
        std::unique_ptr<mge::Reflection> m_reflection;
        std::vector<WorldUser*> m_users;
    };

    // Adds the scene methods to World (Worlds.cpp, called from initEcs)
    void addSceneMethods(nanobind::class_<PyWorld>& cls);

} // namespace mge::python
