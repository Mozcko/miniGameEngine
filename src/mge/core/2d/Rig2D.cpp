#include <mge/core/2d/Rig2D.h>

#include <mge/core/Jobs.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/anim/AnimatorPose.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cmath>
#include <numeric>

#include <glm/gtc/quaternion.hpp>

namespace mge {

    namespace {
        constexpr float kPi = 3.14159265358979f;
        constexpr float kDefaultFade = 0.15f;
        constexpr std::size_t kMaxFading = 6; // Clips of a layer at the same time

        float wrapAngle(float angle) {
            return std::remainder(angle, 2.0f * kPi);
        }

        glm::mat3x2 localMatrix2D(const Transform& t) {
            // Turned around z only
            const float c = 1.0f - 2.0f * t.rotation.z * t.rotation.z;
            const float s = 2.0f * t.rotation.w * t.rotation.z;
            return {t.scale.x * c, t.scale.x * s, -t.scale.y * s, t.scale.y * c, t.position.x, t.position.y};
        }

        glm::vec2 turnOnly(const glm::mat3x2& m, const glm::vec2& v) {
            return m[0] * v.x + m[1] * v.y;
        }

        // From the joint's space to the rig's
        glm::mat3x2 matrixOf(const Skeleton& skeleton, const Pose& pose, int joint) {
            glm::mat3x2 m(1.0f);
            for (int j = joint; j >= 0; j = skeleton.joint(j).parent)
                m = combine2D(localMatrix2D(pose.local[std::size_t(j)]), m);
            return m;
        }

        // The key in force at `t`, the next one and how far on the way
        struct KeyPosition {
            std::size_t key = 0;
            std::size_t next = 0;
            float blend = 0.0f;
        };
        KeyPosition findKey(const std::vector<float>& times, float t) {
            const auto after = std::upper_bound(times.begin(), times.end(), t);
            if (after == times.begin()) return {};
            KeyPosition at;
            at.key = static_cast<std::size_t>(after - times.begin()) - 1;
            at.next = std::min(at.key + 1, times.size() - 1);
            const float span = times[at.next] - times[at.key];
            if (span > 0.0f) at.blend = (t - times[at.key]) / span;
            return at;
        }

        template <typename T> const T* itemAt(const std::vector<T>& items, int index) {
            if (index < 0 || static_cast<std::size_t>(index) >= items.size()) return nullptr;
            return &items[static_cast<std::size_t>(index)];
        }
        template <typename T> bool isIndex(int index, const std::vector<T>& items) {
            return index >= 0 && static_cast<std::size_t>(index) < items.size();
        }
        template <typename T> int findNamed(const std::vector<T>& items, std::string_view name) {
            for (std::size_t i = 0; i < items.size(); ++i)
                if (items[i].name == name) return static_cast<int>(i);
            return -1;
        }

        void sampleTracks(const Rig2D& rig, int clip, float time, bool loop, int skin, RigPose2D& pose) {
            const RigTracks2D& tracks = rig.tracks[std::size_t(clip)];
            const float t = clipTime(rig.clips[std::size_t(clip)], time, loop);
            for (const RigTracks2D::Pieces& track : tracks.pieces)
                pose.pieces[std::size_t(track.slot)] =
                    rig.pieceOf(skin, track.slot, track.shown[findKey(track.times, t).key]);
            for (const RigTracks2D::Colors& track : tracks.colors) {
                const KeyPosition at = findKey(track.times, t);
                pose.colors[std::size_t(track.slot)] =
                    glm::mix(track.colors[at.key], track.colors[at.next], at.blend);
            }
            for (const RigTracks2D::Deform& track : tracks.deforms) {
                const KeyPosition at = findKey(track.times, t);
                const std::size_t count = rig.pieces[std::size_t(track.piece)].vertices.size();
                const glm::vec2* from = track.offsets.data() + at.key * count;
                const glm::vec2* to = track.offsets.data() + at.next * count;
                glm::vec2* out = pose.deform.data() + rig.deformStart(track.piece);
                for (std::size_t i = 0; i < count; ++i) out[i] = glm::mix(from[i], to[i], at.blend);
            }
            if (!tracks.order.times.empty()) {
                const auto first = tracks.order.slots.begin() +
                                   std::ptrdiff_t(findKey(tracks.order.times, t).key * rig.slots.size());
                std::copy(first, first + std::ptrdiff_t(rig.slots.size()), pose.order.begin());
            }
        }

