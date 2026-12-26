#pragma once

#include "Common.h"

#include <mge/graphics/DynamicMesh.h>
#include <mge/graphics/RenderTexture.h>
#include <mge/graphics/Renderer2D.h>
#include <mge/physics/SoftBody.h>

namespace mge::python {

    class PyApplication;

    enum class AssetState {
        Loading, // Texture2D.load_async: until it is uploaded
        Ready,
        Failed
    };

    class PyMesh {
    public:
        PyMesh() = default;
        ~PyMesh();

        void destroy();
        bool isAlive() const { return m_alive; }
        const mge::MeshData& cpuMesh() const { return m_cpuMesh; }
        const mge::GpuMesh& gpuMesh() const { return m_dynamic ? m_dynamicMesh.mesh() : m_gpuMesh; }
        // Only of one from createDynamic (#512)
        void updateSoftBody(const mge::SoftBody& soft, float alpha, const mge::SoftMeshOptions& options);

        static std::shared_ptr<PyMesh> createCube(float size = 1.0f, mge::Application* app = nullptr);
        static std::shared_ptr<PyMesh> createSphere(float radius = 0.5f, int rings = 16, int sectors = 16,
                                                    mge::Application* app = nullptr);
        static std::shared_ptr<PyMesh> createPlane(float width = 1.0f, float depth = 1.0f,
                                                   mge::Application* app = nullptr, int columns = 1,
                                                   int rows = 1);
        static std::shared_ptr<PyMesh> createCylinder(float radius = 0.5f, float height = 1.0f,
                                                      int sectors = 16, mge::Application* app = nullptr);
        static std::shared_ptr<PyMesh> upload(const std::vector<float>& vertices,
                                              const std::vector<uint32_t>& indices,
                                              mge::Application* app = nullptr);
        static std::shared_ptr<PyMesh> createDynamic(mge::Application* app = nullptr);
        static std::shared_ptr<PyMesh> createAndRegister(mge::MeshData data, mge::Application* app);

    private:
        friend class PyRenderer;
        PyApplication* m_app = nullptr;
        mge::GpuResourceId m_trackerId = 0;
        bool m_alive = false;
        mge::MeshData m_cpuMesh;
        mge::GpuMesh m_gpuMesh;
        bool m_dynamic = false; // Then it is m_dynamicMesh that is drawn
        mge::DynamicMesh m_dynamicMesh;

        void track();
    };

    // A font for draw_text and Ui.set_font (#533, Fonts.cpp). Headless it can only measure
    class PyFont {
    public:
        ~PyFont();
        static std::shared_ptr<PyFont> load(const std::string& path, float size, mge::Application* app);
        const mge::Font& font() const { return m_font.font; }
        const mge::GpuFont& gpu() const { return m_font; }

    private:
        PyApplication* m_app = nullptr; // While its texture is on the GPU
        mge::GpuResourceId m_trackerId = 0;
        mge::GpuFont m_font;
    };

    class PyTexture2D {
    public:
        PyTexture2D() = default;
        ~PyTexture2D();

        void destroy();
        bool isAlive() const { return m_alive; }
        int width() const { return m_width; }
        int height() const { return m_height; }
        const mge::Texture2D& texture() const { return m_rendered ? m_rendered->texture() : m_texture; }
        mge::RenderTexture* rendered() const { return m_rendered.get(); } // Of createRender
        AssetState state() const { return m_state; }

        // Throws EngineError when the file can't be read (or there is no GPU)
        static std::shared_ptr<PyTexture2D> load(const std::string& path, mge::Application* app = nullptr);
        // Returns at once; decoded on a worker and uploaded during a later frame
        static std::shared_ptr<PyTexture2D> loadAsync(const std::string& path,
                                                      mge::Application* app = nullptr);
        void startLoad() { m_state = AssetState::Loading; }
        bool finishLoad(PyApplication& app, const mge::DecodedImage* image); // nullptr: failed
        void failLoad() { m_state = AssetState::Failed; }

