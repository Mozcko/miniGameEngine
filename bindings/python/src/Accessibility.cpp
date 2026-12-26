// Colour vision, contrast and subtitles for Python (#535)
#include "App.h"

#include <mge/core/ColorVision.h>
#include <mge/ui/Subtitles.h>

#include <nanobind/stl/array.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include <array>
#include <optional>
#include <string>
#include <utility>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        using Rgb = std::array<float, 3>;

        glm::vec3 vec(const Rgb& color) {
            return {color[0], color[1], color[2]};
        }

        PySubtitleTrack makeTrack(std::optional<mge::ui::SubtitleTrack> track, const std::string& error) {
            if (!track) throw EngineError(error);
            return {std::make_shared<const mge::ui::SubtitleTrack>(std::move(*track))};
        }
    } // namespace

    void initAccessibility(nb::module_& m) {
        nb::enum_<mge::ColorDeficiency>(m, "ColorDeficiency", "Which cones are missing or weak.")
            .value("NONE", mge::ColorDeficiency::None)
            .value("PROTAN", mge::ColorDeficiency::Protan)
            .value("DEUTAN", mge::ColorDeficiency::Deutan)
            .value("TRITAN", mge::ColorDeficiency::Tritan)
            .value("ACHROMAT", mge::ColorDeficiency::Achromat);

        nb::class_<mge::ColorVision>(m, "ColorVision",
                                     "simulate=True: the game as somebody with it sees it, to check it. "
                                     "False: what they can't tell apart "
                                     "is moved to colours that they can, as an option for the player.")
            .def(
                "__init__",
                [](mge::ColorVision* self, mge::ColorDeficiency deficiency, bool simulate, float strength) {
                    new (self) mge::ColorVision{deficiency, simulate, strength};
                },
                nb::arg("deficiency"), nb::arg("simulate") = false, nb::arg("strength") = 1.0f)
            .def_rw("deficiency", &mge::ColorVision::deficiency)
            .def_rw("simulate", &mge::ColorVision::simulate)
            .def_rw("strength", &mge::ColorVision::strength, "0-1: most people have a part of it.");

        m.def(
            "apply_color_vision",
            [](const mge::ColorVision& vision, const Rgb& color) {
                const glm::vec3 out = mge::applyColorVision(vision, vec(color));
                return Rgb{out.r, out.g, out.b};
            },
            nb::arg("vision"), nb::arg("color"),
            "What Application.set_color_vision does, for one colour: to choose or test a palette.");
        m.def(
            "contrast_ratio", [](const Rgb& a, const Rgb& b) { return mge::contrastRatio(vec(a), vec(b)); },
            nb::arg("a"), nb::arg("b"),
            "Of two colours, 1 to 21 (WCAG 2): text needs 4.5, or 3 if it is large, and 7 with high "
            "contrast.");

        nb::class_<mge::ui::SubtitleSettings>(m, "SubtitleSettings",
                                              "Subtitles.settings: options for the player.")
            .def_rw("enabled", &mge::ui::SubtitleSettings::enabled)
            .def_rw("captions", &mge::ui::SubtitleSettings::captions, "Also sounds, [Door creaks].")
            .def_rw("speaker_names", &mge::ui::SubtitleSettings::speakerNames)
            .def_rw("speaker_colors", &mge::ui::SubtitleSettings::speakerColors)
            .def_rw("text_scale", &mge::ui::SubtitleSettings::textScale, "On top of the scales of the UI.")
            .def_rw("background", &mge::ui::SubtitleSettings::background, "0-1: the box behind the text.")
            .def_rw("characters_per_second", &mge::ui::SubtitleSettings::charactersPerSecond,
                    "To read; only for lines without a length.")
            .def_rw("min_seconds", &mge::ui::SubtitleSettings::minSeconds)
            .def_rw("max_seconds", &mge::ui::SubtitleSettings::maxSeconds)
            .def_rw("characters_per_line", &mge::ui::SubtitleSettings::charactersPerLine)
            .def_rw("lines", &mge::ui::SubtitleSettings::lines, "Longer texts are shown in parts.");

        nb::class_<mge::ui::SubtitleCue>(m, "SubtitleCue", "One that is shown.")
            .def_ro("speaker", &mge::ui::SubtitleCue::speaker)
            .def_ro("text", &mge::ui::SubtitleCue::text)
            .def_ro("caption", &mge::ui::SubtitleCue::caption, "A sound, not a voice.")
            .def_ro("start", &mge::ui::SubtitleCue::start)
            .def_ro("end", &mge::ui::SubtitleCue::end);

        nb::class_<PySubtitleTrack>(m, "SubtitleTrack", "An .srt or .vtt file, for a video or a cutscene.")
            .def_static(
                "load",
                [](const std::string& path) {
                    return makeTrack(mge::ui::SubtitleTrack::load(path), "Can't read the subtitles " + path);
                },
                nb::arg("path"), "Relative to the asset root, also in packs.")
            .def_static(
                "parse",
                [](const std::string& text) {
                    std::string error;
                    std::optional<mge::ui::SubtitleTrack> track = mge::ui::SubtitleTrack::parse(text, &error);
                    return makeTrack(std::move(track), error);
                },
                nb::arg("text"))
            .def_prop_ro("cues", [](const PySubtitleTrack& self) { return self.track->cues; });

        nb::class_<PySubtitles>(m, "Subtitles",
                                "Application.subtitles: who says what, for as long as it takes to say or to "
                                "read. They move on with the "
                                "time of the game. Texts may have {#ffcc00}colour{/} and {b}bold{/b}.")
            .def_prop_ro(
                "settings",
                [](PySubtitles& self) -> mge::ui::SubtitleSettings& { return self.subtitles.settings; },
                nb::rv_policy::reference_internal)
            .def(
                "say",
                [](PySubtitles& self, const std::string& speaker, const std::string& text, float seconds,
                   float delay) { self.subtitles.say(speaker, text, {seconds, delay}); },
                nb::arg("speaker"), nb::arg("text"), nb::arg("seconds") = 0.0f, nb::arg("delay") = 0.0f,
                "seconds: how long the voice speaks, 0 = as long as it takes to read. Another line of the "
                "same "
                "speaker ends the one before; those of others are shown together.")
            .def(
                "caption",
                [](PySubtitles& self, const std::string& sound, float seconds, float delay) {
                    self.subtitles.caption(sound, {seconds, delay});
                },
                nb::arg("sound"), nb::arg("seconds") = 0.0f, nb::arg("delay") = 0.0f, "A sound that matters.")
            .def(
                "follow",
                [](PySubtitles& self, const PySubtitleTrack* track, float seconds) {
                    std::shared_ptr<const mge::ui::SubtitleTrack> next = track ? track->track : nullptr;
                    self.subtitles.follow(next.get(), seconds);
                    self.track = std::move(next);
                },
                nb::arg("track").none(), nb::arg("seconds") = 0.0f,
                "What the track has at this second, instead of the last call: each frame, with the time of "
                "the "
                "video or cutscene. None takes it away.")
            .def(
                "clear", [](PySubtitles& self) { self.subtitles.clear(); },
                "Skipped: also what is still to come.")
            .def_prop_ro(
                "visible",
                [](const PySubtitles& self) {
                    std::vector<mge::ui::SubtitleCue> cues;
                    for (const mge::ui::SubtitleCue* cue : self.subtitles.visible()) cues.push_back(*cue);
                    return cues;
                },
                "Oldest first.")
            .def(
                "set_speaker_color",
                [](PySubtitles& self, const std::string& speaker, const Rgb& color) {
                    self.subtitles.setSpeakerColor(speaker, glm::vec4(vec(color), 1.0f));
                },
                nb::arg("speaker"), nb::arg("color"),
                "Without one of their own, speakers get one of a few that differ also for the colour-blind.")
            .def(
                "draw",
                [](PySubtitles& self, float bottom) { self.subtitles.draw(self.app->ui().open(), bottom); },
                nb::arg("bottom") = 40.0f,
                "Between ui.begin and ui.end. bottom: left free below, x the scale of the UI.");
    }

} // namespace mge::python