        std::string checkPiece(const Rig2D& rig, const RigPiece2D& piece) {
            const std::string who = "piece '" + piece.name + "': ";
            if (piece.uvs.size() != piece.vertices.size()) return who + "it needs one uv per vertex";
            if (piece.indices.size() % 3 != 0) return who + "its indices aren't triangles";
            for (const std::uint16_t index : piece.indices)
                if (index >= piece.vertices.size()) return who + "a triangle has a vertex that isn't there";
            if (!piece.skinned()) return {};
            if (piece.binds.size() > 255) return who + "it hangs from more than 255 joints";
            if (piece.influences.size() != piece.vertices.size() ||
                piece.weights.size() != piece.vertices.size())
                return who + "it needs influences and weights for each vertex";
            for (const RigPiece2D::Bind& bind : piece.binds)
                if (!isIndex(bind.joint, rig.skeleton.joints())) return who + "it hangs from no joint";
            for (const glm::u8vec4& influence : piece.influences)
                for (int i = 0; i < 4; ++i)
                    if (influence[i] >= piece.binds.size()) return who + "a vertex follows no joint";
            return {};
        }

        std::string checkTracks(const Rig2D& rig, const RigTracks2D& tracks) {
            const auto times = [](const std::vector<float>& t, std::size_t values, std::size_t perKey) {
                return !t.empty() && std::is_sorted(t.begin(), t.end()) && values == t.size() * perKey;
            };
            for (const RigTracks2D::Pieces& track : tracks.pieces)
                if (!isIndex(track.slot, rig.slots) || !times(track.times, track.shown.size(), 1))
                    return "a track of pieces has no slot, or its keys are wrong";
            for (const RigTracks2D::Colors& track : tracks.colors)
                if (!isIndex(track.slot, rig.slots) || !times(track.times, track.colors.size(), 1))
                    return "a track of colours has no slot, or its keys are wrong";
            for (const RigTracks2D::Deform& track : tracks.deforms)
                if (!isIndex(track.piece, rig.pieces) ||
                    !times(track.times, track.offsets.size(),
                           rig.pieces[std::size_t(track.piece)].vertices.size()))
                    return "a track of shapes has no piece, or its keys are wrong";
            const RigTracks2D::Order& order = tracks.order;
            if (order.times.empty()) return {};
            if (!times(order.times, order.slots.size(), rig.slots.size()))
                return "the keys of its order are wrong";
            std::vector<int> seen(rig.slots.size(), -1);
            for (std::size_t i = 0; i < order.slots.size(); ++i) {
                const int key = static_cast<int>(i / rig.slots.size());
                if (order.slots[i] >= seen.size() || seen[order.slots[i]] == key)
                    return "its order doesn't have each slot once";
                seen[order.slots[i]] = key;
            }
            return {};
        }
    } // namespace

    glm::quat rotationFromAngle2D(float angle) {
        return {std::cos(angle * 0.5f), 0.0f, 0.0f, std::sin(angle * 0.5f)};
    }

    float angleFromRotation2D(const glm::quat& rotation) {
        return wrapAngle(2.0f * std::atan2(rotation.z, rotation.w));
    }

    glm::mat3x2 affine2D(const glm::vec2& position, float angle, const glm::vec2& scale) {
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        return {scale.x * c, scale.x * s, -scale.y * s, scale.y * c, position.x, position.y};
    }

    glm::mat3x2 combine2D(const glm::mat3x2& outer, const glm::mat3x2& inner) {
        glm::mat3x2 m;
        m[0] = turnOnly(outer, inner[0]);
        m[1] = turnOnly(outer, inner[1]);
        m[2] = turnOnly(outer, inner[2]) + outer[2];
        return m;
    }

    glm::mat3x2 inverse2D(const glm::mat3x2& matrix) {
        const float determinant = matrix[0].x * matrix[1].y - matrix[1].x * matrix[0].y;
        if (determinant == 0.0f || !std::isfinite(1.0f / determinant)) return glm::mat3x2(0.0f);
        const float d = 1.0f / determinant;
        glm::mat3x2 m(matrix[1].y * d, -matrix[0].y * d, -matrix[1].x * d, matrix[0].x * d, 0.0f, 0.0f);
        m[2] = -turnOnly(m, matrix[2]);
        return m;
    }

