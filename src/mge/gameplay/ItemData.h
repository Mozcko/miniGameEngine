#pragma once

#include <mge/core/Json.h>
#include <mge/gameplay/Attributes.h>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Items as data (#515): *.items.json files that `mge validate` checks and the game can reload while it runs.
// ItemSystem (Inventory.h) puts them in inventories.
//
//   {"format": "mge-items", "version": 1,
//    "items": {
//      "potion": {"title": "Healing potion", "tags": ["potion"], "maxStack": 10, "weight": 0.5,
//                 "use": {"effects": ["mending"]}},
//      "sword": {"title": "Iron sword", "tags": ["weapon.sword"], "weight": 3,
//                "equip": {"modifiers": [{"attribute": "power", "value": 5}]},
//                "data": {"icon": "sword", "price": 120}}}}
namespace mge {

    class AssetManager;

    struct ItemDef {
        std::string name;              // In the file, and in inventories
        std::string title;             // For the player. The name if the file has none
        std::string description;       //
        std::vector<std::string> tags; // What it is: "weapon.sword" goes where a "weapon" does (tagMatches)
        int maxStack = 1;              // How many fit in a slot
        float weight = 0.0f;           // Of one

        std::vector<AttributeModifier> modifiers; // While it's in an equipment slot
        std::vector<std::string> useEffects;      // Effects (AbilityData.h) on whoever it's used on
        bool consumed = true;                     // Using it takes one away

        json::Value data; // The game's own: icon, price, sounds…

        bool hasTag(std::string_view tag) const; // That one or a kind of it
    };

    struct ItemLibrary {
        std::map<std::string, ItemDef, std::less<>> items;

        const ItemDef* item(std::string_view name) const;
        void merge(const ItemLibrary& other); // Adds what `other` has, and replaces what both have
    };

    // With an error it returns nothing and appends "path: message" lines to `errors` (if given)
    std::optional<ItemLibrary> parseItems(const json::Value& value,
                                          std::vector<std::string>* errors = nullptr);
    std::optional<ItemLibrary> parseItemText(std::string_view text,
                                             std::vector<std::string>* errors = nullptr);
    json::Value itemSchema(); // The JSON Schema of the format (`mge validate --print-schema items`)

    // As an asset, with hot reload: ItemSystem::use(assets.load<ItemLibrary>("game.items.json")).
    // A file with errors is logged and doesn't replace the one before.
    void registerItemLoader(AssetManager& assets);

} // namespace mge
