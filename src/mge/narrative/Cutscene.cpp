#include <mge/narrative/Cutscene.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>
#include <mge/narrative/NarrativeReader.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <initializer_list>
#include <set>
#include <utility>

namespace mge::narrative {

    using narrative_detail::Reader;

    namespace {
        enum class MemberKind {
            Number,
            NotNegative,
            Text,
            Vec3,
            Bool,
            Ease,
            Shot,
            Qte,
            Arguments
        };
        struct Member {
            const char* name;
            MemberKind kind;
            bool required = false;
        };

        // Every kind of track: what the reader accepts and the schema says
        struct TrackKind {
            const char* type;
            const char* list; // The name of its list
            std::vector<Member> members;
            std::vector<Member> items; // They all have "time" as well
        };

        const std::vector<TrackKind>& trackKinds() {
            using K = MemberKind;
            static const std::vector<TrackKind> kKinds = {
                {"camera",
                 "keys",
                 {},
                 {{"shot", K::Shot, true}, {"blend", K::NotNegative}, {"ease", K::Ease}}},
                {"focus",
                 "keys",
                 {},
                 {{"on", K::Text},
                  {"distance", K::NotNegative},
                  {"region", K::NotNegative},
                  {"falloff", K::NotNegative},
                  {"blur", K::NotNegative},
                  {"in", K::NotNegative},
                  {"ease", K::Ease}}},
                {"shake", "cues", {}, {{"strength", K::NotNegative}, {"seconds", K::NotNegative}}},
                {"animation",
                 "clips",
                 {{"actor", K::Text, true}},
                 {{"clip", K::Text, true},
                  {"duration", K::NotNegative},
                  {"in", K::NotNegative},
                  {"out", K::NotNegative},
                  {"speed", K::Number},
                  {"offset", K::Number},
                  {"weight", K::NotNegative},
                  {"loop", K::Bool},
                  {"joint", K::Text}}},
                {"transform",
                 "keys",
                 {{"actor", K::Text, true}},
                 {{"position", K::Vec3}, {"rotation", K::Vec3}, {"scale", K::Vec3}, {"ease", K::Ease}}},
                {"morph",
                 "keys",
                 {{"actor", K::Text, true}, {"target", K::Text, true}},
                 {{"value", K::Number, true}, {"ease", K::Ease}}},
                {"value", "keys", {{"name", K::Text, true}}, {{"value", K::Number, true}, {"ease", K::Ease}}},
                {"sound", "cues", {}, {{"id", K::Text, true}}},
                {"line",
                 "cues",
                 {},
                 {{"speaker", K::Text},
                  {"text", K::Text},
                  {"id", K::Text},
                  {"voice", K::Text},
                  {"duration", K::NotNegative}}},
                {"dialogue", "cues", {}, {{"node", K::Text, true}, {"hold", K::Bool}}},
                {"qte",
                 "cues",
                 {},
                 {{"qte", K::Qte, true}, {"speed", K::NotNegative}, {"success", K::Text}, {"fail", K::Text}}},
                {"visemes",
                 "cues",
                 {{"actor", K::Text, true}},
                 {{"file", K::Text}, {"text", K::Text}, {"duration", K::NotNegative}}},
                {"emotion",
                 "keys",
                 {{"actor", K::Text, true}},
                 {{"emotion", K::Text}, {"intensity", K::NotNegative}, {"in", K::NotNegative}}},
                {"gesture",
                 "cues",
                 {{"actor", K::Text, true}},
                 {{"name", K::Text, true}, {"weight", K::NotNegative}}},
                {"look",
                 "keys",
                 {{"actor", K::Text, true}},
                 {{"target", K::Text},
                  {"position", K::Vec3},
                  {"weight", K::NotNegative},
                  {"in", K::NotNegative}}},
                {"stage",
                 "keys",
                 {{"actor", K::Text, true}},
                 {{"do", K::Text, true},
                  {"to", K::Text},
                  {"position", K::Vec3},
                  {"facing", K::Number},
                  {"gait", K::Text},
                  {"seconds", K::NotNegative},
                  {"distance", K::NotNegative}}},
                {"event", "cues", {}, {{"name", K::Text, true}, {"args", K::Arguments}}},
            };
            return kKinds;
        }

