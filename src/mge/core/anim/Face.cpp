#include <mge/core/anim/Face.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>
#include <mge/core/Random.h>
#include <mge/core/anim/AnimJson.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <utility>

#include <glm/gtc/quaternion.hpp>

namespace mge {

    using anim_detail::fail;
    using anim_detail::finite;
    using anim_detail::readVec3;
    using anim_detail::writeVec3;

    namespace {
        float smooth(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        // 0 to 1, for the n-th time that something happens to this seed
        float chance(std::uint32_t seed, std::int32_t n, std::int32_t what) {
            return float(hash2i(n, what, seed) >> 8) / 16777216.0f;
        }

        // Eyes close faster than they open
        float lidsAt(double since, float seconds) {
            if (since <= 0.0 || since >= double(seconds)) return 0.0f;
            const float t = float(since) / seconds;
            return t < 0.4f ? smooth(t / 0.3f) : 1.0f - smooth((t - 0.4f) / 0.6f);
        }

        // Both are functions of the time: the same ones come back in a replay, or on another machine
        float blinkAt(std::uint32_t seed, double time, float every, float seconds) {
            if (every <= 0.0f || seconds <= 0.0f) return 0.0f;
            const auto now = static_cast<std::int32_t>(std::floor(time / double(every)));
            float lids = 0.0f;
            for (const std::int32_t n : {now - 1, now}) {
                const double start = (double(n) + 0.1 + 0.8 * double(chance(seed, n, 1))) * double(every);
                lids = std::max(lids, lidsAt(time - start, seconds));
                if (chance(seed, n, 2) < 0.15f) // Twice
                    lids = std::max(lids, lidsAt(time - start - double(seconds) * 1.5, seconds));
            }
            return lids;
        }

        glm::vec2 glance(std::uint32_t seed, std::int32_t n, float degrees) {
            if (chance(seed, n, 3) < 0.4f) return glm::vec2(0.0f); // Back to what it looks at
            const float angle = 6.2831853f * chance(seed, n, 4);
            const float reach = degrees * std::sqrt(chance(seed, n, 5));
            return {std::cos(angle) * reach, std::sin(angle) * reach * 0.6f}; // More to the sides
        }
        glm::vec2 glanceAt(std::uint32_t seed, double time, float every, float degrees) {
            if (every <= 0.0f || degrees <= 0.0f) return glm::vec2(0.0f);
            auto n = static_cast<std::int32_t>(std::floor(time / double(every)));
            double start = (double(n) + 0.9 * double(chance(seed, n, 6))) * double(every);
            if (time < start) {
                --n;
                start = (double(n) + 0.9 * double(chance(seed, n, 6))) * double(every);
            }
            const float jump = smooth(float(time - start) / 0.045f);
            return glm::mix(glance(seed, n - 1, degrees), glance(seed, n, degrees), jump);
        }

        bool isNone(std::string_view emotion) {
            return emotion.empty() || emotion == "none" || emotion == "neutral";
        }

        bool readEmotion(const json::Value& value, const std::string& path, Emotion& out,
                         std::string* error) {
            if (!value.isObject()) return fail(error, path + ": expected an object");
            for (const auto& [name, item] : value.asObject()) {
                const std::string here = path + "/" + name;
                if (name != "targets" && name != "turns") return fail(error, here + ": unknown member");
                if (!item.isObject()) return fail(error, here + ": expected an object");
                for (const auto& [key, amount] : item.asObject()) {
                    if (name == "targets") {
                        if (!finite(amount)) return fail(error, here + "/" + key + ": expected a number");
                        out.targets.push_back({key, float(amount.asNumber())});
                    } else {
                        Emotion::Turn turn{key, {}};
                        if (!readVec3(amount, turn.degrees))
                            return fail(error, here + "/" + key + ": expected degrees [x, y, z]");
                        out.turns.push_back(std::move(turn));
                    }
                }
            }
            return true;
        }

        bool readVisemes(const json::Value& value, VisemeSet& out, std::string* error) {
            if (value.isString()) {
                if (value.asString() == "arkit")
                    out = VisemeSet::arkit();
                else if (value.asString() == "oculus")
                    out = VisemeSet::oculus();
                else
                    return fail(error, "/visemes: expected \"arkit\", \"oculus\" or targets");
                return true;
            }
            if (!value.isObject()) return fail(error, "/visemes: expected an object");
            for (const auto& [target, amounts] : value.asObject()) {
                const std::string here = "/visemes/" + target;
                if (!amounts.isObject()) return fail(error, here + ": expected an object");
                VisemeSet::Shape shape{target, {}};
                for (const auto& [name, amount] : amounts.asObject()) {
                    const std::optional<Viseme> viseme = findViseme(name);
                    if (!viseme) return fail(error, here + ": unknown viseme \"" + name + "\"");
                    if (!finite(amount)) return fail(error, here + "/" + name + ": expected a number");
                    shape.amount[static_cast<std::size_t>(*viseme)] = float(amount.asNumber());
                }
                out.shapes.push_back(std::move(shape));
            }
            return true;
        }

        bool readNames(const json::Value& value, const char* path, std::vector<std::string>& out,
                       std::string* error) {
            if (!value.isArray()) return fail(error, std::string(path) + ": expected a list of names");
            for (std::size_t i = 0; i < value.size(); ++i) {
                if (!value[i].isString() || value[i].asString().empty())
                    return fail(error, std::string(path) + "/" + std::to_string(i) + ": expected a name");
                out.push_back(value[i].asString());
            }
            return true;
        }

        bool readLook(const json::Value& value, FaceRig::Look& out, std::string* error) {
            if (!value.isObject()) return fail(error, "/look: expected an object");
            for (const auto& [name, item] : value.asObject()) {
                bool ok = true;
                if (name == "left")
                    ok = readNames(item, "/look/left", out.left, error);
                else if (name == "right")
                    ok = readNames(item, "/look/right", out.right, error);
                else if (name == "up")
                    ok = readNames(item, "/look/up", out.up, error);
                else if (name == "down")
                    ok = readNames(item, "/look/down", out.down, error);
                else if (name != "degrees")
                    ok = fail(error, "/look/" + name + ": unknown member");
                else if (!finite(item) || item.asNumber() < 1.0 || item.asNumber() > 90.0)
                    ok = fail(error, "/look/degrees: expected a number from 1 to 90");
                else
                    out.degrees = float(item.asNumber());
                if (!ok) return false;
            }
            return true;
        }

        bool readRig(const json::Value& value, FaceRig& rig, std::string* error) {
            if (!value.isObject() || value.string("format") != "mge-face")
                return fail(error, "not a face (\"format\": \"mge-face\")");
            for (const auto& [name, item] : value.asObject()) {
                bool ok = true;
                if (name == "emotions") {
                    if (!item.isObject()) return fail(error, "/emotions: expected an object");
                    for (const auto& [emotion, what] : item.asObject())
                        if (!readEmotion(what, "/emotions/" + emotion, rig.emotions[emotion], error))
                            return false;
                } else if (name == "blink") {
                    ok = readNames(item, "/blink", rig.blink, error);
                } else if (name == "eyes") {
                    ok = readNames(item, "/eyes", rig.eyes, error);
                } else if (name == "look") {
                    ok = readLook(item, rig.look, error);
                } else if (name != "visemes" && name != "jaw" && name != "format") {
                    ok = fail(error, "/" + name + ": unknown member");
                }
                if (!ok) return false;
            }
            if (value.contains("visemes") && !readVisemes(value["visemes"], rig.visemes, error)) return false;
            if (const json::Value& jaw = value["jaw"]; !jaw.isNull()) {
                glm::vec3 axis(1.0f, 0.0f, 0.0f);
                if (jaw.string("joint").empty()) return fail(error, "/jaw: it needs a \"joint\"");
                if (!finite(jaw["degrees"])) return fail(error, "/jaw: it needs \"degrees\"");
                if (jaw.contains("axis") && (!readVec3(jaw["axis"], axis) || glm::dot(axis, axis) < 1e-6f))
                    return fail(error, "/jaw/axis: expected a direction [x, y, z]");
                rig.visemes.jaw = jaw.string("joint");
                rig.visemes.jawDegrees = float(jaw["degrees"].asNumber());
                rig.visemes.jawAxis = axis;
            }
            return true;
        }
    } // namespace

