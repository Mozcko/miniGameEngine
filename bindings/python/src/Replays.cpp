// Replays for Python (#537), mirroring the C API's mge_replay_*
#include "App.h"

#include <mge/core/Replay.h>

#include <cstdint>
#include <string>

namespace mge::python {

    namespace nb = nanobind;

    mge::Replay& PyReplay::replay() const {
        return app->replay();
    }

    void addReplayMethods(nb::class_<mge::Application, PyApplication>& app) {
        app.def_prop_ro(
            "replay",
            [](mge::Application& self) -> PyReplay& { return static_cast<PyApplication*>(&self)->replays(); },
            nb::rv_policy::reference_internal, "Records and plays the input (MGE_RECORD, MGE_REPLAY).");
    }

    void initReplays(nb::module_& m) {
        nb::enum_<mge::Replay::Mode>(m, "ReplayMode")
            .value("OFF", mge::Replay::Mode::Off)
            .value("RECORDING", mge::Replay::Mode::Recording)
            .value("PLAYING", mge::Replay::Mode::Playing);

        nb::class_<PyReplay>(
            m, "Replay",
            "Application.replay: the input and the time of each frame in a file; played back, the "
            "game does the same again. Without code: MGE_RECORD=<file> and MGE_REPLAY=<file>.")
            .def(
                "record",
                [](PyReplay& self, const std::string& path) {
                    if (!self.replay().record(path)) throw nb::value_error(self.replay().error().c_str());
                },
                nb::arg("path"), "In on_init. The file has what was recorded up to a crash.")
            .def(
                "play",
                [](PyReplay& self, const std::string& path, bool realTime) {
                    if (!self.replay().play(path, realTime))
                        throw nb::value_error(self.replay().error().c_str());
                },
                nb::arg("path"), nb::arg("real_time") = false,
                "In on_init. The application stops at its end. real_time: as fast as it was, to watch it; if "
                "not, as fast as it can.")
            .def_prop_ro("mode", [](const PyReplay& self) { return self.replay().mode(); })
            .def(
                "value",
                [](PyReplay& self, const std::string& name, std::uint64_t now) {
                    return self.replay().value(name, now);
                },
                nb::arg("name"), nb::arg("now"),
                "Something that is different each time: a seed, the date. Recording or without a replay this "
                "is "
                "now; playing, what it was then. Ask in the same order for the same name.")
            .def(
                "add_state",
                [](PyReplay& self, const nb::args& values) {
                    if (self.replay().mode() == mge::Replay::Mode::Off) return;
                    if (!self.state) {
                        self.state.emplace();
                        self.replay().setStateHash([&self] {
                            const std::uint64_t hash = self.state->value();
                            self.state.emplace();
                            return hash;
                        });
                    }
                    for (const nb::handle value : values) {
                        const std::string text = nb::repr(value).c_str();
                        self.state->addBytes(text.data(), text.size() + 1);
                    }
                },
                nb::arg("values"),
                "In on_update: this is part of the state that is compared after each frame, for a game that "
                "keeps "
                "it outside of entities. Numbers, strings, lists... whatever has the same repr() when it is "
                "the "
                "same. Without any call, what is compared is the Transform of every entity.")
            .def_prop_ro(
                "frame", [](const PyReplay& self) { return self.replay().frame(); },
                "Recorded or played so far.")
            .def_prop_ro(
                "frame_count", [](const PyReplay& self) { return self.replay().frameCount(); },
                "Of the file that is played.")
            .def_prop_ro(
                "diverged_at", [](const PyReplay& self) { return self.replay().divergedAt(); },
                "The first frame that had another state (from 1), or 0.");
    }

} // namespace mge::python
