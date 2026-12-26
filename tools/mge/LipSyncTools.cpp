#include "LipSyncTools.h"

#include <mge/core/Json.h>
#include <mge/core/Localization.h>
#include <mge/synth/SpeechAnalysis.h>

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <utility>

// From the vendored stb_vorbis (third_party/stb_vorbis/stb_vorbis_impl.c), compiled in its own C unit
extern "C" int mgeDecodeVorbisMemory(const unsigned char* mem, int len, int* channels, int* sampleRate,
                                     short** output);

namespace mge::cli {

    namespace {
        void printHelp() {
            std::cout << "Usage: mge lipsync <voice.ogg|voice.wav>... [options]\n\n"
                         "Writes what a mouth does during each recording, <name>.visemes.json, for\n"
                         "lips.speak(assets.load<VisemeTrack>(\"vo/<name>.visemes.json\")). It works without a\n"
                         "text; with what is said it is more exact.\n\n"
                         "Options:\n"
                         "  --text <words>            What is said\n"
                         "  --text-file <file>        The same, from a UTF-8 file\n"
                         "  --strings <table.csv>     Of many: the text whose key is the name of the recording\n"
                         "  --language <en|es>        How the text is read, and the column of the table\n"
                         "                            (default: en)\n"
                         "  -o, --output <file>       For a single one. Default: next to the recording\n";
        }

        bool fail(std::string* error, const char* message) {
            if (error) *error = message;
            return false;
        }

        std::uint32_t little(const std::uint8_t* bytes, std::size_t count) {
            std::uint32_t value = 0;
            for (std::size_t i = 0; i < count; ++i) value |= std::uint32_t(bytes[i]) << (8 * i);
            return value;
        }

        bool readWave(const std::vector<std::uint8_t>& bytes, Recording& out, std::string* error) {
            std::uint32_t format = 0, bits = 0;
            for (std::size_t at = 12; at + 8 <= bytes.size();) {
                const std::uint8_t* chunk = bytes.data() + at;
                const std::size_t left = bytes.size() - at - 8;
                const std::size_t size = std::min<std::size_t>(little(chunk + 4, 4), left); // Cut short: what is there
                const std::uint8_t* data = chunk + 8;
                if (std::memcmp(chunk, "fmt ", 4) == 0 && size >= 16) {
                    format = little(data, 2);
                    out.channels = int(little(data + 2, 2));
                    out.sampleRate = int(little(data + 4, 4) & 0x7FFFFFFFu);
                    bits = little(data + 14, 2);
                    if (format == 0xFFFE && size >= 26) format = little(data + 24, 2); // Extensible
                } else if (std::memcmp(chunk, "data", 4) == 0) {
                    const bool whole = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
                    if (!whole && !(format == 3 && bits == 32))
                        return fail(error, "a WAV of a kind that isn't supported: PCM or 32-bit float");
                    const std::size_t width = bits / 8;
                    out.samples.reserve(size / width);
                    for (std::size_t i = 0; i + width <= size; i += width) {
                        const std::uint32_t raw = little(data + i, width);
                        float value = 0.0f;
                        if (format == 3) {
                            std::memcpy(&value, &raw, sizeof value);
                            if (!std::isfinite(value)) value = 0.0f;
                        } else if (bits == 8) { // The only one without a sign
                            value = (float(raw) - 128.0f) / 128.0f;
                        } else {
                            const std::uint32_t top = raw << (32 - bits);
                            const double full = top & 0x80000000u ? double(top) - 4294967296.0 : double(top);
                            value = float(full / 2147483648.0);
                        }
                        out.samples.push_back(value);
                    }
                    return true;
                }
                at += 8 + size + (size & 1);
            }
            return fail(error, "a WAV without sound");
        }

        bool readOgg(const std::vector<std::uint8_t>& bytes, Recording& out, std::string* error) {
            if (bytes.size() > std::size_t(std::numeric_limits<int>::max())) return fail(error, "too long");
            short* pcm = nullptr;
            const int frames = mgeDecodeVorbisMemory(bytes.data(), int(bytes.size()), &out.channels,
                                                     &out.sampleRate, &pcm);
            const bool ok = frames > 0 && pcm && out.channels > 0;
            if (ok) {
                out.samples.resize(std::size_t(frames) * std::size_t(out.channels));
                for (std::size_t i = 0; i < out.samples.size(); ++i) out.samples[i] = float(pcm[i]) / 32768.0f;
            }
            std::free(pcm); // stb_vorbis allocates with malloc
            return ok || fail(error, "not an Ogg Vorbis file that can be read (Opus isn't Vorbis)");
        }

