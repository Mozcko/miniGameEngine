#include <mge/core/anim/Attention.h>

#include <mge/core/ScratchVector.h>
#include <mge/core/anim/Face.h>
#include <mge/core/anim/Staging.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <utility>

namespace mge {

    namespace {
        constexpr glm::vec3 kUp{0.0f, 1.0f, 0.0f};
        constexpr glm::vec3 kSide{1.0f, 0.0f, 0.0f};
        constexpr float kHysteresis = 12.0f; // Degrees beyond the reach before it gives up

        // (To the left, up) of a character that looks along +Z
        glm::vec2 degreesOf(const glm::vec3& direction) {
            const float flat = std::hypot(direction.x, direction.z);
            if (flat < 1e-5f && std::abs(direction.y) < 1e-5f) return glm::vec2(0.0f);
            // Straight up or down has no sides
            const float side = flat < 1e-5f ? 0.0f : std::atan2(direction.x, direction.z);
            return glm::degrees(glm::vec2(side, std::atan2(direction.y, flat)));
        }
        glm::quat turnTo(const glm::vec2& degrees) {
            return glm::angleAxis(glm::radians(degrees.x), kUp) *
                   glm::angleAxis(-glm::radians(degrees.y), kSide);
        }
        float shortest(float degrees) {
            return std::remainder(degrees, 360.0f);
        }

        // Fresh, not that of the last TransformSystem pass
        glm::mat4 worldMatrix(Registry& registry, Entity entity) {
            glm::mat4 out(1.0f);
            for (int steps = 0; steps < 256 && registry.valid(entity); ++steps) { // Cycles
                if (const Transform* place = registry.tryGet<Transform>(entity))
                    out = place->localMatrix() * out;
                const Parent* parent = registry.tryGet<Parent>(entity);
                if (!parent) break;
                entity = parent->entity;
            }
            return out;
        }

        glm::vec3 transformed(const glm::mat4& matrix, const glm::vec3& point) {
            return glm::vec3(matrix * glm::vec4(point, 1.0f));
        }

        glm::quat rotationOf(const glm::mat4& matrix) {
            glm::mat3 axes(matrix);
            for (int i = 0; i < 3; ++i)
                if (const float length = glm::length(axes[i]); length > 1e-6f) axes[i] /= length;
            return glm::normalize(glm::quat_cast(axes));
        }

        glm::mat4 restMatrix(const Skeleton& skeleton, int joint) {
            glm::mat4 out(1.0f);
            for (int steps = 0; joint >= 0 && steps < skeleton.jointCount(); ++steps) {
                out = skeleton.joint(joint).rest.localMatrix() * out;
                joint = skeleton.joint(joint).parent;
            }
            return skeleton.rootTransform * out;
        }

        bool endsWith(const std::string& name, std::string_view end) {
            if (name.size() < end.size()) return false;
            return std::equal(end.rbegin(), end.rend(), name.rbegin(), [](char a, char b) {
                return a == static_cast<char>(std::tolower(static_cast<unsigned char>(b)));
            });
        }
        bool contains(std::string name, std::string_view part) {
            for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return name.find(part) != std::string::npos;
        }

        template <typename T> void approach(T& value, T& speed, const T& goal, float rate, float dt) {
            // A critically damped spring, exact for any step
            const float fall = std::exp(-rate * dt);
            const T away = value - goal;
            const T push = (speed + away * rate) * dt;
            speed = (speed - push * rate) * fall;
            value = goal + (away + push) * fall;
        }
    } // namespace

    Gaze mixGaze(const Gaze& from, const Gaze& to, float t) {
        if (t <= 0.0f) return from;
        if (t >= 1.0f) return to;
        Gaze out;
        out.weight = from.weight + (to.weight - from.weight) * t;
        if (from.weight <= 0.0f || to.weight <= 0.0f) { // Only one of them is somewhere
            const Gaze& there = from.weight > 0.0f ? from : to;
            out.degrees = there.degrees;
            out.distance = there.distance;
            return out;
        }
        out.degrees = from.degrees + (to.degrees - from.degrees) * t;
        out.distance = from.distance + (to.distance - from.distance) * t;
        return out;
    }

