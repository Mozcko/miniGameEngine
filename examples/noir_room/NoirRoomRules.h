#pragma once

#include <mge/core/ecs/Registry.h>
#include <mge/core/math/Geometry.h>
#include <mge/core/dialogue/Dialogue.h>
#include <mge/narrative/AcousticStealth.h>
#include <mge/narrative/ClueJournal.h>
#include <mge/narrative/PropInspect.h>
#include <mge/narrative/ShotDirector.h>
#include <mge/narrative/StorySave.h>
#include <mge/physics/CollisionWorld.h>
#include <mge/physics/MeshCollider.h>
#include <mge/procgen/MeshData.h>

#include <glm/glm.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// Noir room (#417): a zero-asset detective vertical slice for the narrative module. A rainy office at night:
// the player walks between a desk (tungsten lamp, leather notebook), a holoscreen on the wall and the window.
// Someone has bugged the lamp. Searching it is noisy, so the holoscreen's news broadcast has to mask the
// search; the notebook hides a radio frequency on its second page. Bug + frequency make a deduction, which
// ends in a timed choice. Everything here is headless and deterministic: the view (NoirRoomApp.cpp) only
// draws this state, and tests/examples/test_noir_room.cpp plays it with a ManualClock.
namespace noir {

    enum class Mode {
        Explore,  // Walking; the focused hotspot shows a prompt
        Dialogue, // A Yarn node is running (lines are advanced by the view or the test)
        Inspect,  // Close-up of a prop (PropInspect)
        Solved    // The case is closed; the ending's dialogue may still be running
    };

    // One fixed step of input. `move` is in world XZ (the view turns stick/keys into it, camera-relative).
    struct NoirInput {
        glm::vec2 move{0.0f};
        bool interact = false;  // Explore: use the focused hotspot
        bool back = false;      // Inspect: put the prop down
        glm::vec2 rotate{0.0f}; // Inspect: drag in pixels
        bool nextPage = false;  // Inspect: turn the notebook's page
    };

    // Props that can be inspected
    enum class Prop {
        None,
        Lamp,
        Notebook
    };

    // A sound the view should play (synthesized; ids match NoirRoomApp)
    enum class Cue {
        Footstep,
        Interact,
        Clue,
        Screw,  // Searching the lamp
        Static, // The bug noticed the search
        Page,
        ScreenOn,
        ScreenOff,
        Thunder
    };

    struct RoomLayout {
        // Room: x in [−3, 3], z in [−2.5, 2.5], height 3
        glm::vec3 halfSize{3.0f, 1.5f, 2.5f};
        glm::vec3 desk{0.9f, 0.0f, -1.7f};        // Desk centre on the floor
        float deskTop = 0.78f;                    // Height of the desk top
        glm::vec3 lamp{1.45f, 0.78f, -1.85f};     // Lamp base (on the desk)
        glm::vec3 notebook{0.55f, 0.78f, -1.55f}; // Notebook centre (on the desk)
        glm::vec3 screen{2.94f, 1.55f, 0.6f};     // Holoscreen centre (right wall)
        glm::vec3 window{-1.4f, 1.6f, -2.5f};     // Window centre (back wall)
        glm::vec2 windowSize{1.6f, 1.2f};
        glm::vec3 playerStart{-0.4f, 0.0f, 1.4f};
    };

    struct NoirSettings {
        float walkSpeed = 1.6f;
        float playerRadius = 0.3f;
        float choiceTimeout = 6.0f; // Seconds for timed choices (options of nodes tagged #timed)
        float searchNoise = 52.0f;  // dB of unscrewing the lamp, per second of inspection
        float screenLevel = 64.0f;  // dB of the holoscreen's broadcast
        float footstepInterval = 0.45f;
    };

    class NoirRoom {
    public:
        explicit NoirRoom(NoirSettings settings = {});

        // One fixed step (call it at the tick rate)
        void update(float dt, const NoirInput& input);

        Mode mode() const { return m_mode; }
        const RoomLayout& layout() const { return m_layout; }
        const NoirSettings& settings() const { return m_settings; }

        // --- Player
        const glm::vec3& playerPosition() const { return m_player; }
        float playerYaw() const { return m_yaw; } // Radians, 0 = facing −Z
        glm::vec3 playerForward() const;

        // --- Hotspots: the focused one (Explore) and its prompt anchor
        std::optional<std::string> focusedHotspot() const;
        const std::string& focusedPrompt() const { return m_focusPrompt; }
        glm::vec3 focusedAnchor() const { return m_focusAnchor; }

