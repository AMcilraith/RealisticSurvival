//
// Created by Limo on 23/05/2026.
//

#include "parsing/ItemTypeParser.hpp"

#include "parsing/FileTraversal.hpp"
#include "generic/IconParser.hpp"
#include "registering/ItemTypeFactory.hpp"
#include "util/Log.hpp"

std::map<std::string, UUWEItemType*> ItemTypeParser::itemTypes{};

namespace {
void ParseTunableEntry(std::map<std::string, float>& out, const toml::table& entry, const std::string& itemId)
{
    for (const auto& [key, value] : entry)
    {
        if (!value.is_number())
        {
            Log::Warning("Item type {} is missing tunable data value for {}", itemId, std::string(key.str()));
            continue;
        }
        out[std::string(key.str())] = static_cast<float>(value.as_floating_point() ? value.as_floating_point()->get()
                                                                                   : static_cast<double>(value.as_integer()->get()));
    }
}

std::map<std::string, float> ParseTunableTable(const toml::table& table, const std::string& itemId, const std::string& fieldName)
{
    std::map<std::string, float> out;
    const auto& node = table[fieldName];

    // [[item_type.tunable_data]]  → array of { Key = float }
    if (const auto* arr = node.as_array())
    {
        for (const auto& child : *arr)
        {
            const auto* entry = child.as_table();
            if (!entry)
            {
                Log::Warning("Item type {} has malformed tunable data entry", itemId);
                continue;
            }
            ParseTunableEntry(out, *entry, itemId);
        }
        return out;
    }

    // tunable_data = { Food = 20.0, Water = 10.0 }
    if (const auto* entry = node.as_table())
    {
        ParseTunableEntry(out, *entry, itemId);
        return out;
    }

    Log::Warning("Item type {} has malformed {}", itemId, fieldName);
    return out;
}

void ParseTagArray(ItemTypeFactory& factory, const toml::table& table, const std::string& itemId, const std::string& fieldName)
{
    const auto* arr = table[fieldName].as_array();
    if (!arr)
        return;
    for (const auto& node : *arr)
    {
        const auto* entry = node.as_table();
        if (!entry || !entry->contains("tag") || !(*entry)["tag"].is_string())
        {
            Log::Warning("Item type {} has malformed {} tag", itemId, fieldName);
            continue;
        }
        factory.addGameplayTag((*entry)["tag"].as_string()->get());
    }
}
} // namespace