    Attention Attention::forSkeleton(const Skeleton& skeleton, std::string_view head) {
        Attention out;
        int top = head.empty() ? -1 : skeleton.find(head);
        for (int i = 0; i < skeleton.jointCount() && head.empty() && top < 0; ++i)
            if (endsWith(skeleton.joint(i).name, "head")) top = i;
        if (top < 0) return out;

        out.parts.push_back({skeleton.joint(top).name, 1.0f, {60.0f, 38.0f}});
        const Part below[] = {
            {{}, 0.35f, {22.0f, 14.0f}}, {{}, 0.12f, {14.0f, 6.0f}}, {{}, 0.08f, {9.0f, 4.0f}}};
        int joint = skeleton.joint(top).parent;
        for (const Part& part : below) {
            if (joint < 0 || skeleton.joint(joint).parent < 0) break; // It would turn the whole body
            const std::string& name = skeleton.joint(joint).name;
            if (contains(name, "hip") || contains(name, "pelvis")) break;
            out.parts.push_back(part);
            out.parts.back().joint = name;
            joint = skeleton.joint(joint).parent;
        }
        std::reverse(out.parts.begin(), out.parts.end());

        out.from = glm::vec3(restMatrix(skeleton, top)[3]);
        glm::vec3 sum(0.0f);
        for (int i = 0; i < skeleton.jointCount(); ++i) {
            if (skeleton.joint(i).parent != top || !contains(skeleton.joint(i).name, "eye")) continue;
            const std::string& name = skeleton.joint(i).name;
            if (contains(name, "brow") || contains(name, "lid") || contains(name, "lash")) continue;
            out.eyes.push_back(name);
            sum += glm::vec3(restMatrix(skeleton, i)[3]);
        }
        if (!out.eyes.empty()) out.from = sum / static_cast<float>(out.eyes.size());
        return out;
    }

    void Attention::look(AttentionTarget target) {
        for (AttentionTarget& known : m_targets)
            if (known.name == target.name) {
                known = std::move(target);
                return;
            }
        m_targets.push_back(std::move(target));
    }

    void Attention::look(std::string_view name, Entity entity, float priority, float weight) {
        for (AttentionTarget& known : m_targets)
            if (known.name == name) {
                known.entity = entity;
                known.point.reset();
                known.priority = priority;
                known.weight = weight;
                return;
            }
        m_targets.push_back({std::string(name), entity, {}, priority, weight});
    }

    void Attention::look(std::string_view name, const glm::vec3& point, float priority, float weight) {
        for (AttentionTarget& known : m_targets)
            if (known.name == name) {
                known.entity = kNullEntity;
                known.point = point;
                known.priority = priority;
                known.weight = weight;
                return;
            }
        m_targets.push_back({std::string(name), kNullEntity, point, priority, weight});
    }

    void Attention::forget(std::string_view name) {
        m_targets.erase(
            std::remove_if(m_targets.begin(), m_targets.end(),
                           [&](const AttentionTarget& t) { return name.empty() || t.name == name; }),
            m_targets.end());
    }

    const AttentionTarget* Attention::target() const {
        for (const AttentionTarget& known : m_targets)
            if (!m_current.empty() && known.name == m_current) return &known;
        return nullptr;
    }

    glm::vec3 eyesOf(Registry& registry, Entity entity) {
        const Attention* attention = registry.tryGet<Attention>(entity);
        const Staging* staging = registry.tryGet<Staging>(entity);
        return (attention ? attention->from : Attention().from) +
               (staging ? staging->headOffset() : glm::vec3(0.0f));
    }

    Gaze gazeAt(Registry& registry, Entity self, const AttentionTarget& target) {
        glm::vec3 point = target.point.value_or(glm::vec3(0.0f));
        if (!target.entity.isNull()) {
            if (!registry.valid(target.entity)) return {};
            if (registry.has<Attention>(target.entity) && !target.point)
                point = eyesOf(registry, target.entity);
            point = transformed(worldMatrix(registry, target.entity), point);
        } else if (!target.point) {
            return {};
        }
        const glm::vec3 to = transformed(glm::inverse(worldMatrix(registry, self)), point) -
                             (registry.has<Attention>(self) ? eyesOf(registry, self) : glm::vec3(0.0f));
        const float distance = glm::length(to);
        if (!(distance > 1e-4f) || !std::isfinite(distance)) return {};
        return {degreesOf(to), distance, std::clamp(target.weight, 0.0f, 1.0f)};
    }

