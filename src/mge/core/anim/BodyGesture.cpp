#include <mge/core/anim/BodyGesture.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>
#include <mge/core/anim/AnimJson.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <utility>

#include <glm/gtc/quaternion.hpp>

namespace mge {

    using anim_detail::fail;
    using anim_detail::finite;
    using anim_detail::readVec3;
    using anim_detail::writeVec3;

    namespace {
        constexpr const char* kBlends[] = {"replace", "additive", "additiveFromRest"};

        float smooth(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        glm::vec3 degreesAt(const std::vector<BodyGesture::Key>& keys, float time) {
            if (keys.empty()) return glm::vec3(0.0f);
            const auto next =
                std::upper_bound(keys.begin(), keys.end(), time,
                                 [](float t, const BodyGesture::Key& key) { return t < key.time; });
            if (next == keys.begin()) return keys.front().degrees;
            if (next == keys.end()) return keys.back().degrees;
            const BodyGesture::Key& from = *(next - 1);
            return glm::mix(from.degrees, next->degrees,
                            smooth((time - from.time) / (next->time - from.time)));
        }

        bool readTurns(const json::Value& value, const std::string& path, BodyGesture& out,
                       std::string* error) {
            if (!value.isObject()) return fail(error, path + ": expected an object");
            for (const auto& [joint, list] : value.asObject()) {
                const std::string here = path + "/" + joint;
                if (!list.isArray()) return fail(error, here + ": expected a list of keys");
                BodyGesture::Turn turn{joint, {}};
                for (std::size_t i = 0; i < list.size(); ++i) {
                    const json::Value& item = list[i];
                    BodyGesture::Key key;
                    if (!item.isArray() || item.size() != 2 || !finite(item[0]) ||
                        !readVec3(item[1], key.degrees))
                        return fail(error, here + "/" + std::to_string(i) +
                                               ": expected [seconds, [x, y, z] degrees]");
                    key.time = float(item[0].asNumber());
                    if (key.time < (turn.keys.empty() ? 0.0f : turn.keys.back().time))
                        return fail(error, here + "/" + std::to_string(i) + ": it comes before the last one");
                    turn.keys.push_back(key);
                }
                out.turns.push_back(std::move(turn));
            }
            return true;
        }

        bool readGesture(const json::Value& value, const std::string& path, BodyGesture& out,
                         std::string* error) {
            if (!value.isObject()) return fail(error, path + ": expected an object");
            for (const auto& [name, item] : value.asObject()) {
                const std::string here = path + "/" + name;
                float* number = name == "in"        ? &out.fadeIn
                                : name == "out"     ? &out.fadeOut
                                : name == "seconds" ? &out.seconds
                                : name == "speed"   ? &out.speed
                                : name == "weight"  ? &out.weight
                                                    : nullptr;
                if (number) {
                    if (!finite(item) || item.asNumber() < 0.0)
                        return fail(error, here + ": expected a number from 0 up");
                    *number = float(item.asNumber());
                } else if (name == "clip" || name == "joint") {
                    if (!item.isString()) return fail(error, here + ": expected a name");
                    (name == "clip" ? out.clip : out.joint) = item.asString();
                } else if (name == "blend") {
                    const auto known = std::find(std::begin(kBlends), std::end(kBlends), item.asString());
                    if (known == std::end(kBlends))
                        return fail(error,
                                    here + R"(: expected "replace", "additive" or "additiveFromRest")");
                    out.blend = static_cast<LayerBlend>(known - std::begin(kBlends));
                } else if (name == "turns") {
                    if (!readTurns(item, here, out, error)) return false;
                } else {
                    return fail(error, here + ": unknown member");
                }
            }
            if (out.clip.empty() && out.turns.empty())
                return fail(error, path + ": it needs a \"clip\" or \"turns\"");
            return true;
        }
    } // namespace

    // ---- What there is ----

    BodyGesture BodyGesture::fromClip(std::string clip, std::string joint, LayerBlend blend) {
        BodyGesture out;
        out.clip = std::move(clip);
        out.joint = std::move(joint);
        out.blend = blend;
        return out;
    }

    float BodyGesture::duration() const {
        if (seconds > 0.0f) return seconds;
        float last = 0.0f;
        for (const Turn& turn : turns)
            if (!turn.keys.empty()) last = std::max(last, turn.keys.back().time);
        return last;
    }