        // --- Dialogue: the view draws runner() with ui::DialogueBox; the rules run commands and timeouts
        mge::DialogueRunner& dialogue() { return m_runner; }
        const mge::DialogueRunner& dialogue() const { return m_runner; }
        bool timedChoice() const; // The current options are timed
        float choiceTimeRemaining() const { return m_choiceRemaining; }
        // Chooses an option (view or test); same as runner().choose + advance, and records the choice
        void choose(std::size_t option);
        // Advances past the current line
        void advanceLine();

        // --- Inspection
        Prop inspectedProp() const { return m_prop; }
        const mge::narrative::PropInspect& inspect() const { return m_inspect; }
        // Picks on the prop with a view ray (PropInspect::viewRay); returns the sub-hotspot id found, if any
        std::optional<std::string> pick(const mge::Ray& viewRay);
        // Prop meshes in their local space (the view uploads the same data it picks against)
        static mge::MeshData lampMesh();
        static mge::MeshData notebookMesh(int page);

        // --- Story state
        mge::narrative::ClueJournal& journal() { return m_journal; }
        const mge::narrative::ClueJournal& journal() const { return m_journal; }
        mge::narrative::ShotDirector& director() { return m_director; }
        const mge::narrative::ShotDirector& director() const { return m_director; }
        const mge::narrative::AcousticStealth& stealth() const { return m_stealth; }
        bool screenOn() const { return m_screenOn; }
        bool bugDead() const { return m_bugDead; } // The listener heard the search and cut the line
        float bugSuspicion() const;
        const std::string& beat() const { return m_beat; }
        const std::string& ending() const { return m_ending; }
        std::vector<Cue> takeCues();
        float time() const { return m_time; }
        float lightning() const { return m_lightning; } // 1 at a thunder strike, fading out

        // Checkpoints (StorySave): written at the beats "start", "found_bug", "solved"
        bool saveCheckpoint(const std::filesystem::path& path, std::string* error = nullptr) const;
        bool loadCheckpoint(const std::filesystem::path& path, std::string* error = nullptr);
        // Writes a checkpoint after each beat when set (empty = off)
        void setAutosavePath(std::filesystem::path path) { m_autosave = std::move(path); }

        static const char* script();   // The embedded Yarn script
        static const char* manifest(); // The embedded shot manifest (mge-shots)
        static mge::narrative::ChapterManifest chapter();

    private:
        void setupHotspots();
        void startNode(const std::string& node);
        void runCommands();
        void handleCommand(const mge::DialogueCommand& command);
        void beginInspect(Prop prop);
        void endInspect();
        void explore(float dt, const NoirInput& input);
        void updateInspect(float dt, const NoirInput& input);
        void updateFocus();
        void reachBeat(const std::string& beat);
        void resetState();
        void framePlayer();

        NoirSettings m_settings;
        RoomLayout m_layout;
        Mode m_mode = Mode::Explore;
        float m_time = 0.0f;

        glm::vec3 m_player{0.0f};
        float m_yaw = 0.0f;
        float m_stepTimer = 0.0f;

        mge::Registry m_registry;
        mge::CollisionWorld m_collision;
        mge::Entity m_focus = mge::kNullEntity;
        glm::vec3 m_focusAnchor{0.0f};
        std::string m_focusId, m_focusPrompt;

        mge::DialogueProgram m_program;
        mge::DialogueRunner m_runner;
        std::uint64_t m_optionsStep = ~std::uint64_t(0);
        float m_choiceRemaining = 0.0f;

        mge::narrative::ShotDirector m_director;
        mge::narrative::ClueJournal m_journal;
        mge::narrative::AcousticStealth m_stealth;
        int m_bugSensor = -1;
        int m_screenMasker = -1;

        mge::narrative::PropInspect m_inspect;
        Prop m_prop = Prop::None;
        mge::MeshCollider m_lampCollider;
        mge::MeshCollider m_notebookCollider;
        float m_searchTimer = 0.0f;

        bool m_screenOn = false;
        bool m_bugDead = false;
        float m_thunderTimer = 7.0f;
        float m_lightning = 0.0f;
        Prop m_pendingInspect = Prop::None;
        std::string m_beat = "start";
        std::string m_ending;
        std::string m_shotZone;
        std::vector<Cue> m_cues;
        std::filesystem::path m_autosave;
    };

} // namespace noir
