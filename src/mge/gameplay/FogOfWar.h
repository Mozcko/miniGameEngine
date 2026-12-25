#pragma once

#include <mge/core/Json.h>
#include <mge/core/nav/NavAgent.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

// Fog of war (#517) on a grid: what each team sees now, and what it has seen before. Headless and
// deterministic.
//
//   FogOfWar fog({128, 128});
//   fog.setHeight({40, 12}, FogOfWar::kWall);
//   registry.add<FogViewer>(scout, {9.0f});             // Sees 9 cells far
//   addFogSystem(world, fog, mapping);
//   if (fog.state(cell, 0) == FogState::Visible) ...    // Team 0 sees it
//   fogPicture.update(fog, 0, dt);                      // To draw it: a texture with a pixel per cell
//
// A viewer costs only when it gets to another cell (some microseconds, depending on how far it sees).
namespace mge {

    enum class FogState : std::uint8_t {
        Hidden,
        Explored, // Seen before, not now
        Visible
    };

    // Component: an entity (with Transform) that sees the cells around it for its team
    struct FogViewer {
        float radius = 8.0f; // In cells
        int team = 0;
        // Sees over what is up to this much higher than the ground where it stands. Infinite: over everything
        float eyeHeight = 0.0f;
    };

    class FogOfWar {
    public:
        static constexpr int kMaxTeams = 8;
        static constexpr float kWall = std::numeric_limits<float>::infinity(); // Height that nobody sees over

        FogOfWar() = default;
        explicit FogOfWar(glm::ivec2 size) { reset(size); }

        void reset(glm::ivec2 size); // All hidden, all flat, no viewers and no allies
        glm::ivec2 size() const { return m_size; }
        bool inside(glm::ivec2 cell) const {
            return cell.x >= 0 && cell.y >= 0 && cell.x < m_size.x && cell.y < m_size.y;
        }

        // Ground heights (0 at first). A cell higher than a viewer's eyes (the height of its cell plus its
        // eyeHeight) can be seen, but not what is behind it. Whoever has it in range looks again at once.
        void setHeight(glm::ivec2 cell, float height);
        float height(glm::ivec2 cell) const { return inside(cell) ? m_height[index(cell)] : 0.0f; }

        // What `team` sees also counts for `ally`, but not the other way round
        void shareSight(int team, int ally, bool on = true);

        // The state of a cell for a team, with what its allies share. Hidden outside of the grid
        FogState state(glm::ivec2 cell, int team) const;
        bool visible(glm::ivec2 cell, int team) const { return state(cell, team) == FogState::Visible; }

        // A viewer of the game's own, by a number that it chooses (entities have theirs). To be called again
        // whenever it moves
        void look(std::uint32_t viewer, glm::ivec2 cell, const FogViewer& how);
        void forget(std::uint32_t viewer);

        // All the FogViewers with a Transform; those that are gone since the last time no longer see
        void update(Registry& registry, const NavGridMapping& mapping = {});

        // As if it had been seen (a map that the player finds)
        void explore(glm::ivec2 cell, int team);
        void exploreAll(int team);

        // Changes with every change of what is visible or explored (for caches)
        std::uint64_t revision() const { return m_revision; }

        // What was explored; the viewers come back with their entities. False (and nothing changes) if it
        // isn't that, or of another size
        json::Value save() const;
        bool load(const json::Value& saved);

    private:
        struct Viewer {
            glm::ivec2 cell{0};
            FogViewer how;
            std::vector<std::uint32_t> seen; // Cells, with those that come twice
            std::uint32_t round = 0;         // Of the last update() that found its entity
        };
        std::size_t index(glm::ivec2 cell) const {
            return static_cast<std::size_t>(cell.y) * static_cast<std::size_t>(m_size.x) +
                   static_cast<std::size_t>(cell.x);
        }
        Viewer& lookAs(std::uint64_t key, glm::ivec2 cell, const FogViewer& how);
        void show(Viewer& viewer);
        void hide(Viewer& viewer);

        glm::ivec2 m_size{0};
        std::vector<float> m_height;
        std::vector<std::uint8_t> m_visible, m_explored; // A bit per team
        std::vector<std::uint16_t> m_count[kMaxTeams];   // Viewers that see the cell. Empty until needed
        std::uint8_t m_sees[kMaxTeams] = {1, 2, 4, 8, 16, 32, 64, 128}; // Teams whose sight it has
        std::unordered_map<std::uint64_t, Viewer> m_viewers;
        std::uint32_t m_round = 0;
        std::uint64_t m_revision = 1;
    };

    // Updates the fog in the Fixed phase. Add it after the systems that move things
    void addFogSystem(World& world, FogOfWar& fog, NavGridMapping mapping = {});

    // The fog of a team as a picture to draw over the map: black, with an alpha that fades from one state to
    // the other. One RGBA pixel per cell, first the row y = 0.
    class FogPicture {
    public:
        float hidden = 1.0f, explored = 0.55f; // Alpha. What is visible has 0
        float fadeSeconds = 0.25f;             // From hidden to visible

        // True if a pixel changed (upload it again)
        bool update(const FogOfWar& fog, int team, float dt);
        const std::vector<std::uint8_t>& pixels() const { return m_pixels; }

    private:
        std::vector<float> m_alpha;
        std::vector<std::uint8_t> m_pixels;
        std::uint64_t m_revision = 0;
        int m_team = -1;
        bool m_fading = false;
    };

} // namespace mge
