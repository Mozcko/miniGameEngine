#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/anim/Attention.h>
#include <mge/core/anim/Face.h>
#include <mge/core/anim/Overlay.h>
#include <mge/core/anim/Staging.h>
#include <mge/core/dialogue/Dialogue.h>
#include <mge/core/ecs/Entity.h>
#include <mge/core/ecs/Transform.h>
#include <mge/narrative/Cutscene.h>
#include <mge/narrative/DialogueCamera.h>
#include <mge/narrative/ShotDirector.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mge {
    class Registry;
    class World;
}

namespace mge::narrative {

    // For the game: sounds, lines, and what only it knows how to do
    struct CutsceneEvent {
        enum class Type : std::uint8_t {
            Sound,
            Line,     // Its voice, and ui::Subtitles::say(speaker, text, {duration})
            Dialogue, // The node `id` has started
            Qte,      // The same
            QteOver,  // And it was `won`, or not
            Event,    // Also when it's skipped: a door that has to be open afterwards
            Light,    // Of a shot
            Jumped,   // It was skipped, or moved in time: stop the sounds and subtitles that are left
            Finished
        };
        Type type = Type::Event;
        std::string id; // Of the sound, line, node, event or light
        std::string speaker;
        std::string text;
        std::string voice;
        float duration = 0.0f;
        std::vector<std::string> args;
        LightCue light;
        bool skipped = false; // It is only for its result: without a sound, at once
        bool won = false;
    };

    // Plays a Cutscene (#541). An ECS component or a member; headless and deterministic. What it does depends
    // only on the section and the time, so seeking, skipping and playing end the same way.
    //
    //     CutscenePlayer intro(assets.load<Cutscene>("cutscenes/intro.cutscene.json"));
    //     intro.bind("Ana", ana);                   // The root of the character
    //     intro.setCamera(camera);
    //     intro.setDialogue(&runner);
    //     intro.play();
    //     ... each frame, after the cameras of the game and before updateSkinnedModels:
    //     intro.update(registry, dt);               // Or addCutsceneSystem(world)
    //     for (const CutsceneEvent& event : intro.takeEvents()) ...
    //
    // With a dialogue cue it stops there and starts the node. The game shows it and advances it as any other,
    // and gives its commands to handleCommand(): <<section angry>> says which section comes when the node
    // ends. Meanwhile, clips that loop go on.
    //
    // Actors with a LipSync say their lines (#542): updateLipSync goes after this and before
    // updateSkinnedModels. What the game gives them to say meanwhile, such as the lines of the dialogue, goes
    // first. In the same way, those with a Face feel what the "emotion" tracks say (#543), with updateFaces
    // after this; what the game makes them feel meanwhile lasts until the next key. And those with
    // BodyGestures make the ones of the "gesture" tracks (#544), and those with an Attention look where the
    // "look" tracks say (#545), with updateAttention after this. A dialogue moves the looks itself, until
    // the next key. At the end of a section, one that isn't over
    // goes on by itself.
    //
    // Those with a Staging go to the marks of setStage() that the "stage" tracks say (#546), with
    // updateStaging after this. While a dialogue makes the cutscene wait they go on by themselves, and what
    // the game or the dialogue tells them to do meanwhile lasts until the next key.
    //
    // A "qte" track starts the quick time events of the file on the QuickTime of setQuickTime() (#548), which
    // the game updates before this. The cutscene goes on meanwhile at the speed that the track says, stops
    // before another one, a dialogue or the end of the section, and goes to the section of what comes out.
    class CutscenePlayer {
    public:
        CutscenePlayer() = default;
        explicit CutscenePlayer(std::shared_ptr<const Cutscene> cutscene);
        explicit CutscenePlayer(Handle<Cutscene> cutscene);

        void setCutscene(std::shared_ptr<const Cutscene> cutscene); // Stops
        const Cutscene* cutscene() const;                           // Null: none, or still loading