    void Attention::hold(const Gaze& head, const Gaze& eyesTo) {
        m_held = true;
        m_head = head;
        m_eyes = eyesTo;
        m_headSpeed = m_eyesSpeed = {};
    }

    void Attention::follow(Gaze& gaze, Speed& speed, const Gaze& to, float seconds, float dt) {
        const float rate = 4.7f / std::max(seconds, 1e-3f); // 95 % of the way after `seconds`
        if (to.weight > 0.0f && gaze.weight < 1e-3f) {      // It wasn't looking at anything
            gaze.degrees = to.degrees;
            gaze.distance = to.distance;
            speed.degrees = glm::vec2(0.0f);
            speed.distance = 0.0f;
        } else if (to.weight > 0.0f) {
            approach(gaze.degrees, speed.degrees, to.degrees, rate, dt);
            approach(gaze.distance, speed.distance, to.distance, rate, dt);
        }
        approach(gaze.weight, speed.weight, to.weight, rate, dt);
        gaze.weight = std::clamp(gaze.weight, 0.0f, 1.0f);
        if (to.weight <= 0.0f && gaze.weight < 1e-3f) gaze.weight = 0.0f;
    }

    void Attention::update(Registry& registry, Entity self, float dt) {
        if (!m_held) {
            const AttentionTarget* best = nullptr;
            Gaze goal;
            for (const AttentionTarget& candidate : m_targets) {
                if (best && candidate.priority < best->priority) continue;
                const Gaze gaze = gazeAt(registry, self, candidate);
                const float more = candidate.name == m_current ? kHysteresis : 0.0f;
                if (gaze.weight <= 0.0f || std::abs(gaze.degrees.x) > reach.x + more ||
                    std::abs(gaze.degrees.y) > reach.y + more)
                    continue;
                best = &candidate;
                goal = gaze;
            }
            if (!best)
                m_current.clear();
            else if (m_current != best->name)
                m_current = best->name;
            follow(m_head, m_headSpeed, goal, headSeconds, std::max(dt, 0.0f));
            follow(m_eyes, m_eyesSpeed, goal, eyesSeconds, std::max(dt, 0.0f));
        }
        const glm::mat4 place = worldMatrix(registry, self);
        const glm::vec3 own = eyesOf(registry, self);
        const auto pointOf = [&](const Gaze& gaze) {
            return transformed(place, own + turnTo(gaze.degrees) * glm::vec3(0, 0, gaze.distance));
        };
        m_headPoint = pointOf(m_head);
        m_eyesPoint = pointOf(m_eyes);

        // Eyes that are morph targets don't know where the head is: about where it should be
        Face* face = eyes.empty() ? registry.tryGet<Face>(self) : nullptr;
        const bool looks = m_eyes.weight * strength > 0.0f;
        if (!face || (!looks && !m_faced)) return;
        glm::vec2 turned(0.0f);
        for (const Part& part : parts) turned += part.limit;
        turned = glm::clamp(m_head.degrees * m_head.weight * strength, -turned, turned);
        face->gaze =
            looks ? glm::clamp(m_eyes.degrees * m_eyes.weight * strength - turned, -eyesLimit, eyesLimit)
                  : glm::vec2(0.0f);
        m_faced = looks;
    }

    void updateAttention(Registry& registry, float dt) {
        registry.each<Attention>(
            [&](Entity entity, Attention& attention) { attention.update(registry, entity, dt); });
    }

    void addAttentionSystem(World& world) {
        world.addSystem(SystemPhase::Update, "attention",
                        [](World& w, float dt) { updateAttention(w.registry(), dt); });
    }