    RigPiece2D RigPiece2D::image(std::string name, const glm::vec2& size, const glm::vec2& uvMin,
                                 const glm::vec2& uvMax, const glm::vec2& pivot, const glm::mat3x2& place) {
        RigPiece2D piece;
        piece.name = std::move(name);
        const glm::vec2 corners[4] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
        for (const glm::vec2& corner : corners) {
            piece.vertices.push_back(transformPoint2D(place, (corner - pivot) * size));
            piece.uvs.emplace_back(glm::mix(uvMin.x, uvMax.x, corner.x),
                                   glm::mix(uvMax.y, uvMin.y, corner.y));
        }
        piece.indices = {0, 1, 2, 0, 2, 3};
        return piece;
    }

    bool Rig2D::finish(std::string* error) {
        const auto check = [&]() -> std::string {
            const std::size_t joints = skeleton.joints().size();
            if (joints == 0) return "it has no joints";
            if (lengths.size() > joints) return "it has more lengths than joints";
            lengths.resize(joints, 0.0f);
            if (slots.size() > 65535) return "it has too many slots";
            for (const RigSlot2D& slot : slots)
                if (!isIndex(slot.joint, skeleton.joints())) return "slot '" + slot.name + "' has no joint";
            for (const RigPiece2D& piece : pieces)
                if (std::string wrong = checkPiece(*this, piece); !wrong.empty()) return wrong;
            if (skins.empty()) skins.push_back({"default", {}});
            for (RigSkin2D& skin : skins) {
                if (skin.pieces.size() > slots.size())
                    return "skin '" + skin.name + "' has more lists than there are slots";
                skin.pieces.resize(slots.size());
                for (const std::vector<int>& list : skin.pieces)
                    for (const int piece : list)
                        if (piece != -1 && !isIndex(piece, pieces))
                            return "skin '" + skin.name + "' has a piece that isn't there";
            }
            for (const RigGoal2D& goal : goals)
                if (!isIndex(goal.joint, skeleton.joints()) ||
                    (goal.targetJoint != -1 && !isIndex(goal.targetJoint, skeleton.joints())))
                    return "a goal has no joint";
            if (tracks.size() > clips.size()) return "it has more tracks than clips";
            tracks.resize(clips.size());
            m_deformStarts.assign(pieces.size(), -1);
            m_deformCount = 0;
            for (std::size_t i = 0; i < clips.size(); ++i) {
                if (std::string wrong = checkTracks(*this, tracks[i]); !wrong.empty())
                    return "clip '" + clips[i].name + "': " + wrong;
                std::stable_sort(tracks[i].events.begin(), tracks[i].events.end(),
                                 [](const AnimatorEventMarker& a, const AnimatorEventMarker& b) {
                                     return a.time < b.time;
                                 });
                for (const RigTracks2D::Deform& track : tracks[i].deforms) {
                    int& start = m_deformStarts[std::size_t(track.piece)];
                    if (start >= 0) continue;
                    start = static_cast<int>(m_deformCount);
                    m_deformCount += pieces[std::size_t(track.piece)].vertices.size();
                }
            }
            if (defaultClip != -1 && !isIndex(defaultClip, clips)) return "its default clip isn't there";
            return {};
        };
        const std::string wrong = check();
        if (error) *error = wrong;
        return wrong.empty();
    }

    int Rig2D::findSlot(std::string_view slotName) const {
        return findNamed(slots, slotName);
    }
    int Rig2D::findSkin(std::string_view skinName) const {
        return findNamed(skins, skinName);
    }
    int Rig2D::findClip(std::string_view clipName) const {
        return findNamed(clips, clipName);
    }
    int Rig2D::findPiece(std::string_view pieceName) const {
        return findNamed(pieces, pieceName);
    }

    int Rig2D::pieceOf(int skin, int slot, int shown) const {
        if (shown < 0 || !isIndex(slot, slots)) return -1;
        for (const int from : {skin, 0}) {
            if (!isIndex(from, skins)) continue;
            const std::vector<int>& list = skins[std::size_t(from)].pieces[std::size_t(slot)];
            if (list.empty()) continue;
            return isIndex(shown, list) ? list[std::size_t(shown)] : -1;
        }
        return -1;
    }

