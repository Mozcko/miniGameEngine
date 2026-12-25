// NOLINTBEGIN(readability-identifier-naming)
#include <mge/c/mge_c_internal.h>

#include <mge/core/Assets.h>
#include <mge/core/Json.h>
#include <mge/core/Localization.h>
#include <mge/core/dialogue/Dialogue.h>

struct mge_localization {
    mge::Localization table;
    std::string text; // The last string returned by value
};

struct mge_dialogue {
    mge::DialogueProgram program;
    std::unique_ptr<mge::DialogueRunner> runner;
    std::string text; // The last string returned by value
};

namespace mge::c_impl {
    mge::DialogueRunner& dialogueRunner(mge_dialogue& dialogue) {
        return *dialogue.runner;
    }
} // namespace mge::c_impl

namespace {

    mge_dialogue* createDialogue(std::string_view script, const char* origin) {
        auto dialogue = std::make_unique<mge_dialogue>();
        std::string error;
        if (!dialogue->program.parse(script, &error)) {
            mge::c_impl::setLastError(std::string(origin) + ": " + error);
            return nullptr;
        }
        dialogue->runner = std::make_unique<mge::DialogueRunner>(dialogue->program);
        return dialogue.release();
    }

    mge_dialogue_step stepOf(mge::DialogueRunner::Step step) {
        switch (step) {
        case mge::DialogueRunner::Step::Line: return MGE_DIALOGUE_LINE;
        case mge::DialogueRunner::Step::Options: return MGE_DIALOGUE_OPTIONS;
        case mge::DialogueRunner::Step::Command: return MGE_DIALOGUE_COMMAND;
        case mge::DialogueRunner::Step::End: break;
        }
        return MGE_DIALOGUE_END;
    }

    const char* keep(std::string& slot, std::string value) {
        slot = std::move(value);
        return slot.c_str();
    }

} // namespace