        void checkMember(Reader& r, const json::Value& value, const Member& member, const std::string& path) {
            if (value.isNull()) {
                if (member.required) r.error(path, std::string("it needs a \"") + member.name + "\"");
                return;
            }
            const std::string here = path + "/" + member.name;
            switch (member.kind) {
            case MemberKind::Number:
            case MemberKind::NotNegative:
                if (!value.isNumber() || !std::isfinite(float(value.asNumber())))
                    r.error(here, "expected a number");
                else if (member.kind == MemberKind::NotNegative && value.asNumber() < 0.0)
                    r.error(here, "it can't be negative");
                break;
            case MemberKind::Text:
                if (!value.isString())
                    r.error(here, "expected a text");
                else if (member.required && value.asString().empty())
                    r.error(here, "it can't be empty");
                break;
            case MemberKind::Vec3: r.vec3(value, here, glm::vec3(0.0f)); break;
            case MemberKind::Bool:
                if (!value.isBool()) r.error(here, "expected true or false");
                break;
            case MemberKind::Ease:
                if (!value.isString()) r.error(here, "expected the name of a curve");
                break;                    // Which one: when it's read
            case MemberKind::Shot: break; // Also
            case MemberKind::Qte: break;
            case MemberKind::Arguments:
                if (!value.isArray()) r.error(here, "expected a list");
                break;
            }
        }

        // Its members, and none that nobody knows
        void checkObject(Reader& r, const json::Value& value, const std::vector<Member>& members,
                         std::initializer_list<const char*> others, const std::string& path) {
            for (const Member& member : members) checkMember(r, value[member.name], member, path);
            for (const auto& [name, unused] : value.asObject()) {
                (void)unused;
                const auto is = [&n = name](const char* known) { return n == known; };
                const auto isMember = [&n = name](const Member& known) { return n == known.name; };
                if (std::none_of(others.begin(), others.end(), is) &&
                    std::none_of(members.begin(), members.end(), isMember))
                    r.error(path + "/" + name, "unknown member");
            }
        }

        float readingSeconds(const std::string& text) {
            // As ui::Subtitles: 17 characters per second, and time enough to notice it
            const auto characters = std::count_if(text.begin(), text.end(), [](char c) {
                return (static_cast<unsigned char>(c) & 0xC0) != 0x80;
            });
            return std::max(1.2f, float(characters) / 17.0f);
        }

        std::string argument(const json::Value& value) {
            return value.isString() ? value.asString() : json::write(value);
        }

        class SectionReader {
        public:
            SectionReader(Reader& r, Cutscene& cutscene, std::string name, const CutsceneFileReader& readFile)
                : m_r(r), m_cutscene(cutscene), m_name(std::move(name)), m_readFile(readFile) {}

            CutsceneSection read(const json::Value& value, const std::string& path) {
                if (value.contains("duration"))
                    checkMember(m_r, value["duration"], {"duration", MemberKind::NotNegative}, path);
                if (value.contains("next")) checkMember(m_r, value["next"], {"next", MemberKind::Text}, path);
                m_section.next = value.string("next");
                const json::Value& tracks = value["tracks"];
                if (!tracks.isArray()) m_r.error(path + "/tracks", "expected a list of tracks");
                for (std::size_t i = 0; i < tracks.size(); ++i)
                    track(tracks[i], path + "/tracks/" + std::to_string(i));
                const auto byTime = [](const auto& a, const auto& b) { return a.time < b.time; };
                std::stable_sort(m_section.camera.begin(), m_section.camera.end(), byTime);
                std::stable_sort(m_section.focus.begin(), m_section.focus.end(), byTime);
                std::stable_sort(m_section.cues.begin(), m_section.cues.end(), byTime);
                for (std::size_t i = 0; i < tracks.size(); ++i)
                    for (const CutsceneSection::StagingTrack& track : m_section.stagings)
                        if (tracks[i].string("type") == "transform" &&
                            tracks[i].string("actor") == track.actor)
                            m_r.error(path + "/tracks/" + std::to_string(i),
                                      "\"" + track.actor + "\" is already moved by a \"stage\" track");
                speakLines();
                m_section.duration =
                    value["duration"].isNumber() ? float(value["duration"].asNumber()) : m_end;
                return std::move(m_section);
            }

        private:
            void until(float time) { m_end = std::max(m_end, time); }