    // ---- What a face has ----

    FaceRig FaceRig::arkit() {
        FaceRig rig;
        // The same on both sides
        const auto add = [&](const char* emotion, std::initializer_list<std::pair<const char*, float>> both,
                             std::initializer_list<std::pair<const char*, float>> single) {
            Emotion& out = rig.emotions[emotion];
            for (const auto& [name, value] : both)
                for (const char* side : {"Left", "Right"})
                    out.targets.push_back({std::string(name) + side, value});
            for (const auto& [name, value] : single) out.targets.push_back({name, value});
        };
        add("happy", {{"mouthSmile", 0.75f}, {"cheekSquint", 0.5f}, {"eyeSquint", 0.3f}},
            {{"browInnerUp", 0.1f}});
        add("sad", {{"mouthFrown", 0.65f}, {"eyeSquint", 0.2f}, {"eyeLookDown", 0.2f}},
            {{"browInnerUp", 0.85f}, {"mouthShrugLower", 0.3f}});
        add("angry",
            {{"browDown", 0.9f},
             {"eyeSquint", 0.45f},
             {"noseSneer", 0.4f},
             {"mouthFrown", 0.35f},
             {"mouthPress", 0.3f}},
            {{"jawForward", 0.2f}});
        add("afraid", {{"eyeWide", 0.8f}, {"browOuterUp", 0.4f}, {"mouthStretch", 0.45f}},
            {{"browInnerUp", 0.9f}, {"jawOpen", 0.12f}});
        add("surprised", {{"eyeWide", 0.7f}, {"browOuterUp", 0.85f}},
            {{"browInnerUp", 0.8f}, {"jawOpen", 0.3f}});
        add("disgusted",
            {{"noseSneer", 0.85f},
             {"mouthUpperUp", 0.4f},
             {"browDown", 0.5f},
             {"eyeSquint", 0.4f},
             {"mouthFrown", 0.3f}},
            {});
        rig.visemes = VisemeSet::arkit();
        rig.blink = {"eyeBlinkLeft", "eyeBlinkRight"};
        rig.look.left = {"eyeLookOutLeft", "eyeLookInRight"};
        rig.look.right = {"eyeLookInLeft", "eyeLookOutRight"};
        rig.look.up = {"eyeLookUpLeft", "eyeLookUpRight"};
        rig.look.down = {"eyeLookDownLeft", "eyeLookDownRight"};
        return rig;
    }

