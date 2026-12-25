#pragma once

#include <mge/core/Camera2D.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/math/Geometry.h>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

// Choosing entities on the screen (#517), as in a strategy game: with a click, with a box, all of a kind, and
// groups to come back to. Headless. Points are pixels, origin top-left, y down.
//
//   registry.add<Selectable>(soldier, {0.5f, 0});       // Radius, team
//   ScreenView view(cameraMatrices(world, camera, app.viewport()), app.viewport());
//   gesture.press(mouse); gesture.move(mouse);          // With the button: a rectangle to draw
//   if (auto done = gesture.release(mouse, time)) selection.apply(registry, view, *done,
//   SelectMode::Replace); orders.move(registry, selection.entities(), target);
namespace mge {

    // Component: it can be chosen
    struct Selectable {
        float radius = 0.5f; // Around the Transform's position, in world units
        int team = 0;
        int kind = 0;          // Those that a double click takes together
        int priority = 0;      // A box takes only the ones with the highest: units before buildings
        bool selected = false; // Written by Selection
    };

    // Where things are on the screen
    class ScreenView {
    public:
        ScreenView(const glm::mat4& viewProjection, glm::vec2 viewport);
        ScreenView(const CameraMatrices& camera, glm::vec2 viewport);
        explicit ScreenView(const Camera2D& camera); // Of x and y

        struct Spot {
            glm::vec2 centre; // Pixels
            float radius;     // Pixels
            float depth;      // Less is closer
        };
        // Nothing if it is behind the camera
        std::optional<Spot> project(const glm::vec3& centre, float radius) const;
        // What is under a point: the way from the camera into the world, and where it meets the height y
        Ray ray(glm::vec2 point) const;
        std::optional<glm::vec3> ground(glm::vec2 point, float y = 0.0f) const;
        glm::vec2 viewport() const { return m_viewport; }

    private:
        glm::mat4 m_matrix;
        glm::vec2 m_viewport;
    };

    // Says which entities count (those that the fog doesn't hide, …). Empty: all
    using SelectFilter = std::function<bool(Entity, const Selectable&)>;

    // The Selectable under a point, at most `slop` pixels from it: the closest to the camera of those that
    // contain the point, or else the nearest one to it. Null if there is none
    Entity entityAt(Registry& registry, const ScreenView& view, glm::vec2 point,
                    const SelectFilter& filter = {}, float slop = 4.0f);
    // All that the box between two opposite corners touches, in the order of the registry
    std::vector<Entity> entitiesInBox(Registry& registry, const ScreenView& view, glm::vec2 a, glm::vec2 b,
                                      const SelectFilter& filter = {});

    enum class SelectMode : std::uint8_t {
        Replace,
        Add,
        Toggle // Those that are in it leave
    };

    // Turns presses of the pointer into clicks, double clicks and boxes
    struct SelectGesture {
        enum class Kind : std::uint8_t {
            Click,
            DoubleClick,
            Box
        };
        struct Result {
            Kind kind;
            glm::vec2 from, to;
        };
        float boxDistance = 6.0f; // Pixels. With less it is a click
        double doubleClickSeconds = 0.35;

        void press(glm::vec2 point);
        void move(glm::vec2 point);
        std::optional<Result> release(glm::vec2 point, double time);
        void cancel() { m_down = false; }
        // While a box is being drawn, its corners: top left and bottom right
        std::optional<std::array<glm::vec2, 2>> box() const;

    private:
        bool m_down = false, m_isBox = false;
        glm::vec2 m_from{0.0f}, m_to{0.0f}, m_lastClick{0.0f};
        double m_lastTime = -1e9;
    };

    // What is chosen now. Entities that are destroyed, or lose their Selectable, leave by themselves
    class Selection {
    public:
        static constexpr int kGroups = 10;

        int team = 0;        // The only one of which it takes entities. -1: any
        SelectFilter filter; // Besides the team

        void apply(Registry& registry, const ScreenView& view, const SelectGesture::Result& gesture,
                   SelectMode mode = SelectMode::Replace);
        void click(Registry& registry, const ScreenView& view, glm::vec2 point,
                   SelectMode mode = SelectMode::Replace);
        void box(Registry& registry, const ScreenView& view, glm::vec2 a, glm::vec2 b,
                 SelectMode mode = SelectMode::Replace);
        // All on the screen of the same kind as the one there
        void kindAt(Registry& registry, const ScreenView& view, glm::vec2 point,
                    SelectMode mode = SelectMode::Replace);
        // These, in this order; those that aren't Selectable, or of another team, are left out
        void select(Registry& registry, const std::vector<Entity>& entities,
                    SelectMode mode = SelectMode::Replace);
        void clear(Registry& registry) { select(registry, {}); }

        // Without the ones that are gone
        const std::vector<Entity>& entities(Registry& registry);

        // Groups 0 to 9: keep what is chosen, and choose it again (false if nobody is left)
        void store(Registry& registry, int group);
        bool recall(Registry& registry, int group, SelectMode mode = SelectMode::Replace);

    private:
        bool takes(Entity entity, const Selectable& selectable) const;

        std::vector<Entity> m_entities;
        std::array<std::vector<Entity>, kGroups> m_groups;
    };

} // namespace mge
