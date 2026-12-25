// NOLINTBEGIN(readability-identifier-naming)
// C API: quests and objectives (#516)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>

#include <mge/core/Assets.h>
#include <mge/core/EventBus.h>
#include <mge/core/Json.h>
#include <mge/gameplay/Quests.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mge::c_impl {
    void stepQuests(mge_app& app, float dt) {
        if (app.quests) app.quests->update(dt);
    }
} // namespace mge::c_impl

namespace {

    // Null without an app that runs
    mge::QuestLog* logOf(mge_app* app) {
        if (!app || !app->world || !app->app) return nullptr;
        if (!app->quests) app->quests = std::make_unique<mge::QuestLog>(&app->app->events());
        return app->quests.get();
    }

    std::optional<mge::QuestLibrary> parse(std::string_view json, const std::string& where) {
        std::vector<std::string> errors;
        std::optional<mge::QuestLibrary> library = mge::parseQuestText(json, &errors);
        if (!library) {
            std::string message = where;
            for (const std::string& error : errors) message += "\n" + error;
            mge::c_impl::setLastError(message);
        }
        return library;
    }

    void setVariable(mge_app* app, const char* variable, mge::DialogueValue value) {
        mge::QuestLog* log = logOf(app);
        if (log && variable) log->set(variable, std::move(value));
    }

    mge::DialogueValue variableOf(mge_app* app, const char* variable) {
        const mge::QuestLog* log = logOf(app);
        const bool there = log && variable && log->variables().count(variable) > 0;
        return there ? log->get(variable) : mge::DialogueValue(std::string());
    }

} // namespace

extern "C" {

mge_result mge_quests_load(mge_app* app, const char* path) {
    mge::QuestLog* log = logOf(app);
    if (!log || !path) return MGE_ERROR_INVALID_ARGUMENT;
    const std::optional<std::vector<std::uint8_t>> bytes = mge::readAssetFile(path);
    if (!bytes) {
        mge::c_impl::setLastError(std::string("mge_quests_load: can't read ") + path);
        return MGE_ERROR_NOT_FOUND;
    }
    std::optional<mge::QuestLibrary> library =
        parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()}, path);
    if (!library) return MGE_ERROR_INVALID_ARGUMENT;
    log->use(std::move(*library));
    return MGE_OK;
}

mge_result mge_quests_add(mge_app* app, const char* json) {
    mge::QuestLog* log = logOf(app);
    if (!log || !json) return MGE_ERROR_INVALID_ARGUMENT;
    const std::optional<mge::QuestLibrary> library = parse(json, "mge_quests_add");
    if (!library) return MGE_ERROR_INVALID_ARGUMENT;
    log->add(*library);
    return MGE_OK;
}

bool mge_quest_can_start(mge_app* app, const char* quest) {
    const mge::QuestLog* log = logOf(app);
    return log && quest && log->canStart(quest);
}

bool mge_quest_start(mge_app* app, const char* quest) {
    mge::QuestLog* log = logOf(app);
    return log && quest && log->start(quest);
}

bool mge_quest_complete(mge_app* app, const char* quest, const char* objective) {
    mge::QuestLog* log = logOf(app);
    return log && quest && log->complete(quest, mge::c_impl::text(objective));
}

bool mge_quest_fail(mge_app* app, const char* quest, const char* objective) {
    mge::QuestLog* log = logOf(app);
    return log && quest && log->fail(quest, mge::c_impl::text(objective));
}

bool mge_quest_reset(mge_app* app, const char* quest) {
    mge::QuestLog* log = logOf(app);
    return log && quest && log->reset(quest);
}

int32_t mge_quests_report(mge_app* app, const char* event, const char* subject, int32_t times) {
    mge::QuestLog* log = logOf(app);
    return log && event ? log->report(event, mge::c_impl::text(subject), times) : 0;
}

void mge_quests_set_number(mge_app* app, const char* variable, double value) {
    setVariable(app, variable, value);
}

void mge_quests_set_bool(mge_app* app, const char* variable, bool value) {
    setVariable(app, variable, value);
}

void mge_quests_set_string(mge_app* app, const char* variable, const char* value) {
    setVariable(app, variable, std::string(mge::c_impl::text(value)));
}

double mge_quests_get_number(mge_app* app, const char* variable) {
    return variableOf(app, variable).asNumber();
}

bool mge_quests_get_bool(mge_app* app, const char* variable) {
    return variableOf(app, variable).truthy();
}

const char* mge_quests_get_string(mge_app* app, const char* variable) {
    if (!logOf(app)) return "";
    app->questText = variableOf(app, variable).toString();
    return app->questText.c_str();
}

