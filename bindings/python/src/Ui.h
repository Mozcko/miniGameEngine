#pragma once

#include "Common.h"

#include <mge/core/InputGlyph.h>

#include <mge/ui/Subtitles.h>
#include <mge/ui/Ui.h>

#include <memory>
#include <string>
#include <vector>

namespace mge::python {

    class PyApplication;

    class PyFont; // Render.h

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
        mge::InputGlyph glyphOf(const std::string& action) const; // Of an action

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

        void setFont(std::shared_ptr<PyFont> font, float size); // nullptr: the built-in one

    private:
        void closeLast();

        PyApplication* m_app = nullptr;
        std::shared_ptr<PyFont> m_font; // Of the context, so before it
        mge::ui::Context m_context;
        std::vector<Scope> m_scopes; // Open containers; empty outside begin/end
        bool m_drawn = false;        // end() ran this frame
    };

    // An .srt or .vtt file; shared, as the subtitles that follow it need it longer than Python may
    struct PySubtitleTrack {
        std::shared_ptr<const mge::ui::SubtitleTrack> track;
    };

    // Application.subtitles (#535, Accessibility.cpp)
    struct PySubtitles {
        PyApplication* app;
        mge::ui::Subtitles subtitles{};
        std::shared_ptr<const mge::ui::SubtitleTrack> track{};
    };

} // namespace mge::python
