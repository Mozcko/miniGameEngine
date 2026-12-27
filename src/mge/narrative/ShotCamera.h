#pragma once

#include <mge/core/CameraMotion.h>
#include <mge/core/ecs/Entity.h>
#include <mge/core/math/Easing.h>
#include <mge/core/math/Spline.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace mge {
    class Registry;
}

// What the camera of a shot does (#547): where it is from those it shows, how it moves, whose hands hold it,
// and what is in focus. Parts of narrative::ShotDef, all of them functions of the time since the shot
// started.
namespace mge::narrative {

    // Somebody that a shot shows
    struct ShotSubject {
        glm::vec3 eyes{0.0f};
        glm::quat facing{1.0f, 0.0f, 0.0f, 0.0f}; // They look along its +Z
    };
    // Where somebody is now. Nothing: nobody has that name
    using ShotSubjects = std::function<std::optional<ShotSubject>(std::string_view name)>;
    // The root of a character, with its eyes where its Attention has them
    std::optional<ShotSubject> subjectOf(Registry& registry, Entity entity);

    enum class ShotSize : std::uint8_t {
        Wide,   // Both, whole, and what is around them
        Two,    // Both, from the waist up
        Medium, // One, from the chest up
        Over,   // One, over the shoulder of the other
        Close   // A face
    };
    std::optional<ShotSize> shotSizeByName(std::string_view name); // "wide", "two", "medium", "over", "close"

    // The camera from where people are, instead of a position and a target. All the shots of the same two
    // with the same `left` are on the same side of the line between them, whoever they show: cutting from one
    // to another never crosses it, so nobody seems to turn around
    struct ShotFraming {
        ShotSize size = ShotSize::Medium;
        std::string of;
        std::string with;   // Whom they talk to. Empty: from the front, and there is no Over or Two
        bool left = false;  // The other side of the line
        float scale = 1.0f; // Of the distances, for those who aren't of the size of a person
    };
    float usualFov(ShotSize size); // Radians
    struct ShotPlace {
        glm::vec3 position{0.0f};
        glm::vec3 target{0.0f};
    };
    // fovY: of the shot, to fit both in it. Nothing: `of` isn't there
    std::optional<ShotPlace> framePlace(const ShotFraming& framing, float fovY, const ShotSubjects& subjects);
    // Whether a camera that is there is on the `left` of these two
    bool onTheLeft(const std::string& of, const std::string& with, const glm::vec3& camera,
                   const ShotSubjects& subjects);

    // Along the shot, once. They add up: a dolly and a zoom at the same time is what Vertigo does
    struct ShotMove {
        float seconds = 0.0f; // 0: it doesn't move
        ease::Ease ease = ease::Ease::InOutSine;
        Spline path;                     // From the position on; empty: from there
        std::optional<glm::vec3> target; // Where it looks at the end
        float dolly = 0.0f;              // Metres towards the target
        float truck = 0.0f;              // Metres to its right, with the target
        float crane = 0.0f;              // Metres up, looking at the target
        float orbit = 0.0f;              // Degrees around the target; > 0: to its right
        std::optional<float> fovY;       // Radians, at the end
    };

    // What is sharp, for a post-processing with depth of field (ShotLook.h)
    struct ShotFocus {
        std::string on;        // Somebody, or "target": what the shot looks at. Empty: `distance`
        float distance = 0.0f; // Metres
        float region = -1.0f;  // Metres that are sharp, before and after it. < 0: more, the further it is
        float falloff = -1.0f; // Metres until the rest is as blurred as it gets. < 0: the same
        float blur = 8.0f;     // Pixels
        bool none() const { return blur <= 0.0f || (on.empty() && distance <= 0.0f); }
    };
    struct ShotLens { // The same, at a moment
        float distance = 0.0f;
        float region = 0.0f;
        float falloff = 1.0f;
        float blur = 0.0f; // 0: everything is sharp
    };
    // From a camera; `target`: the distance to what it looks at
    ShotLens lensOf(const ShotFocus& focus, const glm::vec3& position, const glm::quat& rotation,
                    float target, const ShotSubjects& subjects);
    ShotLens mixLenses(const ShotLens& a, const ShotLens& b, float t);

} // namespace mge::narrative