        // RGBA8 of its whole size, outside of render passes
        void write(const uint8_t* pixels);
        static std::shared_ptr<PyTexture2D> createRgba(int width, int height, const uint8_t* pixels,
                                                       size_t byteCount, mge::Application* app = nullptr);
        // Views draw into it (#528). Throws EngineError when the GPU can't create it; headless: not alive
        static std::shared_ptr<PyTexture2D> createRender(int width, int height, bool mipmaps = false,
                                                         mge::Application* app = nullptr);
        static std::shared_ptr<PyTexture2D> createSolid(int width, int height, const glm::vec4& color,
                                                        mge::Application* app = nullptr);

    private:
        void adopt(PyApplication& app, mge::Texture2D texture); // Tracks it until the device goes away
        void track(PyApplication& app);

        friend class PyRenderer;
        PyApplication* m_app = nullptr;
        mge::GpuResourceId m_trackerId = 0;
        bool m_alive = false;
        AssetState m_state = AssetState::Ready;
        int m_width = 0;
        int m_height = 0;
        mge::Texture2D m_texture;
        std::unique_ptr<mge::RenderTexture> m_rendered; // Then it is its image that is drawn
    };

    struct PyLighting {
        glm::vec3 sunDir{0.0f, -1.0f, 0.0f};
        glm::vec3 sunColor{1.0f, 1.0f, 1.0f};
        float sunIntensity = 1.0f;
        glm::vec3 skyAmbient{0.2f, 0.2f, 0.25f};
        glm::vec3 groundAmbient{0.1f, 0.1f, 0.1f};
        glm::vec3 fogColor{0.7f, 0.8f, 0.9f};
        float fogDensity = 0.0f;
    };

    class PyRenderer {
    public:
        explicit PyRenderer(PyApplication* app) : m_app(app) {}
        PyApplication& app() { return *m_app; }

        // Recorded, and drawn when on_render ends (after the shadow pass)
        void drawMesh(const std::shared_ptr<PyMesh>& mesh, const glm::mat4& transform, const glm::vec4& tint,
                      const std::shared_ptr<PyTexture2D>& texture);

        void setLighting(const PyLighting& lighting);
        void setCamera(const glm::mat4& view, const glm::mat4& proj);
        void setTimeOfDay(float hour);
        void advanceTime(float hours);

        // UI 2D
        void drawRect(float x, float y, float w, float h, const glm::vec4& color);
        void drawRectOutline(float x, float y, float w, float h, const glm::vec4& color,
                             float thickness = 1.0f);
        void drawLine(float x0, float y0, float x1, float y1, const glm::vec4& color, float thickness = 1.0f);
        // size: in pixels, instead of scale; font: the built-in one without it
        void drawText(const std::string& text, float x, float y, float scale, const glm::vec4& color,
                      const std::shared_ptr<PyFont>& font, float size,
                      const std::optional<mge::TextEffects>& effects);
        void drawImage(const std::shared_ptr<PyTexture2D>& texture, float x, float y, float w, float h,
                       const glm::vec4& color = glm::vec4(1.0f));

        std::shared_ptr<PyMesh> createCube(float size = 1.0f);
        std::shared_ptr<PyMesh> createSphere(float radius = 0.5f, int rings = 16, int sectors = 16);
        std::shared_ptr<PyMesh> createPlane(float width = 1.0f, float depth = 1.0f, int columns = 1,
                                            int rows = 1);
        std::shared_ptr<PyMesh> createCylinder(float radius = 0.5f, float height = 1.0f, int sectors = 16);

    private:
        PyApplication* m_app = nullptr;
    };

    // Adds lighting, shadow, sky and post-processing methods to Renderer (RenderSetup.cpp)
    void addRenderSetupMethods(nanobind::class_<PyRenderer>& cls);

} // namespace mge::python
