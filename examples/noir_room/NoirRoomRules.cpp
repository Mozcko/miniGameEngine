#include <examples/noir_room/NoirRoomRules.h>

#include <mge/core/Json.h>
#include <mge/core/Log.h>
#include <mge/core/ecs/Transform.h>
#include <mge/narrative/Hotspot.h>
#include <mge/procgen/MeshOps.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace noir {

    namespace {
        // The case, as Yarn. Lines carry #line ids (localization, voice-over); <<clue>>, <<checkpoint>>,
        // <<inspect>>, <<screen>> and <<solved>> are the game's commands, the rest are ShotDirector verbs.
        const char* kScript = R"(title: Intro
---
<<timeline opening>>
Narrator: Rain again. Third night this week the city tries to wash the office clean. #line:intro_1
Detective: Somebody knew about the Marlowe deal before I did. Somebody close. #line:intro_2
Detective: Time to find out who's been listening. #line:intro_3
<<shot wide>>
===
title: Window
---
<<shot window>>
Detective: Neon bleeding through the rain. That drumming would cover a talk on the fire escape. #line:window_1
<<clue rain>>
<<shot wide>>
===
title: Screen
---
<<shot screen>>
<<if $screen_on>>
Detective: The late news, loud enough to drown a confession. #line:screen_on
-> Leave it on #line:screen_keep
-> Switch it off #line:screen_off
    <<screen off>>
<<else>>
Detective: The holoscreen. Dead air and a dusty frame. #line:screen_idle
-> Put the news on. Loud. #line:screen_news
    <<screen on>>
-> Leave it #line:screen_leave
<<endif>>
<<shot wide>>
===
title: Lamp
---
<<shot desk>>
<<if $has_bug>>
Detective: The bug stays where it is. Let them listen to the rain. #line:lamp_done
<<shot wide>>
<<else>>
Detective: Brass lamp. The base sits a hair too high. #line:lamp_1
<<inspect lamp>>
<<endif>>
===
title: Caught
---
<<grade alarm 0.2>>
Narrator: A burst of static from inside the lamp. Then nothing at all. #line:caught_1
<<grade night 2>>
Detective: Whoever was listening just heard me coming. #line:caught_2
<<inspect lamp>>
===
title: FoundBug
---
<<shot desk>>
Detective: There you are. A contact bug, wired into the base. #line:bug_1
<<clue bug>>
<<checkpoint found_bug>>
<<if $bug_dead>>
Detective: Dead. They cut the line. #line:bug_dead
<<else>>
Detective: Still warm. They don't know I found it. #line:bug_live
<<endif>>
<<shot wide>>
===
title: Notebook
---
<<shot desk>>
<<if $has_frequency>>
Detective: 91.7. I could recite it in my sleep now. #line:notebook_done
<<shot wide>>
<<else>>
Detective: My notebook. Leather, coffee rings, half my life in shorthand. #line:notebook_1
<<inspect notebook>>
<<endif>>
===
title: FoundFrequency
---
Detective: Page two. 91.7, circled twice. Not my handwriting. #line:frequency_1
<<clue frequency>>
<<shot wide>>
===
title: Deduction
---
<<timeline reveal>>
Detective: A bug in my lamp. Somebody's frequency in my notebook. #line:deduce_1
Detective: The listening post is close. Close enough to walk in here. #line:deduce_2
<<if $bug_dead>>
Detective: And they know that I know. #line:deduce_dead
<<endif>>
Detective: So what now? #line:deduce_3
-> Call Captain Reyes. #line:choice_call
    <<set $ending to "call">>
    Detective: Reyes. Bring a van, and stay off the radio. #line:end_call
-> Feed them a lie on 91.7. <<if not $bug_dead>> #line:choice_lie
    <<set $ending to "lie">>
    Detective: Time to tell my listener a bedtime story. #line:end_lie
-> Say nothing. #timeout #line:choice_silence
    <<set $ending to "silence">>
    Narrator: The rain keeps talking. You don't. #line:end_silence
<<solved>>
<<checkpoint solved>>
<<timeline ending>>
Narrator: Case closed. For tonight. #line:end_card
===
)";

        // Framings, grades and timelines (format "mge-shots", #413)
        const char* kManifest = R"({
    "format": "mge-shots", "version": 1,
    "grades": {
        "night": {"contrast": 1.15, "saturation": 0.75, "temperature": -0.25, "lift": [0.0, 0.005, 0.02]},
        "noir":  {"contrast": 1.45, "saturation": 0.0, "temperature": -0.1},
        "alarm": {"contrast": 1.3, "saturation": 1.3, "temperature": 0.4, "tint": 0.5, "gain": [1.4, 0.8, 0.8]},
        "dawn":  {"contrast": 1.05, "saturation": 0.9, "temperature": 0.35, "gain": [1.1, 1.0, 0.92]}
    },
    "shots": {
        "establishing": {"position": [2.55, 2.6, 2.3], "target": [-1.4, 1.3, -2.5], "fov": 62,
                         "letterbox": 2.39, "grade": "noir"},
        "wide":      {"position": [-2.65, 2.35, 2.3], "target": [0.6, 0.85, -1.3], "fov": 58, "duration": 1.2,
                      "grade": "night"},
        "desk_wide": {"position": [-1.6, 1.9, 0.4], "target": [1.0, 0.8, -1.8], "fov": 55, "grade": "night"},
        "desk":      {"position": [0.3, 1.8, -2.38], "target": [0.95, 0.78, -1.45], "fov": 60, "duration": 0.8},
        "window":    {"position": [-0.3, 1.5, -0.4], "target": [-1.4, 1.6, -2.6], "fov": 50, "duration": 1.0},
        "screen":    {"position": [1.3, 1.75, 2.25], "target": [2.7, 1.35, 0.4], "fov": 50, "duration": 0.8},
        "reveal":    {"position": [0.5, 1.15, -0.9], "target": [1.45, 1.0, -1.85], "fov": 36, "duration": 1.5,
                      "ease": "inOutCubic", "letterbox": 2.39, "grade": "noir"}
    },
    "timelines": {
        "opening": [["cut", "establishing"], ["sfx", "thunder"], ["wait", 1.5], ["shot", "wide"], ["wait", 1.2]],
        "reveal":  [["shot", "reveal"], ["wait", 1.6]],
        "ending":  [["grade", "dawn", 3], ["letterbox", 2.39, 1.5], ["wait", 2]]
    }
})";

        constexpr const char* kChapter = "noir_room";
        constexpr const char* kProtagonist = "detective";

        mge::DialogueProgram parseScript() {
            mge::DialogueProgram program;
            std::string error;
            if (!program.parse(kScript, &error)) MGE_LOG_ERROR("NoirRoom", "Script: ", error);
            return program;
        }

        mge::MeshData placed(mge::MeshData mesh, const glm::vec3& at) {
            mge::transformMesh(mesh, glm::translate(glm::mat4(1.0f), at));
            return mesh;
        }

        const char* hotspotId(mge::Registry& registry, mge::Entity e) {
            if (e == mge::kNullEntity) return nullptr;
            const auto* h = registry.tryGet<mge::narrative::Hotspot>(e);
            return h ? h->id.c_str() : nullptr;
        }
    } // namespace

    const char* NoirRoom::script() {
        return kScript;
    }
    const char* NoirRoom::manifest() {
        return kManifest;
    }

    mge::narrative::ChapterManifest NoirRoom::chapter() {
        mge::narrative::ChapterManifest c;
        c.chapterId = kChapter;
        c.protagonistId = kProtagonist;
        c.beats = {"start", "found_bug", "solved"};
        c.canonicalDefaults = {{"screen_on", false},
                               {"bug_dead", false},
                               {"has_bug", false},
                               {"has_frequency", false},
                               {"ending", ""}};
        return c;
    }

    mge::MeshData NoirRoom::lampMesh() {
        namespace prim = mge::primitives;
        mge::MeshData mesh;
        // The bug: a matte green box glued under the base (only seen with the lamp tipped over)
        mge::appendMesh(mesh, placed(prim::box({0.05f, 0.012f, 0.04f}, {0.12f, 0.3f, 0.12f, 1.0f}),
                                     {0.0f, 0.006f, 0.0f}));
        const glm::vec4 brass{0.62f, 0.46f, 0.2f, 1.0f};
        mge::appendMesh(mesh, placed(prim::cylinder(0.11f, 0.04f, 24, true, brass), {0.0f, 0.026f, 0.0f}));
        mge::appendMesh(mesh, placed(prim::cylinder(0.012f, 0.36f, 12, true, brass), {0.0f, 0.226f, 0.0f}));
        // Banker's shade (green glass) and an over-bright bulb for bloom
        mge::appendMesh(
            mesh, placed(prim::cone(0.17f, 0.15f, 24, {0.08f, 0.32f, 0.16f, 1.0f}), {0.0f, 0.42f, 0.0f}));
        mge::appendMesh(mesh,
                        placed(prim::icosphere(0.035f, 1, {3.0f, 2.3f, 1.3f, 1.0f}), {0.0f, 0.335f, 0.0f}));
        return mesh;
    }

    mge::MeshData NoirRoom::notebookMesh(int page) {
        namespace prim = mge::primitives;
        mge::MeshData mesh;
        const glm::vec4 leather{0.3f, 0.16f, 0.08f, 1.0f};
        if (page <= 0) {
            // Closed: the cover faces +Z (the inspect camera); an elastic strap across it
            mge::appendMesh(mesh, prim::box({0.22f, 0.3f, 0.03f}, leather));
            mge::appendMesh(mesh, placed(prim::box({0.012f, 0.302f, 0.032f}, {0.08f, 0.05f, 0.03f, 1.0f}),
                                         {0.08f, 0, 0}));
            return mesh;
        }
        // Open on pages 2–3: back cover, two cream pages, shorthand lines and a circled number
        mge::appendMesh(mesh, placed(prim::box({0.45f, 0.3f, 0.01f}, leather), {0.0f, 0.0f, -0.011f}));
        const glm::vec4 paper{0.86f, 0.8f, 0.66f, 1.0f};
        mge::appendMesh(mesh, placed(prim::box({0.21f, 0.29f, 0.012f}, paper), {-0.108f, 0.0f, 0.0f}));
        mge::appendMesh(mesh, placed(prim::box({0.21f, 0.29f, 0.012f}, paper), {0.108f, 0.0f, 0.0f}));
        const glm::vec4 ink{0.12f, 0.1f, 0.14f, 1.0f};
        for (int i = 0; i < 9; ++i) {
            const float y = 0.11f - float(i) * 0.024f;
            const float left = 0.12f + 0.03f * float((i * 7) % 3);
            mge::appendMesh(mesh, placed(prim::box({left, 0.004f, 0.002f}, ink), {-0.108f, y, 0.0068f}));
            if (i < 4)
                mge::appendMesh(mesh, placed(prim::box({0.13f, 0.004f, 0.002f}, ink), {0.108f, y, 0.0068f}));
        }
        // 91.7, circled twice in red: a ring facing +Z around four dark strokes
        mge::MeshData ring = prim::torus(0.04f, 0.0035f, 32, 6, {0.75f, 0.08f, 0.06f, 1.0f});
        mge::transformMesh(ring, glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(1, 0, 0)));
        mge::appendMesh(mesh, placed(ring, {0.11f, -0.06f, 0.007f}));
        for (int i = 0; i < 4; ++i)
            mge::appendMesh(mesh, placed(prim::box({0.008f, 0.03f, 0.002f}, ink),
                                         {0.085f + float(i) * 0.016f, -0.06f, 0.0068f}));
        return mesh;
    }

    NoirRoom::NoirRoom(NoirSettings settings)
        : m_settings(settings), m_program(parseScript()), m_runner(m_program) {
        std::vector<std::string> errors;
        const mge::json::ParseResult parsed = mge::json::parse(kManifest);
        std::optional<mge::narrative::ShotManifest> shots;
        if (parsed) shots = mge::narrative::parseShotManifest(*parsed.value, &errors);
        for (const std::string& e : errors) MGE_LOG_ERROR("NoirRoom", "Shots: ", e);
        if (shots) m_director.setManifest(std::move(*shots));

        m_journal.setProtagonist(kProtagonist);
        m_journal.defineClue({"rain", "Rain", "Loud enough to cover voices outside.", ""});
        m_journal.defineClue({"bug", "Contact bug", "Wired into the desk lamp's base.", ""});
        m_journal.defineClue({"frequency", "91.7", "Circled in my notebook. Not my handwriting.", ""});
        m_journal.defineDeduction({"listening_post", "Listening post", {"bug", "frequency"}, ""});

        // The bug hears the room; the holoscreen's broadcast masks it
        mge::narrative::AcousticSensor bug;
        bug.name = "bug";
        bug.position = m_layout.lamp + glm::vec3(0.0f, 0.02f, 0.0f);
        bug.suspicionGain = 0.025f;
        bug.suspicionDecay = 0.15f;
        m_bugSensor = m_stealth.addSensor(bug);
        mge::narrative::MaskingSource screen;
        screen.position = m_layout.screen;
        screen.level = m_settings.screenLevel;
        screen.enabled = false;
        m_screenMasker = m_stealth.addMasker(screen);

        m_lampCollider = mge::MeshCollider::fromMesh(lampMesh());
        m_notebookCollider = mge::MeshCollider::fromMesh(notebookMesh(1));
        setupHotspots();
        resetState();
        startNode("Intro");
    }

    void NoirRoom::setupHotspots() {
        using mge::narrative::Hotspot;
        auto add = [&](const char* id, const char* prompt, const glm::vec3& at, const glm::vec3& half,
                       float radius) {
            const mge::Entity e = m_registry.create();
            mge::Transform t;
            t.position = at;
            m_registry.add<mge::Transform>(e, t);
            Hotspot h;
            h.id = id;
            h.prompt = prompt;
            h.interactRadius = radius;
            m_registry.add<Hotspot>(e, h);
            m_registry.add<mge::Collider>(e, mge::Collider::box(half));
        };
        add("window", "Look outside", m_layout.window, {0.8f, 0.6f, 0.05f}, 1.9f);
        add("screen", "Holoscreen", m_layout.screen, {0.05f, 0.45f, 0.7f}, 1.9f);
        add("lamp", "Examine lamp", m_layout.lamp + glm::vec3(0.0f, 0.42f, 0.0f), {0.17f, 0.1f, 0.17f}, 1.4f);
        add("notebook", "Read notebook", m_layout.notebook + glm::vec3(0.0f, 0.03f, 0.0f),
            {0.15f, 0.02f, 0.11f}, 1.4f);
        // The desk blocks the camera's view of what's under it (gate 2)
        const mge::Entity desk = m_registry.create();
        mge::Transform t;
        t.position = m_layout.desk + glm::vec3(0.0f, m_layout.deskTop * 0.5f, 0.0f);
        m_registry.add<mge::Transform>(desk, t);
        m_registry.add<mge::Collider>(desk, mge::Collider::box({0.8f, m_layout.deskTop * 0.5f, 0.35f}));
        m_collision.syncFromRegistry(m_registry);
    }

    void NoirRoom::resetState() {
        m_player = m_layout.playerStart;
        m_yaw = 0.0f;
        m_mode = Mode::Explore;
        m_prop = Prop::None;
        m_pendingInspect = Prop::None;
        m_inspect.end();
        m_runner = mge::DialogueRunner(m_program);
        m_choiceRemaining = 0.0f;
        m_optionsStep = ~std::uint64_t(0);
        m_screenOn = false;
        m_bugDead = false;
        m_beat = "start";
        m_ending.clear();
        m_journal.clearProgress();
        m_stealth.resetSuspicion();
        m_stealth.masker(m_screenMasker).enabled = false;
        m_stealth.sensor(m_bugSensor).enabled = true;
        for (const auto& [key, value] : chapter().canonicalDefaults) {
            if (value.isBool()) m_runner.set(key, value.asBool());
            if (value.isString()) m_runner.set(key, value.asString());
        }
        m_shotZone = "wide";
        m_director.cut("wide");
    }

    glm::vec3 NoirRoom::playerForward() const {
        return {std::sin(m_yaw), 0.0f, -std::cos(m_yaw)};
    }

    std::optional<std::string> NoirRoom::focusedHotspot() const {
        if (m_focusId.empty()) return std::nullopt;
        return m_focusId;
    }

    float NoirRoom::bugSuspicion() const {
        return m_stealth.suspicion(m_bugSensor);
    }

    std::vector<Cue> NoirRoom::takeCues() {
        std::vector<Cue> cues;
        cues.swap(m_cues);
        return cues;
    }

    // --- Dialogue

    void NoirRoom::startNode(const std::string& node) {
        if (!m_runner.start(node)) {
            MGE_LOG_WARN("NoirRoom", "Unknown node ", node);
            return;
        }
        m_runner.advance();
        if (m_mode != Mode::Solved) m_mode = Mode::Dialogue;
        runCommands();
    }

    void NoirRoom::runCommands() {
        while (m_runner.running() && m_runner.step() == mge::DialogueRunner::Step::Command &&
               !m_director.blocking()) {
            const mge::DialogueCommand command = m_runner.command();
            if (!m_director.handleCommand(command)) handleCommand(command);
            m_runner.advance();
        }
    }

    bool NoirRoom::timedChoice() const {
        if (!m_runner.running() || m_runner.step() != mge::DialogueRunner::Step::Options) return false;
        for (const mge::DialogueOption& o : m_runner.options())
            for (const std::string& tag : o.tags)
                if (tag == "timeout") return true;
        return false;
    }

    void NoirRoom::choose(std::size_t option) {
        if (!m_runner.running() || m_runner.step() != mge::DialogueRunner::Step::Options) return;
        if (option >= m_runner.options().size() || !m_runner.options()[option].available) return;
        m_runner.choose(option);
        m_runner.advance();
        m_choiceRemaining = 0.0f;
        runCommands();
    }

    void NoirRoom::advanceLine() {
        if (!m_runner.running() || m_runner.step() != mge::DialogueRunner::Step::Line) return;
        if (m_director.blocking()) return; // A timeline holds the conversation
        m_runner.advance();
        runCommands();
    }

    void NoirRoom::handleCommand(const mge::DialogueCommand& command) {
        const std::string arg = command.args.empty() ? std::string() : command.args.front();
        if (command.name == "clue") {
            if (m_journal.discover(arg)) m_cues.push_back(Cue::Clue);
            if (arg == "bug") m_runner.set("has_bug", true);
            if (arg == "frequency") m_runner.set("has_frequency", true);
        } else if (command.name == "checkpoint") {
            reachBeat(arg);
        } else if (command.name == "inspect") {
            m_pendingInspect = arg == "lamp" ? Prop::Lamp : arg == "notebook" ? Prop::Notebook : Prop::None;
        } else if (command.name == "screen") {
            m_screenOn = arg == "on";
            m_stealth.masker(m_screenMasker).enabled = m_screenOn;
            m_runner.set("screen_on", m_screenOn);
            m_cues.push_back(m_screenOn ? Cue::ScreenOn : Cue::ScreenOff);
        } else if (command.name == "solved") {
            m_mode = Mode::Solved;
            m_ending = m_runner.get("ending").toString();
        } else {
            MGE_LOG_WARN("NoirRoom", "Unknown command ", command.name);
        }
    }

    void NoirRoom::reachBeat(const std::string& beat) {
        m_beat = beat;
        if (!m_autosave.empty()) {
            std::string error;
            if (!saveCheckpoint(m_autosave, &error)) MGE_LOG_WARN("NoirRoom", "Checkpoint: ", error);
        }
    }

    // --- Update

    void NoirRoom::update(float dt, const NoirInput& input) {
        m_time += dt;
        m_lightning = std::max(0.0f, m_lightning - dt * 2.5f);
        m_thunderTimer -= dt;
        if (m_thunderTimer <= 0.0f) {
            m_thunderTimer = 9.0f + 4.0f * std::sin(m_time * 1.7f) * std::sin(m_time * 1.7f);
            m_lightning = 1.0f;
            m_cues.push_back(Cue::Thunder);
        }

        m_director.update(dt);
        for (const mge::narrative::DirectorEvent& e : m_director.takeEvents()) {
            if (e.type == mge::narrative::DirectorEvent::Type::Sfx && e.id == "thunder") {
                m_lightning = 1.0f;
                m_cues.push_back(Cue::Thunder);
            }
        }

        if (m_runner.running()) {
            runCommands();
            if (timedChoice()) {
                if (m_runner.stepCount() != m_optionsStep) {
                    m_optionsStep = m_runner.stepCount();
                    m_choiceRemaining = m_settings.choiceTimeout;
                }
                m_choiceRemaining = std::max(0.0f, m_choiceRemaining - dt);
                if (m_choiceRemaining <= 0.0f) {
                    const std::vector<mge::DialogueOption>& options = m_runner.options();
                    for (std::size_t i = 0; i < options.size(); ++i)
                        if (std::find(options[i].tags.begin(), options[i].tags.end(), "timeout") !=
                            options[i].tags.end()) {
                            choose(i);
                            break;
                        }
                }
            } else {
                m_choiceRemaining = 0.0f;
            }
        }
        if (!m_runner.running() && m_mode == Mode::Dialogue) {
            // The conversation ended: an inspection it asked for, the deduction it unlocked, or back to
            // walking
            if (m_pendingInspect != Prop::None) {
                beginInspect(m_pendingInspect);
                m_pendingInspect = Prop::None;
            } else if (!m_journal.hasDeduction("listening_post") && m_journal.combine({"bug", "frequency"})) {
                startNode("Deduction");
            } else {
                m_mode = Mode::Explore;
            }
        }

        if (m_mode == Mode::Explore) explore(dt, input);
        if (m_mode == Mode::Inspect) updateInspect(dt, input);
        if (m_mode == Mode::Explore) {
            updateFocus();
        } else {
            m_focus = mge::kNullEntity;
            m_focusId.clear();
            m_focusPrompt.clear();
        }
    }

    void NoirRoom::explore(float dt, const NoirInput& input) {
        glm::vec2 move = input.move;
        const float length = glm::length(move);
        if (length > 1.0f) move /= length;
        if (length > 0.05f) {
            m_yaw = std::atan2(move.x, -move.y);
            glm::vec3 next = m_player + glm::vec3(move.x, 0.0f, move.y) * m_settings.walkSpeed * dt;
            const float r = m_settings.playerRadius;
            next.x = std::clamp(next.x, -m_layout.halfSize.x + r, m_layout.halfSize.x - r);
            next.z = std::clamp(next.z, -m_layout.halfSize.z + r, m_layout.halfSize.z - r);
            // The desk: push the player out of its footprint (grown by the radius) along the shallow axis
            const glm::vec2 lo(m_layout.desk.x - 0.8f - r, m_layout.desk.z - 0.35f - r);
            const glm::vec2 hi(m_layout.desk.x + 0.8f + r, m_layout.desk.z + 0.35f + r);
            if (next.x > lo.x && next.x < hi.x && next.z > lo.y && next.z < hi.y) {
                const float dx = std::min(next.x - lo.x, hi.x - next.x);
                const float dz = std::min(next.z - lo.y, hi.y - next.z);
                if (dx < dz)
                    next.x = next.x - lo.x < hi.x - next.x ? lo.x : hi.x;
                else
                    next.z = next.z - lo.y < hi.y - next.z ? lo.y : hi.y;
            }
            m_player = next;
            m_stepTimer -= dt;
            if (m_stepTimer <= 0.0f) {
                m_stepTimer = m_settings.footstepInterval;
                m_cues.push_back(Cue::Footstep);
            }
        }
        framePlayer();
        if (input.interact) {
            updateFocus();
            if (const char* id = hotspotId(m_registry, m_focus)) {
                m_cues.push_back(Cue::Interact);
                const std::string which(id);
                if (which == "window") startNode("Window");
                if (which == "screen") startNode("Screen");
                if (which == "lamp") startNode("Lamp");
                if (which == "notebook") startNode("Notebook");
            }
        }
    }

    void NoirRoom::framePlayer() {
        // Framed camera cuts (#413): the desk corner gets its own angle, the rest of the room the wide one
        const bool atDesk = m_player.z < -0.35f && m_player.x > -0.4f;
        const std::string zone = atDesk ? "desk_wide" : "wide";
        if (zone != m_shotZone && !m_director.blocking()) {
            m_shotZone = zone;
            m_director.cut(zone);
        } else if (m_director.state().shot != m_shotZone && !m_director.blocking() &&
                   !m_director.transitioning()) {
            m_director.cut(m_shotZone); // Back from a dialogue framing
        }
    }

    void NoirRoom::updateFocus() {
        mge::narrative::HotspotQuery query;
        query.playerPosition = m_player + glm::vec3(0.0f, 1.2f, 0.0f);
        query.playerForward = playerForward();
        query.cameraPosition = m_director.state().position;
        const mge::narrative::HotspotSelection selection =
            mge::narrative::selectHotspot(m_registry, m_collision, query);
        m_focus = selection.entity;
        m_focusAnchor = selection.anchor;
        const auto* h =
            m_focus == mge::kNullEntity ? nullptr : m_registry.tryGet<mge::narrative::Hotspot>(m_focus);
        m_focusId = h ? h->id : std::string();
        m_focusPrompt = h ? h->prompt : std::string();
    }

    // --- Inspection

    void NoirRoom::beginInspect(Prop prop) {
        m_prop = prop;
        m_mode = Mode::Inspect;
        m_searchTimer = 0.0f;
        m_inspect.clearSubHotspots();
        if (prop == Prop::Lamp) {
            m_inspect.begin(&m_lampCollider, {0.0f, 0.24f, 0.0f}, 1, 0.95f);
            m_inspect.addSubHotspot(
                {"bug", mge::Aabb({-0.03f, -0.01f, -0.025f}, {0.03f, 0.008f, 0.025f}), -1});
        } else {
            m_inspect.begin(&m_notebookCollider, {0.0f, 0.0f, 0.0f}, 2, 0.6f);
            m_inspect.addSubHotspot(
                {"frequency", mge::Aabb({0.06f, -0.11f, 0.0f}, {0.16f, -0.01f, 0.02f}), 1});
        }
    }

    void NoirRoom::endInspect() {
        m_inspect.end();
        m_prop = Prop::None;
        m_mode = Mode::Explore;
    }

    void NoirRoom::updateInspect(float dt, const NoirInput& input) {
        if (input.rotate != glm::vec2(0.0f)) m_inspect.rotate(input.rotate.x, input.rotate.y);
        if (input.nextPage && m_prop == Prop::Notebook) {
            m_inspect.nextPage();
            m_cues.push_back(Cue::Page);
        }
        if (m_prop == Prop::Lamp && !m_bugDead) {
            // Handling the lamp is noisy: the bug hears it unless the broadcast masks it
            m_stealth.emit(m_layout.lamp, m_settings.searchNoise);
            m_searchTimer -= dt;
            if (m_searchTimer <= 0.0f) {
                m_searchTimer = 0.5f;
                m_cues.push_back(Cue::Screw);
            }
        }
        for (const mge::narrative::StealthEvent& e : m_stealth.update(dt)) {
            if (e.type == mge::narrative::StealthEventType::Alert && e.sensor == m_bugSensor && !m_bugDead) {
                m_bugDead = true;
                m_runner.set("bug_dead", true);
                m_stealth.sensor(m_bugSensor).enabled = false;
                m_cues.push_back(Cue::Static);
                endInspect();
                startNode("Caught");
                return;
            }
        }
        if (input.back) endInspect();
    }

    std::optional<std::string> NoirRoom::pick(const mge::Ray& viewRay) {
        if (m_mode != Mode::Inspect) return std::nullopt;
        const std::optional<mge::narrative::InspectHit> hit = m_inspect.pick(viewRay);
        if (!hit || hit->id.empty()) return std::nullopt;
        const std::string id = hit->id;
        endInspect();
        startNode(id == "bug" ? "FoundBug" : "FoundFrequency");
        return id;
    }

    // --- Checkpoints

    bool NoirRoom::saveCheckpoint(const std::filesystem::path& path, std::string* error) const {
        mge::narrative::ChapterState state;
        state.chapterId = kChapter;
        state.beat = m_beat;
        state.protagonistId = kProtagonist;
        for (const char* flag : {"screen_on", "bug_dead", "has_bug", "has_frequency"})
            state.flags[flag] = m_runner.get(flag).truthy();
        state.flags["ending"] = m_runner.get("ending").toString();
        mge::json::Value::Object extra;
        extra["journal"] = m_journal.toJson();
        extra["player"] = mge::json::Value::Array{double(m_player.x), double(m_player.z), double(m_yaw)};
        state.extra = std::move(extra);
        return mge::narrative::StorySave().writeCheckpoint(path, state, error);
    }

    bool NoirRoom::loadCheckpoint(const std::filesystem::path& path, std::string* error) {
        const mge::narrative::StoryLoadResult loaded = mge::narrative::StorySave().load(path, {chapter()});
        if (!loaded || loaded.state->chapterId != kChapter) {
            if (error) *error = loaded.error.empty() ? "not a noir_room checkpoint" : loaded.error;
            return false;
        }
        const mge::narrative::ChapterState& state = *loaded.state;
        resetState();
        for (const auto& [key, value] : state.flags) {
            if (value.isBool()) m_runner.set(key, value.asBool());
            if (value.isString()) m_runner.set(key, value.asString());
        }
        m_journal.fromJson(state.extra["journal"]);
        if (m_journal.hasClue("bug") && m_journal.hasClue("frequency"))
            m_journal.combine({"bug", "frequency"});
        const mge::json::Value& player = state.extra["player"];
        if (player.size() == 3) {
            m_player = {float(player[0].asNumber()), 0.0f, float(player[1].asNumber())};
            m_yaw = float(player[2].asNumber());
        }
        m_screenOn = m_runner.get("screen_on").truthy();
        m_stealth.masker(m_screenMasker).enabled = m_screenOn;
        m_bugDead = m_runner.get("bug_dead").truthy();
        m_stealth.sensor(m_bugSensor).enabled = !m_bugDead;
        m_beat = state.beat;
        m_ending = m_runner.get("ending").toString();
        if (m_beat == "solved") m_mode = Mode::Solved;
        return true;
    }

} // namespace noir