    const Attention* findAttention(Registry& registry, Entity entity) {
        if (registry.count<Attention>() == 0) return nullptr;
        for (int steps = 0; steps < 256 && registry.valid(entity); ++steps) { // Cycles
            if (const Attention* attention = registry.tryGet<Attention>(entity)) return attention;
            const Parent* parent = registry.tryGet<Parent>(entity);
            if (!parent) break;
            entity = parent->entity;
        }
        return nullptr;
    }

    void applyAttention(const Attention& attention, const Skeleton& skeleton, Pose& pose,
                        const glm::mat4& modelToWorld) {
        if (pose.local.size() != static_cast<std::size_t>(skeleton.jointCount())) return;
        const float headWeight = std::clamp(attention.headGaze().weight * attention.strength, 0.0f, 1.0f);
        const float eyesWeight = std::clamp(attention.eyesGaze().weight * attention.strength, 0.0f, 1.0f);
        const glm::mat4 toModel = glm::inverse(modelToWorld);
        ScratchVector<glm::mat4> globals;
        const auto rotationAt = [&](int joint) {
            return rotationOf(joint >= 0 ? (*globals)[static_cast<std::size_t>(joint)]
                                         : skeleton.rootTransform);
        };

        const int head = attention.parts.empty() ? -1 : skeleton.find(attention.parts.back().joint);
        if (head >= 0 && headWeight > 0.0f) {
            const glm::vec3 point = transformed(toModel, attention.headPoint());
            const glm::vec3 front = glm::conjugate(restRotation(skeleton, head)) * glm::vec3(0, 0, 1);
            const glm::vec3 between = transformed(glm::inverse(restMatrix(skeleton, head)), attention.from);
            float shares = 0.0f;
            for (const Attention::Part& part : attention.parts) shares += std::max(part.share, 0.0f);
            glm::vec2 animated(0.0f);
            bool first = true;
            for (const Attention::Part& part : attention.parts) {
                const float share = shares > 0.0f ? std::max(part.share, 0.0f) / shares : 1.0f;
                shares -= std::max(part.share, 0.0f);
                const int joint = skeleton.find(part.joint);
                if (joint < 0) continue;
                computeGlobalMatrices(skeleton, pose, *globals); // The ones before have moved the head
                const glm::vec2 now = degreesOf(rotationAt(head) * front);
                if (first) animated = now;
                first = false;
                const glm::vec3 eye = transformed((*globals)[static_cast<std::size_t>(head)], between);
                const auto away = [&](const glm::vec2& a, const glm::vec2& b) {
                    return glm::vec2(shortest(a.x - b.x), a.y - b.y);
                };
                const glm::vec2 goal = animated + away(degreesOf(point - eye), animated) * headWeight;
                const glm::vec2 turn = glm::clamp(away(goal, now) * share, -part.limit, part.limit);
                // Goes from one direction to the other and keeps the head level
                const glm::quat by = turnTo(now + turn) * glm::conjugate(turnTo(now));
                const glm::quat parent = rotationAt(skeleton.joint(joint).parent);
                glm::quat& local = pose.local[static_cast<std::size_t>(joint)].rotation;
                local = glm::normalize(glm::conjugate(parent) * by * parent * local);
            }
        }

        if (attention.eyes.empty() || eyesWeight <= 0.0f) return;
        computeGlobalMatrices(skeleton, pose, *globals);
        const glm::vec3 point = transformed(toModel, attention.eyesPoint());
        for (const std::string& name : attention.eyes) {
            const int joint = skeleton.find(name);
            if (joint < 0) continue;
            // From the front of the head and not from where the eye is, so that its small jumps stay
            const int above = skeleton.joint(joint).parent;
            const glm::quat rest = restRotation(skeleton, above);
            const glm::quat toFront = rest * glm::conjugate(rotationAt(above));
            const glm::vec3 eye((*globals)[static_cast<std::size_t>(joint)][3]);
            const glm::vec2 turn =
                glm::clamp(degreesOf(toFront * (point - eye)), -attention.eyesLimit, attention.eyesLimit);
            glm::quat& local = pose.local[static_cast<std::size_t>(joint)].rotation;
            local = glm::normalize(glm::conjugate(rest) * turnTo(turn * eyesWeight) * rest * local);
        }
    }

} // namespace mge