        void bind(const std::string& actor, Entity entity) { m_actors[actor] = entity; }
        Entity actor(std::string_view name) const; // kNullEntity: not bound
        // Its Transform and Camera are written while it plays, and left as the game had them. Without one,
        // view()
        void setCamera(Entity camera) { m_camera = camera; }
        void setDialogue(DialogueRunner* runner) { m_runner = runner; } // Has to outlive it
        // It is given those of the cutscene, by their names. Has to outlive this. Without one, all are won
        void setQuickTime(QuickTime* quick) { m_quick = quick; }
        void setStage(std::shared_ptr<const StageSet> stage) { m_stage = std::move(stage); }
        // Grade and letterbox of the game, for the blends with it. Its camera comes from setCamera()
        ShotState gameplay;
        float speed = 1.0f;
        DialogueCamera dialogueCamera; // The shot "speaker"

        // From the start of a section; empty: the first. false: there is no such one, or it is still loading,
        // and then it starts when it's there
        bool play(std::string_view section = {});
        void stop(Registry& registry); // Here and now, as if it hadn't been there. Actors stay where they are
        void setPaused(bool paused) { m_paused = paused; }
        bool paused() const { return m_paused; }

        void update(Registry& registry, float dt);

        // To another moment of this section. Forwards, the events in between come with `skipped`; its
        // dialogues don't start. Backwards there are none
        void seek(Registry& registry, float time);
        // To the end, or to what nobody can do for the player: the next choice of a dialogue, and the next
        // QTE that decides which section comes, unless they are automatic
        void skip(Registry& registry);

        // The commands of the dialogue. false: not one of these (section)
        bool handleCommand(const DialogueCommand& command);
        // What comes when the dialogue ends, or this section if there is none
        bool branch(std::string_view section);
        void resume(); // Without a runner: the game has done the dialogue

        bool playing() const { return m_playing; }
        bool waiting() const { return m_waiting; } // For a dialogue
        bool inQte() const { return m_qte.has_value(); }
        const std::string& section() const { return m_section; }
        float time() const { return m_time; } // In the section
        float duration() const;
        const ShotState& view() const { return m_view; } // That of the game when it isn't playing
        float value(std::string_view name, float fallback = 0.0f) const; // Of a "value" track
        std::vector<const CutsceneCue*> lines() const;                   // Those that are said now

        std::vector<CutsceneEvent> takeEvents(); // Since the last call

    private:
        struct Tail { // A clip of the section before, below the first ones of this one
            Entity entity = kNullEntity;
            ClipPlay clip;
            float until = 0.0f;
            bool fades = false;
        };

        struct Initial {
            Entity entity = kNullEntity;
            Transform place;
        };
        struct Feeling { // Of an actor with a Face
            Entity entity = kNullEntity;
            EmotionMix start;   // What there was
            float from = -1.0f; // when the keys after this moment took over
            float last = -1.0f; // Of the section, when it was looked at
            bool held = false;  // By this
        };
        struct Looking { // Of an actor with an Attention
            std::string actor;
            Entity entity = kNullEntity;
            Gaze head, eyes;                   // Before the first key
            std::optional<CutsceneLook> known; // The same, when it was a target of the section before
            bool held = false;                 // By this
        };
        struct Acting {    // An actor with a Staging
            struct State { // What it was told to do at a moment of the section
                float time = 0.0f;
                Staging staging;
                Transform rest;
            };
            std::string actor;
            Entity entity = kNullEntity;
            State start;             // As the section found it
            State base;              // The same, or as the game left it
            std::vector<State> done; // For each of its keys after `from`
            float from = -1.0f;      // The keys after this moment count: before, the game had it
            float last = 0.0f;       // Of the section, when it was looked at
            int shown = -2;          // Which one it has: -1 is `base`
            bool planned = false;
            bool held = false; // By this
        };
        enum class Firing : std::uint8_t {
            Play,
            Skip,
            Seek
        };