    GestureLibrary GestureLibrary::basic(const std::string& head, const std::string& shoulderLeft,
                                         const std::string& shoulderRight) {
        GestureLibrary out;
        const auto add = [&](const char* name, const std::string& joint, std::vector<BodyGesture::Key> keys) {
            if (joint.empty()) return;
            out.gestures[name].turns.push_back({joint, std::move(keys)});
        };
        const glm::vec3 none(0.0f);
        add("nod", head,
            {{0.0f, none}, {0.2f, {13, 0, 0}}, {0.42f, {-2, 0, 0}}, {0.62f, {8, 0, 0}}, {0.9f, none}});
        add("shake", head,
            {{0.0f, none},
             {0.18f, {2, 15, 0}},
             {0.42f, {3, -15, 0}},
             {0.66f, {3, 11, 0}},
             {0.88f, {2, -7, 0}},
             {1.1f, none}});
        add("tilt", head, {{0.0f, none}, {0.35f, {3, 4, 12}}, {1.2f, {3, 4, 12}}, {1.65f, none}});
        if (!shoulderLeft.empty() || !shoulderRight.empty()) {
            add("shrug", shoulderLeft, {{0.0f, none}, {0.3f, {0, 0, 17}}, {0.75f, {0, 0, 15}}, {1.2f, none}});
            add("shrug", shoulderRight,
                {{0.0f, none}, {0.3f, {0, 0, -17}}, {0.75f, {0, 0, -15}}, {1.2f, none}});
            add("shrug", head, {{0.0f, none}, {0.35f, {-3, 0, 6}}, {0.75f, {-3, 0, 6}}, {1.25f, none}});
        }
        return out;
    }

    void GestureLibrary::useClips(const std::vector<AnimationClip>& clips) {
        for (auto& [name, gesture] : gestures) {
            if (gesture.clip.empty() || gesture.seconds > 0.0f) continue;
            const auto clip =
                std::find_if(clips.begin(), clips.end(),
                             [&g = gesture](const AnimationClip& c) { return c.name == g.clip; });
            if (clip == clips.end())
                MGE_LOG_WARN("Gestures", "the gesture \"", name, "\" wants the clip \"", gesture.clip,
                             "\", which the model doesn't have");
            else
                gesture.seconds = std::max(gesture.speed > 0.0f ? clip->duration / gesture.speed : 0.0f,
                                           gesture.duration());
        }
    }

    const BodyGesture* GestureLibrary::find(std::string_view name) const {
        const auto found = gestures.find(name);
        return found == gestures.end() ? nullptr : &found->second;
    }

    json::Value GestureLibrary::toJson() const {
        using Object = json::Value::Object;
        using Array = json::Value::Array;
        const BodyGesture plain;
        Object list;
        for (const auto& [name, gesture] : gestures) {
            Object item, turns;
            if (!gesture.clip.empty()) {
                item["clip"] = gesture.clip;
                item["blend"] = kBlends[static_cast<std::size_t>(gesture.blend)];
            }
            if (!gesture.joint.empty()) item["joint"] = gesture.joint;
            for (const BodyGesture::Turn& turn : gesture.turns) {
                Array keys;
                for (const BodyGesture::Key& key : turn.keys)
                    keys.push_back(Array{double(key.time), writeVec3(key.degrees)});
                turns[turn.joint] = std::move(keys);
            }
            if (!turns.empty()) item["turns"] = std::move(turns);
            const auto number = [&](const char* key, float value, float usual) {
                if (value != usual) item[key] = double(value);
            };
            number("in", gesture.fadeIn, plain.fadeIn);
            number("out", gesture.fadeOut, plain.fadeOut);
            number("seconds", gesture.seconds, plain.seconds);
            number("speed", gesture.speed, plain.speed);
            number("weight", gesture.weight, plain.weight);
            list[name] = std::move(item);
        }
        return Object{{"format", "mge-gestures"}, {"gestures", std::move(list)}};
    }

    std::optional<GestureLibrary> GestureLibrary::parse(std::string_view text, std::string* error) {
        const json::ParseResult parsed = json::parse(text);
        if (!parsed) {
            fail(error, parsed.error);
            return std::nullopt;
        }
        const json::Value& value = *parsed.value;
        if (!value.isObject() || value.string("format") != "mge-gestures") {
            fail(error, "not gestures (\"format\": \"mge-gestures\")");
            return std::nullopt;
        }
        for (const auto& [name, unused] : value.asObject()) {
            (void)unused;
            if (name == "format" || name == "gestures") continue;
            fail(error, "/" + name + ": unknown member");
            return std::nullopt;
        }
        if (!value["gestures"].isObject()) {
            fail(error, "/gestures: expected an object");
            return std::nullopt;
        }
        GestureLibrary out;
        for (const auto& [name, item] : value["gestures"].asObject())
            if (!readGesture(item, "/gestures/" + name, out.gestures[name], error)) return std::nullopt;
        return out;
    }