            void track(const json::Value& value, const std::string& path) {
                if (!value.isObject()) {
                    m_r.error(path, "expected an object");
                    return;
                }
                const std::string type = value.string("type");
                const auto kind = std::find_if(trackKinds().begin(), trackKinds().end(),
                                               [&](const TrackKind& known) { return type == known.type; });
                if (kind == trackKinds().end()) {
                    m_r.error(path + "/type", "unknown track \"" + type + "\"");
                    return;
                }
                checkObject(m_r, value, kind->members, {"type", kind->list}, path);
                const json::Value& list = value[kind->list];
                if (!list.isArray()) {
                    m_r.error(path + "/" + kind->list, "expected a list");
                    return;
                }
                std::vector<const json::Value*> items; // By time
                for (std::size_t i = 0; i < list.size(); ++i) {
                    const std::string here = path + "/" + kind->list + "/" + std::to_string(i);
                    if (!list[i].isObject()) {
                        m_r.error(here, "expected an object");
                        continue;
                    }
                    checkMember(m_r, list[i]["time"], {"time", MemberKind::NotNegative, true}, here);
                    checkObject(m_r, list[i], kind->items, {"time"}, here);
                    m_r.ease(list[i], here, ease::Ease::Linear);
                    if (type == "camera") cameraKey(list[i], here);
                    if (type == "qte") qte(list[i], here);
                    items.push_back(&list[i]);
                    until(float(list[i]["time"].asNumber()));
                }
                std::stable_sort(items.begin(), items.end(), [](const json::Value* a, const json::Value* b) {
                    return (*a)["time"].asNumber() < (*b)["time"].asNumber();
                });
                if (type == "animation")
                    animation(value, items);
                else if (type == "transform")
                    transform(value, items);
                else if (type == "morph")
                    m_section.morphs.push_back({value.string("actor"), value.string("target"), curve(items)});
                else if (type == "value")
                    m_section.values[value.string("name")] = curve(items);
                else if (type == "visemes")
                    visemes(value, items, path);
                else if (type == "emotion")
                    emotion(value, items, path);
                else if (type == "gesture")
                    gesture(value, items);
                else if (type == "look")
                    look(value, items, path);
                else if (type == "stage")
                    staging(value, items, path);
                else if (type == "focus")
                    focus(items, path);
                else if (type == "shake")
                    for (const json::Value* item : items) shake(*item);
                else if (type != "camera" && type != "qte")
                    for (const json::Value* item : items) cue(type, *item);
            }

            static float time(const json::Value& item) { return float(item["time"].asNumber()); }
            static float number(const json::Value& item, const char* key, float fallback) {
                return float(item[key].asNumber(fallback));
            }
            static ease::Ease curveOf(const json::Value& item, ease::Ease fallback) {
                Reader silent;
                return silent.ease(item, {}, fallback);
            }

            void cameraKey(const json::Value& item, const std::string& path) {
                CutsceneCameraKey key;
                key.time = time(item);
                key.blend = number(item, "blend", key.blend);
                key.ease = curveOf(item, key.ease);
                const json::Value& shot = item["shot"];
                if (shot.isObject()) { // Written here: a name that no other has
                    key.shot = m_name + "#" + std::to_string(m_section.camera.size());
                    m_cutscene.shots.shots[key.shot] =
                        narrative_detail::readShot(m_r, shot, path + "/shot", m_cutscene.shots);
                } else {
                    key.shot = shot.asString();
                    if (!shot.isNull() && key.shot != "speaker" && !m_cutscene.shots.shots.count(key.shot))
                        m_r.error(path + "/shot", "unknown shot \"" + key.shot + "\"");
                }
                until(key.time + key.blend);
                m_section.camera.push_back(std::move(key));
            }

            void qte(const json::Value& item, const std::string& path) {
                CutsceneCue cue;
                cue.type = CutsceneCue::Type::Qte;
                cue.time = time(item);
                cue.rate = number(item, "speed", cue.rate);
                cue.success = item.string("success");
                cue.fail = item.string("fail");
                const json::Value& which = item["qte"];
                if (which.isObject()) { // Written here
                    cue.id = m_name + "#" + std::to_string(m_cutscene.qtes.size());
                    m_cutscene.qtes[cue.id] = narrative_detail::readQte(m_r, which, path + "/qte");
                } else {
                    cue.id = which.asString();
                    if (!which.isNull() && !m_cutscene.qtes.count(cue.id))
                        m_r.error(path + "/qte", "unknown qte \"" + cue.id + "\"");
                }
                m_section.cues.push_back(std::move(cue));
            }

            void animation(const json::Value& value, const std::vector<const json::Value*>& items) {
                CutsceneSection::AnimationTrack track;
                track.actor = value.string("actor");
                for (const json::Value* item : items) {
                    CutsceneClip clip;
                    clip.time = time(*item);
                    clip.clip = item->string("clip");
                    clip.duration = number(*item, "duration", clip.duration);
                    clip.fadeIn = number(*item, "in", clip.fadeIn);
                    clip.fadeOut = number(*item, "out", clip.fadeOut);
                    clip.speed = number(*item, "speed", clip.speed);
                    clip.offset = number(*item, "offset", clip.offset);
                    clip.weight = number(*item, "weight", clip.weight);
                    clip.loop = (*item)["loop"].asBool(clip.loop);
                    clip.joint = item->string("joint");
                    until(clip.time + clip.duration);
                    track.clips.push_back(std::move(clip));
                }
                m_section.animations.push_back(std::move(track));
            }