    int Rig2D::deformStart(int piece) const {
        return isIndex(piece, m_deformStarts) ? m_deformStarts[std::size_t(piece)] : -1;
    }

    void Rig2D::restPose(int skin, RigPose2D& out) const {
        skeleton.restPose(out.joints);
        out.pieces.resize(slots.size());
        out.colors.resize(slots.size());
        out.order.resize(slots.size());
        for (std::size_t i = 0; i < slots.size(); ++i) {
            out.pieces[i] = pieceOf(skin, static_cast<int>(i), slots[i].shown);
            out.colors[i] = slots[i].color;
            out.order[i] = static_cast<std::uint16_t>(i);
        }
        out.deform.assign(m_deformCount, glm::vec2(0.0f));
    }

    void sampleRig(const Rig2D& rig, int clip, float time, bool loop, int skin, RigPose2D& pose) {
        if (!isIndex(clip, rig.clips)) return;
        samplePose(rig.clips[std::size_t(clip)], time, loop, pose.joints);
        sampleTracks(rig, clip, time, loop, skin, pose);
    }

    void blendRigPoses(const Rig2D& rig, RigPose2D& pose, const RigPose2D& over, float weight,
                       const std::vector<float>& mask) {
        const auto weightOf = [&](std::size_t joint) {
            return mask.empty() ? weight : (joint < mask.size() ? weight * mask[joint] : 0.0f);
        };
        for (std::size_t j = 0; j < pose.joints.local.size(); ++j) {
            const float w = weightOf(j);
            if (w <= 0.0f) continue;
            Transform& to = pose.joints.local[j];
            const Transform& from = over.joints.local[j];
            if (w >= 1.0f) {
                to = from;
                continue;
            }
            to.position = glm::mix(to.position, from.position, w);
            to.scale = glm::mix(to.scale, from.scale, w);
            const float angle = angleFromRotation2D(to.rotation);
            to.rotation =
                rotationFromAngle2D(angle + wrapAngle(angleFromRotation2D(from.rotation) - angle) * w);
        }
        for (std::size_t s = 0; s < rig.slots.size(); ++s) {
            const float w = weightOf(static_cast<std::size_t>(rig.slots[s].joint));
            if (w <= 0.0f) continue;
            pose.colors[s] = glm::mix(pose.colors[s], over.colors[s], std::min(w, 1.0f));
            // The shape of the piece that the slot will show, and of the one that it still does
            for (const int piece : {pose.pieces[s], over.pieces[s]}) {
                const int start = rig.deformStart(piece);
                if (start < 0) continue;
                const std::size_t first = static_cast<std::size_t>(start);
                const std::size_t last = first + rig.pieces[std::size_t(piece)].vertices.size();
                for (std::size_t i = first; i < last; ++i)
                    pose.deform[i] = glm::mix(pose.deform[i], over.deform[i], std::min(w, 1.0f));
                if (pose.pieces[s] == over.pieces[s]) break;
            }
            if (w >= 0.5f) pose.pieces[s] = over.pieces[s];
        }
        if (weight >= 0.5f) pose.order = over.order;
    }

    void evaluateRigAnimator(const Animator& animator, const Rig2D& rig, int skin, RigPose2D& pose) {
        rig.restPose(skin, pose);
        evaluateAnimator(animator, rig.skeleton, rig.clips, pose.joints);
        for (int layer = 0; animator.valid() && layer < animator.layerCount(); ++layer) {
            const AnimatorLayerState& now = animator.layer(layer);
            const AnimatorState* state =
                itemAt(animator.controller().layers[std::size_t(layer)].states, now.state);
            // Pieces come with the state that is coming in: between two poses there is no half a hand
            if (state && isIndex(state->clip, rig.clips))
                sampleTracks(rig, state->clip, now.time, state->loop, skin, pose);
        }
    }