    std::optional<GestureLibrary> GestureLibrary::load(const std::string& path) {
        const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        if (!bytes) {
            MGE_LOG_ERROR("Gestures", "Can't read ", path);
            return std::nullopt;
        }
        std::string error;
        std::optional<GestureLibrary> set =
            parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()}, &error);
        if (!set) MGE_LOG_ERROR("Gestures", path, ": ", error);
        return set;
    }

    void registerBodyGestureLoader(AssetManager& assets) {
        AssetLoader<GestureLibrary> loader;
        loader.read = [](const std::filesystem::path& path) { return GestureLibrary::load(path.string()); };
        assets.registerLoader(std::move(loader));
    }

    // ---- What they do ----

    bool BodyGestures::play(std::string_view name, float weight, float from) {
        const BodyGesture* gesture = library.find(name);
        if (!gesture || gesture->duration() <= 0.0f) {
            MGE_LOG_WARN("Gestures",
                         gesture ? "nobody has said how long it takes (useClips): \"" : "unknown gesture \"",
                         name, "\"");
            return false;
        }
        stop(name); // The one before fades out while this one comes in
        m_playing.push_back({std::string(name), weight, from, -1.0f});
        return true;
    }

    void BodyGestures::stop(std::string_view name) {
        for (Playing& playing : m_playing)
            if ((name.empty() || playing.name == name) && playing.stopped < 0.0f)
                playing.stopped = playing.time;
    }

    bool BodyGestures::playing(std::string_view name) const {
        return std::any_of(m_playing.begin(), m_playing.end(),
                           [&](const Playing& playing) { return name.empty() || playing.name == name; });
    }

    void BodyGestures::update(float dt) {
        for (Playing& playing : m_playing) playing.time += dt;
        m_playing.erase(std::remove_if(m_playing.begin(), m_playing.end(),
                                       [&](const Playing& playing) {
                                           const BodyGesture* gesture = library.find(playing.name);
                                           return !gesture || playing.time >= gesture->duration() ||
                                                  (playing.stopped >= 0.0f &&
                                                   playing.time >= playing.stopped + gesture->fadeOut);
                                       }),
                        m_playing.end());
    }

    void BodyGestures::apply(AnimationOverlay& overlay) const {
        overlay.clear(OverlaySource::Gesture);
        for (const Playing& playing : m_playing) {
            const BodyGesture* gesture = library.find(playing.name);
            if (!gesture) continue;
            float weight = playing.weight;
            if (playing.stopped >= 0.0f && gesture->fadeOut > 0.0f)
                weight *= 1.0f - smooth((playing.time - playing.stopped) / gesture->fadeOut);
            applyGesture(*gesture, playing.time, weight, overlay);
        }
    }

    void applyGesture(const BodyGesture& gesture, float time, float weight, AnimationOverlay& overlay,
                      OverlaySource source) {
        const float duration = gesture.duration();
        if (time < 0.0f || time >= duration) return;
        weight *= gesture.weight;
        if (gesture.fadeIn > 0.0f) weight *= smooth(time / gesture.fadeIn);
        if (gesture.fadeOut > 0.0f) weight *= smooth((duration - time) / gesture.fadeOut);
        if (weight <= 0.0f) return;
        if (!gesture.clip.empty())
            overlay.play(
                {gesture.clip, time * gesture.speed, false, weight, gesture.joint, source, gesture.blend});
        for (const BodyGesture::Turn& turn : gesture.turns) {
            const glm::vec3 r = glm::radians(degreesAt(turn.keys, time) * weight);
            overlay.addTurn(turn.joint,
                            glm::angleAxis(r.y, glm::vec3(0, 1, 0)) *
                                glm::angleAxis(r.x, glm::vec3(1, 0, 0)) *
                                glm::angleAxis(r.z, glm::vec3(0, 0, 1)),
                            1.0f, source, true);
        }
    }

    void updateBodyGestures(Registry& registry, float dt) {
        registry.each<BodyGestures>([&](Entity entity, BodyGestures& gestures) {
            AnimationOverlay* overlay = registry.tryGet<AnimationOverlay>(entity);
            if (!gestures.playing() && !overlay) return;
            if (!overlay) overlay = &registry.add<AnimationOverlay>(entity);
            gestures.update(dt);
            gestures.apply(*overlay);
        });
    }

    void addBodyGestureSystem(World& world) {
        world.addSystem(SystemPhase::Update, "gestures",
                        [](World& w, float dt) { updateBodyGestures(w.registry(), dt); });
    }

} // namespace mge
