#include <mge/core/2d/DragonBones.h>

#include <mge/core/AssetManager.h>
#include <mge/core/Assets.h>
#include <mge/core/Json.h>
#include <mge/core/Log.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

namespace mge {

    namespace {
        constexpr float kPi = 3.14159265358979f;
        constexpr float kDegrees = kPi / 180.0f;

        using json::Value;

        float wrapAngle(float angle) {
            return std::remainder(angle, 2.0f * kPi);
        }
        float numberOf(const Value& value, std::string_view key, float fallback) {
            const double number = value.number(key, static_cast<double>(fallback));
            return std::isfinite(number) ? static_cast<float>(number) : fallback;
        }

        // `transform` of bones and displays: two angles, one for each axis
        struct Placement {
            glm::vec2 position{0.0f};
            float rotation = 0.0f;
            float skew = 0.0f; // Of the y axis, on top of the rotation
            glm::vec2 scale{1.0f};

            glm::mat3x2 matrix() const {
                glm::mat3x2 m = affine2D(position, rotation, scale);
                m[1] = glm::vec2(-std::sin(rotation + skew), std::cos(rotation + skew)) * scale.y;
                return m;
            }
        };
        Placement placementOf(const Value& value) {
            Placement p;
            p.position = {numberOf(value, "x", 0.0f), numberOf(value, "y", 0.0f)};
            if (value.contains("rotate") || value.contains("skew")) {
                p.rotation = wrapAngle(numberOf(value, "rotate", 0.0f) * kDegrees);
                p.skew = wrapAngle(numberOf(value, "skew", 0.0f) * kDegrees);
            } else {
                p.rotation = wrapAngle(numberOf(value, "skY", 0.0f) * kDegrees);
                p.skew = wrapAngle(numberOf(value, "skX", 0.0f) * kDegrees - p.rotation);
            }
            p.scale = {numberOf(value, "scX", 1.0f), numberOf(value, "scY", 1.0f)};
            return p;
        }

        glm::vec4 colorOf(const Value& value) {
            return glm::vec4(numberOf(value, "rM", 100.0f), numberOf(value, "gM", 100.0f),
                             numberOf(value, "bM", 100.0f), numberOf(value, "aM", 100.0f)) *
                   0.01f;
        }

        glm::mat3x2 matrixAt(const Value& list, std::size_t first) {
            glm::mat3x2 m(1.0f);
            for (std::size_t i = 0; i < 6 && first + i < list.size(); ++i)
                m[static_cast<int>(i / 2)][static_cast<int>(i % 2)] =
                    static_cast<float>(list[first + i].asNumber());
            return m;
        }

        // How far a key has gone towards the next one, 0..1 → 0..1 (or a bit beyond)
        class Easing {
        public:
            explicit Easing(const Value& frame) {
                const Value& curve = frame["curve"];
                if (curve.isArray() && curve.size() >= 4) {
                    // Control points of beziers one after another, from (0, 0) to (1, 1)
                    m_curve.push_back({0.0f, 0.0f});
                    for (std::size_t i = 0; i + 1 < curve.size(); i += 2)
                        m_curve.push_back({static_cast<float>(curve[i].asNumber()),
                                           static_cast<float>(curve[i + 1].asNumber())});
                    if (m_curve.size() % 3 != 1) m_curve.push_back({1.0f, 1.0f});
                    m_curve.resize(m_curve.size() - (m_curve.size() - 1) % 3);
                    m_moves = true;
                } else if (const Value& easing = frame["tweenEasing"]; easing.isNumber()) {
                    m_easing = static_cast<float>(easing.asNumber());
                    m_moves = m_easing > -2.0f && std::isfinite(m_easing);
                }
            }

            bool moves() const { return m_moves; } // Otherwise the value jumps at the next key
            bool straight() const { return m_curve.empty() && m_easing == 0.0f; }
            float at(float t) const {
                if (!m_curve.empty()) return onCurve(t);
                float eased = t;
                float amount = m_easing;
                if (m_easing < 0.0f) {
                    eased = t * t;
                    amount = -m_easing;
                } else if (m_easing <= 1.0f) {
                    eased = 1.0f - (1.0f - t) * (1.0f - t);
                } else {
                    eased = 0.5f * (1.0f - std::cos(t * kPi));
                    amount = m_easing - 1.0f;
                }
                return t + (eased - t) * amount;
            }