mge_quest_state mge_quest_get_state(mge_app* app, const char* quest, const char* objective) {
    const mge::QuestLog* log = logOf(app);
    if (!log || !quest) return MGE_QUEST_INACTIVE;
    return static_cast<mge_quest_state>(objective ? log->state(quest, objective) : log->state(quest));
}

int32_t mge_quests_count(mge_app* app) {
    const mge::QuestLog* log = logOf(app);
    return log ? static_cast<int32_t>(log->quests().size()) : 0;
}

const char* mge_quests_name(mge_app* app, int32_t index) {
    if (index < 0 || index >= mge_quests_count(app)) return nullptr;
    return app->quests->quests()[static_cast<std::size_t>(index)].name.c_str();
}

mge_result mge_quest_get_info(mge_app* app, const char* quest, mge_quest_info* out_info) {
    const mge::QuestLog* log = logOf(app);
    if (!log || !quest || !out_info) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::QuestDef* def = log->library().quest(quest);
    if (!def) return MGE_ERROR_NOT_FOUND;
    app->questText = mge::json::write(def->data);
    mge_quest_info full{};
    full.title = def->title.c_str();
    full.description = def->description.c_str();
    full.data = app->questText.c_str();
    full.state = static_cast<mge_quest_state>(log->state(quest));
    full.objective_count = static_cast<int32_t>(def->objectives.size());
    return mge::c_impl::writeStruct(full, out_info, "out_info");
}

mge_result mge_quest_get_objective(mge_app* app, const char* quest, int32_t index,
                                   mge_quest_objective* out_objective) {
    const mge::QuestLog* log = logOf(app);
    if (!log || !quest || !out_objective) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::QuestDef* def = log->library().quest(quest);
    if (!def || index < 0 || index >= static_cast<int32_t>(def->objectives.size())) {
        return MGE_ERROR_NOT_FOUND;
    }
    const mge::ObjectiveDef& objective = def->objectives[static_cast<std::size_t>(index)];
    const mge::QuestProgress* progress = log->find(quest);
    const mge::ObjectiveProgress* now = progress ? progress->objective(objective.name) : nullptr;
    app->questText = mge::json::write(objective.data);
    mge_quest_objective full{};
    full.name = objective.name.c_str();
    full.title = objective.title.c_str();
    full.description = objective.description.c_str();
    full.data = app->questText.c_str();
    full.state = now ? static_cast<mge_quest_state>(now->state) : MGE_QUEST_INACTIVE;
    full.count = now ? now->count : 0;
    full.times = objective.count ? objective.count->times : 0;
    full.left = now && now->state == mge::QuestState::Active ? now->left : 0.0f;
    full.optional = objective.optional;
    return mge::c_impl::writeStruct(full, out_objective, "out_objective");
}

const char* mge_quests_save(mge_app* app) {
    const mge::QuestLog* log = logOf(app);
    if (!log) return nullptr;
    app->questText = mge::json::write(log->save());
    return app->questText.c_str();
}

bool mge_quests_restore(mge_app* app, const char* json) {
    mge::QuestLog* log = logOf(app);
    if (!log || !json) return false;
    const mge::json::ParseResult state = mge::json::parse(json);
    if (!state || !log->load(*state.value)) {
        mge::c_impl::setLastError("mge_quests_restore: " +
                                  (state ? std::string("it isn't a state of mge_quests_save") : state.error));
        return false;
    }
    return true;
}

mge_subscription mge_quests_on_event(mge_app* app, mge_quest_fn fn, void* user_data) {
    if (!logOf(app) || !fn) return 0;
    return app->app->events().subscribe<mge::QuestEvent>([fn, user_data](const mge::QuestEvent& event) {
        mge_quest_event out{};
        out.kind = static_cast<mge_quest_event_kind>(event.kind);
        out.quest = event.quest.c_str();
        out.objective = event.objective.c_str();
        out.count = event.count;
        out.times = event.times;
        fn(&out, user_data);
    });
}

void mge_quests_share_with_dialogue(mge_app* app, mge_dialogue* dialogue) {
    mge::QuestLog* log = logOf(app);
    if (log && dialogue) mge::shareWithDialogue(*log, mge::c_impl::dialogueRunner(*dialogue));
}

bool mge_quests_run_command(mge_app* app, mge_dialogue* dialogue) {
    mge::QuestLog* log = logOf(app);
    return log && dialogue && mge::runQuestCommand(*log, mge::c_impl::dialogueRunner(*dialogue));
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