void ItemTypeParser::parseFile(const std::string &mod, const std::string &file, const toml::table &table, const bool modifyMode) {
    if (!table.contains("id") || !table["id"].is_string()) {
        Log::Warning("File {} has an item type without an id", file);
        return;
    }
    const auto itemId = table["id"].as_string()->get();

    if (!modifyMode && (!table.contains("name") || !table["name"].is_string())) {
        Log::Warning("Item type {} is missing a name", itemId);
        return;
    }
    const auto itemName = table.contains("name") && table["name"].is_string() ? table["name"].as_string()->get() : "";

    if (!modifyMode && (!table.contains("description") || !table["description"].is_string())) {
        Log::Warning("Item type {} is missing a description", itemId);
        return;
    }
    const auto itemDescription = table.contains("description") && table["description"].is_string()
                                     ? table["description"].as_string()->get()
                                     : "";

    ItemTypeFactory factory(itemId, modifyMode);
    if (!itemName.empty())
        factory.setName(itemName);
    if (!itemDescription.empty())
        factory.setDescription(itemDescription);

    if (table.contains("path") && table["path"].is_string())
        factory.setLookupPath(table["path"].as_string()->get());
    if (table.contains("template") && table["template"].is_string())
        factory.setTemplate(table["template"].as_string()->get());
    if (table.contains("type_tag") && table["type_tag"].is_string())
        factory.setTypeTag(table["type_tag"].as_string()->get());
    if (table.contains("equipment_slot") && table["equipment_slot"].is_string())
        factory.setEquipmentSlot(table["equipment_slot"].as_string()->get());
    if (table.contains("pickup_cue_tag") && table["pickup_cue_tag"].is_string())
        factory.setPickupCueTag(table["pickup_cue_tag"].as_string()->get());
    if (table.contains("drop_cue_tag") && table["drop_cue_tag"].is_string())
        factory.setDropCueTag(table["drop_cue_tag"].as_string()->get());
    if (table.contains("use_from_inventory") && table["use_from_inventory"].is_boolean())
        factory.setUseFromInventory(table["use_from_inventory"].as_boolean()->get());
    if (table.contains("tool") && table["tool"].is_boolean())
        factory.setTool(table["tool"].as_boolean()->get());

    if (table.contains("icon")) {
        switch (const IconParser iconParser(table["icon"], mod); iconParser.getResult()) {
            case InvalidToml:
                Log::Warning("Item type {} has malformed icon", itemId);
                break;
            case FailedMessage:
                Log::Warning("Item type {} failed to read icon: {}", itemId, iconParser.getErrorMessage());
                break;
            case FailedUnexpected:
                Log::Warning("Item type {} failed to read icon unexpectedly", itemId);
                break;
            case Success:
                factory.setIcon(iconParser.getTexture());
                break;
        }
    }

    if (table.contains("actor_path") && table["actor_path"].is_string()) {
        factory.setActor(table["actor_path"].as_string()->get());
    }

    if (table.contains("replace_tunable_data"))
        factory.setTunableData(ParseTunableTable(table, itemId, "replace_tunable_data"), true);
    else if (table.contains("tunable_data"))
        factory.setTunableData(ParseTunableTable(table, itemId, "tunable_data"), false);

    if (table.contains("replace_gameplay_tags")) {
        factory.setReplaceGameplayTags(true);
        ParseTagArray(factory, table, itemId, "replace_gameplay_tags");
    }
    if (table.contains("gameplay_tag") || table.contains("gameplay_tags"))
        ParseTagArray(factory, table, itemId, table.contains("gameplay_tags") ? "gameplay_tags" : "gameplay_tag");

    // adaptations currently map into GameplayTags (same short-term behavior as tag lists)
    if (table.contains("adaptation") || table.contains("adaptations"))
        ParseTagArray(factory, table, itemId, table.contains("adaptations") ? "adaptations" : "adaptation");

    // Replaces the ConsumeEffects list copied from the template. An empty array clears it.
    if (table.contains("consume_effects")) {
        if (const auto* arr = table["consume_effects"].as_array()) {
            std::vector<std::string> paths;
            for (const auto& node : *arr) {
                if (node.is_string())
                    paths.push_back(node.as_string()->get());
                else
                    Log::Warning("Item type {} has a consume_effects entry that is not a string", itemId);
            }
            factory.setConsumeEffects(std::move(paths));
        } else {
            Log::Warning("Item type {} has malformed consume_effects", itemId);
        }
    }

    if (table.contains("published") && table["published"].is_boolean())
        factory.setPublished(table["published"].as_boolean()->get());

    if (const auto result = factory.registerItemType(); result == nullptr)
        Log::Warning("Item type {} failed to {} for an unknown reason", modifyMode ? "modify" : "register", itemId);
    else
        itemTypes.insert(std::make_pair(itemId, result));
}

void ItemTypeParser::ParseItemTypes() {
    for (const auto&[mod, path, toml] : FileTraversal::itemTypeTables) {
        if (toml.contains("item_type_register")) {
            if (!toml["item_type_register"].is_array()) {
                Log::Warning("Malformed item type file {}", path);
                return;
            }

            for (const auto& itemType : *toml["item_type_register"].as_array()) {
                if (!itemType.is_table()) {
                    Log::Warning("Malformed item type file {}", path);
                    return;
                }
                const auto table = *itemType.as_table();

                if (!table.contains("id") || !table["id"].is_string()) {
                    Log::Warning("File {} has an item type registration without an id", path);
                    return;
                }
                const auto itemId = table["id"].as_string()->get();

                if (!table.contains("path") || !table["path"].is_string()) {
                    Log::Warning("Item type {} is missing an asset path", itemId);
                    return;
                }
                const auto assetPath = table["path"].as_string()->get();

                if (const auto result = ItemTypeFactory::registerItemType(itemId, assetPath); result == nullptr)
                    Log::Warning("Item type {} failed to register for an unknown reason", itemId);
                else
                    itemTypes.insert(std::make_pair(itemId, result));
            }
        }

        if (toml.contains("item_type")) {
            if (!toml["item_type"].is_array()) {
                Log::Warning("Malformed item type file {}", path);
                return;
            }

            for (const auto& itemType : *toml["item_type"].as_array()) {
                if (!itemType.is_table()) {
                    Log::Warning("Malformed item type file {}", path);
                    return;
                }
                parseFile(mod, path, *itemType.as_table(), false);
            }
        }

        auto parseModifyArray = [&](const toml::array* arr) {
            if (!arr) {
                Log::Warning("Malformed item type file {}", path);
                return false;
            }
            for (const auto& itemType : *arr) {
                if (!itemType.is_table()) {
                    Log::Warning("Malformed item type file {}", path);
                    return false;
                }
                parseFile(mod, path, *itemType.as_table(), true);
            }
            return true;
        };
        if (toml.contains("item_modify") && !parseModifyArray(toml["item_modify"].as_array()))
            return;
        if (toml.contains("item_type_modify") && !parseModifyArray(toml["item_type_modify"].as_array()))
            return;
    }
}