        private:
            float onCurve(float x) const {
                std::size_t part = 0;
                while (part + 4 < m_curve.size() && m_curve[part + 3].x < x) part += 3;
                const auto point = [&](float t) {
                    const float u = 1.0f - t;
                    return u * u * u * m_curve[part] + 3.0f * u * u * t * m_curve[part + 1] +
                           3.0f * u * t * t * m_curve[part + 2] + t * t * t * m_curve[part + 3];
                };
                float low = 0.0f;
                float high = 1.0f;
                for (int i = 0; i < 16; ++i) {
                    const float middle = 0.5f * (low + high);
                    (point(middle).x < x ? low : high) = middle;
                }
                return point(0.5f * (low + high)).y;
            }

            std::vector<glm::vec2> m_curve;
            float m_easing = 0.0f;
            bool m_moves = false;
        };

        // The keys of one value over a clip, with everything that isn't a straight line cut into some
        template <typename T> struct Keys {
            std::vector<float> times;
            std::vector<T> values;
        };
        struct Timing {
            float frames = 1.0f;  // Of the clip
            float seconds = 1.0f; // Of one frame
            bool loop = true;
        };

        // read(frame, index) → T; mix(a, b, t) → T; pieces(a, b) = at least this many straight pieces
        template <typename T, typename Read, typename Mix, typename Pieces>
        Keys<T> readKeys(const Value& frames, const Timing& timing, Read read, Mix mix, Pieces pieces) {
            Keys<T> keys;
            const Value::Array& list = frames.asArray();
            std::vector<T> values;
            for (std::size_t i = 0; i < list.size(); ++i) values.push_back(read(list[i], i));
            float start = 0.0f;
            const auto add = [&](float frame, const T& value) {
                keys.times.push_back(frame * timing.seconds);
                keys.values.push_back(value);
            };
            for (std::size_t i = 0; i < list.size(); ++i) {
                const bool last = i + 1 == list.size();
                if (start > timing.frames) break;
                add(start, values[i]);
                // The last key goes to the first one if the clip turns around and there is time left
                if (last && (i == 0 || !timing.loop)) break;
                const float length =
                    last ? timing.frames - start : std::max(numberOf(list[i], "duration", 1.0f), 0.0f);
                if (length <= 0.0f) continue;
                const T& next = values[last ? 0 : i + 1];
                const Easing easing(list[i]);
                if (!easing.moves()) {
                    if (!last) add(start + length, values[i]); // Then the next key at the same time
                } else {
                    const int cuts =
                        std::max(easing.straight() ? 1 : static_cast<int>(std::clamp(length, 4.0f, 12.0f)),
                                 pieces(values[i], next));
                    for (int c = 1; c < cuts; ++c) {
                        const float t = static_cast<float>(c) / static_cast<float>(cuts);
                        add(start + length * t, mix(values[i], next, easing.at(t)));
                    }
                    if (last) add(timing.frames, next);
                }
                start += length;
            }
            return keys;
        }

        class Reader {
        public:
            std::optional<Rig2D> read(std::string_view skeleton, std::string_view atlas,
                                      std::string_view wanted, std::string* error) {
                const json::ParseResult file = json::parse(skeleton);
                if (!file) return fail(error, "the skeleton isn't JSON: " + file.error);
                const Value& data = *file.value;
                const Value* armature = nullptr;
                for (const Value& found : data["armature"].asArray()) {
                    if (!wanted.empty() && found.string("name") != wanted) continue;
                    armature = &found;
                    break;
                }
                if (!armature)
                    return fail(error, wanted.empty() ? std::string("there is no armature in it")
                                                      : "there is no armature '" + std::string(wanted) + "'");

                json::ParseResult atlasFile;
                if (!atlas.empty()) {
                    atlasFile = json::parse(atlas);
                    if (!atlasFile) return fail(error, "the atlas isn't JSON: " + atlasFile.error);
                    readAtlas(*atlasFile.value);
                } else {
                    readAtlas(data["textureAtlas"][std::size_t{0}]);
                }

                m_rig.name = armature->string("name");
                m_rate = numberOf(*armature, "frameRate", numberOf(data, "frameRate", 24.0f));
                if (!(m_rate > 0.0f)) m_rate = 24.0f;
                readBones(*armature);
                readSlots(*armature);
                for (const Value& skin : (*armature)["skin"].asArray()) readSkin(skin);
                for (const Value& clip : (*armature)["animation"].asArray()) readClip(clip);
                m_rig.defaultClip = m_rig.clips.empty() ? -1 : 0;
                for (const Value& action : (*armature)["defaultActions"].asArray())
                    if (const int clip = m_rig.findClip(action.string("gotoAndPlay")); clip >= 0)
                        m_rig.defaultClip = clip;

                std::string wrong;
                if (!m_rig.finish(&wrong)) return fail(error, wrong);
                if (!m_missing.empty()) {
                    std::string list;
                    for (const std::string& what : m_missing) list += (list.empty() ? "" : ", ") + what;
                    MGE_LOG_WARN("Rig2D", "'", m_rig.name, "': left out: ", list);
                }
                return std::move(m_rig);
            }