    FaceRig FaceRig::forTargets(const std::vector<std::string>& targets) {
        const auto has = [&](const char* name) {
            return std::find(targets.begin(), targets.end(), name) != targets.end();
        };
        FaceRig rig;
        if (has("eyeBlinkLeft") && has("browInnerUp")) rig = arkit();
        const VisemeSet visemes = VisemeSet::forTargets(targets); // Some have the ones of Oculus, too
        if (!visemes.empty()) rig.visemes = visemes;
        return rig;
    }

    json::Value FaceRig::toJson() const {
        using Object = json::Value::Object;
        const auto names = [](const std::vector<std::string>& list) {
            json::Value::Array out;
            for (const std::string& name : list) out.push_back(name);
            return out;
        };
        Object out{{"format", "mge-face"}}, list, shapes;
        for (const auto& [name, emotion] : emotions) {
            Object item, targets, turns;
            for (const Emotion::Target& target : emotion.targets) targets[target.name] = double(target.value);
            for (const Emotion::Turn& turn : emotion.turns) turns[turn.joint] = writeVec3(turn.degrees);
            if (!targets.empty()) item["targets"] = std::move(targets);
            if (!turns.empty()) item["turns"] = std::move(turns);
            list[name] = std::move(item);
        }
        for (const VisemeSet::Shape& shape : visemes.shapes) {
            Object amounts;
            for (std::size_t i = 0; i < kVisemeCount; ++i)
                if (shape.amount[i] != 0.0f)
                    amounts[visemeName(static_cast<Viseme>(i))] = double(shape.amount[i]);
            shapes[shape.target] = std::move(amounts);
        }
        if (!list.empty()) out["emotions"] = std::move(list);
        if (!shapes.empty()) out["visemes"] = std::move(shapes);
        if (!visemes.jaw.empty())
            out["jaw"] = Object{{"joint", visemes.jaw},
                                {"degrees", double(visemes.jawDegrees)},
                                {"axis", writeVec3(visemes.jawAxis)}};
        if (!blink.empty()) out["blink"] = names(blink);
        if (!eyes.empty()) out["eyes"] = names(eyes);
        Object sides;
        if (!look.left.empty()) sides["left"] = names(look.left);
        if (!look.right.empty()) sides["right"] = names(look.right);
        if (!look.up.empty()) sides["up"] = names(look.up);
        if (!look.down.empty()) sides["down"] = names(look.down);
        if (!sides.empty()) {
            sides["degrees"] = double(look.degrees);
            out["look"] = std::move(sides);
        }
        return out;
    }

