// Strategy toolkit for Python (#517, headless): fog of war, choosing units on the screen, orders for groups.
// Mirrors the C API's mge_fog_*, mge_selection_* and mge_group_orders_*
#include "App.h"
#include "Common.h"
#include "Fx.h"

#include <mge/core/Json.h>
#include <mge/gameplay/FogOfWar.h>
#include <mge/gameplay/GroupOrders.h>
#include <mge/gameplay/Selection.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        using Cell = std::pair<int, int>;
        using Point = std::pair<float, float>;

        int validTeam(int team) {
            if (team < 0 || team >= mge::FogOfWar::kMaxTeams) throw nb::value_error("Fog: teams are 0 to 7");
            return team;
        }
        mge::NavGridMapping mappingOf(const Point& origin, float cellSize) {
            if (!(cellSize > 0.0f)) throw nb::value_error("cell_size must be more than 0");
            return {{origin.first, origin.second}, cellSize};
        }
        std::vector<mge::Entity> entitiesOf(const std::vector<PyEntity>& entities) {
            std::vector<mge::Entity> all;
            for (const PyEntity& entity : entities) all.push_back(entity.toEngine());
            return all;
        }
        std::vector<PyEntity> chosen(mge::Selection& selection, PyWorld& world) {
            std::vector<PyEntity> all;
            for (const mge::Entity entity : selection.entities(world.registry())) all.emplace_back(entity);
            return all;
        }

        void initFog(nb::module_& m) {
            nb::enum_<mge::FogState>(m, "FogState")
                .value("HIDDEN", mge::FogState::Hidden)
                .value("EXPLORED", mge::FogState::Explored, "Seen before, not now.")
                .value("VISIBLE", mge::FogState::Visible);
            nb::class_<mge::FogViewer>(
                m, "FogViewer", "Component: an entity (with a Transform) that sees the cells around it.")
                .def(
                    "__init__",
                    [](mge::FogViewer* self, float radius, int team, float eyeHeight) {
                        new (self) mge::FogViewer{radius, validTeam(team), eyeHeight};
                    },
                    nb::arg("radius") = 8.0f, nb::arg("team") = 0, nb::arg("eye_height") = 0.0f)
                .def_rw("radius", &mge::FogViewer::radius, "In cells.")
                .def_ro("team", &mge::FogViewer::team, "0 to 7.")
                .def_rw(
                    "eye_height", &mge::FogViewer::eyeHeight,
                    "Sees over what is up to this much higher than its ground. math.inf: over everything.");
            using Fog = mge::FogOfWar;
            nb::class_<Fog>(
                m, "FogOfWar",
                "What each team sees of a grid of cells (x, y), and what it has seen. Cell (x, y) covers "
                "origin + [x, x + 1) by [y, y + 1), times cell_size, of the ground plane.")
                .def(
                    "__init__",
                    [](Fog* self, int width, int height) {
                        if (width <= 0 || height <= 0) throw nb::value_error("FogOfWar: at least 1 x 1");
                        new (self) Fog({width, height});
                    },
                    nb::arg("width"), nb::arg("height"), "All hidden and flat.")
                .def_prop_ro("size", [](const Fog& f) { return Cell(f.size().x, f.size().y); })
                .def(
                    "set_height",
                    [](Fog& f, Cell c, float height) { f.setHeight({c.first, c.second}, height); },
                    nb::arg("cell"), nb::arg("height"),
                    "A cell that is higher than a viewer's eyes can be seen, but not what is behind it. "
                    "math.inf: "
                    "nobody sees over it.")
                .def("share_sight", &Fog::shareSight, nb::arg("team"), nb::arg("for_team"),
                     nb::arg("on") = true,
                     "What `team` sees also counts for `for_team`, but not the other way round.")
                .def(
                    "state",
                    [](const Fog& f, Cell c, int team) { return f.state({c.first, c.second}, team); },
                    nb::arg("cell"), nb::arg("team") = 0)
                .def(
                    "visible",
                    [](const Fog& f, Cell c, int team) { return f.visible({c.first, c.second}, team); },
                    nb::arg("cell"), nb::arg("team") = 0)
                .def(
                    "look",
                    [](Fog& f, std::uint32_t viewer, Cell c, const mge::FogViewer& how) {
                        f.look(viewer, {c.first, c.second}, how);
                    },
                    nb::arg("viewer"), nb::arg("cell"), nb::arg("how"),
                    "A viewer of the game's own, by a number that it chooses. Call it again whenever it "
                    "moves.")
                .def("forget", &Fog::forget, nb::arg("viewer"))
                .def(
                    "update",
                    [](Fog& f, PyWorld& world, const Point& origin, float cellSize) {
                        f.update(world.registry(), mappingOf(origin, cellSize));
                    },
                    nb::arg("world"), nb::arg("origin") = Point(0.0f, 0.0f), nb::arg("cell_size") = 1.0f,
                    "In on_fixed_update: looks where all the FogViewers are now.")
                .def(
                    "explore", [](Fog& f, Cell c, int team) { f.explore({c.first, c.second}, team); },
                    nb::arg("cell"), nb::arg("team") = 0, "As if it had been seen.")
                .def("explore_all", &Fog::exploreAll, nb::arg("team") = 0)
                .def_prop_ro("revision", &Fog::revision, "Changes with what is visible or explored.")
                .def(
                    "save", [](const Fog& f) { return mge::json::write(f.save()); },
                    "What was explored, as JSON.")
                .def(
                    "load",
                    [](Fog& f, const std::string& saved) {
                        const mge::json::ParseResult parsed = mge::json::parse(saved);
                        return parsed && f.load(*parsed.value);
                    },
                    nb::arg("saved"), "False, and nothing changes, if it isn't that, or of another size.");
            using Picture = mge::FogPicture;
            nb::class_<Picture>(
                m, "FogPicture",
                "A team's fog as a picture to draw over the map: black, with an alpha that fades.")
                .def(nb::init<>())
                .def_rw("hidden", &Picture::hidden, "Alpha of what is hidden.")
                .def_rw("explored", &Picture::explored, "Alpha of what is explored. What is visible has 0.")
                .def_rw("fade_seconds", &Picture::fadeSeconds, "From hidden to visible.")
                .def("update", &Picture::update, nb::arg("fog"), nb::arg("team"), nb::arg("dt"),
                     "True if a pixel changed.")
                .def_prop_ro(
                    "pixels",
                    [](const Picture& p) {
                        return nb::bytes(reinterpret_cast<const char*>(p.pixels().data()), p.pixels().size());
                    },
                    "width * height RGBA pixels, first the row y = 0.");
        }

        void initSelection(nb::module_& m) {
            using mge::ScreenView;
            using mge::Selectable;
            nb::class_<Selectable>(m, "Selectable", "Component: what the player can choose.")
                .def(
                    "__init__",
                    [](Selectable* self, float radius, int team, int kind, int priority) {
                        new (self) Selectable{radius, team, kind, priority};
                    },
                    nb::arg("radius") = 0.5f, nb::arg("team") = 0, nb::arg("kind") = 0,
                    nb::arg("priority") = 0)
                .def_rw("radius", &Selectable::radius, "Around the Transform's position.")
                .def_rw("team", &Selectable::team)
                .def_rw("kind", &Selectable::kind, "Those that Selection.kind_at takes together.")
                .def_rw("priority", &Selectable::priority,
                        "A box takes only the ones with the highest: units before buildings.")
                .def_ro("selected", &Selectable::selected, "Written by the Selection.");
            nb::class_<ScreenView>(m, "ScreenView",
                                   "A camera and the size of what it is drawn to: see "
                                   "Application.screen_view. Points are pixels, "
                                   "origin top left, y down.")
                .def(
                    "__init__",
                    [](ScreenView* self, const glm::mat4& viewProjection, float width, float height) {
                        new (self) ScreenView(viewProjection, {width, height});
                    },
                    nb::arg("view_projection"), nb::arg("width"), nb::arg("height"))
                .def(
                    "project",
                    [](const ScreenView& v, const glm::vec3& position,
                       float radius) -> std::optional<std::pair<glm::vec2, float>> {
                        const auto spot = v.project(position, radius);
                        if (!spot) return std::nullopt;
                        return std::pair(spot->centre, spot->radius);
                    },
                    nb::arg("position"), nb::arg("radius") = 0.0f,
                    "Where a sphere is on the screen (point, radius), or None behind the camera.")
                .def("ground", &ScreenView::ground, nb::arg("point"), nb::arg("y") = 0.0f,
                     "Where the line of sight through a point meets the height y, or None.")
                .def(
                    "entity_at",
                    [](const ScreenView& v, PyWorld& world, const glm::vec2& point,
                       float slop) -> std::optional<PyEntity> {
                        const mge::Entity it = mge::entityAt(world.registry(), v, point, {}, slop);
                        if (!world.registry().valid(it)) return std::nullopt;
                        return PyEntity(it);
                    },
                    nb::arg("world"), nb::arg("point"), nb::arg("slop") = 4.0f,
                    "The Selectable under a point, of any team, or at most `slop` pixels from it. None if "
                    "none is.");
            nb::enum_<mge::SelectMode>(m, "SelectMode")
                .value("REPLACE", mge::SelectMode::Replace)
                .value("ADD", mge::SelectMode::Add)
                .value("TOGGLE", mge::SelectMode::Toggle, "Those that are in it leave.");
            using mge::Selection;
            constexpr auto kReplace = mge::SelectMode::Replace;
            nb::class_<Selection>(
                m, "Selection",
                "What one player has chosen, of one team (-1 = any). Entities that are gone leave "
                "by themselves.")
                .def(
                    "__init__",
                    [](Selection* self, int team) {
                        new (self) Selection();
                        self->team = team;
                    },
                    nb::arg("team") = 0)
                .def_rw("team", &Selection::team)
                .def(
                    "entities", [](Selection& s, PyWorld& world) { return chosen(s, world); },
                    nb::arg("world"))
                .def(
                    "click",
                    [](Selection& s, PyWorld& world, const ScreenView& view, const glm::vec2& point,
                       mge::SelectMode mode) {
                        s.click(world.registry(), view, point, mode);
                        return chosen(s, world);
                    },
                    nb::arg("world"), nb::arg("view"), nb::arg("point"), nb::arg("mode") = kReplace)
                .def(
                    "box",
                    [](Selection& s, PyWorld& world, const ScreenView& view, const glm::vec2& a,
                       const glm::vec2& b, mge::SelectMode mode) {
                        s.box(world.registry(), view, a, b, mode);
                        return chosen(s, world);
                    },
                    nb::arg("world"), nb::arg("view"), nb::arg("a"), nb::arg("b"), nb::arg("mode") = kReplace,
                    "All that the box between two opposite corners touches.")
                .def(
                    "kind_at",
                    [](Selection& s, PyWorld& world, const ScreenView& view, const glm::vec2& point,
                       mge::SelectMode mode) {
                        s.kindAt(world.registry(), view, point, mode);
                        return chosen(s, world);
                    },
                    nb::arg("world"), nb::arg("view"), nb::arg("point"), nb::arg("mode") = kReplace,
                    "All on the screen of the same kind as the one there (a double click).")
                .def(
                    "select",
                    [](Selection& s, PyWorld& world, const std::vector<PyEntity>& entities,
                       mge::SelectMode mode) {
                        s.select(world.registry(), entitiesOf(entities), mode);
                        return chosen(s, world);
                    },
                    nb::arg("world"), nb::arg("entities"), nb::arg("mode") = kReplace, "[] clears it.")
                .def(
                    "store",
                    [](Selection& s, PyWorld& world, int group) { s.store(world.registry(), group); },
                    nb::arg("world"), nb::arg("group"), "Keeps what is chosen as a group, 0 to 9.")
                .def(
                    "recall",
                    [](Selection& s, PyWorld& world, int group, mge::SelectMode mode) {
                        return s.recall(world.registry(), group, mode);
                    },
                    nb::arg("world"), nb::arg("group"), nb::arg("mode") = kReplace,
                    "Chooses it again. False, and nothing changes, if nobody is left.");
        }

        void initUnits(nb::module_& m) {
            using mge::NavAgent;
            nb::class_<NavAgent>(m, "NavAgent", "Component: how a unit moves.")
                .def(
                    "__init__",
                    [](NavAgent* self, float maxSpeed, float maxAccel, float radius, float separation) {
                        new (self) NavAgent();
                        self->maxSpeed = maxSpeed;
                        self->maxAccel = maxAccel;
                        self->radius = radius;
                        self->separationStrength = separation;
                    },
                    nb::arg("max_speed") = NavAgent{}.maxSpeed, nb::arg("max_accel") = NavAgent{}.maxAccel,
                    nb::arg("radius") = NavAgent{}.radius,
                    nb::arg("separation") = NavAgent{}.separationStrength)
                .def_rw("max_speed", &NavAgent::maxSpeed)
                .def_rw("max_accel", &NavAgent::maxAccel)
                .def_rw("radius", &NavAgent::radius, "They keep twice this between them.")
                .def_rw("separation", &NavAgent::separationStrength, "How hard they push each other away.")
                .def_ro("velocity", &NavAgent::velocity, "x and z.");
            using mge::Formation;
            nb::enum_<Formation>(m, "Formation")
                .value("BOX", Formation::Box)
                .value("LINE", Formation::Line, "About four times as wide as deep.")
                .value("COLUMN", Formation::Column, "About four times as deep as wide.")
                .value("WEDGE", Formation::Wedge)
                .value("CIRCLE", Formation::Circle);
            m.def("formation_offsets", &mge::formationOffsets, nb::arg("formation"), nb::arg("count"),
                  nb::arg("spacing"),
                  "The places around (0, 0), the front ones first: x (right), y (forward).");
            using mge::UnitOrders;
            nb::class_<UnitOrders>(m, "UnitOrders",
                                   "Component that GroupOrders adds to the units that it gives an order.")
                .def_prop_ro("moving", &UnitOrders::moving)
                .def_rw("hold", &UnitOrders::hold,
                        "Stands still for now, because it shoots or so, and goes on later.")
                .def_prop_ro(
                    "places",
                    [](const UnitOrders& orders) {
                        std::vector<glm::vec2> places;
                        for (const mge::UnitMove& move : orders.moves) places.push_back(move.place);
                        return places;
                    },
                    "Where it still has to go: x and z.");
            using mge::GroupOrders;
            nb::class_<GroupOrders>(
                m, "GroupOrders",
                "Walks groups of units (entities with a Transform and a NavAgent) around the "
                "obstacles of a grid, each one to its own place in a formation.")
                .def(
                    "__init__",
                    [](GroupOrders* self, int width, int height, std::vector<float> costs,
                       const Point& origin, float cellSize) {
                        if (width <= 0 || height <= 0 ||
                            costs.size() !=
                                static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) {
                            throw nb::value_error("GroupOrders: costs must have width * height values");
                        }
                        const mge::NavGridMapping mapping = mappingOf(origin, cellSize);
                        new (self) GroupOrders();
                        self->setMap({width, height}, std::move(costs), mapping);
                    },
                    nb::arg("width"), nb::arg("height"), nb::arg("costs"),
                    nb::arg("origin") = Point(0.0f, 0.0f), nb::arg("cell_size") = 1.0f,
                    "costs: as for find_grid_path.")
                .def(
                    "set_cost",
                    [](GroupOrders& o, Cell c, float cost) { o.setCost({c.first, c.second}, cost); },
                    nb::arg("cell"), nb::arg("cost"),
                    "Something was built or torn down: units on their way go around it.")
                .def(
                    "move",
                    [](GroupOrders& o, PyWorld& world, const std::vector<PyEntity>& units,
                       const glm::vec3& target, Formation formation, float spacing,
                       std::optional<glm::vec2> facing, bool queue, bool keepTogether) {
                        GroupOrders::Options options;
                        options.formation = formation;
                        options.spacing = spacing;
                        options.facing = facing;
                        options.queue = queue;
                        options.keepTogether = keepTogether;
                        return o.move(world.registry(), entitiesOf(units), target, options);
                    },
                    nb::arg("world"), nb::arg("units"), nb::arg("target"),
                    nb::arg("formation") = Formation::Box, nb::arg("spacing") = 0.0f,
                    nb::arg("facing") = nb::none(), nb::arg("queue") = false, nb::arg("keep_together") = true,
                    "spacing 0: 2.5 times the largest radius. facing: x and z; None = the way they are "
                    "going. "
                    "queue: after what they are doing. keep_together: all as fast as the slowest one. Those "
                    "that "
                    "can't get there go as close as they can. Returns how many obey.")
                .def(
                    "stop",
                    [](GroupOrders& o, PyWorld& world, const std::vector<PyEntity>& units) {
                        o.stop(world.registry(), entitiesOf(units));
                    },
                    nb::arg("world"), nb::arg("units"),
                    "They stay where they are. Also for units that the game puts elsewhere.")
                .def(
                    "step", [](GroupOrders& o, PyWorld& world, float dt) { o.step(world.registry(), dt); },
                    nb::arg("world"), nb::arg("dt"), "Moves all the units. In on_fixed_update.");
        }
    } // namespace

    void addStrategyMethods(nb::class_<mge::Application, PyApplication>& app) {
        app.def_prop_ro(
            "screen_view",
            [](mge::Application& self) {
                const PyScenePass& scene = static_cast<PyApplication*>(&self)->scene();
                return mge::ScreenView(scene.projection() * scene.view(), glm::vec2(self.viewport()));
            },
            "The camera of the renderer and the window, to find what is under the mouse.");
    }

    void initStrategy(nb::module_& m) {
        initFog(m);
        initSelection(m);
        initUnits(m);
    }

} // namespace mge::python
