// Video files for Python (#532), mirroring the C API's mge_video_*
#include "App.h"
#include "Render.h"

#include <nanobind/stl/pair.h>
#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>

#include <algorithm>

#ifdef MGE_HAS_VIDEO
#include <mge/video/VideoPlayer.h>
#endif

namespace mge::python {

    namespace nb = nanobind;

#ifdef MGE_HAS_VIDEO
    class PyVideo {
    public:
        PyVideo() = default;
        ~PyVideo() { close(); }
        PyVideo(const PyVideo&) = delete;
        PyVideo& operator=(const PyVideo&) = delete;

        void open(const std::string& path, mge::VideoSettings settings, bool silent, mge::Application* app) {
            auto* pyApp = app ? static_cast<PyApplication*>(app) : PyApplication::activeApp();
            if (!pyApp) throw EngineError("Video.open: no application");
            settings.jobs = &pyApp->jobs();
            if (pyApp->audioModule() && !silent) settings.mixer = &pyApp->audioModule()->mixer();
            if (!player.open(path, settings)) throw EngineError("Can't play video " + path);
            m_app = pyApp;
            pyApp->addVideo(this);
        }

        // The app is going away
        void detach() {
            player.close();
            texture.reset();
            m_app = nullptr;
        }

        void close() {
            if (m_app) m_app->removeVideo(this);
            detach();
        }

        bool update(float dt) {
            if (!m_app || !player.update(dt)) return false;
            if (!m_app->gpu() || player.pixels().empty()) return true;
            const mge::VideoInfo& info = player.info();
            if (texture)
                texture->write(player.pixels().data());
            else
                texture = PyTexture2D::createRgba(info.width, info.height, player.pixels().data(),
                                                  player.pixels().size(), m_app);
            return true;
        }

        mge::VideoPlayer player;
        std::shared_ptr<PyTexture2D> texture; // With the first picture; never headless

    private:
        PyApplication* m_app = nullptr;
    };

    void PyApplication::removeVideo(PyVideo* video) {
        m_videos.erase(std::remove(m_videos.begin(), m_videos.end(), video), m_videos.end());
    }

    void PyApplication::closeVideos() {
        for (PyVideo* video : m_videos) video->detach();
        m_videos.clear();
    }

    namespace {
        std::shared_ptr<PyVideo> openVideo(const std::string& path, bool loop, float volume, bool paused,
                                           bool silent, int framesAhead, mge::Application* app) {
            mge::VideoSettings settings;
            settings.loop = loop;
            settings.volume = volume;
            settings.playing = !paused;
            settings.framesAhead = static_cast<std::size_t>(std::clamp(framesAhead, 1, 64));
            auto video = std::make_shared<PyVideo>();
            video->open(path, settings, silent, app);
            return video;
        }
    } // namespace

    void initVideos(nb::module_& m) {
        nb::class_<PyVideo>(
            m, "Video",
            "A video file: MPEG-1 with MP2 sound (ffmpeg -i in.mp4 -c:v mpeg1video -q:v 4 -c:a mp2 "
            "-b:a 128k -f mpeg out.mpg). Its pictures follow its sound.")
            .def_static(
                "open", &openVideo, nb::arg("path"), nb::arg("loop") = false, nb::arg("volume") = 1.0f,
                nb::arg("paused") = false, nb::arg("silent") = false, nb::arg("frames_ahead") = 4,
                nb::arg("app") = nullptr,
                "Relative to the asset root, also in packs. paused: at the first picture, until play(). "
                "frames_ahead: decoded in advance. Raises EngineError.")
            .def("update", &PyVideo::update, nb::arg("dt"),
                 "Each frame, in on_update, with the time since the last one. True: there is a new picture.")
            .def_prop_ro(
                "texture", [](const PyVideo& video) { return video.texture; },
                nb::sig("def texture(self) -> Texture2D | None"),
                "The picture, always the same object. None until the first one is decoded, a few "
                "milliseconds "
                "after opening it, and in headless apps.")
            .def_prop_ro(
                "pixels",
                [](const PyVideo& video) {
                    const std::vector<std::uint8_t>& pixels = video.player.pixels();
                    return nb::bytes(reinterpret_cast<const char*>(pixels.data()), pixels.size());
                },
                "The same as RGBA8, the first row at the top; empty without one.")
            .def(
                "play", [](PyVideo& video) { video.player.play(); }, "From the start if it had ended.")
            .def("pause", [](PyVideo& video) { video.player.pause(); })
            .def(
                "seek", [](PyVideo& video, double seconds) { video.player.seek(seconds); },
                nb::arg("seconds"))
            .def("close", &PyVideo::close)
            .def_prop_rw(
                "loop", [](const PyVideo& video) { return video.player.loop(); },
                [](PyVideo& video, bool loop) { video.player.setLoop(loop); })
            .def_prop_rw(
                "volume", [](const PyVideo& video) { return video.player.volume(); },
                [](PyVideo& video, float volume) { video.player.setVolume(volume); })
            .def_prop_ro("playing", [](const PyVideo& video) { return video.player.playing(); })
            .def_prop_ro(
                "ended", [](const PyVideo& video) { return video.player.ended(); }, "Also when it is closed.")
            .def_prop_ro(
                "time", [](const PyVideo& video) { return video.player.time(); },
                "Seconds, for Subtitles.follow.")
            .def_prop_ro(
                "seconds", [](const PyVideo& video) { return video.player.seconds(); }, "How long it is.")
            .def_prop_ro("size",
                         [](const PyVideo& video) {
                             return std::make_pair(video.player.info().width, video.player.info().height);
                         })
            .def_prop_ro(
                "pixel_aspect", [](const PyVideo& video) { return video.player.info().pixelAspect; },
                "How wide its pixels are for their height; 1 in almost every file.")
            .def_prop_ro("frame_rate", [](const PyVideo& video) { return video.player.info().frameRate; })
            .def_prop_ro("has_audio", [](const PyVideo& video) { return video.player.info().hasAudio; });
    }
#else
    // Built with -DMGE_VIDEO=OFF
    class PyVideo {};
    void PyApplication::removeVideo(PyVideo* /*video*/) {}
    void PyApplication::closeVideos() {}

    void initVideos(nb::module_& m) {
        nb::class_<PyVideo>(m, "Video").def_static("open", [](const nb::args&, const nb::kwargs&) {
            throw EngineError("Video.open: the engine was built with -DMGE_VIDEO=OFF");
        });
    }
#endif

} // namespace mge::python