        private:
            struct Region {
                glm::vec2 position{0.0f}, size{0.0f};   // In the atlas
                glm::vec2 frame{0.0f}, frameSize{0.0f}; // The untrimmed picture; the frame starts at `frame`
                bool turned = false;
            };

            static std::nullopt_t fail(std::string* error, std::string what) {
                if (error) *error = std::move(what);
                return std::nullopt;
            }
            void leaveOut(std::string what) { m_missing.insert(std::move(what)); }

            void readAtlas(const Value& atlas) {
                m_rig.texture = atlas.string("imagePath");
                m_atlasSize = {numberOf(atlas, "width", 0.0f), numberOf(atlas, "height", 0.0f)};
                const float scale = numberOf(atlas, "scale", 1.0f);
                m_atlasScale = scale > 0.0f ? 1.0f / scale : 1.0f;
                for (const Value& picture : atlas["SubTexture"].asArray()) {
                    Region region;
                    region.position = {numberOf(picture, "x", 0.0f), numberOf(picture, "y", 0.0f)};
                    region.size = {numberOf(picture, "width", 0.0f), numberOf(picture, "height", 0.0f)};
                    region.turned = picture.boolean("rotated");
                    region.frame = {numberOf(picture, "frameX", 0.0f), numberOf(picture, "frameY", 0.0f)};
                    region.frameSize = {numberOf(picture, "frameWidth", -1.0f),
                                        numberOf(picture, "frameHeight", -1.0f)};
                    if (!(region.frameSize.x > 0.0f && region.frameSize.y > 0.0f)) {
                        region.frame = glm::vec2(0.0f);
                        region.frameSize =
                            region.turned ? glm::vec2(region.size.y, region.size.x) : region.size;
                    }
                    // Without the size of the picture, that of what is in it
                    if (atlas["width"].asNumber() <= 0.0 || atlas["height"].asNumber() <= 0.0)
                        m_atlasSize = glm::max(m_atlasSize, region.position + region.size);
                    m_regions[picture.string("name")] = region;
                }
            }

            // From the picture's own (0, 0)..(1, 1), y down, to the uvs of the atlas, v up
            glm::vec2 atlasUv(const Region& region, const glm::vec2& uv) const {
                const glm::vec2 inside = region.turned ? glm::vec2(1.0f - uv.y, uv.x) : uv;
                const glm::vec2 pixel = region.position + inside * region.size;
                return {pixel.x / m_atlasSize.x, 1.0f - pixel.y / m_atlasSize.y};
            }

            void readBones(const Value& armature) {
                const Value::Array& bones = armature["bone"].asArray();
                std::vector<Joint> joints(bones.size());
                m_rig.lengths.resize(bones.size());
                for (std::size_t i = 0; i < bones.size(); ++i) {
                    joints[i].name = bones[i].string("name");
                    m_joints.emplace(joints[i].name, static_cast<int>(i));
                }
                for (std::size_t i = 0; i < bones.size(); ++i) {
                    const Value& bone = bones[i];
                    if (bone.string("type") == "surface") leaveOut("surfaces");
                    if (!bone.boolean("inheritRotation", true) || !bone.boolean("inheritScale", true) ||
                        !bone.boolean("inheritTranslation", true))
                        leaveOut("bones that don't follow all of their parent's movement");
                    joints[i].parent = jointOf(bone.string("parent"));
                    if (joints[i].parent == static_cast<int>(i)) joints[i].parent = -1;
                    Placement p = placementOf(bone["transform"]);
                    if (std::abs(p.skew) > kPi * 0.5f) { // A mirrored bone
                        p.scale.y = -p.scale.y;
                        p.skew = wrapAngle(p.skew - kPi);
                    }
                    if (std::abs(p.skew) > 1.0f * kDegrees) leaveOut("slanted bones");
                    joints[i].rest.position = glm::vec3(p.position, 0.0f);
                    joints[i].rest.rotation = rotationFromAngle2D(p.rotation);
                    joints[i].rest.scale = glm::vec3(p.scale, 1.0f);
                    m_rest.push_back(p);
                    m_rig.lengths[i] = numberOf(bone, "length", 0.0f);
                }
                m_rig.skeleton = Skeleton(std::move(joints));
                for (const Value& ik : armature["ik"].asArray()) {
                    RigGoal2D goal;
                    goal.joint = jointOf(ik.string("bone"));
                    goal.targetJoint = jointOf(ik.string("target"));
                    if (goal.joint < 0 || goal.targetJoint < 0) continue;
                    goal.twoBones = ik.integer("chain", 0) > 0;
                    goal.bendPositive = ik.boolean("bendPositive", true);
                    goal.weight = numberOf(ik, "weight", 1.0f);
                    m_rig.goals.push_back(goal);
                }
            }

