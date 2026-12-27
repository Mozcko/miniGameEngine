#include <mge/narrative/ShotCamera.h>

#include <mge/core/anim/Attention.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace mge::narrative {

    namespace {
        constexpr glm::vec3 kUp{0.0f, 1.0f, 0.0f};
        constexpr std::array<std::pair<const char*, ShotSize>, 5> kSizes = {{{"wide", ShotSize::Wide},
                                                                             {"two", ShotSize::Two},
                                                                             {"medium", ShotSize::Medium},
                                                                             {"over", ShotSize::Over},
                                                                             {"close", ShotSize::Close}}};

        glm::vec3 flat(const glm::vec3& v, const glm::vec3& fallback) {
            const glm::vec3 level(v.x, 0.0f, v.z);
            const float length = glm::length(level);
            return length > 1e-4f ? level / length : fallback;
        }

        // Across the line between two people, the same for both of them
        glm::vec3 sideOf(const std::string& of, const std::string& with, const glm::vec3& a,
                         const glm::vec3& b) {
            const glm::vec3 along = of < with ? b - a : a - b;
            return glm::cross(flat(along, {0.0f, 0.0f, 1.0f}), kUp);
        }
    } // namespace

    std::optional<ShotSubject> subjectOf(Registry& registry, Entity entity) {
        const Transform* root = registry.valid(entity) ? registry.tryGet<Transform>(entity) : nullptr;
        if (!root) return std::nullopt;
        ShotSubject out;
        out.eyes = glm::vec3(root->localMatrix() * glm::vec4(eyesOf(registry, entity), 1.0f));
        out.facing = root->rotation;
        return out;
    }

    std::optional<ShotSize> shotSizeByName(std::string_view name) {
        for (const auto& [known, size] : kSizes)
            if (name == known) return size;
        return std::nullopt;
    }

    float usualFov(ShotSize size) {
        switch (size) {
        case ShotSize::Wide: return glm::radians(45.0f);
        case ShotSize::Two: return glm::radians(38.0f);
        case ShotSize::Medium: return glm::radians(34.0f);
        case ShotSize::Over: return glm::radians(32.0f);
        case ShotSize::Close: break;
        }
        return glm::radians(27.0f);
    }

    bool onTheLeft(const std::string& of, const std::string& with, const glm::vec3& camera,
                   const ShotSubjects& subjects) {
        const std::optional<ShotSubject> a = subjects ? subjects(of) : std::nullopt;
        const std::optional<ShotSubject> b = a ? subjects(with) : std::nullopt;
        return b && glm::dot(camera - a->eyes, sideOf(of, with, a->eyes, b->eyes)) < 0.0f;
    }

    std::optional<ShotPlace> framePlace(const ShotFraming& framing, float fovY,
                                        const ShotSubjects& subjects) {
        const std::optional<ShotSubject> subject = subjects ? subjects(framing.of) : std::nullopt;
        if (!subject) return std::nullopt;
        const glm::vec3 face = subject->eyes;
        const std::optional<ShotSubject> other =
            framing.with.empty() || framing.with == framing.of ? std::nullopt : subjects(framing.with);
        const float scale = framing.scale;

        // From the subject to the other one, or to where it looks; and the side that the camera is on
        const glm::vec3 front = flat(subject->facing * glm::vec3(0.0f, 0.0f, 1.0f), {0.0f, 0.0f, 1.0f});
        const glm::vec3 ahead = other ? flat(other->eyes - face, front) : front;
        const glm::vec3 side =
            (framing.left ? -1.0f : 1.0f) *
            (other ? sideOf(framing.of, framing.with, face, other->eyes) : glm::cross(ahead, kUp));
        const auto from = [&](float metres, float degrees) { // Of the line, to the side
            const float angle = glm::radians(degrees);
            return face + metres * scale * (std::cos(angle) * ahead + std::sin(angle) * side);
        };

        ShotSize size = framing.size;
        if (!other && (size == ShotSize::Over || size == ShotSize::Two)) size = ShotSize::Medium;
        ShotPlace out;
        switch (size) {
        case ShotSize::Close:
            out.position = from(1.35f, 28.0f);
            out.target = face + scale * (0.05f * ahead - 0.05f * kUp); // With room where it looks to
            break;
        case ShotSize::Medium:
            out.position = from(2.1f, 32.0f);
            out.target = face + scale * (0.12f * ahead - 0.2f * kUp);
            break;
        case ShotSize::Over: {
            // Behind the other one, whose shoulder takes a side of the picture
            const float gap = glm::length(glm::vec3(other->eyes - face) * glm::vec3(1.0f, 0.0f, 1.0f));
            out.position = other->eyes + scale * (0.85f * ahead + 0.52f * side + 0.06f * kUp);
            out.target = face - scale * (0.12f * kUp) - (0.07f * gap) * side;
            break;
        }
        case ShotSize::Two:
        case ShotSize::Wide: {
            const bool wide = size == ShotSize::Wide;
            const glm::vec3 middle = other ? 0.5f * (face + other->eyes) : face;
            const float half =
                (other ? 0.5f * glm::distance(face, other->eyes) : 0.0f) + (wide ? 1.2f : 0.45f) * scale;
            // On a screen of 16:9, and their heads with the rest of them
            const float tangent = std::max(std::tan(0.5f * fovY), 1e-2f);
            const float away =
                std::max(half / (tangent * 16.0f / 9.0f), (wide ? 1.3f : 0.6f) * scale / tangent);
            out.position = middle + away * (other ? side : glm::normalize(ahead + 0.5f * side)) +
                           (wide ? 0.3f : 0.0f) * scale * kUp;
            out.target = middle - (wide ? 0.6f : 0.2f) * scale * kUp;
            break;
        }
        }
        return out;
    }

    ShotLens lensOf(const ShotFocus& focus, const glm::vec3& position, const glm::quat& rotation,
                    float target, const ShotSubjects& subjects) {
        ShotLens out;
        if (focus.none()) return out;
        out.distance = focus.distance;
        if (focus.on == "target") {
            out.distance = target;
        } else if (!focus.on.empty()) {
            const std::optional<ShotSubject> subject = subjects ? subjects(focus.on) : std::nullopt;
            if (!subject) return out; // All sharp, and not whoever isn't there
            out.distance = glm::dot(subject->eyes - position, rotation * glm::vec3(0.0f, 0.0f, -1.0f));
        }
        out.distance = std::max(out.distance, 0.05f);
        // Of a portrait lens, more or less: the closer it is, the less is sharp
        out.region = focus.region >= 0.0f ? focus.region : 0.1f * out.distance;
        out.falloff = focus.falloff >= 0.0f ? focus.falloff : 0.6f * out.distance;
        out.blur = focus.blur;
        return out;
    }

    ShotLens mixLenses(const ShotLens& a, const ShotLens& b, float t) {
        if (t <= 0.0f) return a;
        if (t >= 1.0f) return b;
        if (a.blur <= 0.0f || b.blur <= 0.0f) { // Only the blur comes or goes
            ShotLens out = a.blur > 0.0f ? a : b;
            out.blur = a.blur + (b.blur - a.blur) * t;
            return out;
        }
        ShotLens out;
        // As a lens turns: quickly far away, slowly close to it
        out.distance = 1.0f / (1.0f / a.distance + (1.0f / b.distance - 1.0f / a.distance) * t);
        out.region = a.region + (b.region - a.region) * t;
        out.falloff = a.falloff + (b.falloff - a.falloff) * t;
        out.blur = a.blur + (b.blur - a.blur) * t;
        return out;
    }

} // namespace mge::narrative
