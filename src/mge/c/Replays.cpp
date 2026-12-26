// NOLINTBEGIN(readability-identifier-naming)
// C API: replays (#537)
#include <mge/c/mge_c_internal.h>

#include <mge/core/Replay.h>

namespace {
    mge::Replay* replayOf(mge_app* app) {
        return app && app->app ? &app->app->replay() : nullptr;
    }
    mge_result start(mge_app* app, const char* path, const char* function,
                     bool (*begin)(mge::Replay&, const char*)) {
        mge::Replay* replay = replayOf(app);
        if (!replay || !path || !*path) {
            mge::c_impl::setLastError(std::string(function) + ": app and path are needed");
            return MGE_ERROR_INVALID_ARGUMENT;
        }
        if (begin(*replay, path)) return MGE_OK;
        mge::c_impl::setLastError(std::string(function) + ": " + replay->error());
        return MGE_ERROR_INVALID_ARGUMENT;
    }
} // namespace

extern "C" {

mge_result mge_replay_record(mge_app* app, const char* path) {
    return start(app, path, "mge_replay_record",
                 [](mge::Replay& replay, const char* file) { return replay.record(file); });
}

mge_result mge_replay_play(mge_app* app, const char* path, bool real_time) {
    if (real_time)
        return start(app, path, "mge_replay_play",
                     [](mge::Replay& replay, const char* file) { return replay.play(file, true); });
    return start(app, path, "mge_replay_play",
                 [](mge::Replay& replay, const char* file) { return replay.play(file); });
}

mge_replay_mode mge_replay_get_mode(mge_app* app) {
    const mge::Replay* replay = replayOf(app);
    if (!replay || replay->mode() == mge::Replay::Mode::Off) return MGE_REPLAY_OFF;
    return replay->recording() ? MGE_REPLAY_RECORDING : MGE_REPLAY_PLAYING;
}

uint64_t mge_replay_value(mge_app* app, const char* name, uint64_t now) {
    mge::Replay* replay = replayOf(app);
    return replay && name ? replay->value(name, now) : now;
}

void mge_replay_add_state(mge_app* app, const void* data, size_t size) {
    mge::Replay* replay = replayOf(app);
    if (!replay || !data || replay->mode() == mge::Replay::Mode::Off) return;
    if (!app->replayState) {
        app->replayState.emplace();
        replay->setStateHash([app] {
            const std::uint64_t hash = app->replayState->value();
            app->replayState.emplace();
            return hash;
        });
    }
    app->replayState->addBytes(data, size);
}

uint64_t mge_replay_frame(mge_app* app) {
    const mge::Replay* replay = replayOf(app);
    return replay ? replay->frame() : 0;
}

uint64_t mge_replay_frame_count(mge_app* app) {
    const mge::Replay* replay = replayOf(app);
    return replay ? replay->frameCount() : 0;
}

uint64_t mge_replay_diverged_at(mge_app* app) {
    const mge::Replay* replay = replayOf(app);
    return replay ? replay->divergedAt() : 0;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