    void applyRigGoal(const Rig2D& rig, const RigGoal2D& goal, Pose& pose) {
        const Skeleton& skeleton = rig.skeleton;
        if (!isIndex(goal.joint, pose.local) || goal.weight <= 0.0f) return;
        const glm::vec2 target = isIndex(goal.targetJoint, pose.local)
                                     ? matrixOf(skeleton, pose, goal.targetJoint)[2]
                                     : goal.target;
        const float weight = std::min(goal.weight, 1.0f);
        Transform& joint = pose.local[std::size_t(goal.joint)];
        const int upper = skeleton.joint(goal.joint).parent;
        if (goal.twoBones && upper >= 0) {
            Transform& root = pose.local[std::size_t(upper)];
            const glm::mat3x2 space = matrixOf(skeleton, pose, skeleton.joint(upper).parent);
            const glm::vec2 way = transformPoint2D(inverse2D(space), target) - glm::vec2(root.position);
            const glm::mat3x2 turned = localMatrix2D(root);
            const glm::vec2 elbow = turnOnly(turned, glm::vec2(joint.position));
            const glm::vec2 bone =
                turnOnly(localMatrix2D(joint), glm::vec2(rig.lengths[std::size_t(goal.joint)], 0.0f));
            const float upperLength = glm::length(elbow);
            const float lowerLength = glm::length(turnOnly(turned, bone));
            const float distance = glm::length(way);
            if (upperLength > 0.0f && distance > 0.0f) {
                // The triangle of the two bones and the way to the target; out of reach they line up
                const float cosine =
                    (upperLength * upperLength + distance * distance - lowerLength * lowerLength) /
                    (2.0f * upperLength * distance);
                const float inside = std::acos(std::clamp(cosine, -1.0f, 1.0f));
                const float direction = std::atan2(way.y, way.x) + (goal.bendPositive ? -inside : inside);
                const float turn = wrapAngle(direction - std::atan2(elbow.y, elbow.x)) * weight;
                root.rotation = rotationFromAngle2D(angleFromRotation2D(root.rotation) + turn);
            }
        }
        const glm::mat3x2 space = matrixOf(skeleton, pose, upper);
        const glm::vec2 way = transformPoint2D(inverse2D(space), target) - glm::vec2(joint.position);
        if (way == glm::vec2(0.0f)) return;
        const float angle = angleFromRotation2D(joint.rotation);
        const float direction = std::atan2(way.y, way.x) + (joint.scale.x < 0.0f ? kPi : 0.0f);
        float turn = wrapAngle(direction - angle - (goal.twoBones ? 0.0f : goal.facing));
        if (!goal.twoBones) turn = std::clamp(turn, -std::abs(goal.maxTurn), std::abs(goal.maxTurn));
        joint.rotation = rotationFromAngle2D(angle + turn * weight);
    }

    void rigJointMatrices(const Rig2D& rig, const Pose& pose, std::vector<glm::mat3x2>& out) {
        out.resize(pose.local.size());
        for (const int j : rig.skeleton.order()) {
            const int parent = rig.skeleton.joint(j).parent;
            const glm::mat3x2 local = localMatrix2D(pose.local[std::size_t(j)]);
            out[std::size_t(j)] = parent >= 0 ? combine2D(out[std::size_t(parent)], local) : local;
        }
    }

    void rigSlotVertices(const Rig2D& rig, const RigPose2D& pose, const std::vector<glm::mat3x2>& joints,
                         int slot, const glm::mat3x2& place, std::vector<glm::vec2>& out) {
        out.clear();
        if (!isIndex(slot, pose.pieces)) return;
        const int index = pose.pieces[std::size_t(slot)];
        const RigPiece2D* piece = itemAt(rig.pieces, index);
        if (!piece) return;
        const int start = rig.deformStart(index);
        const glm::vec2* deform = start >= 0 ? pose.deform.data() + start : nullptr;
        const std::size_t count = piece->vertices.size();
        out.resize(count);
        if (!piece->skinned()) {
            const glm::mat3x2 m = combine2D(place, joints[std::size_t(rig.slots[std::size_t(slot)].joint)]);
            for (std::size_t i = 0; i < count; ++i)
                out[i] = transformPoint2D(m, deform ? piece->vertices[i] + deform[i] : piece->vertices[i]);
            return;
        }
        ScratchVector<glm::mat3x2> moves;
        for (const RigPiece2D::Bind& bind : piece->binds)
            moves->push_back(combine2D(combine2D(place, joints[std::size_t(bind.joint)]), bind.inverse));
        for (std::size_t i = 0; i < count; ++i) {
            const glm::vec2 vertex = deform ? piece->vertices[i] + deform[i] : piece->vertices[i];
            glm::vec2 sum(0.0f);
            for (int k = 0; k < 4; ++k) {
                const float weight = piece->weights[i][k];
                if (weight != 0.0f)
                    sum += weight * transformPoint2D((*moves)[piece->influences[i][k]], vertex);
            }
            out[i] = sum;
        }
    }

