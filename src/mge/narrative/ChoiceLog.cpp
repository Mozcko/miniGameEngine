#include <mge/core/Assets.h>
#include <mge/core/Log.h>
#include <mge/narrative/ChoiceLog.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace mge::narrative {

    namespace {
        std::string translated(const std::string& text, const Localization* localization) {
            return localization && localization->has(text) ? localization->tr(text) : text;
        }
    } // namespace

    std::string noticeText(const ChoiceNotice& notice, const Localization* localization) {
        const std::string name = translated(notice.who, localization);
        const std::string key = notice.text.empty() ? "choice.remembers" : notice.text;
        if (localization && localization->has(key)) return localization->tr(key, {{"name", name}});
        return notice.text.empty() ? name + " will remember that." : notice.text;
    }

    // ---- What was chosen ----

    void ChoiceLog::record(std::string_view id, std::string_view option) {
        if (id.empty() || option.empty()) return;
        const auto same = std::find_if(m_choices.begin(), m_choices.end(),
                                       [&](const Choice& choice) { return choice.id == id; });
        Choice& choice = same != m_choices.end() ? *same : m_choices.emplace_back();
        choice = {std::string(id), std::string(option), m_chapter};
    }

    const std::string& ChoiceLog::option(std::string_view id) const {
        static const std::string kNone;
        for (const Choice& choice : m_choices)
            if (choice.id == id) return choice.option;
        return kNone;
    }

    void ChoiceLog::forgetChapter(std::string_view id) {
        m_choices.erase(std::remove_if(m_choices.begin(), m_choices.end(),
                                       [&](const Choice& choice) { return choice.chapter == id; }),
                        m_choices.end());
        m_notices.clear();
    }

    void ChoiceLog::clear() {
        m_choices.clear();
        m_notices.clear();
    }

    void ChoiceLog::remember(std::string_view who, std::string_view text) {
        if (who.empty() && text.empty()) return;
        m_notices.push_back({std::string(who), std::string(text)});
    }

    std::vector<ChoiceNotice> ChoiceLog::takeNotices() {
        return std::exchange(m_notices, {});
    }

    bool ChoiceLog::handleCommand(const DialogueCommand& command, bool skipped) {
        const std::vector<std::string>& args = command.args;
        if (command.name == "choice") {
            if (args.size() == 2)
                record(args[0], args[1]);
            else
                MGE_LOG_WARN("Choices", "Expected <<choice id option>>");
            return true;
        }
        if (command.name != "remember") return false;
        if (args.empty() || args.size() > 2)
            MGE_LOG_WARN("Choices", "Expected <<remember who \"text\">>");
        else if (!skipped)
            remember(args[0], args.size() > 1 ? args[1] : std::string());
        return true;
    }

    json::Value ChoiceLog::toJson() const {
        json::Value::Array out;
        for (const Choice& choice : m_choices) {
            json::Value::Object o;
            o["id"] = choice.id;
            o["option"] = choice.option;
            if (!choice.chapter.empty()) o["chapter"] = choice.chapter;
            out.emplace_back(std::move(o));
        }
        return out;
    }

    ChoiceLog ChoiceLog::fromJson(const json::Value& value) {
        ChoiceLog log;
        for (const json::Value& choice : value.asArray()) {
            log.beginChapter(choice.string("chapter"));
            log.record(choice.string("id"), choice.string("option"));
        }
        log.beginChapter({});
        return log;
    }

    bool runChoiceCommand(ChoiceLog& log, DialogueRunner& runner) {
        if (!runner.running() || runner.step() != DialogueRunner::Step::Command) return false;
        const DialogueCommand& command = runner.command();
        if (!log.handleCommand(command)) return false;
        if (command.name == "choice" && command.args.size() == 2)
            runner.set("choice_" + command.args[0], command.args[1]);
        return true;
    }

    void shareChoices(const ChoiceLog& log, DialogueRunner& runner) {
        for (const Choice& choice : log.choices()) runner.set("choice_" + choice.id, choice.option);
    }

    int backfillChoices(ChoiceLog& log, const ChapterManifest& manifest, const json::Value::Object& flags) {
        int added = 0;
        const std::string before = log.chapter();
        log.beginChapter(manifest.chapterId);
        for (const ChoiceDef& choice : manifest.choices) {
            if (log.made(choice.id)) continue;
            const auto met = [&](const ChoiceDef::Option& option) {
                return !option.when.empty() &&
                       std::all_of(option.when.begin(), option.when.end(), [&](const auto& flag) {
                           const auto found = flags.find(flag.first);
                           return found != flags.end() && found->second == flag.second;
                       });
            };
            const auto option = std::find_if(choice.options.begin(), choice.options.end(), met);
            if (option == choice.options.end()) continue;
            log.record(choice.id, option->id);
            ++added;
        }
        log.beginChapter(before);
        return added;
    }

    // ---- What the others chose ----

    std::optional<ChoiceStats> ChoiceStats::parse(const json::Value& value,
                                                  std::vector<std::string>* errors) {
        bool ok = true;
        const auto fail = [&](const std::string& message) {
            ok = false;
            if (errors) errors->push_back(message);
        };
        const auto count = [&](const json::Value& v, const std::string& path) {
            const double number = v.asNumber(-1.0);
            if (std::isfinite(number) && number >= 0.0) return number;
            fail(path + ": expected how many players");
            return 0.0;
        };
        if (value.string("format") != "mge-choice-stats") {
            fail(": not the choices of the players (\"format\": \"mge-choice-stats\")");
            return std::nullopt;
        }
        ChoiceStats out;
        if (!value["players"].isNull()) out.m_players = count(value["players"], "/players");
        if (!value["choices"].isNull() && !value["choices"].isObject())
            fail("/choices: expected an object of choices");
        for (const auto& [id, options] : value["choices"].asObject()) {
            const std::string path = "/choices/" + id;
            if (!options.isObject()) fail(path + ": expected an object of options");
            for (const auto& [option, players] : options.asObject())
                out.m_counts[id][option] = count(players, path + "/" + option);
        }
        if (!ok) return std::nullopt;
        return out;
    }

    std::optional<ChoiceStats> ChoiceStats::load(const std::string& path) {
        const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        if (!bytes) {
            MGE_LOG_ERROR("Choices", "Can't read ", path);
            return std::nullopt;
        }
        const json::ParseResult parsed = json::parse(std::string(bytes->begin(), bytes->end()));
        if (!parsed) {
            MGE_LOG_ERROR("Choices", path, ": ", parsed.error);
            return std::nullopt;
        }
        std::vector<std::string> errors;
        std::optional<ChoiceStats> stats = parse(*parsed.value, &errors);
        for (const std::string& error : errors) MGE_LOG_ERROR("Choices", path, error);
        return stats;
    }

    json::Value ChoiceStats::toJson() const {
        json::Value::Object choices;
        for (const auto& [id, options] : m_counts) {
            json::Value::Object counts;
            for (const auto& [option, players] : options) counts[option] = players;
            choices[id] = std::move(counts);
        }
        json::Value::Object o;
        o["format"] = "mge-choice-stats";
        o["players"] = m_players;
        o["choices"] = std::move(choices);
        return o;
    }

    void ChoiceStats::add(const ChoiceLog& log) {
        m_players += 1.0;
        for (const Choice& choice : log.choices()) m_counts[choice.id][choice.option] += 1.0;
    }

    void ChoiceStats::add(const ChoiceStats& other) {
        const ChoiceStats from = other; // It may be this one
        m_players += from.m_players;
        for (const auto& [id, options] : from.m_counts)
            for (const auto& [option, players] : options) m_counts[id][option] += players;
    }

    double ChoiceStats::count(std::string_view id, std::string_view option) const {
        const auto choice = m_counts.find(id);
        if (choice == m_counts.end()) return 0.0;
        const auto found = choice->second.find(option);
        return found == choice->second.end() ? 0.0 : found->second;
    }

    double ChoiceStats::answers(std::string_view id) const {
        double total = 0.0;
        if (const auto choice = m_counts.find(id); choice != m_counts.end())
            for (const auto& option : choice->second) total += option.second;
        return total;
    }

    std::optional<float> ChoiceStats::share(std::string_view id, std::string_view option) const {
        const double total = answers(id);
        if (total <= 0.0) return std::nullopt;
        return float(count(id, option) / total);
    }

    std::vector<ChoiceSummary> summarizeChapter(const ChapterManifest& manifest, const ChoiceLog& log,
                                                const ChoiceStats* stats) {
        std::vector<ChoiceSummary> out;
        for (const ChoiceDef& def : manifest.choices) {
            ChoiceSummary choice;
            choice.id = def.id;
            choice.text = def.text;
            for (const ChoiceDef::Option& option : def.options) {
                ChoiceSummary::Option one;
                one.id = option.id;
                one.text = option.text;
                one.chosen = log.chose(def.id, option.id);
                if (stats) one.share = stats->share(def.id, option.id);
                choice.made |= one.chosen;
                choice.options.push_back(std::move(one));
            }
            out.push_back(std::move(choice));
        }
        return out;
    }

} // namespace mge::narrative
