// NOLINTBEGIN(readability-identifier-naming)
// C API: colour vision, contrast and subtitles (#535)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>

#include <mge/core/ColorVision.h>
#include <mge/ui/Subtitles.h>

#include <cstring>
#include <optional>

struct mge_subtitle_track {
    std::shared_ptr<const mge::ui::SubtitleTrack> track;
};

namespace {

    bool toEngine(const mge_color_vision* vision, mge::ColorVision& out) {
        out = {};
        if (!vision) return true;
        const int deficiency = mge::c_impl::enumValue(vision->deficiency);
        if (deficiency < MGE_COLOR_DEFICIENCY_NONE || deficiency > MGE_COLOR_DEFICIENCY_ACHROMAT) {
            mge::c_impl::setLastError("Invalid mge_color_vision.deficiency");
            return false;
        }
        out.deficiency = static_cast<mge::ColorDeficiency>(deficiency);
        out.simulate = vision->simulate;
        out.strength = vision->strength;
        return true;
    }

    mge_subtitle_track* makeTrack(std::optional<mge::ui::SubtitleTrack> track, const std::string& error) {
        if (!track) {
            mge::c_impl::setLastError(error);
            return nullptr;
        }
        return new mge_subtitle_track{std::make_shared<const mge::ui::SubtitleTrack>(std::move(*track))};
    }

} // namespace

extern "C" {

mge_result mge_set_color_vision(mge_app* app, const mge_color_vision* vision) {
    mge::ColorVision out;
    if (!app || !toEngine(vision, out)) return MGE_ERROR_INVALID_ARGUMENT;
    if (app->gpu) app->gpu->setColorVision(out); // Headless there is no image
    return MGE_OK;
}

mge_result mge_color_vision_apply(const mge_color_vision* vision, const float rgb[3], float out_rgb[3]) {
    mge::ColorVision out;
    if (!rgb || !out_rgb || !toEngine(vision, out)) return MGE_ERROR_INVALID_ARGUMENT;
    const glm::vec3 color = mge::applyColorVision(out, {rgb[0], rgb[1], rgb[2]});
    for (int i = 0; i < 3; i++) out_rgb[i] = color[i];
    return MGE_OK;
}

float mge_contrast_ratio(const float rgb_a[3], const float rgb_b[3]) {
    if (!rgb_a || !rgb_b) return 1.0f;
    return mge::contrastRatio({rgb_a[0], rgb_a[1], rgb_a[2]}, {rgb_b[0], rgb_b[1], rgb_b[2]});
}

void mge_subtitle_settings_default(mge_subtitle_settings* settings) {
    if (!settings) return;
    const mge::ui::SubtitleSettings d;
    std::memset(settings, 0, sizeof(*settings));
    settings->struct_size = sizeof(*settings);
    settings->enabled = d.enabled;
    settings->captions = d.captions;
    settings->speaker_names = d.speakerNames;
    settings->speaker_colors = d.speakerColors;
    settings->text_scale = d.textScale;
    settings->background = d.background;
    settings->characters_per_second = d.charactersPerSecond;
    settings->min_seconds = d.minSeconds;
    settings->max_seconds = d.maxSeconds;
    settings->characters_per_line = d.charactersPerLine;
    settings->lines = d.lines;
}

mge_result mge_subtitle_set_settings(mge_app* app, const mge_subtitle_settings* settings) {
    if (!app || !settings) return MGE_ERROR_INVALID_ARGUMENT;
    mge_subtitle_settings s;
    mge_subtitle_settings_default(&s);
    if (!mge::c_impl::readStruct(*settings, s, "mge_subtitle_settings")) return MGE_ERROR_INVALID_ARGUMENT;
    mge::ui::SubtitleSettings& out = app->subtitles.settings;
    out.enabled = s.enabled;
    out.captions = s.captions;
    out.speakerNames = s.speaker_names;
    out.speakerColors = s.speaker_colors;
    out.textScale = s.text_scale;
    out.background = s.background;
    out.charactersPerSecond = s.characters_per_second;
    out.minSeconds = s.min_seconds;
    out.maxSeconds = s.max_seconds;
    out.charactersPerLine = s.characters_per_line;
    out.lines = s.lines;
    return MGE_OK;
}

mge_result mge_subtitle_say(mge_app* app, const char* speaker, const char* text, float seconds, float delay) {
    if (!app || !text) return MGE_ERROR_INVALID_ARGUMENT;
    app->subtitles.say(speaker ? speaker : "", text, {seconds, delay, {}});
    return MGE_OK;
}

mge_result mge_subtitle_caption(mge_app* app, const char* sound, float seconds, float delay) {
    if (!app || !sound) return MGE_ERROR_INVALID_ARGUMENT;
    app->subtitles.caption(sound, {seconds, delay, {}});
    return MGE_OK;
}

void mge_subtitle_clear(mge_app* app) {
    if (app) app->subtitles.clear();
}

void mge_subtitle_set_speaker_color(mge_app* app, const char* speaker, float r, float g, float b) {
    if (app && speaker) app->subtitles.setSpeakerColor(speaker, {r, g, b, 1.0f});
}

int mge_subtitle_count(mge_app* app) {
    return app ? static_cast<int>(app->subtitles.visible().size()) : 0;
}

bool mge_subtitle_get(mge_app* app, int index, mge_subtitle* out) {
    if (!app || !out || index < 0) return false;
    const std::vector<const mge::ui::SubtitleCue*> visible = app->subtitles.visible();
    if (static_cast<std::size_t>(index) >= visible.size()) return false;
    const mge::ui::SubtitleCue& cue = *visible[static_cast<std::size_t>(index)];
    *out = {cue.speaker.c_str(), cue.text.c_str(), cue.caption};
    return true;
}

void mge_subtitle_draw(mge_app* app, float bottom) {
    if (app && app->ui && app->uiOpen) app->subtitles.draw(*app->ui, bottom > 0.0f ? bottom : 40.0f);
}

mge_subtitle_track* mge_subtitle_track_load(const char* path) {
    if (!path) return nullptr;
    return makeTrack(mge::ui::SubtitleTrack::load(path), std::string("Can't read the subtitles ") + path);
}

mge_subtitle_track* mge_subtitle_track_parse(const char* text) {
    if (!text) return nullptr;
    std::string error;
    std::optional<mge::ui::SubtitleTrack> track = mge::ui::SubtitleTrack::parse(text, &error);
    return makeTrack(std::move(track), error);
}

void mge_subtitle_track_destroy(mge_subtitle_track* track) {
    delete track;
}

int mge_subtitle_track_count(const mge_subtitle_track* track) {
    return track ? static_cast<int>(track->track->cues.size()) : 0;
}

void mge_subtitle_follow(mge_app* app, const mge_subtitle_track* track, float seconds) {
    if (!app) return;
    // First the new one: the subtitles point into the one that is let go
    std::shared_ptr<const mge::ui::SubtitleTrack> next = track ? track->track : nullptr;
    app->subtitles.follow(next.get(), seconds);
    app->subtitleTrack = std::move(next);
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