            void transform(const json::Value& value, const std::vector<const json::Value*>& items) {
                CutsceneSection::TransformTrack track;
                track.actor = value.string("actor");
                Reader silent;
                for (const json::Value* item : items) {
                    CutsceneTransformKey key;
                    key.time = time(*item);
                    key.ease = curveOf(*item, key.ease);
                    if (item->contains("position"))
                        key.position = silent.vec3((*item)["position"], {}, glm::vec3(0.0f));
                    if (item->contains("rotation")) {
                        const glm::vec3 degrees = silent.vec3((*item)["rotation"], {}, glm::vec3(0.0f));
                        key.rotation = glm::angleAxis(glm::radians(degrees.y), glm::vec3(0, 1, 0)) *
                                       glm::angleAxis(glm::radians(degrees.x), glm::vec3(1, 0, 0)) *
                                       glm::angleAxis(glm::radians(degrees.z), glm::vec3(0, 0, 1));
                    }
                    if (item->contains("scale"))
                        key.scale = silent.vec3((*item)["scale"], {}, glm::vec3(1.0f));
                    track.keys.push_back(key);
                }
                m_section.transforms.push_back(std::move(track));
            }

            static std::vector<CutsceneCurveKey> curve(const std::vector<const json::Value*>& items) {
                std::vector<CutsceneCurveKey> keys;
                for (const json::Value* item : items) {
                    CutsceneCurveKey key;
                    key.time = time(*item);
                    key.value = number(*item, "value", 0.0f);
                    key.ease = curveOf(*item, key.ease);
                    keys.push_back(key);
                }
                return keys;
            }

            void visemes(const json::Value& value, const std::vector<const json::Value*>& items,
                         const std::string& path) {
                CutsceneSection::SpeechTrack track;
                track.actor = value.string("actor");
                for (const json::Value* item : items) {
                    const std::string file = item->string("file"), text = item->string("text");
                    const std::string at =
                        path + "/cues/" + std::to_string(item - &value["cues"].asArray().front());
                    VisemeTrack mouth;
                    if (!file.empty()) {
                        const std::optional<json::Value> read =
                            m_readFile ? m_readFile(file) : std::optional<json::Value>();
                        std::string why;
                        std::optional<VisemeTrack> parsed;
                        if (read) parsed = VisemeTrack::parse(json::write(*read), &why);
                        if (parsed)
                            mouth = std::move(*parsed);
                        else
                            m_r.error(at + "/file",
                                      "can't read \"" + file + "\"" + (why.empty() ? why : ": " + why));
                    } else if (!text.empty()) {
                        mouth = visemesFromText(text, number(*item, "duration", 0.0f), m_cutscene.language);
                    } else {
                        m_r.error(at, "it needs a \"file\" or a \"text\"");
                    }
                    until(time(*item) + mouth.duration);
                    track.cues.push_back(
                        {time(*item), std::make_shared<const VisemeTrack>(std::move(mouth))});
                }
                m_section.visemes.push_back(std::move(track));
            }

            void emotion(const json::Value& value, const std::vector<const json::Value*>& items,
                         const std::string& path) {
                CutsceneSection::EmotionTrack track;
                track.actor = value.string("actor");
                for (const CutsceneSection::EmotionTrack& other : m_section.emotions)
                    if (other.actor == track.actor)
                        m_r.error(path, "\"" + track.actor + "\" already has a track of emotions");
                for (const json::Value* item : items) {
                    CutsceneEmotion key;
                    key.time = time(*item);
                    key.emotion = item->string("emotion");
                    key.intensity = std::min(number(*item, "intensity", key.intensity), 1.0f);
                    key.fadeIn = number(*item, "in", key.fadeIn);
                    until(key.time + key.fadeIn);
                    track.keys.push_back(std::move(key));
                }
                m_section.emotions.push_back(std::move(track));
            }

            void gesture(const json::Value& value, const std::vector<const json::Value*>& items) {
                CutsceneSection::GestureTrack track;
                track.actor = value.string("actor");
                for (const json::Value* item : items)
                    track.cues.push_back({time(*item), item->string("name"), number(*item, "weight", 1.0f)});
                m_section.gestures.push_back(std::move(track));
            }

