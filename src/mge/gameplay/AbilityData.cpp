#include <mge/gameplay/AbilityData.h>

#include <mge/gameplay/DataReader.h>

#include <array>
#include <cstddef>
#include <utility>

namespace mge {

    namespace {
        using gameplay_detail::DataReader;

        constexpr const char* kFormat = "mge-abilities";
        constexpr std::array<const char*, 4> kStackingNames{"refresh", "stack", "separate", "ignore"};

        EffectDef readEffect(DataReader& r, const std::string& name, const json::Value& value,
                             const std::string& path) {
            EffectDef effect;
            effect.name = name;
            if (!r.object(value, path,
                          {"duration", "permanent", "period", "modifiers", "changes", "tags", "needs",
                           "blockedBy", "removes", "stacking", "maxStacks"})) {
                return effect;
            }
            r.notNegative(value, "duration", path, effect.duration);
            r.boolean(value, "permanent", path, effect.permanent);
            r.notNegative(value, "period", path, effect.period);
            r.modifiers(value, "modifiers", path, effect.modifiers);
            for (std::size_t i = 0; i < r.list(value, "changes", path); ++i) {
                const json::Value& item = value["changes"][i];
                const std::string here = path + "/changes/" + std::to_string(i);
                if (!r.object(item, here, {"attribute", "by", "from", "times"})) {
                    continue;
                }
                EffectChange change;
                r.text(item, "attribute", here, change.attribute);
                r.number(item, "by", here, change.by);
                r.text(item, "from", here, change.from);
                r.number(item, "times", here, change.times);
                if (change.attribute.empty()) {
                    r.error(here, "it needs an \"attribute\"");
                }
                if (change.from.empty() == item.contains("times")) {
                    r.error(here, "\"from\" and \"times\" go together");
                }
                effect.changes.push_back(std::move(change));
            }
            r.names(value, "tags", path, effect.tags);
            r.names(value, "needs", path, effect.needs);
            r.names(value, "blockedBy", path, effect.blockedBy);
            r.names(value, "removes", path, effect.removes);
            if (const auto stacking = r.choice(value, "stacking", path, kStackingNames)) {
                effect.stacking = static_cast<EffectStacking>(*stacking);
            }
            r.integer(value, "maxStacks", path, 0, effect.maxStacks);

            if (effect.permanent && effect.duration > 0.0f) {
                r.error(path + "/duration", "it's \"permanent\", so it has no duration");
            }
            if (!effect.lasts()) {
                for (const char* key : {"period", "modifiers", "tags", "stacking", "maxStacks"}) {
                    if (value.contains(key)) {
                        r.error(path + "/" + key, "it needs a \"duration\" or \"permanent\": true");
                    }
                }
            }
            if (effect.period > 0.0f && effect.period < kShortestPeriod) {
                r.error(path + "/period", "expected 0.01 or more");
            }
            if (effect.period > 0.0f && effect.changes.empty()) {
                r.error(path + "/period", "there are no \"changes\" to repeat");
            }
            if (effect.maxStacks > 0 && effect.stacking != EffectStacking::Stack &&
                effect.stacking != EffectStacking::Separate) {
                r.error(path + "/maxStacks", R"(only with "stacking": "stack" or "separate")");
            }
            return effect;
        }

        AbilityDef readAbility(DataReader& r, const std::string& name, const json::Value& value,
                               const std::string& path) {
            AbilityDef ability;
            ability.name = name;
            if (!r.object(value, path,
                          {"costs", "cooldown", "charges", "castTime", "needs", "blockedBy", "effects",
                           "selfEffects"})) {
                return ability;
            }
            if (value["costs"].isObject()) {
                for (const auto& cost : value["costs"].asObject()) {
                    float amount = 0.0f;
                    r.notNegative(value["costs"], cost.first.c_str(), path + "/costs", amount);
                    ability.costs.emplace_back(cost.first, amount);
                }
            } else if (value.contains("costs")) {
                r.error(path + "/costs", "expected an object: attribute, how much");
            }
            r.notNegative(value, "cooldown", path, ability.cooldown);
            r.integer(value, "charges", path, 1, ability.charges);
            r.notNegative(value, "castTime", path, ability.castTime);
            r.names(value, "needs", path, ability.needs);
            r.names(value, "blockedBy", path, ability.blockedBy);
            r.names(value, "effects", path, ability.effects);
            r.names(value, "selfEffects", path, ability.selfEffects);
            if (ability.charges > 1 && ability.cooldown <= 0.0f) {
                r.error(path + "/charges", "without a \"cooldown\" they never run out");
            }
            return ability;
        }

        void checkEffects(DataReader& r, const AbilityLibrary& library, const std::vector<std::string>& names,
                          const std::string& path) {
            for (std::size_t i = 0; i < names.size(); ++i) {
                if (!library.effect(names[i])) {
                    r.error(path + "/" + std::to_string(i), "there is no effect \"" + names[i] + "\"");
                }
            }
        }