extern "C" {

/* --- Localization --- */

MGE_C_API mge_localization* mge_localization_create(void) {
    return new mge_localization();
}

MGE_C_API void mge_localization_destroy(mge_localization* loc) {
    delete loc;
}

MGE_C_API bool mge_localization_load_csv(mge_localization* loc, const char* csv) {
    if (!loc || !csv) return false;
    std::string error;
    if (!loc->table.loadCsv(csv, &error)) {
        mge::c_impl::setLastError("mge_localization_load_csv: " + error);
        return false;
    }
    return true;
}

MGE_C_API bool mge_localization_load_csv_file(mge_localization* loc, const char* path) {
    if (!loc || !path) return false;
    std::string error;
    if (!loc->table.loadCsvFile(path, &error)) {
        mge::c_impl::setLastError("mge_localization_load_csv_file: " + error);
        return false;
    }
    return true;
}

MGE_C_API void mge_localization_set_language(mge_localization* loc, const char* language) {
    if (loc && language) loc->table.setLanguage(language);
}

MGE_C_API const char* mge_localization_language(const mge_localization* loc) {
    return loc ? loc->table.language().c_str() : "";
}

MGE_C_API const char* mge_tr(mge_localization* loc, const char* key) {
    if (!loc || !key) return "";
    return keep(loc->text, loc->table.tr(key));
}

MGE_C_API const char* mge_tr_plural(mge_localization* loc, const char* key, int64_t count) {
    if (!loc || !key) return "";
    return keep(loc->text, loc->table.trPlural(key, static_cast<long long>(count)));
}

/* --- Dialogue --- */

MGE_C_API mge_dialogue* mge_dialogue_create(const char* script) {
    if (!script) {
        mge::c_impl::setLastError("mge_dialogue_create: script is NULL");
        return nullptr;
    }
    return createDialogue(script, "mge_dialogue_create");
}

MGE_C_API mge_dialogue* mge_dialogue_load(const char* path) {
    if (!path) {
        mge::c_impl::setLastError("mge_dialogue_load: path is NULL");
        return nullptr;
    }
    const std::optional<std::vector<std::uint8_t>> bytes = mge::readAssetFile(path);
    if (!bytes) {
        mge::c_impl::setLastError(std::string("mge_dialogue_load: could not open ") + path);
        return nullptr;
    }
    return createDialogue(std::string(bytes->begin(), bytes->end()), path);
}

MGE_C_API void mge_dialogue_destroy(mge_dialogue* dialogue) {
    delete dialogue;
}

MGE_C_API bool mge_dialogue_has_node(const mge_dialogue* dialogue, const char* node) {
    return dialogue && node && dialogue->program.hasNode(node);
}

MGE_C_API bool mge_dialogue_start(mge_dialogue* dialogue, const char* node) {
    return dialogue && node && dialogue->runner->start(node);
}

MGE_C_API mge_dialogue_step mge_dialogue_advance(mge_dialogue* dialogue) {
    if (!dialogue) return MGE_DIALOGUE_END;
    return stepOf(dialogue->runner->advance());
}

MGE_C_API mge_dialogue_step mge_dialogue_current_step(const mge_dialogue* dialogue) {
    return dialogue ? stepOf(dialogue->runner->step()) : MGE_DIALOGUE_END;
}

MGE_C_API const char* mge_dialogue_line_text(mge_dialogue* dialogue) {
    return dialogue ? dialogue->runner->line().text.c_str() : "";
}

MGE_C_API const char* mge_dialogue_line_speaker(mge_dialogue* dialogue) {
    return dialogue ? dialogue->runner->line().speaker.c_str() : "";
}

MGE_C_API const char* mge_dialogue_line_id(mge_dialogue* dialogue) {
    return dialogue ? dialogue->runner->line().id.c_str() : "";
}

MGE_C_API size_t mge_dialogue_option_count(const mge_dialogue* dialogue) {
    return dialogue ? dialogue->runner->options().size() : 0;
}

MGE_C_API const char* mge_dialogue_option_text(mge_dialogue* dialogue, size_t index) {
    if (!dialogue || index >= dialogue->runner->options().size()) return "";
    return dialogue->runner->options()[index].text.c_str();
}

MGE_C_API bool mge_dialogue_option_available(const mge_dialogue* dialogue, size_t index) {
    return dialogue && index < dialogue->runner->options().size() &&
           dialogue->runner->options()[index].available;
}

MGE_C_API mge_result mge_dialogue_choose(mge_dialogue* dialogue, size_t index) {
    if (!dialogue) return MGE_ERROR_INVALID_HANDLE;
    if (dialogue->runner->step() != mge::DialogueRunner::Step::Options ||
        index >= dialogue->runner->options().size()) {
        mge::c_impl::setLastError("mge_dialogue_choose: no such option");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    dialogue->runner->choose(index);
    return MGE_OK;
}

MGE_C_API const char* mge_dialogue_command_name(mge_dialogue* dialogue) {
    return dialogue ? dialogue->runner->command().name.c_str() : "";
}

MGE_C_API size_t mge_dialogue_command_arg_count(const mge_dialogue* dialogue) {
    return dialogue ? dialogue->runner->command().args.size() : 0;
}

MGE_C_API const char* mge_dialogue_command_arg(mge_dialogue* dialogue, size_t index) {
    if (!dialogue || index >= dialogue->runner->command().args.size()) return "";
    return dialogue->runner->command().args[index].c_str();
}

MGE_C_API void mge_dialogue_set_number(mge_dialogue* dialogue, const char* variable, double value) {
    if (dialogue && variable) dialogue->runner->set(variable, mge::DialogueValue(value));
}

MGE_C_API void mge_dialogue_set_bool(mge_dialogue* dialogue, const char* variable, bool value) {
    if (dialogue && variable) dialogue->runner->set(variable, mge::DialogueValue(value));
}

MGE_C_API void mge_dialogue_set_string(mge_dialogue* dialogue, const char* variable, const char* value) {
    if (dialogue && variable)
        dialogue->runner->set(variable, mge::DialogueValue(std::string(value ? value : "")));
}

MGE_C_API double mge_dialogue_get_number(const mge_dialogue* dialogue, const char* variable) {
    return dialogue && variable ? dialogue->runner->get(variable).asNumber() : 0.0;
}

MGE_C_API bool mge_dialogue_get_bool(const mge_dialogue* dialogue, const char* variable) {
    return dialogue && variable && dialogue->runner->get(variable).truthy();
}

MGE_C_API const char* mge_dialogue_get_string(mge_dialogue* dialogue, const char* variable) {
    if (!dialogue || !variable) return "";
    return keep(dialogue->text, dialogue->runner->get(variable).toString());
}

MGE_C_API int32_t mge_dialogue_visit_count(const mge_dialogue* dialogue, const char* node) {
    return dialogue && node ? dialogue->runner->visitCount(node) : 0;
}

MGE_C_API void mge_dialogue_set_localization(mge_dialogue* dialogue, const mge_localization* loc) {
    if (dialogue) dialogue->runner->setLocalization(loc ? &loc->table : nullptr);
}

MGE_C_API const char* mge_dialogue_save(mge_dialogue* dialogue) {
    if (!dialogue) return "";
    return keep(dialogue->text, mge::json::write(dialogue->runner->save()));
}

MGE_C_API bool mge_dialogue_restore(mge_dialogue* dialogue, const char* json) {
    if (!dialogue || !json) return false;
    mge::json::ParseResult parsed = mge::json::parse(json);
    if (!parsed) {
        mge::c_impl::setLastError("mge_dialogue_restore: " + parsed.error);
        return false;
    }
    if (!dialogue->runner->load(*parsed.value)) {
        mge::c_impl::setLastError("mge_dialogue_restore: the state does not match the script");
        return false;
    }
    return true;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