            void focus(const std::vector<const json::Value*>& items, const std::string& path) {
                for (const json::Value* item : items) {
                    CutsceneFocus key;
                    key.time = time(*item);
                    key.focus.on = item->string("on");
                    key.focus.distance = number(*item, "distance", 0.0f);
                    key.focus.region = number(*item, "region", key.focus.region);
                    key.focus.falloff = number(*item, "falloff", key.focus.falloff);
                    key.focus.blur = key.focus.on == "none" ? 0.0f : number(*item, "blur", key.focus.blur);
                    key.fadeIn = number(*item, "in", key.fadeIn);
                    key.ease = curveOf(*item, key.ease);
                    if (key.focus.on == "target" || (key.focus.on.empty() && key.focus.distance <= 0.0f))
                        m_r.error(path, "a focus is \"on\" somebody, or at a \"distance\"");
                    until(key.time + key.fadeIn);
                    m_section.focus.push_back(std::move(key));
                }
            }

            void shake(const json::Value& item) {
                CutsceneShake cue;
                cue.time = time(item);
                cue.strength = number(item, "strength", cue.strength);
                cue.seconds = number(item, "seconds", cue.seconds);
                until(cue.time + cue.seconds);
                m_section.shakes.push_back(cue);
            }

            void look(const json::Value& value, const std::vector<const json::Value*>& items,
                      const std::string& path) {
                CutsceneSection::LookTrack track;
                track.actor = value.string("actor");
                for (const CutsceneSection::LookTrack& other : m_section.looks)
                    if (other.actor == track.actor)
                        m_r.error(path, "\"" + track.actor + "\" already has a track of looks");
                for (const json::Value* item : items) {
                    CutsceneLook key;
                    key.time = time(*item);
                    key.target = item->string("target");
                    if (item->contains("position")) {
                        Reader silent;
                        key.position = silent.vec3((*item)["position"], {}, glm::vec3(0.0f));
                    }
                    key.weight = std::min(number(*item, "weight", key.weight), 1.0f);
                    key.fadeIn = number(*item, "in", key.fadeIn);
                    if (key.target == track.actor && !track.actor.empty())
                        m_r.error(path, "\"" + track.actor + "\" can't look at itself");
                    until(key.time + key.fadeIn);
                    track.keys.push_back(std::move(key));
                }
                m_section.looks.push_back(std::move(track));
            }

            void staging(const json::Value& value, const std::vector<const json::Value*>& items,
                         const std::string& path) {
                using Act = CutsceneStaging::Act;
                static const std::map<std::string, Act, std::less<>> kActs = {
                    {"walk", Act::Walk}, {"turn", Act::Turn}, {"stand", Act::Stand}, {"place", Act::Place}};
                CutsceneSection::StagingTrack track;
                track.actor = value.string("actor");
                for (const CutsceneSection::StagingTrack& other : m_section.stagings)
                    if (other.actor == track.actor)
                        m_r.error(path, "\"" + track.actor + "\" already has a \"stage\" track");
                for (const json::Value* item : items) {
                    const std::string at =
                        path + "/keys/" + std::to_string(item - &value["keys"].asArray().front());
                    CutsceneStaging key;
                    key.time = time(*item);
                    const auto act = kActs.find(item->string("do"));
                    if (act != kActs.end())
                        key.act = act->second;
                    else if ((*item)["do"].isString())
                        m_r.error(at + "/do", "expected \"walk\", \"turn\", \"stand\" or \"place\"");
                    key.to = item->string("to");
                    if (item->contains("position")) {
                        Reader silent;
                        key.position = silent.vec3((*item)["position"], {}, glm::vec3(0.0f));
                    }
                    if (item->contains("facing")) key.facing = number(*item, "facing", 0.0f);
                    if (item->contains("gait")) key.gait = item->string("gait");
                    key.seconds = number(*item, "seconds", key.seconds);
                    key.distance = number(*item, "distance", key.distance);
                    const bool turns = key.act == Act::Turn && key.facing;
                    if (key.act != Act::Stand && key.to.empty() == !key.position && !turns)
                        m_r.error(at, "it needs a \"to\" or a \"position\"");
                    if (key.to == track.actor && !track.actor.empty())
                        m_r.error(at + "/to", "\"" + track.actor + "\" can't go to itself");
                    until(key.time + key.seconds);
                    track.keys.push_back(std::move(key));
                }
                m_section.stagings.push_back(std::move(track));
            }

