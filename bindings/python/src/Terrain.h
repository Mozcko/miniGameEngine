#pragma once

#include "Render.h"

#include <mge/graphics/Terrain.h>
#include <mge/physics/MeshCollider.h>
#include <mge/procgen/SplatMap.h>

#include <memory>

namespace mge::python {

    // Ground from a grid of heights (#525, the C API's mge_terrain)
    class PyTerrain {
    public:
        PyTerrain(mge::Heightfield field, mge::Application* app);
        ~PyTerrain();
        PyTerrain(const PyTerrain&) = delete;
        PyTerrain& operator=(const PyTerrain&) = delete;

        const std::shared_ptr<mge::Heightfield>& field() const { return m_field; }
        const std::shared_ptr<mge::MeshCollider>& collider() const { return m_collider; }
        const mge::SplatMap* splat() const { return m_splat.get(); }
        mge::SplatMap& makeSplat(); // Of the first paint or rule
        mge::JobSystem* jobs() const;

        const mge::TerrainSettings& settings() const { return m_settings; }
        void setSettings(const mge::TerrainSettings& settings);
        // nullptr without a GPU; made by the first call
        mge::Terrain* drawn();
        std::shared_ptr<mge::Terrain> shared() const { return m_drawn; }

    private:
        std::shared_ptr<mge::Heightfield> m_field;
        std::shared_ptr<mge::MeshCollider> m_collider;
        std::shared_ptr<mge::SplatMap> m_splat;
        mge::TerrainSettings m_settings;
        PyApplication* m_app = nullptr;
        mge::GpuResourceId m_trackerId = 0;
        std::shared_ptr<mge::Terrain> m_drawn;
    };

} // namespace mge::python
