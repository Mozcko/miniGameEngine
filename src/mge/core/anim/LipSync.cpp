#include <mge/core/anim/LipSync.h>

#include <mge/core/AssetManager.h>
#include <mge/core/Assets.h>
#include <mge/core/Log.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace mge {

    namespace {
        constexpr std::array<const char*, kVisemeCount> kNames = {
            "sil", "PP", "FF", "TH", "DD", "kk", "CH", "SS", "nn", "RR", "aa", "E", "I", "O", "U"};
        constexpr std::array<float, kVisemeCount> kOpening = {
            0.0f, 0.0f, 0.06f, 0.18f, 0.2f, 0.25f, 0.2f, 0.12f, 0.22f, 0.25f, 1.0f, 0.55f, 0.3f, 0.6f, 0.3f};
        // Who wins where shapes overlap
        float dominance(Viseme viseme) {
            switch (viseme) {
            case Viseme::Pp: return 4.0f; // The lips have to touch
            case Viseme::Ff: return 3.0f;
            case Viseme::Ch: return 1.6f;
            case Viseme::Ou:
            case Viseme::Oh: return 1.4f; // Rounded lips start early
            case Viseme::Dd:
            case Viseme::Kk:
            case Viseme::Nn: return 0.7f; // The tongue does it
            case Viseme::Silence: return 0.6f;
            default: return 1.0f;
            }
        }
        // From 0 at -0.5 to 1 at 0.5
        float step(float x) {
            const float t = std::clamp(x + 0.5f, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        bool fail(std::string* error, const std::string& message) {
            if (error) *error = message;
            return false;
        }

        bool readOwn(const json::Value& value, VisemeTrack& track, std::string* error) {
            const json::Value& list = value["visemes"];
            if (!list.isArray()) return fail(error, "it needs a list of \"visemes\"");
            for (std::size_t i = 0; i < list.size(); ++i) {
                const std::string here = "/visemes/" + std::to_string(i) + ": ";
                const json::Value& item = list[i];
                if (!item.isArray() || item.size() < 2 || item.size() > 3 || !item[0].isNumber())
                    return fail(error,
                                here + "expected [seconds, \"viseme\"] or [seconds, \"viseme\", weight]");
                const std::optional<Viseme> viseme = findViseme(item[1].asString());
                if (!viseme) return fail(error, here + "unknown viseme \"" + item[1].asString() + "\"");
                track.keys.push_back({float(item[0].asNumber()), *viseme,
                                      std::clamp(float(item[2].asNumber(1.0)), 0.0f, 1.0f)});
            }
            track.duration = float(value["duration"].asNumber());
            return true;
        }

        // Its shapes are drawings: A closed, B teeth, C open, D wide open, E rounded, F puckered, G f, H l,
        // X rest
        bool readRhubarb(const json::Value& value, VisemeTrack& track, std::string* error) {
            const json::Value& cues = value["mouthCues"];
            for (std::size_t i = 0; i < cues.size(); ++i) {
                VisemeKey key;
                key.time = float(cues[i]["start"].asNumber());
                const std::string shape = cues[i].string("value");
                switch (shape.size() == 1 ? shape[0] : '?') {
                case 'A': key.viseme = Viseme::Pp; break;
                case 'B': key.viseme = Viseme::Ss; break;
                case 'C': key.viseme = Viseme::E; break;
                case 'D': key.viseme = Viseme::Aa; break;
                case 'E': key.viseme = Viseme::Oh; break;
                case 'F': key.viseme = Viseme::Ou; break;
                case 'G': key.viseme = Viseme::Ff; break;
                case 'H': key.viseme = Viseme::Nn; break;
                case 'X': break;
                default:
                    return fail(error,
                                "/mouthCues/" + std::to_string(i) + ": unknown shape \"" + shape + "\"");
                }
                track.keys.push_back(key);
                track.duration = std::max(track.duration, float(cues[i]["end"].asNumber()));
            }
            track.duration = std::max(track.duration, float(value["metadata"]["duration"].asNumber()));
            return true;
        }

        std::optional<Viseme> pollyViseme(const std::string& name) {
            struct Pair {
                const char* name;
                Viseme viseme;
            };
            static constexpr std::array<Pair, 18> kPolly = {{{"sil", Viseme::Silence},
                                                             {"p", Viseme::Pp},
                                                             {"f", Viseme::Ff},
                                                             {"T", Viseme::Th},
                                                             {"t", Viseme::Dd},
                                                             {"k", Viseme::Kk},
                                                             {"S", Viseme::Ch},
                                                             {"s", Viseme::Ss},
                                                             {"r", Viseme::Rr},
                                                             {"l", Viseme::Nn},
                                                             {"a", Viseme::Aa},
                                                             {"@", Viseme::E},
                                                             {"e", Viseme::E},
                                                             {"E", Viseme::E},
                                                             {"i", Viseme::Ih},
                                                             {"o", Viseme::Oh},
                                                             {"O", Viseme::Oh},
                                                             {"u", Viseme::Ou}}};
            for (const Pair& pair : kPolly)
                if (name == pair.name) return pair.viseme;
            return std::nullopt;
        }

        bool readPolly(std::string_view text, VisemeTrack& track, std::string* error) {
            int line = 0;
            while (!text.empty()) {
                const std::size_t end = std::min(text.find('\n'), text.size());
                const std::string_view row = text.substr(0, end);
                text.remove_prefix(std::min(end + 1, text.size()));
                ++line;
                if (row.find_first_not_of(" \t\r") == std::string_view::npos) continue;
                const json::ParseResult mark = json::parse(row);
                const std::string here = "line " + std::to_string(line) + ": ";
                if (!mark || !mark.value->isObject()) return fail(error, here + "not a speech mark");
                const float time = float((*mark.value)["time"].asNumber()) / 1000.0f;
                track.duration = std::max(track.duration, time);
                if (mark.value->string("type") != "viseme") continue; // Words, sentences
                const std::string name = mark.value->string("value");
                const std::optional<Viseme> viseme = pollyViseme(name);
                if (!viseme) return fail(error, here + "unknown viseme \"" + name + "\"");
                track.keys.push_back({time, *viseme, 1.0f});
            }
            return !track.keys.empty() || fail(error, "it has no visemes");
        }

        // --- Letters
        struct Sound {
            Viseme viseme = Viseme::Silence;
            float length = 0.0f; // Relative to a consonant
        };
        struct Spelling {
            const char* letters;
            Sound sounds[3] = {}; // Without length: none
        };
        constexpr float kVowel = 1.9f;

        // The longest that fits is taken
        const std::vector<Spelling>& spellings(bool spanish) {
            using V = Viseme;
            static const std::vector<Spelling> kCommon = {{"b", {{V::Pp, 1}}},
                                                          {"p", {{V::Pp, 1}}},
                                                          {"m", {{V::Pp, 1.1f}}},
                                                          {"f", {{V::Ff, 1}}},
                                                          {"t", {{V::Dd, 0.9f}}},
                                                          {"d", {{V::Dd, 0.9f}}},
                                                          {"k", {{V::Kk, 1}}},
                                                          {"c", {{V::Kk, 1}}},
                                                          {"g", {{V::Kk, 1}}},
                                                          {"q", {{V::Kk, 1}}},
                                                          {"ch", {{V::Ch, 1.2f}}},
                                                          {"s", {{V::Ss, 1}}},
                                                          {"x", {{V::Kk, 0.7f}, {V::Ss, 0.8f}}},
                                                          {"n", {{V::Nn, 0.9f}}},
                                                          {"l", {{V::Nn, 0.9f}}},
                                                          {"r", {{V::Rr, 0.9f}}},
                                                          {"a", {{V::Aa, kVowel}}},
                                                          {"e", {{V::E, kVowel}}},
                                                          {"i", {{V::Ih, kVowel}}},
                                                          {"o", {{V::Oh, kVowel}}},
                                                          {"u", {{V::Ou, kVowel}}},
                                                          {"á", {{V::Aa, 2.3f}}},
                                                          {"é", {{V::E, 2.3f}}},
                                                          {"í", {{V::Ih, 2.3f}}},
                                                          {"ó", {{V::Oh, 2.3f}}},
                                                          {"ú", {{V::Ou, 2.3f}}},
                                                          {"ü", {{V::Ou, 1}}},
                                                          {"ñ", {{V::Nn, 1.1f}}},
                                                          {"ç", {{V::Ss, 1}}},
                                                          {"w", {{V::Ou, 0.9f}}},
                                                          {"ce", {{V::Ss, 1}, {V::E, kVowel}}},
                                                          {"ci", {{V::Ss, 1}, {V::Ih, kVowel}}}};
            static const std::vector<Spelling> kEnglish = {
                {"you", {{V::Ih, 0.6f}, {V::Ou, 2}}},
                {"v", {{V::Ff, 1}}},
                {"z", {{V::Ss, 1}}},
                {"j", {{V::Ch, 1}}},
                {"h", {{V::E, 0.4f}}},
                {"y", {{V::Ih, 1}}},
                {"th", {{V::Th, 1}}},
                {"sh", {{V::Ch, 1.2f}}},
                {"ph", {{V::Ff, 1}}},
                {"wh", {{V::Ou, 0.9f}}},
                {"ck", {{V::Kk, 1}}},
                {"gh", {}},
                {"kn", {{V::Nn, 0.9f}}},
                {"wr", {{V::Rr, 0.9f}}},
                {"qu", {{V::Kk, 0.9f}, {V::Ou, 0.7f}}},
                {"ng", {{V::Nn, 0.7f}, {V::Kk, 0.6f}}},
                {"ee", {{V::Ih, 2.3f}}},
                {"ea", {{V::Ih, 2.2f}}},
                {"oo", {{V::Ou, 2.2f}}},
                {"ou", {{V::Aa, 1.3f}, {V::Ou, 1.1f}}},
                {"ow", {{V::Oh, 1.4f}, {V::Ou, 1}}},
                {"oa", {{V::Oh, 1.4f}, {V::Ou, 0.9f}}},
                {"ai", {{V::E, 1.4f}, {V::Ih, 1}}},
                {"ay", {{V::E, 1.4f}, {V::Ih, 1}}},
                {"ey", {{V::E, 1.4f}, {V::Ih, 1}}},
                {"igh", {{V::Aa, 1.5f}, {V::Ih, 1.1f}}},
                {"oi", {{V::Oh, 1.4f}, {V::Ih, 1}}},
                {"oy", {{V::Oh, 1.4f}, {V::Ih, 1}}},
                {"au", {{V::Oh, 2}}},
                {"aw", {{V::Oh, 2}}},
                {"tion", {{V::Ch, 1.1f}, {V::E, 0.8f}, {V::Nn, 0.9f}}}};
            static const std::vector<Spelling> kSpanish = {{"v", {{V::Pp, 1}}},
                                                           {"z", {{V::Ss, 1}}},
                                                           {"j", {{V::Kk, 1}}},
                                                           {"h", {}},
                                                           {"y", {{V::Ih, 0.9f}}},
                                                           {"ll", {{V::Ih, 0.9f}}},
                                                           {"rr", {{V::Rr, 1.4f}}},
                                                           {"qu", {{V::Kk, 1}}},
                                                           {"gue", {{V::Kk, 1}, {V::E, kVowel}}},
                                                           {"gui", {{V::Kk, 1}, {V::Ih, kVowel}}}};
            static const auto join = [](const std::vector<Spelling>& own) {
                std::vector<Spelling> all = own;
                all.insert(all.end(), kCommon.begin(), kCommon.end());
                std::stable_sort(all.begin(), all.end(), [](const Spelling& a, const Spelling& b) {
                    return std::string_view(a.letters).size() > std::string_view(b.letters).size();
                });
                return all;
            };
            static const std::vector<Spelling> kAllEnglish = join(kEnglish), kAllSpanish = join(kSpanish);
            return spanish ? kAllSpanish : kAllEnglish;
        }

        bool isVowel(char c) {
            return std::string_view("aeiou").find(c) != std::string_view::npos;
        }
        bool isLetter(char c) {
            return (c >= 'a' && c <= 'z') || (static_cast<unsigned char>(c) & 0x80) != 0 || c == '\'';
        }

        void spell(std::string word, bool spanish, std::vector<Sound>& out) {
            // The last e isn't said: came, line
            if (!spanish && word.size() > 3 && word.back() == 'e' && !isVowel(word[word.size() - 2]) &&
                std::any_of(word.begin(), word.end() - 1, isVowel))
                word.pop_back();
            for (std::string_view rest = word; !rest.empty();) {
                const std::vector<Spelling>& all = spellings(spanish);
                const auto found = std::find_if(all.begin(), all.end(), [&](const Spelling& s) {
                    return rest.substr(0, std::string_view(s.letters).size()) == s.letters;
                });
                if (found == all.end()) {
                    rest.remove_prefix(1);
                    continue;
                }
                rest.remove_prefix(std::string_view(found->letters).size());
                for (const Sound& sound : found->sounds) {
                    if (sound.length <= 0.0f) continue;
                    if (!out.empty() && out.back().viseme == sound.viseme) // Letters that come twice
                        out.back().length = std::max(out.back().length, sound.length);
                    else
                        out.push_back(sound);
                }
            }
        }
    } // namespace

    const char* visemeName(Viseme viseme) {
        const auto index = static_cast<std::size_t>(viseme);
        return index < kVisemeCount ? kNames[index] : "?";
    }

    std::optional<Viseme> findViseme(std::string_view name) {
        for (std::size_t i = 0; i < kVisemeCount; ++i)
            if (name == kNames[i]) return static_cast<Viseme>(i);
        return std::nullopt;
    }

    float visemeOpening(Viseme viseme) {
        const auto index = static_cast<std::size_t>(viseme);
        return index < kVisemeCount ? kOpening[index] : 0.0f;
    }

    VisemeWeights VisemeTrack::sample(float time, float smoothing) const {
        VisemeWeights out;
        const float wide = std::max(smoothing, 1e-4f);
        if (keys.empty() || time <= -wide || time >= duration + wide) {
            out[Viseme::Silence] = 1.0f;
            return out;
        }
        // Each one rises around its start and falls around its end
        const auto after = [&](float t) {
            return std::upper_bound(keys.begin(), keys.end(), t,
                                    [](float value, const VisemeKey& key) { return value < key.time; });
        };
        auto first = after(time - wide);
        if (first != keys.begin()) --first;
        const auto last = after(time + wide);
        float sum = 0.0f;
        const auto add = [&](Viseme viseme, float amount, float weight) {
            amount *= dominance(viseme);
            sum += amount;
            out[viseme] += amount * weight;
            out[Viseme::Silence] += amount * (1.0f - weight);
        };
        const float begin = keys.front().time;
        add(Viseme::Silence, 1.0f - step((time - begin) / wide), 1.0f);
        for (auto key = first; key != last; ++key) {
            const float end = key + 1 == keys.end() ? std::max(duration, key->time) : (key + 1)->time;
            const float amount = step((time - key->time) / wide) - step((time - end) / wide);
            if (amount > 0.0f) add(key->viseme, amount, key->weight);
        }
        add(Viseme::Silence, step((time - std::max(duration, keys.back().time)) / wide), 1.0f);
        if (sum <= 1e-6f) {
            out = {};
            out[Viseme::Silence] = 1.0f;
            return out;
        }
        for (float& amount : out.amount) amount /= sum;
        return out;
    }

    json::Value VisemeTrack::toJson() const {
        const auto rounded = [](float value) { return std::round(double(value) * 1000.0) / 1000.0; };
        json::Value::Array list;
        for (const VisemeKey& key : keys) {
            json::Value::Array item{rounded(key.time), visemeName(key.viseme)};
            if (key.weight != 1.0f) item.push_back(rounded(key.weight));
            list.push_back(std::move(item));
        }
        return json::Value::Object{
            {"format", "mge-visemes"}, {"duration", rounded(duration)}, {"visemes", std::move(list)}};
    }

    std::optional<VisemeTrack> VisemeTrack::parse(std::string_view text, std::string* error) {
        VisemeTrack track;
        const json::ParseResult parsed = json::parse(text);
        bool ok = false;
        if (parsed && parsed.value->string("format") == "mge-visemes")
            ok = readOwn(*parsed.value, track, error);
        else if (parsed && (*parsed.value)["mouthCues"].isArray())
            ok = readRhubarb(*parsed.value, track, error);
        else if (text.find("\"viseme\"") != std::string_view::npos)
            ok = readPolly(text, track, error);
        else
            fail(error, parsed ? "not a track of visemes (\"format\": \"mge-visemes\")" : parsed.error);
        if (!ok) return std::nullopt;
        for (const VisemeKey& key : track.keys)
            if (!std::isfinite(key.time) || key.time < 0.0f) {
                fail(error, "a viseme before the start");
                return std::nullopt;
            }
        if (!std::isfinite(track.duration)) track.duration = 0.0f;
        std::stable_sort(track.keys.begin(), track.keys.end(),
                         [](const VisemeKey& a, const VisemeKey& b) { return a.time < b.time; });
        if (!track.keys.empty()) track.duration = std::max(track.duration, track.keys.back().time);
        return track;
    }

    std::optional<VisemeTrack> VisemeTrack::load(const std::string& path) {
        const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        if (!bytes) {
            MGE_LOG_ERROR("LipSync", "Can't read ", path);
            return std::nullopt;
        }
        std::string error;
        std::optional<VisemeTrack> track =
            parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()}, &error);
        if (!track) MGE_LOG_ERROR("LipSync", path, ": ", error);
        return track;
    }

    void registerVisemeLoader(AssetManager& assets) {
        AssetLoader<VisemeTrack> loader;
        loader.read = [](const std::filesystem::path& path) { return VisemeTrack::load(path.string()); };
        assets.registerLoader(std::move(loader));
    }

    VisemeTrack visemesFromText(std::string_view text, float seconds, std::string_view language) {
        const bool spanish = language.substr(0, 2) == "es";
        constexpr float kConsonant = 0.062f; // Seconds
        std::vector<Sound> sounds;
        std::string word;
        const auto say = [&] {
            // Another word may start as the last one ended
            std::vector<Sound> said;
            spell(std::move(word), spanish, said);
            sounds.insert(sounds.end(), said.begin(), said.end());
            word.clear();
        };
        const auto rest = [&](float length) {
            say();
            if (sounds.empty()) return; // Not before the first word
            if (sounds.back().viseme == Viseme::Silence)
                sounds.back().length = std::max(sounds.back().length, length);
            else
                sounds.push_back({Viseme::Silence, length});
        };
        for (std::size_t i = 0; i < text.size(); ++i) {
            char c = text[i];
            if (c == '{') { // A tag
                const std::size_t end = text.find('}', i);
                if (end != std::string_view::npos) i = end;
                continue;
            }
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            // Capitals of Latin-1: the second byte
            if (!word.empty() && static_cast<unsigned char>(word.back()) == 0xC3 &&
                static_cast<unsigned char>(c) >= 0x80 && static_cast<unsigned char>(c) < 0x9F)
                c = static_cast<char>(static_cast<unsigned char>(c) + 0x20);
            if (isLetter(c)) {
                if (c != '\'') word += c;
            } else if (c >= '0' && c <= '9') { // Two syllables that nobody can read
                say();
                sounds.insert(sounds.end(), {{Viseme::Dd, 1.0f}, {Viseme::E, kVowel}, {Viseme::Nn, 1.0f}});
            } else if (c == ',' || c == ';' || c == ':' || c == '-') {
                rest(3.0f);
            } else if (c == '.' || c == '!' || c == '?') {
                rest(6.0f);
            } else {
                say();
            }
        }
        say();
        if (!sounds.empty() && sounds.back().viseme == Viseme::Silence) sounds.pop_back();

        VisemeTrack track;
        float total = 0.0f;
        for (const Sound& sound : sounds) total += sound.length;
        if (total <= 0.0f) {
            track.duration = std::max(seconds, 0.0f);
            return track;
        }
        const float unit = seconds > 0.0f ? seconds / total : kConsonant;
        float time = 0.0f;
        for (const Sound& sound : sounds) {
            if (track.keys.empty() || track.keys.back().viseme != sound.viseme)
                track.keys.push_back({time, sound.viseme, 1.0f});
            time += sound.length * unit;
        }
        track.duration = time;
        return track;
    }

    void VisemeSet::set(const std::string& target, std::initializer_list<std::pair<Viseme, float>> amounts) {
        auto shape = std::find_if(shapes.begin(), shapes.end(),
                                  [&](const Shape& other) { return other.target == target; });
        if (shape == shapes.end()) shape = shapes.insert(shapes.end(), Shape{target, {}});
        for (const auto& [viseme, amount] : amounts)
            if (viseme < Viseme::Count) shape->amount[static_cast<std::size_t>(viseme)] = amount;
    }

    VisemeSet VisemeSet::oculus(const std::string& prefix) {
        VisemeSet out;
        for (std::size_t i = 1; i < kVisemeCount; ++i)
            out.set(prefix + kNames[i], {{static_cast<Viseme>(i), 1.0f}});
        return out;
    }

    VisemeSet VisemeSet::arkit() {
        using V = Viseme;
        VisemeSet out;
        VisemeSet::Shape jawOpen{"jawOpen", {}};
        for (std::size_t i = 0; i < kVisemeCount; ++i) jawOpen.amount[i] = 0.7f * kOpening[i];
        out.shapes.push_back(jawOpen);
        out.set("mouthClose", {{V::Pp, 0.04f}});
        out.set("mouthPressLeft", {{V::Pp, 0.4f}});
        out.set("mouthPressRight", {{V::Pp, 0.4f}});
        out.set("mouthRollLower", {{V::Ff, 0.6f}, {V::Pp, 0.2f}});
        out.set("mouthUpperUpLeft", {{V::Ff, 0.25f}, {V::Ss, 0.2f}, {V::E, 0.2f}});
        out.set("mouthUpperUpRight", {{V::Ff, 0.25f}, {V::Ss, 0.2f}, {V::E, 0.2f}});
        out.set("mouthFunnel", {{V::Ch, 0.55f}, {V::Oh, 0.5f}, {V::Rr, 0.35f}, {V::Ou, 0.3f}});
        out.set("mouthPucker", {{V::Ou, 0.75f}, {V::Oh, 0.25f}, {V::Ch, 0.2f}});
        out.set("mouthStretchLeft", {{V::E, 0.3f}, {V::Ih, 0.4f}, {V::Ss, 0.35f}});
        out.set("mouthStretchRight", {{V::E, 0.3f}, {V::Ih, 0.4f}, {V::Ss, 0.35f}});
        out.set("tongueOut", {{V::Th, 0.25f}});
        return out;
    }

    VisemeSet VisemeSet::jawJoint(const std::string& joint, float degrees, const glm::vec3& axis) {
        VisemeSet out;
        out.jaw = joint;
        out.jawDegrees = degrees;
        out.jawAxis = axis;
        return out;
    }

    VisemeSet VisemeSet::forTargets(const std::vector<std::string>& targets) {
        const auto has = [&](const std::string& name) {
            return std::find(targets.begin(), targets.end(), name) != targets.end();
        };
        for (const char* prefix : {"viseme_", ""})
            if (has(std::string(prefix) + "aa") && has(std::string(prefix) + "PP")) return oculus(prefix);
        return has("jawOpen") && has("mouthFunnel") ? arkit() : VisemeSet();
    }

    void applyVisemes(const VisemeSet& set, const VisemeWeights& weights, float strength,
                      AnimationOverlay& overlay) {
        const float speaking = std::clamp(1.0f - weights[Viseme::Silence], 0.0f, 1.0f);
        const auto sum = [&](const std::array<float, kVisemeCount>& amounts) {
            float value = 0.0f;
            for (std::size_t i = 1; i < kVisemeCount; ++i) value += weights.amount[i] * amounts[i];
            // As it is while it speaks: the weight below takes care of the rest
            return speaking > 1e-4f ? value / speaking * strength : 0.0f;
        };
        for (const VisemeSet::Shape& shape : set.shapes) {
            // Those of the last frame are written over, without another copy of the name
            const auto there =
                std::find_if(overlay.morphs.begin(), overlay.morphs.end(), [&](const MorphPlay& play) {
                    return play.source == OverlaySource::Face && play.target == shape.target;
                });
            if (there != overlay.morphs.end()) {
                there->value = sum(shape.amount);
                there->weight = speaking;
            } else {
                overlay.set({shape.target, sum(shape.amount), speaking, OverlaySource::Face});
            }
        }
        if (!set.jaw.empty())
            overlay.turn(
                {set.jaw,
                 glm::angleAxis(glm::radians(set.jawDegrees * sum(kOpening)), glm::normalize(set.jawAxis)),
                 speaking, OverlaySource::Face});
    }

    void LipSync::speak(Handle<VisemeTrack> track, float offset) {
        speak(std::shared_ptr<const VisemeTrack>(), offset);
        m_loading = std::move(track);
    }

    void LipSync::speak(std::shared_ptr<const VisemeTrack> track, float offset) {
        m_track = std::move(track);
        m_loading = {};
        m_time = offset;
        m_follows = false;
    }

    void LipSync::speak(VisemeTrack track, float offset) {
        speak(std::make_shared<const VisemeTrack>(std::move(track)), offset);
    }

    void LipSync::follow(float seconds) {
        m_time = seconds;
        m_follows = true;
    }

    void LipSync::stop() {
        m_track.reset();
        m_loading = {};
        m_time = 0.0f;
        m_follows = false;
    }

    void LipSync::update(float dt) {
        if (m_loading) { // Only just loaded: it catches up
            m_track = std::make_shared<const VisemeTrack>(*m_loading);
            m_loading = {};
        }
        if (m_track) {
            if (!m_follows) m_time += dt;
            m_weights = m_track->sample(m_time, smoothing);
            if (m_time > m_track->duration + smoothing && !m_follows) stop();
            m_open = 0.0f;
            return;
        }
        // Opens faster than it closes. Loud is open, and quiet, nearly closed
        const float level = std::sqrt(std::clamp(m_level * 2.5f, 0.0f, 1.0f));
        m_open += (level - m_open) * (1.0f - std::exp(-dt / (level > m_open ? 0.03f : 0.08f)));
        m_weights = {};
        m_weights[Viseme::Aa] = m_open;
        m_weights[Viseme::Silence] = 1.0f - m_open;
    }

    void updateLipSync(Registry& registry, float dt) {
        registry.each<LipSync>([&](Entity entity, LipSync& lips) {
            lips.update(dt);
            AnimationOverlay* overlay = registry.tryGet<AnimationOverlay>(entity);
            if (!overlay) overlay = &registry.add<AnimationOverlay>(entity);
            applyVisemes(lips.shapes, lips.weights(), lips.strength, *overlay);
        });
    }

    void addLipSyncSystem(World& world) {
        world.addSystem(SystemPhase::Update, "lipsync",
                        [](World& w, float dt) { updateLipSync(w.registry(), dt); });
    }

} // namespace mge