        const CutsceneSection* current() const;
        ShotSubjects subjects(Registry& registry) const;
        bool showsSpeaker(const CutsceneCameraKey& key) const;
        void followDialogue(Registry& registry, float dt);
        void enter(Registry& registry);
        void leave(Registry& registry);
        void finish(Registry& registry);
        void goOn(Registry& registry); // To the next section
        void remember(Registry& registry, const CutsceneSection::TransformTrack& track);
        void evaluate(Registry& registry);
        void evaluateView(Registry& registry);
        void poseActors(Registry& registry);
        void moveMouths(Registry& registry);
        void closeMouths(Registry& registry);
        void moveFaces(Registry& registry);
        void moveLooks(Registry& registry);
        void meetActors(Registry& registry);
        void moveStagings(Registry& registry);
        void planStagings(Registry& registry);
        void leaveStagings(Registry& registry);
        const std::vector<CutsceneStaging>* stagingsOf(const std::string& name) const;
        // Where somebody is at a moment of the section
        std::optional<Transform> placeAt(Registry& registry, const std::string& name, float time) const;
        bool tell(Registry& registry, const CutsceneStaging& key, Staging& staging,
                  const Transform& at) const;
        void looksGoOn(Registry& registry); // To the next section
        Gaze gazeOf(Registry& registry, Entity entity, const CutsceneLook& look) const;
        const std::vector<CutsceneLook>* looksOf(const std::string& name) const;
        float lastDialogue() const; // When the last one that it has waited for was; -1: none
        void playedClips(const CutsceneSection& section, float time,
                         std::vector<std::pair<Entity, ClipPlay>>& out) const;
        void letGesturesGoOn(Registry& registry);
        void checkNames(Registry& registry) const;
        float elapsed(float since) const; // Since that moment of the section, with what it has waited
        void clearOverlays(Registry& registry);
        bool fireUntil(const CutsceneSection& section, float time, Firing how); // true: it waits
        void fireShot(const CutsceneCameraKey& key, bool skipped);
        void startDialogue(const CutsceneCue& cue);
        bool skipDialogue();
        void startQte(const CutsceneCue& cue);
        bool skipQte();
        void endQte(bool won);
        void giveQtes();
        void hold(float seconds);
        bool ownsQte() const; // The game hasn't started another
        void advance(Registry& registry, float dt);
        void refresh(Registry& registry);

        std::shared_ptr<const Cutscene> m_cutscene;
        Handle<Cutscene> m_asset;
        std::uint32_t m_version = 0;
        std::map<std::string, Entity, std::less<>> m_actors;
        Entity m_camera = kNullEntity;
        DialogueRunner* m_runner = nullptr;
        QuickTime* m_quick = nullptr;
        struct Qte {
            CutsceneCue cue;
            std::uint64_t started = 0; // Of the QuickTime
        };
        std::optional<Qte> m_qte; // The one that is on

        std::string m_section;
        std::string m_branch;
        float m_time = 0.0f;
        double m_held = 0.0; // Seconds that it has waited, for what loops
        struct Wait {
            float time = 0.0f;
            float seconds = 0.0f;
        };
        std::vector<Wait> m_waits; // In this section
        std::size_t m_nextCue = 0;
        std::size_t m_nextShot = 0;
        bool m_playing = false;
        bool m_paused = false;
        bool m_entered = false;
        bool m_waiting = false;
        bool m_answered = false;  // The dialogue has ended with a section to go to
        bool m_wantsPlay = false; // Once it's loaded

        std::vector<Initial> m_initial; // Of the actors that move, when the section started
        std::vector<Tail> m_tails;
        std::vector<std::pair<Entity, std::shared_ptr<const VisemeTrack>>> m_said; // What it gave to each one
        std::vector<Feeling> m_feelings;
        std::vector<Looking> m_looks;
        std::vector<Acting> m_acting;
        std::shared_ptr<const StageSet> m_stage;
        std::optional<ShotState> m_from; // The view when the section started; none: that of the game
        ShotState m_view;
        Transform m_written; // What the camera was given, to see if the game moves it
        float m_writtenFov = 0.0f;
        bool m_wrote = false;
        std::vector<CutsceneEvent> m_events;
    };

    // Updates every CutscenePlayer component, in the Update phase
    void addCutsceneSystem(World& world);

} // namespace mge::narrative