    RigPlayer2D::RigPlayer2D(std::shared_ptr<const Rig2D> rig) : m_rig(std::move(rig)) {
        if (!m_rig) return;
        if (m_rig->defaultClip >= 0) play(m_rig->defaultClip);
        evaluate();
    }

    const RigPlayer2D::Playing* RigPlayer2D::top(int layer) const {
        const Layer* found = itemAt(m_layers, layer);
        return found && !found->clips.empty() ? &found->clips.back() : nullptr;
    }

    RigPlayer2D::Playing* RigPlayer2D::top(int layer) {
        if (!isIndex(layer, m_layers)) return nullptr;
        std::vector<Playing>& clips = m_layers[std::size_t(layer)].clips;
        return clips.empty() ? nullptr : &clips.back();
    }

    bool RigPlayer2D::play(std::string_view clipName, const RigPlay2D& options) {
        return m_rig && play(m_rig->findClip(clipName), options);
    }

    bool RigPlayer2D::play(int index, const RigPlay2D& options) {
        if (!m_rig || !isIndex(index, m_rig->clips) || options.layer < 0 || options.layer > 255) return false;
        const int maskJoint = options.joint.empty() ? -1 : m_rig->skeleton.find(options.joint);
        if (!options.joint.empty() && maskJoint < 0) return false;
        if (static_cast<std::size_t>(options.layer) >= m_layers.size())
            m_layers.resize(static_cast<std::size_t>(options.layer) + 1);
        Layer& layer = m_layers[std::size_t(options.layer)];
        const RigTracks2D& tracks = m_rig->tracks[std::size_t(index)];
        const float asked =
            options.fade >= 0.0f ? options.fade : (tracks.fadeIn > 0.0f ? tracks.fadeIn : kDefaultFade);
        const bool loop = options.loop < 0 ? tracks.loop : options.loop != 0;
        if (maskJoint != layer.maskJoint) {
            layer.maskJoint = maskJoint;
            if (maskJoint < 0)
                layer.mask.clear();
            else
                layer.mask = maskFromJoint(m_rig->skeleton, maskJoint);
        }
        const bool empty = layer.clips.empty();
        if (empty) layer.weight = options.layer == 0 || asked <= 0.0f ? 1.0f : 0.0f;
        const bool leaving = layer.rate < 0.0f;
        layer.rate = layer.weight < 1.0f ? 1.0f / std::max(asked, 1e-4f) : 0.0f;

        if (Playing* now = top(options.layer); now && now->clip == index && !options.restart) {
            const bool over = !now->loop && now->time >= m_rig->clips[std::size_t(index)].duration;
            if (!over && !(leaving && !now->loop)) {
                now->speed = options.speed;
                now->loop = loop;
                return true;
            }
        }
        if (layer.clips.size() >= kMaxFading) {
            layer.clips.erase(layer.clips.begin());
            layer.clips.front().weight = 1.0f;
        }
        Playing next;
        next.clip = index;
        next.speed = options.speed;
        next.loop = loop;
        next.fade = empty ? 0.0f : asked;
        next.weight = next.fade > 0.0f ? 0.0f : 1.0f;
        layer.clips.push_back(next);
        return true;
    }

    void RigPlayer2D::stop(int layer, float fade) {
        if (!top(layer)) return;
        Layer& leaving = m_layers[std::size_t(layer)];
        if (fade > 0.0f)
            leaving.rate = -1.0f / fade;
        else
            leaving.clips.clear();
    }

    int RigPlayer2D::clip(int layer) const {
        const Playing* playing = top(layer);
        return playing ? playing->clip : -1;
    }

    bool RigPlayer2D::playing(std::string_view clipName, int layer) const {
        const int index = clip(layer);
        return index >= 0 && m_rig->clips[std::size_t(index)].name == clipName;
    }

    float RigPlayer2D::time(int layer) const {
        const Playing* playing = top(layer);
        return playing ? playing->time : 0.0f;
    }

