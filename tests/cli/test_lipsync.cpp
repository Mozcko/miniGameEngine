// mge lipsync (#542)
#include <doctest/doctest.h>

#include "LipSyncTools.h"

#include <mge/synth/Offline.h>
#include <mge/synth/SpeechAnalysis.h>

#include "../synth/SpeechTone.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace mge;
using namespace mge::cli;
namespace fs = std::filesystem;

namespace {
    void little(std::vector<std::uint8_t>& out, std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) out.push_back(std::uint8_t(value >> (8 * i)));
    }
    std::vector<std::uint8_t> wave(int format, int channels, int rate, int bits,
                                   const std::vector<std::uint8_t>& data) {
        std::vector<std::uint8_t> out = {'R', 'I', 'F', 'F', 0,   0,   0,   0,
                                         'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
        little(out, 16, 4);
        little(out, std::uint32_t(format), 2);
        little(out, std::uint32_t(channels), 2);
        little(out, std::uint32_t(rate), 4);
        little(out, std::uint32_t(rate * channels * bits / 8), 4);
        little(out, std::uint32_t(channels * bits / 8), 2);
        little(out, std::uint32_t(bits), 2);
        for (const char c : {'L', 'I', 'S', 'T', '\3', '\0', '\0', '\0', 'a', 'b', 'c', '\0'}) // Odd: padded
            out.push_back(std::uint8_t(c));
        for (const char c : {'d', 'a', 't', 'a'}) out.push_back(std::uint8_t(c));
        little(out, std::uint32_t(data.size()), 4);
        out.insert(out.end(), data.begin(), data.end());
        return out;
    }
    void write(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
        std::ofstream(path, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    }
    int run(std::vector<std::string> arguments) {
        std::vector<char*> pointers;
        for (std::string& argument : arguments) pointers.push_back(argument.data());
        return cmdLipSync(int(pointers.size()), pointers.data());
    }
    std::vector<std::uint8_t> voice() {
        using V = Viseme;
        std::vector<std::uint8_t> data;
        for (const float x : mge_test::speak({{V::Silence, 0.15f},
                                              {V::Pp, 0.08f},
                                              {V::Aa, 0.2f},
                                              {V::Pp, 0.08f},
                                              {V::Aa, 0.25f},
                                              {V::Silence, 0.3f},
                                              {V::Oh, 0.3f},
                                              {V::Ss, 0.15f},
                                              {V::Ih, 0.25f},
                                              {V::Silence, 0.2f}},
                                             24000))
            little(data, std::uint32_t(std::int32_t(x * 32000.0f)), 2);
        return wave(1, 1, 24000, 16, data);
    }
} // namespace

TEST_CASE("lipsync: the kinds of WAV (#542)") {
    const auto read = [](const std::vector<std::uint8_t>& bytes) {
        std::string error;
        const std::optional<Recording> out = readRecording(bytes, &error);
        REQUIRE_MESSAGE(out, error);
        return *out;
    };
    const Recording two = read(wave(1, 2, 8000, 16, {0x00, 0x40, 0x00, 0xC0, 0xFF, 0x7F, 0x00, 0x80}));
    CHECK(two.channels == 2);
    CHECK(two.sampleRate == 8000);
    REQUIRE(two.samples.size() == 4);
    CHECK(two.samples[0] == 0.5f);
    CHECK(two.samples[1] == -0.5f);
    CHECK(two.samples[2] == doctest::Approx(1.0f).epsilon(0.001));
    CHECK(two.samples[3] == -1.0f);
    CHECK(read(wave(1, 1, 8000, 8, {0, 128, 192})).samples == std::vector<float>{-1.0f, 0.0f, 0.5f});
    CHECK(read(wave(1, 1, 8000, 24, {0, 0, 0xC0})).samples == std::vector<float>{-0.5f});
    CHECK(read(wave(1, 1, 8000, 32, {0, 0, 0, 0x40})).samples == std::vector<float>{0.5f});
    CHECK(read(wave(3, 1, 8000, 32, {0, 0, 0x80, 0xBF})).samples == std::vector<float>{-1.0f});

    std::string error;
    CHECK_FALSE(readRecording({}, &error).has_value());
    CHECK_FALSE(readRecording(wave(2, 1, 8000, 4, {1, 2}), &error).has_value()); // ADPCM
    CHECK_FALSE(readRecording(wave(1, 0, 8000, 16, {1, 2}), &error).has_value());
    CHECK_FALSE(readRecording({'O', 'g', 'g', 'S', 0, 0, 0, 0}, &error).has_value());
    CHECK(error.find("Vorbis") != std::string::npos);
    std::vector<std::uint8_t> cut = wave(1, 1, 8000, 16, {1, 2, 3, 4});
    for (; !cut.empty(); cut.pop_back()) (void)readRecording(cut);
}

TEST_CASE("lipsync: the track of a recording is the golden one (#542)") {
    const fs::path directory = fs::temp_directory_path() / "mge_lipsync_test";
    fs::create_directories(directory);
    write(directory / "papa_osi.wav", voice());
    std::ofstream(directory / "strings.csv") << "key,en,es\npapa_osi,No idea,\"Papa, osi\"\n";

    for (const std::string name : {"text", "no_text"}) {
        const bool text = name == "text";
        std::vector<std::string> arguments = {(directory / "papa_osi.wav").string()};
        if (text)
            arguments.insert(arguments.end(),
                             {"--strings", (directory / "strings.csv").string(), "--language", "es"});
        REQUIRE(run(arguments) == 0);
        const std::optional<VisemeTrack> track =
            VisemeTrack::load((directory / "papa_osi.visemes.json").string());
        REQUIRE(track);

        // The visemes are always the same; their times can change a little with the compiler
        const fs::path golden = fs::path(MGE_CLI_GOLDEN_DIR) / ("lipsync_" + name + ".visemes.json");
        if (std::getenv("MGE_UPDATE_GOLDEN"))
            fs::copy_file(directory / "papa_osi.visemes.json", golden, fs::copy_options::overwrite_existing);
        const std::optional<VisemeTrack> expected = VisemeTrack::load(golden.string());
        REQUIRE_MESSAGE(expected, "regenerate with MGE_UPDATE_GOLDEN=1");
        INFO(json::write(track->toJson()));
        REQUIRE(track->keys.size() == expected->keys.size());
        for (std::size_t i = 0; i < track->keys.size(); ++i) {
            CHECK(track->keys[i].viseme == expected->keys[i].viseme);
            CHECK(std::abs(track->keys[i].time - expected->keys[i].time) < 0.021f);
            CHECK(std::abs(track->keys[i].weight - expected->keys[i].weight) < 0.05f);
        }
        CHECK(track->duration == doctest::Approx(expected->duration));
    }
    fs::remove_all(directory);
}

TEST_CASE("lipsync: arguments (#542)") {
    CHECK(run({}) == 1);
    CHECK(run({"--help"}) == 0);
    CHECK(run({"--louder", "a.wav"}) == 1);
    CHECK(run({"/no/such.wav"}) == 1);
    CHECK(run({"a.wav", "b.wav", "--text", "hello"}) == 1);
    CHECK(run({"a.wav", "--strings", "/no/such.csv"}) == 1);
}