        std::optional<std::vector<std::uint8_t>> readBytes(const std::filesystem::path& path) {
            std::ifstream file(path, std::ios::binary);
            if (!file) return std::nullopt;
            return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file), {});
        }
    } // namespace

    std::optional<Recording> readRecording(const std::vector<std::uint8_t>& bytes, std::string* error) {
        Recording out;
        const auto is = [&](std::size_t at, const char* letters) {
            return bytes.size() >= at + 4 && std::memcmp(bytes.data() + at, letters, 4) == 0;
        };
        bool ok = false;
        if (is(0, "RIFF") && is(8, "WAVE"))
            ok = readWave(bytes, out, error);
        else if (is(0, "OggS"))
            ok = readOgg(bytes, out, error);
        else
            fail(error, "neither WAV nor Ogg Vorbis");
        if (ok && (out.channels <= 0 || out.channels > 64 || out.sampleRate < 1000 || out.sampleRate > 768000))
            ok = fail(error, "its channels or its sample rate make no sense");
        if (!ok) return std::nullopt;
        return out;
    }

    int cmdLipSync(int argc, char* argv[]) {
        std::vector<std::filesystem::path> inputs;
        std::filesystem::path output;
        std::string text, language = "en";
        std::optional<std::filesystem::path> table;
        for (int i = 0; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                printHelp();
                return 0;
            }
            if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
                output = argv[++i];
            } else if (arg == "--text" && i + 1 < argc) {
                text = argv[++i];
            } else if (arg == "--text-file" && i + 1 < argc) {
                const std::optional<std::vector<std::uint8_t>> bytes = readBytes(argv[++i]);
                if (!bytes) {
                    std::cerr << "Error: can't read " << argv[i] << "\n";
                    return 1;
                }
                text.assign(bytes->begin(), bytes->end());
            } else if (arg == "--strings" && i + 1 < argc) {
                table = argv[++i];
            } else if (arg == "--language" && i + 1 < argc) {
                language = argv[++i];
            } else if (!arg.empty() && arg[0] == '-') {
                std::cerr << "Error: unknown option '" << arg << "'.\n";
                return 1;
            } else {
                inputs.emplace_back(std::string(arg));
            }
        }
        if (inputs.empty()) {
            printHelp();
            return 1;
        }
        if (inputs.size() > 1 && (!output.empty() || !text.empty())) {
            std::cerr << "Error: --output, --text and --text-file are for a single recording. For many: "
                         "--strings.\n";
            return 1;
        }
        Localization strings;
        if (table) {
            const std::optional<std::vector<std::uint8_t>> bytes = readBytes(*table);
            std::string error = "can't read it";
            if (!bytes ||
                !strings.loadCsv({reinterpret_cast<const char*>(bytes->data()), bytes->size()}, &error)) {
                std::cerr << "Error: " << table->string() << ": " << error << "\n";
                return 1;
            }
            strings.setLanguage(language);
        }

        int failed = 0;
        for (const std::filesystem::path& input : inputs) {
            std::string error = "can't read it";
            const std::optional<std::vector<std::uint8_t>> bytes = readBytes(input);
            const std::optional<Recording> voice =
                bytes ? readRecording(*bytes, &error) : std::optional<Recording>();
            if (!voice) {
                std::cerr << "Error: " << input.string() << ": " << error << "\n";
                ++failed;
                continue;
            }
            std::string said = text;
            const std::string name = input.stem().string();
            if (table && strings.has(name)) said = strings.tr(name);
            const VisemeTrack track =
                analyseSpeech(voice->samples, voice->channels, voice->sampleRate, {said, language});
            const std::filesystem::path file =
                output.empty() ? input.parent_path() / (name + ".visemes.json") : output;
            std::ofstream out(file, std::ios::binary);
            out << json::write(track.toJson()) << "\n";
            out.close();
            if (!out) {
                std::cerr << "Error: can't write " << file.string() << "\n";
                ++failed;
                continue;
            }
            std::cout << file.string() << ": " << track.keys.size() << " visemes in "
                      << std::round(double(track.duration) * 100.0) / 100.0 << " s"
                      << (said.empty() ? ", without a text" : "") << "\n";
        }
        return failed == 0 ? 0 : 1;
    }

} // namespace mge::cli