            int jointOf(const std::string& name) const {
                const auto found = m_joints.find(name);
                return found == m_joints.end() ? -1 : found->second;
            }

            void readSlots(const Value& armature) {
                for (const Value& slot : armature["slot"].asArray()) {
                    RigSlot2D out;
                    out.name = slot.string("name");
                    out.joint = std::max(jointOf(slot.string("parent")), 0);
                    out.color = colorOf(slot["color"]);
                    out.shown = slot.integer("displayIndex", 0);
                    const std::string blend = slot.string("blendMode", "normal");
                    if (blend != "normal") leaveOut("blend mode '" + blend + "'");
                    if (colorAdds(slot["color"])) leaveOut("colours that add");
                    m_rig.slots.push_back(std::move(out));
                }
            }

            static bool colorAdds(const Value& color) {
                for (const char* key : {"aO", "rO", "gO", "bO"})
                    if (color.number(key) != 0.0) return true;
                return false;
            }

            void readSkin(const Value& skin) {
                RigSkin2D out;
                out.name = skin.string("name", "default");
                if (out.name.empty()) out.name = "default";
                out.pieces.resize(m_rig.slots.size());
                for (const Value& slot : skin["slot"].asArray()) {
                    const int index = m_rig.findSlot(slot.string("name"));
                    if (index < 0) continue;
                    const Value& displays = slot["display"];
                    for (const Value& display : displays.asArray()) {
                        const int piece = readDisplay(display, displays);
                        out.pieces[std::size_t(index)].push_back(piece);
                        if (piece < 0) continue;
                        m_meshes[{out.name, m_rig.slots[std::size_t(index)].name, display.string("name")}] =
                            piece;
                    }
                }
                m_rig.skins.push_back(std::move(out));
            }

            int readDisplay(const Value& display, const Value& all) {
                const std::string type = display.string("type", "image");
                if (type == "boundingBox") return -1; // Not to be seen
                if (type != "image" && type != "mesh") {
                    leaveOut("displays of type '" + type + "'");
                    return -1;
                }
                const std::string name = display.string("name");
                const std::string path = display.string("path", name);
                const auto region = m_regions.find(path);
                if (region == m_regions.end()) {
                    leaveOut("the picture '" + path + "', which isn't in the atlas");
                    return -1;
                }
                RigPiece2D piece = type == "mesh" ? readMesh(display, all, region->second)
                                                  : readImage(display, region->second);
                piece.name = name;
                if (piece.vertices.empty()) return -1;
                m_rig.pieces.push_back(std::move(piece));
                return static_cast<int>(m_rig.pieces.size()) - 1;
            }