    std::optional<FaceRig> FaceRig::parse(std::string_view text, std::string* error) {
        const json::ParseResult parsed = json::parse(text);
        FaceRig rig;
        if (!parsed) {
            fail(error, parsed.error);
            return std::nullopt;
        }
        if (!readRig(*parsed.value, rig, error)) return std::nullopt;
        return rig;
    }

    std::optional<FaceRig> FaceRig::load(const std::string& path) {
        const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        if (!bytes) {
            MGE_LOG_ERROR("Face", "Can't read ", path);
            return std::nullopt;
        }
        std::string error;
        std::optional<FaceRig> rig =
            parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()}, &error);
        if (!rig) MGE_LOG_ERROR("Face", path, ": ", error);
        return rig;
    }

    void registerFaceLoader(AssetManager& assets) {
        AssetLoader<FaceRig> loader;
        loader.read = [](const std::filesystem::path& path) { return FaceRig::load(path.string()); };
        assets.registerLoader(std::move(loader));
    }

    // ---- What it does ----

    EmotionMix blendEmotions(const EmotionMix& from, std::string_view emotion, float intensity, float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        const bool none = isNone(emotion);
        EmotionMix out;
        bool found = none;
        for (const EmotionWeight& item : from) {
            const bool same = !none && item.emotion == emotion;
            const float weight = item.weight * (1.0f - t) + (same ? intensity * t : 0.0f);
            if (weight > 0.0f || same) out.push_back({item.emotion, weight});
            found = found || same;
        }
        if (!found) out.push_back({std::string(emotion), intensity * t});
        return out;
    }

    bool Face::knows(std::string_view emotion) const {
        return isNone(emotion) || rig.emotions.find(emotion) != rig.emotions.end();
    }

    bool Face::feel(std::string_view emotion, float intensity, float seconds) {
        if (!knows(emotion)) {
            MGE_LOG_WARN("Face", "this face doesn't have the emotion \"", emotion, "\"");
            return false;
        }
        m_held = false;
        m_emotion = isNone(emotion) ? std::string_view() : emotion;
        m_intensity = std::clamp(intensity, 0.0f, 1.0f);
        fadeTo(m_emotion, m_intensity, seconds);
        return true;
    }

    void Face::fadeTo(std::string_view emotion, float intensity, float seconds) {
        m_from = m_mix;
        m_fadeSeconds = seconds;
        m_fade = seconds > 0.0f ? 0.0f : 1.0f;
        if (m_fade >= 1.0f) m_mix = blendEmotions(m_from, emotion, intensity, 1.0f);
    }

    void Face::blink() {
        m_blinkAt = m_time;
    }

    void Face::hold(EmotionMix mix) {
        m_mix = std::move(mix);
        m_held = true;
    }

    void Face::release(float seconds) {
        if (!m_held) return;
        m_held = false;
        fadeTo(m_emotion, m_intensity, seconds);
    }

    void Face::update(float dt) {
        m_time += double(dt);
        if (!m_held && m_fade < 1.0f) {
            m_fade = std::min(m_fade + dt / m_fadeSeconds, 1.0f);
            m_mix = blendEmotions(m_from, m_emotion, m_intensity, smooth(m_fade));
        }
        m_lids = std::max(blinkAt(seed, m_time, blinkEvery, blinkSeconds),
                          lidsAt(m_time - m_blinkAt, blinkSeconds));
        m_eyes = gaze + glanceAt(seed, m_time, glanceEvery, glanceDegrees);
    }

    void applyFace(const FaceRig& rig, const EmotionMix& mix, float lids, const glm::vec2& eyes,
                   AnimationOverlay& overlay) {
        // What the emotions of the last frame moved, and these don't
        for (MorphPlay& morph : overlay.morphs)
            if (morph.source == OverlaySource::Emotion) morph.weight = 0.0f;
        for (JointTurn& turn : overlay.turns)
            if (turn.source == OverlaySource::Emotion) turn.weight = 0.0f;

        // On the way from one to another, a target has the average of what each one wants
        float sum = 0.0f;
        const auto each = [&](const auto& visit) {
            for (const EmotionWeight& item : mix)
                if (const auto found = rig.emotions.find(item.emotion);
                    found != rig.emotions.end() && item.weight > 0.0f)
                    visit(found->second, item.weight);
        };
        each([&](const Emotion&, float weight) { sum += weight; });
        const float there = std::min(sum, 1.0f);
        each([&](const Emotion& emotion, float) {
            for (const Emotion::Target& target : emotion.targets) {
                float value = 0.0f;
                each([&](const Emotion& other, float weight) {
                    for (const Emotion::Target& same : other.targets)
                        if (same.name == target.name) value += same.value * weight / sum;
                });
                overlay.set(target.name, value, there, OverlaySource::Emotion);
            }
            for (const Emotion::Turn& turn : emotion.turns) {
                glm::vec3 degrees(0.0f);
                each([&](const Emotion& other, float weight) {
                    for (const Emotion::Turn& same : other.turns)
                        if (same.joint == turn.joint) degrees += same.degrees * weight / sum;
                });
                overlay.turn(turn.joint, turnFromDegrees(degrees), there, OverlaySource::Emotion, true);
            }
        });

        for (const std::string& target : rig.blink) overlay.set(target, 1.0f, lids, OverlaySource::Eyes);
        const glm::quat turned = turnFromDegrees({-eyes.y, eyes.x, 0.0f});
        for (const std::string& eye : rig.eyes) overlay.turn(eye, turned, 1.0f, OverlaySource::Eyes, true);
        const auto move = [&](const std::vector<std::string>& targets, float degrees) {
            const float amount = std::clamp(degrees / std::max(rig.look.degrees, 1.0f), 0.0f, 1.0f);
            for (const std::string& target : targets) overlay.set(target, 1.0f, amount, OverlaySource::Eyes);
        };
        move(rig.look.left, eyes.x);
        move(rig.look.right, -eyes.x);
        move(rig.look.up, eyes.y);
        move(rig.look.down, -eyes.y);
    }

    void updateFaces(Registry& registry, float dt) {
        registry.each<Face>([&](Entity entity, Face& face) {
            if (face.seed == 0) face.seed = hash2i(static_cast<std::int32_t>(entity.index), 543, 1) | 1u;
            face.update(dt);
            AnimationOverlay* overlay = registry.tryGet<AnimationOverlay>(entity);
            if (!overlay) overlay = &registry.add<AnimationOverlay>(entity);
            applyFace(face.rig, face.mix(), face.lids(), face.eyes(), *overlay);
        });
    }

    void addFaceSystem(World& world) {
        world.addSystem(SystemPhase::Update, "faces",
                        [](World& w, float dt) { updateFaces(w.registry(), dt); });
    }

} // namespace mge