    void RigPlayer2D::setTime(float seconds, int layer) {
        Playing* playing = top(layer);
        if (!playing || !std::isfinite(seconds)) return;
        playing->time = clipTime(m_rig->clips[std::size_t(playing->clip)], seconds, playing->loop);
        playing->begun = false;
    }

    void RigPlayer2D::setSpeed(float speed, int layer) {
        if (Playing* playing = top(layer)) playing->speed = speed;
    }

    bool RigPlayer2D::finished(int layer) const {
        const Playing* playing = top(layer);
        return !playing ||
               (!playing->loop && playing->time >= m_rig->clips[std::size_t(playing->clip)].duration);
    }

    bool RigPlayer2D::setSkin(std::string_view skinName) {
        const int index = m_rig ? m_rig->findSkin(skinName) : -1;
        if (index < 0) return false;
        m_skin = index;
        return true;
    }

    RigPlayer2D::Override& RigPlayer2D::overrideOf(int slot) {
        for (Override& found : m_overrides)
            if (found.slot == slot) return found;
        m_overrides.emplace_back();
        m_overrides.back().slot = slot;
        return m_overrides.back();
    }

    bool RigPlayer2D::setPiece(std::string_view slotName, std::string_view pieceName) {
        if (!m_rig) return false;
        const int slot = m_rig->findSlot(slotName);
        const int piece = pieceName.empty() ? -1 : m_rig->findPiece(pieceName);
        if (slot < 0 || (piece < 0 && !pieceName.empty())) return false;
        Override& changed = overrideOf(slot);
        changed.hasPiece = true;
        changed.piece = piece;
        return true;
    }

    void RigPlayer2D::clearPiece(std::string_view slotName) {
        const int slot = m_rig ? m_rig->findSlot(slotName) : -1;
        if (slot >= 0) overrideOf(slot).hasPiece = false;
    }

    bool RigPlayer2D::setColor(std::string_view slotName, const glm::vec4& color) {
        const int slot = m_rig ? m_rig->findSlot(slotName) : -1;
        if (slot < 0) return false;
        overrideOf(slot).color = color;
        return true;
    }

    bool RigPlayer2D::setGoal(std::string_view jointName, RigGoal2D goal) {
        goal.joint = m_rig ? m_rig->skeleton.find(jointName) : -1;
        if (goal.joint < 0) return false;
        for (RigGoal2D& found : m_goals) {
            if (found.joint != goal.joint) continue;
            found = goal;
            return true;
        }
        m_goals.push_back(goal);
        return true;
    }

    void RigPlayer2D::clearGoal(std::string_view jointName) {
        const int joint = m_rig ? m_rig->skeleton.find(jointName) : -1;
        m_goals.erase(std::remove_if(m_goals.begin(), m_goals.end(),
                                     [joint](const RigGoal2D& goal) { return goal.joint == joint; }),
                      m_goals.end());
    }

    bool RigPlayer2D::fired(std::string_view event) const {
        return std::find(m_events.begin(), m_events.end(), event) != m_events.end();
    }

    void RigPlayer2D::advance(Playing& playing, float dt, bool tell) {
        const float duration = m_rig->clips[std::size_t(playing.clip)].duration;
        const float step = dt * playing.speed;
        if (step < 0.0f) { // Backwards nothing is told
            playing.time += step;
            if (playing.time < 0.0f)
                playing.time =
                    playing.loop && duration > 0.0f ? duration - std::fmod(-playing.time, duration) : 0.0f;
            return;
        }
        const std::vector<AnimatorEventMarker>& markers = m_rig->tracks[std::size_t(playing.clip)].events;
        const auto pass = [&](float from, float to) {
            if (!tell) return;
            for (const AnimatorEventMarker& marker : markers)
                if ((marker.time > from || (!playing.begun && marker.time == from)) && marker.time <= to)
                    m_events.push_back(marker.name);
        };
        float from = playing.time;
        float to = from + step;
        if (playing.loop && duration > 0.0f) {
            // After a long pause each marker is told a few times, not a thousand
            if (to > duration * 5.0f) to = duration * 4.0f + std::fmod(to, duration);
            while (to >= duration) {
                pass(from, duration);
                to -= duration;
                from = 0.0f;
                playing.begun = false;
            }
        } else {
            to = std::min(to, duration);
        }
        pass(from, to);
        playing.begun = true;
        playing.time = to;
    }

