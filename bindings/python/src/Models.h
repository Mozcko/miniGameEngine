#pragma once

#include "Common.h"
#include "Ecs.h"

#include <mge/core/anim/Animator.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/RenderQueue.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mge::python {

    class PyApplication;

    // One instantiate() call: a root entity (the handle the game moves) parenting the model's root nodes
    struct ModelNodes {
        mge::Entity root;
        mge::ModelInstance nodes;
    };

    // A loaded glTF model. The app shares it while it has instances (their components point into it), so a
    // game may drop its Model and keep the entities.
    struct ModelData {
        PyApplication* app = nullptr; // nullptr once destroyed or the app shut down (the model is then inert)
        mge::GpuModel model;
        std::vector<std::string> clipNames;
        std::vector<float> clipDurations;
        std::vector<ModelNodes> instances;
    };

    // The app's glTF models (#383, the C API's Models.cpp): animates them before on_render and hands them to
    // the 3D pass
    class PyModels {
    public:
        explicit PyModels(PyApplication* app) : m_app(app) {}

        std::shared_ptr<ModelData> add(const std::optional<mge::GltfModel>& gltf, const std::string& what);
        mge::Entity instantiate(ModelData& model);
        void destroy(ModelData& model); // And its instances

        void prepare(float dt);
        // For PyScenePass: static meshes go through its queue, skinned ones are drawn directly
        bool any() const;
        void enqueue(mge::RenderQueue& queue);
        void drawSkinned(mge::MeshRenderer& renderer);
        void castSkinned(mge::ShadowPass& pass);
        void shutdown();

    private:
        void prune();

        PyApplication* m_app = nullptr;
        std::vector<std::shared_ptr<ModelData>> m_models;
        std::unique_ptr<mge::JointPalette> m_palette;
    };

} // namespace mge::python