            RigPiece2D readImage(const Value& display, const Region& region) {
                RigPiece2D piece;
                const Value& pivot = display["pivot"];
                const glm::vec2 centre(numberOf(pivot, "x", 0.5f), numberOf(pivot, "y", 0.5f));
                const glm::vec2 origin = -(centre * region.frameSize + region.frame);
                const glm::vec2 size = region.turned ? glm::vec2(region.size.y, region.size.x) : region.size;
                const glm::mat3x2 place = placementOf(display["transform"]).matrix();
                for (const glm::vec2& corner :
                     {glm::vec2(0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(1.0f), glm::vec2(0.0f, 1.0f)}) {
                    piece.vertices.push_back(
                        transformPoint2D(place, (origin + corner * size) * m_atlasScale));
                    piece.uvs.push_back(atlasUv(region, corner));
                }
                piece.indices = {0, 1, 2, 0, 2, 3};
                m_spaces.push_back(place);
                return piece;
            }

            RigPiece2D readMesh(const Value& display, const Value& all, const Region& region) {
                // With `share` its shape is that of another mesh of the slot
                const Value* shape = &display;
                if (const std::string shared = display.string("share"); !shared.empty())
                    for (const Value& other : all.asArray())
                        if (other.string("name") == shared && !other.contains("share")) shape = &other;

                RigPiece2D piece;
                const Value& vertices = (*shape)["vertices"];
                const Value& uvs = (*shape)["uvs"];
                const std::size_t count = std::min(vertices.size(), uvs.size()) / 2;
                const auto pointAt = [](const Value& list, std::size_t i) {
                    return glm::vec2(static_cast<float>(list[i * 2].asNumber()),
                                     static_cast<float>(list[i * 2 + 1].asNumber()));
                };
                if (count == 0 || count > 65535) {
                    leaveOut("a mesh without vertices");
                    return {};
                }
                const Value& weights = (*shape)["weights"];
                const bool skinned = weights.size() > 0;
                const glm::mat3x2 place =
                    skinned ? matrixAt((*shape)["slotPose"], 0) : placementOf(display["transform"]).matrix();
                for (std::size_t i = 0; i < count; ++i) {
                    piece.vertices.push_back(transformPoint2D(place, pointAt(vertices, i)));
                    piece.uvs.push_back(atlasUv(region, pointAt(uvs, i)));
                }
                for (const Value& index : (*shape)["triangles"].asArray()) {
                    if (index.asInt(-1) < 0 || static_cast<std::size_t>(index.asInt()) >= count) {
                        leaveOut("a mesh with a triangle that has no vertices");
                        return {};
                    }
                    piece.indices.push_back(static_cast<std::uint16_t>(index.asInt()));
                }
                piece.indices.resize(piece.indices.size() / 3 * 3);
                if (skinned && !readWeights(*shape, piece)) return {};
                m_spaces.push_back(place);
                return piece;
            }

            bool readWeights(const Value& shape, RigPiece2D& piece) {
                std::map<int, std::uint8_t> binds; // By number of the bone in the file
                const Value& poses = shape["bonePose"];
                for (std::size_t i = 0; i + 6 < poses.size() && piece.binds.size() < 255; i += 7) {
                    const int joint = poses[i].asInt(-1);
                    if (joint < 0 || joint >= m_rig.skeleton.jointCount()) continue;
                    binds[joint] = static_cast<std::uint8_t>(piece.binds.size());
                    piece.binds.push_back({joint, inverse2D(matrixAt(poses, i + 1))});
                }
                const Value& weights = shape["weights"];
                std::size_t at = 0;
                bool follows = !binds.empty();
                for (std::size_t v = 0; v < piece.vertices.size(); ++v) {
                    std::vector<std::pair<float, std::uint8_t>> list;
                    const std::size_t count = static_cast<std::size_t>(std::max(weights[at++].asInt(), 0));
                    for (std::size_t i = 0; i < count && at + 1 < weights.size(); ++i, at += 2) {
                        const auto bind = binds.find(weights[at].asInt(-1));
                        const float weight = static_cast<float>(weights[at + 1].asNumber());
                        if (bind != binds.end() && weight > 0.0f) list.emplace_back(weight, bind->second);
                    }
                    // The four that matter most
                    std::stable_sort(list.begin(), list.end(),
                                     [](const auto& a, const auto& b) { return a.first > b.first; });
                    if (list.size() > 4) list.resize(4);
                    glm::u8vec4 influence(0);
                    glm::vec4 weight(0.0f);
                    float sum = 0.0f;
                    for (std::size_t i = 0; i < list.size(); ++i) {
                        influence[static_cast<int>(i)] = list[i].second;
                        weight[static_cast<int>(i)] = list[i].first;
                        sum += list[i].first;
                    }
                    follows = follows && sum > 0.0f;
                    piece.influences.push_back(influence);
                    piece.weights.push_back(sum > 0.0f ? weight / sum : weight);
                }
                if (!follows) leaveOut("a mesh with vertices that follow no bone");
                return follows;
            }

            void readClip(const Value& animation) {
                AnimationClip clip;
                RigTracks2D tracks;
                clip.name = animation.string("name", "default");
                Timing timing;
                timing.frames = std::max(numberOf(animation, "duration", 1.0f), 1.0f);
                timing.loop = animation.integer("playTimes", 1) == 0;
                const float speed = numberOf(animation, "scale", 1.0f);
                timing.seconds = 1.0f / (m_rate * (speed > 0.0f ? speed : 1.0f));
                clip.duration = timing.frames * timing.seconds;
                tracks.loop = timing.loop;
                tracks.fadeIn = std::max(numberOf(animation, "fadeInTime", 0.0f), 0.0f);

                readEvents(animation["frame"], timing, tracks);
                for (const Value& bone : animation["bone"].asArray())
                    readBoneKeys(bone, timing, clip, tracks);
                for (const Value& slot : animation["slot"].asArray()) readSlotKeys(slot, timing, tracks);
                for (const Value& shape : animation["ffd"].asArray()) readShapeKeys(shape, timing, tracks);
                readOrderKeys(animation["zOrder"]["frame"], timing, tracks);
                if (animation["ik"].size() > 0) leaveOut("IK that changes in a clip");
                if (animation["surface"].size() > 0) leaveOut("surfaces");
                m_rig.clips.push_back(std::move(clip));
                m_rig.tracks.push_back(std::move(tracks));
            }

            static void readEvents(const Value& frames, const Timing& timing, RigTracks2D& tracks) {
                float start = 0.0f;
                for (const Value& frame : frames.asArray()) {
                    const float time = std::min(start, timing.frames) * timing.seconds;
                    for (const char* key : {"event", "sound"})
                        if (std::string name = frame.string(key); !name.empty())
                            tracks.events.push_back({time, std::move(name)});
                    for (const Value& event : frame["events"].asArray())
                        if (std::string name = event.string("name"); !name.empty())
                            tracks.events.push_back({time, std::move(name)});
                    start += numberOf(frame, "duration", 1.0f);
                }
            }

            template <typename T>
            static void addChannel(AnimationClip& clip, int joint, AnimationPath path, const Keys<T>& keys,
                                   glm::vec4 (*value)(const T&)) {
                if (keys.times.empty()) return;
                AnimationChannel channel;
                channel.joint = joint;
                channel.path = path;
                channel.times = keys.times;
                for (const T& key : keys.values) channel.values.push_back(value(key));
                clip.channels.push_back(std::move(channel));
            }

            // Turns are kept as they are, more than a circle too: `ahead` more times around in that direction
            static float untangle(float angle, std::size_t index, float& last, int& ahead, int next) {
                if (index > 0) {
                    if (ahead == 0) {
                        angle = last + wrapAngle(angle - last);
                    } else {
                        if (ahead > 0 ? angle >= last : angle <= last) ahead += ahead > 0 ? -1 : 1;
                        angle += 2.0f * kPi * static_cast<float>(ahead);
                    }
                }
                ahead = next;
                last = angle;
                return angle;
            }

            void readBoneKeys(const Value& bone, const Timing& timing, AnimationClip& clip,
                              RigTracks2D& tracks) {
                const int joint = jointOf(bone.string("name"));
                if (joint < 0) return;
                const Placement rest = m_rest[std::size_t(joint)];
                const auto one = [](const auto&, const auto&) { return 1; };
                const auto between = [](const auto& a, const auto& b, float t) { return a + (b - a) * t; };
                // A joint takes the shorter way between two keys: none is more than a quarter turn from the
                // next
                const auto quarters = [](float a, float b) {
                    const float turns = std::ceil(std::abs(b - a) / (kPi * 0.5f));
                    return turns < 256.0f ? static_cast<int>(turns) : 256;
                };
                const auto asRotation = [](const float& angle) {
                    const glm::quat q = rotationFromAngle2D(angle);
                    return glm::vec4(q.x, q.y, q.z, q.w);
                };
                const auto asPosition = [](const glm::vec2& p) { return glm::vec4(p, 0.0f, 0.0f); };
                const auto asScale = [](const glm::vec2& s) { return glm::vec4(s, 1.0f, 0.0f); };
                float last = 0.0f;
                int ahead = 0;

                // Old files have all of a bone in one list, new ones a list for each thing
                const bool old = bone["frame"].size() > 0;
                const Value& moves = old ? bone["frame"] : bone["translateFrame"];
                const Value& turns = old ? bone["frame"] : bone["rotateFrame"];
                const Value& sizes = old ? bone["frame"] : bone["scaleFrame"];
                const auto position = [&](const Value& frame, std::size_t) {
                    const Value& from = old ? frame["transform"] : frame;
                    return rest.position + glm::vec2(numberOf(from, "x", 0.0f), numberOf(from, "y", 0.0f));
                };
                const auto rotation = [&](const Value& frame, std::size_t index) {
                    Placement p;
                    if (old) {
                        p = placementOf(frame["transform"]);
                    } else {
                        p.rotation = numberOf(frame, "rotate", 0.0f) * kDegrees;
                        p.skew = numberOf(frame, "skew", 0.0f) * kDegrees;
                    }
                    if (std::abs(wrapAngle(p.skew)) > 1.0f * kDegrees) leaveOut("slanted bones");
                    const int next = frame.integer(old ? "tweenRotate" : "clockwise", 0);
                    return rest.rotation + untangle(p.rotation, index, last, ahead, next);
                };
                const auto scale = [&](const Value& frame, std::size_t) {
                    const Value& from = old ? frame["transform"] : frame;
                    const char* x = old ? "scX" : "x";
                    const char* y = old ? "scY" : "y";
                    return rest.scale * glm::vec2(numberOf(from, x, 1.0f), numberOf(from, y, 1.0f));
                };
                addChannel<glm::vec2>(clip, joint, AnimationPath::Translation,
                                      readKeys<glm::vec2>(moves, timing, position, between, one), asPosition);
                addChannel<float>(clip, joint, AnimationPath::Rotation,
                                  readKeys<float>(turns, timing, rotation, between, quarters), asRotation);
                addChannel<glm::vec2>(clip, joint, AnimationPath::Scale,
                                      readKeys<glm::vec2>(sizes, timing, scale, between, one), asScale);
                readEvents(bone["frame"], timing, tracks);
            }

            void readSlotKeys(const Value& slot, const Timing& timing, RigTracks2D& tracks) {
                const int index = m_rig.findSlot(slot.string("name"));
                if (index < 0) return;
                const Value& shown = slot.contains("displayFrame") ? slot["displayFrame"] : slot["frame"];
                RigTracks2D::Pieces pieces;
                pieces.slot = index;
                float start = 0.0f;
                for (const Value& frame : shown.asArray()) {
                    pieces.times.push_back(start * timing.seconds);
                    pieces.shown.push_back(frame.contains("value") ? frame.integer("value")
                                                                   : frame.integer("displayIndex", 0));
                    start += std::max(numberOf(frame, "duration", 1.0f), 0.0f);
                }
                if (!pieces.times.empty()) tracks.pieces.push_back(std::move(pieces));
                readEvents(shown, timing, tracks);

                const Value& tinted = slot.contains("colorFrame") ? slot["colorFrame"] : slot["frame"];
                bool changes = slot.contains("colorFrame");
                const auto color = [&](const Value& frame, std::size_t) {
                    const Value& value = frame.contains("value") ? frame["value"] : frame["color"];
                    if (value.isObject() && value.size() > 0) changes = true;
                    if (colorAdds(value)) leaveOut("colours that add");
                    return colorOf(value);
                };
                Keys<glm::vec4> colors = readKeys<glm::vec4>(
                    tinted, timing, color,
                    [](const glm::vec4& a, const glm::vec4& b, float t) { return glm::mix(a, b, t); },
                    [](const glm::vec4&, const glm::vec4&) { return 1; });
                if (changes && !colors.times.empty())
                    tracks.colors.push_back({index, std::move(colors.times), std::move(colors.values)});
            }

            void readShapeKeys(const Value& shape, const Timing& timing, RigTracks2D& tracks) {
                const auto mesh = m_meshes.find(
                    {shape.string("skin", "default"), shape.string("slot"), shape.string("name")});
                if (mesh == m_meshes.end()) return;
                const std::size_t piece = static_cast<std::size_t>(mesh->second);
                const std::size_t count = m_rig.pieces[piece].vertices.size();
                const glm::mat3x2& space = m_spaces[piece];
                using Offsets = std::vector<glm::vec2>;
                const auto offsets = [&](const Value& frame, std::size_t) {
                    Offsets out(count, glm::vec2(0.0f));
                    const Value& list = frame["vertices"];
                    const std::size_t first = static_cast<std::size_t>(std::max(frame.integer("offset"), 0));
                    for (std::size_t i = 0; i < list.size() && (first + i) / 2 < count; ++i)
                        out[(first + i) / 2][static_cast<int>((first + i) % 2)] =
                            static_cast<float>(list[i].asNumber());
                    for (glm::vec2& offset : out) offset = space[0] * offset.x + space[1] * offset.y;
                    return out;
                };
                const Keys<Offsets> keys = readKeys<Offsets>(
                    shape["frame"], timing, offsets,
                    [](const Offsets& a, const Offsets& b, float t) {
                        Offsets out(a.size());
                        for (std::size_t i = 0; i < a.size(); ++i) out[i] = glm::mix(a[i], b[i], t);
                        return out;
                    },
                    [](const Offsets&, const Offsets&) { return 1; });
                if (keys.times.empty()) return;
                RigTracks2D::Deform track;
                track.piece = mesh->second;
                track.times = keys.times;
                for (const Offsets& key : keys.values)
                    track.offsets.insert(track.offsets.end(), key.begin(), key.end());
                tracks.deforms.push_back(std::move(track));
            }

            // Pairs: this slot goes so many places forward. The rest keep their order around them
            void readOrderKeys(const Value& frames, const Timing& timing, RigTracks2D& tracks) {
                const std::size_t count = m_rig.slots.size();
                float start = 0.0f;
                for (const Value& frame : frames.asArray()) {
                    std::vector<int> order(count, -1);
                    std::vector<bool> moved(count, false);
                    const Value& pairs = frame["zOrder"];
                    for (std::size_t i = 0; i + 1 < pairs.size(); i += 2) {
                        const int slot = pairs[i].asInt(-1);
                        const std::int64_t place = std::int64_t{slot} + pairs[i + 1].asInt();
                        if (slot < 0 || place < 0 || static_cast<std::size_t>(slot) >= count ||
                            static_cast<std::size_t>(place) >= count || order[std::size_t(place)] >= 0 ||
                            moved[std::size_t(slot)])
                            continue;
                        order[std::size_t(place)] = slot;
                        moved[std::size_t(slot)] = true;
                    }
                    std::size_t next = 0;
                    tracks.order.times.push_back(start * timing.seconds);
                    for (const int slot : order) {
                        if (slot < 0)
                            while (moved[next]) ++next;
                        tracks.order.slots.push_back(
                            static_cast<std::uint16_t>(slot < 0 ? next++ : std::size_t(slot)));
                    }
                    start += std::max(numberOf(frame, "duration", 1.0f), 0.0f);
                }
                if (count == 0) tracks.order = {};
            }

            Rig2D m_rig;
            float m_rate = 24.0f;
            float m_atlasScale = 1.0f;
            glm::vec2 m_atlasSize{0.0f};
            std::map<std::string, Region> m_regions;
            std::map<std::string, int> m_joints;
            std::vector<Placement> m_rest;     // By joint
            std::vector<glm::mat3x2> m_spaces; // By piece: from the file's vertices to its own
            std::map<std::array<std::string, 3>, int> m_meshes; // Skin, slot, display → piece
            std::set<std::string> m_missing;
        };
    } // namespace