    void RigPlayer2D::update(float dt) {
        m_events.clear();
        if (!m_rig) return;
        if (!(dt > 0.0f)) dt = 0.0f;
        for (std::size_t l = 0; l < m_layers.size(); ++l) {
            Layer& layer = m_layers[l];
            if (layer.clips.empty()) continue;
            for (Playing& playing : layer.clips) {
                const bool last = &playing == &layer.clips.back();
                advance(playing, dt, last && layer.rate >= 0.0f);
                if (playing.weight < 1.0f)
                    playing.weight = std::min(playing.weight + dt / playing.fade, 1.0f);
            }
            // What is under one that is fully in no longer shows
            std::size_t full = layer.clips.size() - 1;
            while (full > 0 && layer.clips[full].weight < 1.0f) --full;
            layer.clips.erase(layer.clips.begin(), layer.clips.begin() + std::ptrdiff_t(full));

            layer.weight += layer.rate * dt;
            if (layer.rate > 0.0f && layer.weight >= 1.0f) {
                layer.weight = 1.0f;
                layer.rate = 0.0f;
            }
            if (layer.rate < 0.0f && layer.weight <= 0.0f)
                layer.clips.clear();
            else if (l > 0 && layer.rate >= 0.0f && finished(static_cast<int>(l)))
                layer.rate = -1.0f / kDefaultFade; // A gesture leaves by itself
        }
        evaluate();
    }

    void RigPlayer2D::evaluate() {
        const Rig2D& rig = *m_rig;
        rig.restPose(m_skin, m_pose);
        for (const Layer& layer : m_layers) {
            if (layer.clips.empty()) continue;
            if (layer.clips.size() == 1 && layer.weight >= 1.0f && layer.mask.empty()) {
                const Playing& only = layer.clips.front();
                sampleRig(rig, only.clip, only.time, only.loop, m_skin, m_pose);
                continue;
            }
            m_below = m_pose;
            for (const Playing& playing : layer.clips) {
                m_sample = m_below;
                sampleRig(rig, playing.clip, playing.time, playing.loop, m_skin, m_sample);
                blendRigPoses(rig, m_pose, m_sample, playing.weight * layer.weight, layer.mask);
            }
        }
        for (const Override& changed : m_overrides) {
            const std::size_t slot = static_cast<std::size_t>(changed.slot);
            if (changed.hasPiece) m_pose.pieces[slot] = changed.piece;
            m_pose.colors[slot] *= changed.color;
        }
        for (const RigGoal2D& goal : rig.goals) applyRigGoal(rig, goal, m_pose.joints);
        for (const RigGoal2D& goal : m_goals) applyRigGoal(rig, goal, m_pose.joints);
        rigJointMatrices(rig, m_pose.joints, m_joints);
    }

    glm::mat3x2 RigPlayer2D::jointMatrix(std::string_view jointName) const {
        const int joint = m_rig ? m_rig->skeleton.find(jointName) : -1;
        return joint >= 0 ? m_joints[std::size_t(joint)] : glm::mat3x2(1.0f);
    }

    glm::vec2 RigPlayer2D::jointTip(std::string_view jointName) const {
        const int joint = m_rig ? m_rig->skeleton.find(jointName) : -1;
        if (joint < 0) return glm::vec2(0.0f);
        return transformPoint2D(m_joints[std::size_t(joint)], {m_rig->lengths[std::size_t(joint)], 0.0f});
    }

    void updateRigPlayers2D(Registry& registry, float dt, JobSystem* jobs) {
        ScratchVector<RigPlayer2D*> players;
        registry.each<RigPlayer2D>([&](Entity, RigPlayer2D& player) { players->push_back(&player); });
        parallelFor(jobs, players->size(), 8, [&](std::size_t first, std::size_t last) {
            for (std::size_t i = first; i < last; ++i) (*players)[i]->update(dt);
        });
    }

    void addRig2DSystem(World& world) {
        world.addSystem(SystemPhase::Update, "Rig2DSystem", SystemAccess().writes<RigPlayer2D>(),
                        [](World& w, float dt) { updateRigPlayers2D(w.registry(), dt, w.jobs()); });
    }

} // namespace mge
