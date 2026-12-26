// NOLINTBEGIN(readability-identifier-naming)
// C API: video files (#532)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>

#include <mge/core/Application.h>

#include <algorithm>
#include <cstring>

#ifdef MGE_HAS_VIDEO
#include <mge/video/VideoPlayer.h>

struct mge_video {
    mge_app* app = nullptr; // nullptr after its shutdown
    mge::VideoPlayer player;
    mge_texture* texture = nullptr; // With the first picture; never headless
};

namespace {
    void updateTexture(mge_video& video) {
        mge_app& app = *video.app;
        const std::vector<std::uint8_t>& pixels = video.player.pixels();
        if (!app.gpu || pixels.empty()) return;
        const mge::VideoInfo& info = video.player.info();
        if (!video.texture)
            video.texture = mge_texture_create_rgba(&app, info.width, info.height, pixels.data());
        else if (video.texture->alive)
            video.texture->texture.updateRegion(app.gpu->device(), 0, 0,
                                                static_cast<std::uint32_t>(info.width),
                                                static_cast<std::uint32_t>(info.height), pixels.data());
    }
} // namespace
#else
struct mge_video {};
#endif

extern "C" {

void mge_video_params_default(mge_video_params* params) {
    if (!params) return;
    std::memset(params, 0, sizeof(*params));
    params->struct_size = sizeof(*params);
    params->volume = 1.0f;
    params->frames_ahead = 4;
}

#ifdef MGE_HAS_VIDEO

mge_video* mge_video_open(mge_app* app, const char* path, const mge_video_params* params) {
    if (!app || !app->app || !path) {
        mge::c_impl::setLastError("mge_video_open: invalid argument");
        return nullptr;
    }
    mge_video_params p;
    mge_video_params_default(&p);
    if (params && !mge::c_impl::readStruct(*params, p, "mge_video_params")) return nullptr;
    mge::VideoSettings settings;
    settings.jobs = &app->app->jobs();
    if (app->audio && !p.silent) settings.mixer = &app->audio->mixer();
    settings.loop = p.loop;
    settings.playing = !p.paused;
    settings.volume = p.volume;
    settings.framesAhead = static_cast<std::size_t>(std::clamp(p.frames_ahead, 1, 64));
    auto video = std::make_unique<mge_video>();
    if (!video->player.open(path, settings)) {
        mge::c_impl::setLastError(std::string("mge_video_open: can't play ") + path);
        return nullptr;
    }
    video->app = app;
    mge_video* raw = video.release();
    mge::c_impl::addShutdownHook(*app, raw, [raw] {
        raw->player.close();
        raw->app = nullptr;
    });
    return raw;
}

void mge_video_destroy(mge_video* video) {
    if (!video) return;
    if (video->app) mge::c_impl::removeShutdownHook(video->app, video);
    mge_texture_destroy(video->texture);
    delete video;
}

bool mge_video_update(mge_video* video, float dt) {
    if (!video || !video->app || !video->player.update(dt)) return false;
    updateTexture(*video);
    return true;
}

mge_texture* mge_video_texture(mge_video* video) {
    return video && video->app ? video->texture : nullptr;
}

const uint8_t* mge_video_pixels(const mge_video* video) {
    return video && !video->player.pixels().empty() ? video->player.pixels().data() : nullptr;
}

void mge_video_play(mge_video* video) {
    if (video) video->player.play();
}

void mge_video_pause(mge_video* video) {
    if (video) video->player.pause();
}

void mge_video_seek(mge_video* video, double seconds) {
    if (video) video->player.seek(seconds);
}

void mge_video_set_loop(mge_video* video, bool loop) {
    if (video) video->player.setLoop(loop);
}

void mge_video_set_volume(mge_video* video, float volume) {
    if (video) video->player.setVolume(volume);
}

bool mge_video_is_playing(const mge_video* video) {
    return video && video->player.playing();
}

bool mge_video_ended(const mge_video* video) {
    return !video || video->player.ended();
}

double mge_video_time(const mge_video* video) {
    return video ? video->player.time() : 0.0;
}

bool mge_video_get_info(const mge_video* video, mge_video_info* out) {
    if (!video || !video->player.isOpen() || !out) return false;
    const mge::VideoInfo& info = video->player.info();
    out->width = info.width;
    out->height = info.height;
    out->pixel_aspect = info.pixelAspect;
    out->frame_rate = info.frameRate;
    out->seconds = info.seconds;
    out->has_audio = info.hasAudio;
    return true;
}

#else // -DMGE_VIDEO=OFF

mge_video* mge_video_open(mge_app* /*app*/, const char* /*path*/, const mge_video_params* /*params*/) {
    mge::c_impl::setLastError("mge_video_open: the engine was built with -DMGE_VIDEO=OFF");
    return nullptr;
}
void mge_video_destroy(mge_video* /*video*/) {}
bool mge_video_update(mge_video* /*video*/, float /*dt*/) {
    return false;
}
mge_texture* mge_video_texture(mge_video* /*video*/) {
    return nullptr;
}
const uint8_t* mge_video_pixels(const mge_video* /*video*/) {
    return nullptr;
}
void mge_video_play(mge_video* /*video*/) {}
void mge_video_pause(mge_video* /*video*/) {}
void mge_video_seek(mge_video* /*video*/, double /*seconds*/) {}
void mge_video_set_loop(mge_video* /*video*/, bool /*loop*/) {}
void mge_video_set_volume(mge_video* /*video*/, float /*volume*/) {}
bool mge_video_is_playing(const mge_video* /*video*/) {
    return false;
}
bool mge_video_ended(const mge_video* /*video*/) {
    return true;
}
double mge_video_time(const mge_video* /*video*/) {
    return 0.0;
}
bool mge_video_get_info(const mge_video* /*video*/, mge_video_info* /*out*/) {
    return false;
}

#endif

} // extern "C"
// NOLINTEND(readability-identifier-naming)