    std::optional<Rig2D> parseDragonBones(std::string_view skeleton, std::string_view atlas,
                                          std::string_view armature, std::string* error) {
        return Reader().read(skeleton, atlas, armature, error);
    }

    std::optional<Rig2D> loadRig2D(const std::filesystem::path& path, std::string_view armature) {
        const auto readText = [](const std::filesystem::path& file) {
            const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(file);
            return bytes ? std::optional<std::string>(std::string(bytes->begin(), bytes->end()))
                         : std::nullopt;
        };
        const std::optional<std::string> skeleton = readText(path);
        if (!skeleton) {
            MGE_LOG_ERROR("Rig2D", "Can't read ", path.generic_string());
            return std::nullopt;
        }
        // hero_ske.json, hero_tex.json; without that ending, its picture must be in the same file
        std::string stem = path.stem().string();
        const std::string ending = "_ske";
        std::optional<std::string> atlas;
        if (stem.size() > ending.size() &&
            stem.compare(stem.size() - ending.size(), ending.size(), ending) == 0)
            atlas =
                readText(path.parent_path() / (stem.substr(0, stem.size() - ending.size()) + "_tex.json"));
        std::string error;
        std::optional<Rig2D> rig =
            parseDragonBones(*skeleton, atlas ? *atlas : std::string(), armature, &error);
        if (!rig) {
            MGE_LOG_ERROR("Rig2D", path.generic_string(), ": ", error);
            return std::nullopt;
        }
        if (!rig->texture.empty()) {
            // From the asset root, as the loaders of textures want it, also when the AssetManager asks
            std::filesystem::path folder = path.parent_path();
            if (folder.is_absolute()) {
                const std::filesystem::path inside = folder.lexically_relative(assetRoot());
                if (!inside.empty() && *inside.begin() != "..") folder = inside;
            }
            rig->texture = (folder / rig->texture).lexically_normal().generic_string();
        }
        return rig;
    }

    void registerRig2DLoader(AssetManager& assets) {
        AssetLoader<Rig2D> loader;
        loader.read = [](const std::filesystem::path& path) { return loadRig2D(path); };
        assets.registerLoader(std::move(loader));
    }

} // namespace mge