            // Whoever says a line moves the mouth, unless the file says how
            void speakLines() {
                const std::size_t written = m_section.visemes.size();
                for (const CutsceneCue& cue : m_section.cues) {
                    if (cue.type != CutsceneCue::Type::Line || cue.speaker.empty() || cue.text.empty())
                        continue;
                    const auto begin = m_section.visemes.begin();
                    const auto own = begin + std::ptrdiff_t(written);
                    const auto theirs = [&](const auto& track) { return track.actor == cue.speaker; };
                    if (std::any_of(begin, own, theirs)) continue;
                    VisemeTrack mouth = visemesFromText(cue.text, 0.0f, m_cutscene.language);
                    if (mouth.duration > cue.duration) // The line can also stay for longer than it takes
                        mouth = visemesFromText(cue.text, cue.duration, m_cutscene.language);
                    auto track = std::find_if(own, m_section.visemes.end(), theirs);
                    if (track == m_section.visemes.end())
                        track = m_section.visemes.insert(track, {cue.speaker, {}, true});
                    track->cues.push_back({cue.time, std::make_shared<const VisemeTrack>(std::move(mouth))});
                }
            }

            void cue(const std::string& type, const json::Value& item) {
                CutsceneCue cue;
                cue.time = time(item);
                cue.id = item.string("id");
                if (type == "sound") {
                    cue.type = CutsceneCue::Type::Sound;
                } else if (type == "line") {
                    cue.type = CutsceneCue::Type::Line;
                    cue.speaker = item.string("speaker");
                    cue.text = item.string("text");
                    cue.voice = item.string("voice");
                    cue.duration = number(item, "duration", readingSeconds(cue.text));
                    until(cue.time + cue.duration);
                } else if (type == "dialogue") {
                    cue.type = CutsceneCue::Type::Dialogue;
                    cue.id = item.string("node");
                    cue.hold = item["hold"].asBool(cue.hold);
                } else {
                    cue.id = item.string("name");
                    const json::Value& args = item["args"];
                    for (std::size_t i = 0; i < args.size(); ++i) cue.args.push_back(argument(args[i]));
                }
                m_section.cues.push_back(std::move(cue));
            }

            Reader& m_r;
            Cutscene& m_cutscene;
            std::string m_name;
            const CutsceneFileReader& m_readFile;
            CutsceneSection m_section;
            float m_end = 0.0f;
        };

        std::optional<json::Value> readJson(const std::filesystem::path& path) {
            const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
            if (!bytes) {
                MGE_LOG_ERROR("Narrative", "Can't read ", path.generic_string());
                return std::nullopt;
            }
            json::ParseResult parsed =
                json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
            if (!parsed) {
                MGE_LOG_ERROR("Narrative", path.generic_string(), ": ", parsed.error);
                return std::nullopt;
            }
            return std::move(parsed.value);
        }

        json::Value memberSchema(MemberKind kind) {
            using Object = json::Value::Object;
            using Array = json::Value::Array;
            switch (kind) {
            case MemberKind::Number: return Object{{"type", "number"}};
            case MemberKind::NotNegative: return Object{{"type", "number"}, {"minimum", 0}};
            case MemberKind::Text: return Object{{"type", "string"}};
            case MemberKind::Vec3: return narrative_detail::vec3Schema();
            case MemberKind::Bool: return Object{{"type", "boolean"}};
            case MemberKind::Ease: return narrative_detail::easeSchema();
            case MemberKind::Shot:
                return Object{{"description", "The name of a shot, or a shot"},
                              {"anyOf", Array{Object{{"type", "string"}}, narrative_detail::shotSchema()}}};
            case MemberKind::Qte:
                return Object{{"description", "The name of a quick time event, or one"},
                              {"anyOf", Array{Object{{"type", "string"}}, narrative_detail::qteSchema()}}};
            case MemberKind::Arguments: break;
            }
            return Object{{"type", "array"}};
        }
    } // namespace

    const CutsceneSection* Cutscene::find(std::string_view section) const {
        const auto found = sections.find(section);
        return found == sections.end() ? nullptr : &found->second;
    }

