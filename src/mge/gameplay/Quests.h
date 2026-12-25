#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/Json.h>
#include <mge/gameplay/QuestData.h>

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// How far the player is with the quests of a *.quests.json file (#516, QuestData.h). The game says what
// happens (`report`), how things are (`set`), or that an objective is done (`complete`); the log finds out
// what that means, and tells it on the event bus. Headless.
//
//   QuestLog quests(&app.events());
//   quests.use(app.assets().load<QuestLibrary>("game.quests.json")); // registerQuestLoader first
//   addQuestSystem(app.world(), quests);                             // Time limits, new data
//
//   quests.start("wolves");
//   app.events().subscribe<Died>([&](const Died& e) { quests.report("killed", e.kind); });
//   quests.set("shepherd_dead", true);
//   app.events().subscribe<QuestEvent>([&](const QuestEvent& e) { … }); // Rewards, messages, sounds
namespace mge {

    class EventBus;
    class World;

    enum class QuestState : std::uint8_t {
        Inactive, // Not started
        Active,
        Done,
        Failed,
        Skipped // Objectives only: another way was taken, or the quest ended without it
    };
    const char* questStateName(QuestState state); // "active"

    struct ObjectiveProgress {
        std::string name;
        QuestState state = QuestState::Inactive;
        int count = 0;     // Of ObjectiveDef::count
        int failures = 0;  // Of ObjectiveDef::failCount
        float left = 0.0f; // Seconds until it fails, with a time limit
    };

    struct QuestProgress {
        std::string name;
        QuestState state = QuestState::Active;
        std::vector<ObjectiveProgress> objectives; // As in the file

        const ObjectiveProgress* objective(std::string_view objective) const;
    };

    // On the event bus
    struct QuestEvent {
        enum class Kind : std::uint8_t {
            Started,
            Progress, // It counted. Objectives only
            Done,
            Failed,
            Skipped // Objectives only
        };
        Kind kind = Kind::Started;
        std::string quest;
        std::string objective; // "" = the quest itself
        int count = 0;         // Of `times`, with a count
        int times = 0;
    };

    class QuestLog {
    public:
        explicit QuestLog(EventBus* events = nullptr) : m_events(events) {}

        // The quests that there are. Those that are active go on with the new ones: hot reload
        void use(QuestLibrary library);
        void use(Handle<QuestLibrary> library); // From when it's loaded, and again when its file changes
        void add(const QuestLibrary& library);  // On top of it, also when that changes
        const QuestLibrary& library() const { return m_library; }

        bool canStart(std::string_view quest) const; // Not started yet, and what it needs is there
        bool start(std::string_view quest);          // False if it can't
        // An active one, or false. Without an objective, the whole quest, whatever is left of it
        bool complete(std::string_view quest, std::string_view objective = {});
        bool fail(std::string_view quest, std::string_view objective = {});
        bool reset(std::string_view quest); // As if it had never started

        // Something happened: ("killed", "wolf"), ("talked", "shepherd"). Only what is active counts it.
        // Returns how many objectives did.
        int report(std::string_view event, std::string_view subject = {}, int times = 1);
        // How something is: what `when` and `failWhen` look at
        void set(std::string_view variable, DialogueValue value);
        DialogueValue get(std::string_view variable) const; // false if nobody has set it
        const std::map<std::string, DialogueValue, std::less<>>& variables() const { return m_variables; }

        QuestState state(std::string_view quest) const;
        QuestState state(std::string_view quest, std::string_view objective) const;
        const QuestProgress* find(std::string_view quest) const;              // Null if it hasn't started
        const std::vector<QuestProgress>& quests() const { return m_quests; } // As they were started

        void update(float dt); // Time limits and new data. addQuestSystem does it

        // All of it, variables too. For a story: ChapterState::extra. load() returns false, and changes
        // nothing, if it isn't one of save(). Quests that the library doesn't have (yet) are kept.
        json::Value save() const;
        bool load(const json::Value& state);

    private:
        QuestProgress* active(std::string_view quest);
        void refresh();
        void settle();
        bool settle(const QuestDef& def, QuestProgress& quest);
        bool step(const ObjectiveDef& def, QuestProgress& quest, ObjectiveProgress& objective);
        void begin(const QuestDef& def);
        void end(QuestProgress& quest, QuestState state);
        void move(const QuestProgress& quest, ObjectiveProgress& objective, QuestState state);
        void emit(QuestEvent::Kind kind, const QuestProgress& quest, const ObjectiveProgress* objective);
        bool finish(std::string_view quest, std::string_view objective, QuestState state);

        EventBus* m_events = nullptr;
        QuestLibrary m_library; // In use, with what was added
        QuestLibrary m_added;
        Handle<QuestLibrary> m_asset;
        std::uint32_t m_assetVersion = 0;
        std::vector<QuestProgress> m_quests;
        std::map<std::string, DialogueValue, std::less<>> m_variables;
    };

    void addQuestSystem(World& world, QuestLog& log); // In the Fixed phase

    // Dialogues (#221) and quests. Before the runner goes on: the log gets its variables, and the runner gets
    // "active", "done"… in $quest_wolves and $quest_wolves_hunt, for its <<if>>s
    void shareWithDialogue(QuestLog& log, DialogueRunner& runner);
    // <<quest start wolves>>, <<quest complete wolves [reward]>>, <<quest fail wolves [hunt]>>,
    // <<quest reset wolves>>, <<quest report talked shepherd [3]>>. Call it at a Step::Command: false if
    // it's another command. It shares before and after that.
    bool runQuestCommand(QuestLog& log, DialogueRunner& runner);

} // namespace mge