        // The members of an object, or none and an error
        const json::Value::Object& members(DataReader& r, const json::Value& file, const char* key) {
            if (file.contains(key) && !file[key].isObject()) {
                r.error(std::string("/") + key, "expected an object");
            }
            return file[key].asObject();
        }
    } // namespace

    bool tagMatches(std::string_view tag, std::string_view wanted) {
        return tag.size() >= wanted.size() && tag.compare(0, wanted.size(), wanted) == 0 &&
               (tag.size() == wanted.size() || tag[wanted.size()] == '.');
    }

    const EffectDef* AbilityLibrary::effect(std::string_view name) const {
        const auto found = effects.find(name);
        return found == effects.end() ? nullptr : &found->second;
    }

    const AbilityDef* AbilityLibrary::ability(std::string_view name) const {
        const auto found = abilities.find(name);
        return found == abilities.end() ? nullptr : &found->second;
    }

    void AbilityLibrary::merge(const AbilityLibrary& other) {
        for (const auto& effect : other.effects) {
            effects[effect.first] = effect.second;
        }
        for (const auto& ability : other.abilities) {
            abilities[ability.first] = ability.second;
        }
    }

    std::optional<AbilityLibrary> parseAbilities(const json::Value& value, std::vector<std::string>* errors) {
        DataReader r(errors);
        AbilityLibrary library;
        if (!gameplay_detail::readHeader(r, value, kFormat)) {
            return std::nullopt;
        }
        r.object(value, "", {"$schema", "format", "version", "effects", "abilities"});
        for (const auto& effect : members(r, value, "effects")) {
            library.effects[effect.first] =
                readEffect(r, effect.first, effect.second, "/effects/" + effect.first);
        }
        for (const auto& ability : members(r, value, "abilities")) {
            const std::string path = "/abilities/" + ability.first;
            const AbilityDef def = readAbility(r, ability.first, ability.second, path);
            checkEffects(r, library, def.effects, path + "/effects");
            checkEffects(r, library, def.selfEffects, path + "/selfEffects");
            library.abilities[ability.first] = def;
        }
        return r.good() ? std::optional(std::move(library)) : std::nullopt;
    }

    std::optional<AbilityLibrary> parseAbilityText(std::string_view text, std::vector<std::string>* errors) {
        const json::ParseResult file = json::parse(text);
        if (!file) {
            if (errors) {
                errors->push_back(": " + file.error);
            }
            return std::nullopt;
        }
        return parseAbilities(*file.value, errors);
    }

    json::Value abilitySchema() {
        using namespace gameplay_detail;
        const json::Value change = schemaObject(
            {{"attribute", schemaOf("string")},
             {"by", schemaOf("number", "Negative = damage")},
             {"from", schemaOf("string", "Attribute of whoever caused the effect")},
             {"times", schemaOf("number", "This many times the value of `from` is added to `by`")}},
            {"attribute"});
        const json::Value effect = schemaObject({
            {"duration", schemaAtLeast("number", 0.0, "Seconds. Without it the effect is instant")},
            {"permanent", schemaOf("boolean", "Until it is removed")},
            {"period", schemaAtLeast("number", 0.0, "Seconds between one time of `changes` and the next")},
            {"modifiers", schemaModifiers("While the effect lasts")},
            {"changes", schemaList(change, "Damage and healing: at the start, or every `period`")},
            {"tags", schemaNames("That the target has while the effect lasts")},
            {"needs", schemaNames("Tags that the target has to have, all of them")},
            {"blockedBy", schemaNames("Tags that the target can't have, not one")},
            {"removes", schemaNames("Ends the target's effects that have one of these tags")},
            {"stacking", schemaChoice(kStackingNames, "When it comes again. Default refresh")},
            {"maxStacks", schemaAtLeast("integer", 0.0, "0 = any number")},
        });
        const json::Value ability = schemaObject({
            {"costs", schemaMap(schemaAtLeast("number", 0.0), "Attribute, how much")},
            {"cooldown", schemaAtLeast("number", 0.0, "Seconds until a charge is back")},
            {"charges", schemaAtLeast("integer", 1.0)},
            {"castTime", schemaAtLeast("number", 0.0, "Seconds")},
            {"needs", schemaNames("Tags that whoever uses it has to have, all of them")},
            {"blockedBy", schemaNames("Tags that whoever uses it can't have, not one")},
            {"effects", schemaNames("On the target")},
            {"selfEffects", schemaNames("On whoever uses it")},
        });
        return schemaFile(kFormat, "abilities.schema.json", "mge abilities and effects",
                          "What abilities and effects do, for mge::AbilitySystem (#514). Generated by "
                          "`mge validate --print-schema abilities`.",
                          {{"$schema", schemaOf("string")},
                           {"effects", schemaMap(effect)},
                           {"abilities", schemaMap(ability)}});
    }

    void registerAbilityLoader(AssetManager& assets) {
        gameplay_detail::registerDataLoader<AbilityLibrary>(
            assets, [](std::string_view text, std::vector<std::string>* errors) {
                return parseAbilityText(text, errors);
            });
    }

} // namespace mge