    std::vector<std::string> Cutscene::actors() const {
        std::set<std::string> names;
        const auto focused = [&](const ShotFocus& focus) {
            if (!focus.on.empty() && focus.on != "target" && focus.on != "shot" && focus.on != "none")
                names.insert(focus.on);
        };
        for (const auto& entry : shots.shots) {
            const ShotDef& shot = entry.second;
            if (!shot.subject.empty()) names.insert(shot.subject);
            if (shot.focus) focused(*shot.focus);
            if (!shot.framing) continue;
            names.insert(shot.framing->of);
            if (!shot.framing->with.empty()) names.insert(shot.framing->with);
        }
        for (const auto& entry : sections) {
            for (const CutsceneFocus& key : entry.second.focus) focused(key.focus);
            for (const auto& track : entry.second.animations) names.insert(track.actor);
            for (const auto& track : entry.second.transforms) names.insert(track.actor);
            for (const auto& track : entry.second.morphs) names.insert(track.actor);
            for (const auto& track : entry.second.emotions) names.insert(track.actor);
            for (const auto& track : entry.second.gestures) names.insert(track.actor);
            for (const auto& track : entry.second.stagings) names.insert(track.actor);
            for (const auto& track : entry.second.looks) {
                names.insert(track.actor);
                for (const CutsceneLook& key : track.keys)
                    if (!key.target.empty() && key.target != "none" && key.target != "camera")
                        names.insert(key.target);
            }
            for (const auto& track : entry.second.visemes)
                if (!track.fromLines) names.insert(track.actor); // A narrator may have no body
        }
        return {names.begin(), names.end()};
    }

    float sampleCurve(const std::vector<CutsceneCurveKey>& keys, float time) {
        if (keys.empty()) return 0.0f;
        const auto next = std::upper_bound(keys.begin(), keys.end(), time,
                                           [](float t, const CutsceneCurveKey& key) { return t < key.time; });
        if (next == keys.begin()) return keys.front().value;
        const CutsceneCurveKey& from = *(next - 1);
        if (next == keys.end()) return from.value;
        const float t = (time - from.time) / (next->time - from.time);
        return from.value + (next->value - from.value) * ease::apply(next->ease, t);
    }

    std::optional<Cutscene> parseCutscene(const json::Value& value, std::vector<std::string>* errors,
                                          const CutsceneFileReader& readFile) {
        Reader r{errors};
        if (!value.isObject() || value.string("format") != "mge-cutscene") {
            r.error("", "not a cutscene (\"format\": \"mge-cutscene\")");
            return std::nullopt;
        }
        if (value.integer("version", 1) != 1) r.error("/version", "unsupported version");
        checkObject(r, value,
                    {{"start", MemberKind::Text},
                     {"language", MemberKind::Text},
                     {"blendOut", MemberKind::NotNegative},
                     {"duration", MemberKind::NotNegative}},
                    {"format", "version", "shots", "grades", "qtes", "sections", "tracks"}, "");
        Cutscene cutscene;
        cutscene.language = value.string("language");
        cutscene.blendOut = float(value["blendOut"].asNumber());
        if (const json::Value& shots = value["shots"]; shots.isString()) {
            const std::optional<json::Value> file =
                readFile ? readFile(shots.asString()) : std::optional<json::Value>();
            std::vector<std::string> problems;
            std::optional<ShotManifest> manifest;
            if (file) manifest = parseShotManifest(*file, &problems);
            if (manifest)
                cutscene.shots = std::move(*manifest);
            else
                r.error("/shots", "can't read \"" + shots.asString() + "\"" +
                                      (problems.empty() ? std::string() : ": " + problems.front()));
        } else if (!shots.isNull() && !shots.isObject()) {
            r.error("/shots", "expected shots, or the file that has them");
        }
        narrative_detail::readShots(r, value, cutscene.shots);
        cutscene.shots.timelines.clear();

        if (!value["qtes"].isNull() && !value["qtes"].isObject()) r.error("/qtes", "expected an object");
        for (const auto& [name, qte] : value["qtes"].asObject())
            cutscene.qtes[name] = narrative_detail::readQte(r, qte, "/qtes/" + name);

        if (value.contains("tracks")) {
            if (value.contains("sections")) r.error("/tracks", "they go in the sections");
            cutscene.sections["main"] = SectionReader(r, cutscene, "main", readFile).read(value, "");
        } else if (!value["sections"].isObject() || value["sections"].size() == 0) {
            r.error("", "it needs \"sections\" or \"tracks\"");
        }
        for (const auto& [name, section] : value["sections"].asObject()) {
            const std::string path = "/sections/" + name;
            if (!section.isObject()) {
                r.error(path, "expected an object");
                continue;
            }
            checkObject(r, section, {}, {"tracks", "duration", "next"}, path);
            cutscene.sections[name] = SectionReader(r, cutscene, name, readFile).read(section, path);
        }
        for (const auto& [name, section] : cutscene.sections)
            if (!section.next.empty() && !cutscene.sections.count(section.next))
                r.error("/sections/" + name + "/next", "unknown section \"" + section.next + "\"");
        for (const auto& entry : cutscene.sections)
            for (const CutsceneCue& cue : entry.second.cues)
                for (const std::string& to : {cue.success, cue.fail})
                    if (!to.empty() && !cutscene.sections.count(to))
                        r.error("/sections/" + entry.first,
                                "a qte goes to \"" + to + "\", which isn't there");
        cutscene.start = value.string("start");
        if (cutscene.start.empty())
            cutscene.start = cutscene.sections.size() == 1 ? cutscene.sections.begin()->first : "main";
        if (!cutscene.sections.empty() && !cutscene.sections.count(cutscene.start))
            r.error("/start", "unknown section \"" + cutscene.start + "\"");
        if (!r.ok) return std::nullopt;
        return cutscene;
    }

