#pragma once

#include "Common.h"

#include <mge/ui/Ui.h>

#include <string>
#include <vector>

namespace mge::python {

    class PyApplication;

    // The app's immediate-mode UI (#383, the C API's Ui.cpp), built in on_render between begin() and end()
    class PyUi {
    public:
        // Containers opened by begin_panel / begin_row / begin_column (and their `with` forms)
        enum class Scope {
            Frame,
            Panel,
            Layout
        };

        explicit PyUi(PyApplication* app) : m_app(app) {}

        void begin(float width, float height);
        void end();
        mge::ui::Context& context() { return m_context; }
        const mge::ui::Context& context() const { return m_context; }
        mge::ui::Context& open(); // Raises outside begin/end

        void beginPanel(const std::string& id, float width, float height, mge::ui::Anchor anchor, float x,
                        float y);
        void beginRow();
        void beginColumn();
        void close(Scope scope); // Raises when another container is still open inside
        std::size_t depth() const { return m_scopes.size(); }
        void unwind(std::size_t depth); // Closes every scope opened after it

        // After on_render: closes a frame left open, and turns the platform's text input on while a field has
        // the focus
        void endFrame();

    private:
        void closeLast();

        PyApplication* m_app = nullptr;
        mge::ui::Context m_context;
        std::vector<Scope> m_scopes; // Open containers; empty outside begin/end
        bool m_drawn = false;        // end() ran this frame
    };

} // namespace mge::python