    json::Value cutsceneSchema() {
        using Object = json::Value::Object;
        using Array = json::Value::Array;
        Array types;
        Object members, lists;
        for (const TrackKind& kind : trackKinds()) {
            types.push_back(kind.type);
            for (const Member& member : kind.members) members[member.name] = memberSchema(member.kind);
            // Tracks that share the name of their list share the schema of its items: which ones go in which
            // track is for the reader
            json::Value& items = lists[kind.list];
            if (items.isNull()) items = Object{{"time", memberSchema(MemberKind::NotNegative)}};
            for (const Member& member : kind.items) items.object()[member.name] = memberSchema(member.kind);
        }
        members["type"] = Object{{"type", "string"}, {"enum", types}};
        for (const auto& [name, items] : lists)
            members[name] = Object{{"type", "array"},
                                   {"items", Object{{"type", "object"},
                                                    {"required", Array{"time"}},
                                                    {"additionalProperties", false},
                                                    {"properties", items}}}};
        const json::Value tracks = Object{{"type", "array"},
                                          {"items", Object{{"type", "object"},
                                                           {"required", Array{"type"}},
                                                           {"additionalProperties", false},
                                                           {"properties", members}}}};
        const json::Value seconds = memberSchema(MemberKind::NotNegative);
        const json::Value text = memberSchema(MemberKind::Text);
        const Object section{
            {"type", "object"},
            {"required", Array{"tracks"}},
            {"additionalProperties", false},
            {"properties", Object{{"tracks", tracks}, {"duration", seconds}, {"next", text}}}};
        const Object shots{
            {"description", "Shots by name, or the .shots.json file that has them"},
            {"anyOf",
             Array{Object{{"type", "string"}},
                   Object{{"type", "object"}, {"additionalProperties", narrative_detail::shotSchema()}}}}};
        return Object{
            {"$schema", "https://json-schema.org/draft/2020-12/schema"},
            {"$id", "https://github.com/Mozcko/miniGameEngine/blob/main/docs/schemas/cutscene.schema.json"},
            {"title", "mge cutscene"},
            {"description", "Sections of tracks for narrative::CutscenePlayer (#541). Generated by "
                            "`mge validate --print-schema cutscene`."},
            {"type", "object"},
            {"required", Array{"format"}},
            {"additionalProperties", false},
            {"properties",
             Object{{"format", Object{{"const", "mge-cutscene"}}},
                    {"version", Object{{"const", 1}}},
                    {"start", text},
                    {"language", text},
                    {"blendOut", seconds},
                    {"duration", seconds},
                    {"grades",
                     Object{{"type", "object"}, {"additionalProperties", narrative_detail::gradeSchema()}}},
                    {"qtes",
                     Object{{"type", "object"}, {"additionalProperties", narrative_detail::qteSchema()}}},
                    {"shots", shots},
                    {"tracks", tracks},
                    {"sections", Object{{"type", "object"}, {"additionalProperties", section}}}}}};
    }

    std::optional<Cutscene> loadCutscene(const std::string& path) {
        const std::filesystem::path file(path);
        const std::optional<json::Value> value = readJson(file);
        if (!value) return std::nullopt;
        std::vector<std::string> errors;
        std::optional<Cutscene> cutscene = parseCutscene(
            *value, &errors, [&](const std::string& other) { return readJson(file.parent_path() / other); });
        for (const std::string& error : errors) MGE_LOG_ERROR("Narrative", path, ": ", error);
        return cutscene;
    }

    void registerCutsceneLoader(AssetManager& assets) {
        AssetLoader<Cutscene> loader;
        loader.read = [](const std::filesystem::path& path) { return loadCutscene(path.string()); };
        assets.registerLoader(std::move(loader));
    }

} // namespace mge::narrative
