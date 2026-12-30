//
// Created by Limo on 23/05/2026.
//

#include "parsing/BuilderActionParser.hpp"

#include "parsing/FileTraversal.hpp"
#include "generic/IconParser.hpp"
#include "registering/BuilderActionFactory.hpp"
#include "util/Log.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>

std::map<std::string, USN2BuilderConstructActionData*> BuilderActionParser::builderActions{};

namespace {

std::string ToLower(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::optional<EBuilderMenuCategory> ParseMenuCategory(const std::string& raw) {
    const auto v = ToLower(raw);
    if (v == "sculpt")
        return EBuilderMenuCategory::Sculpt;
    if (v == "base" || v == "baseobject" || v == "base_object")
        return EBuilderMenuCategory::BaseObject;
    if (v == "world" || v == "worldobject" || v == "world_object")
        return EBuilderMenuCategory::WorldObject;
    if (v == "interior")
        return EBuilderMenuCategory::Interior;
    if (v == "predefined" || v == "predefinedlocationonly")
        return EBuilderMenuCategory::PredefinedLocationOnly;
    return std::nullopt;
}

std::optional<EBuilderSnapping> ParseSnapping(const std::string& raw) {
    const auto v = ToLower(raw);
    if (v == "freeform")
        return EBuilderSnapping::Freeform;
    if (v == "base")
        return EBuilderSnapping::Base;
    if (v == "none")
        return EBuilderSnapping::None;
    return std::nullopt;
}

std::string NormalizeSoftPath(std::string path) {
    // Accept "PATH /Game/..." like IconParser, or bare soft paths.
    if (path.starts_with("PATH ") || path.starts_with("path "))
        path = path.substr(5);
    while (!path.empty() && path.front() == ' ')
        path.erase(path.begin());
    return path;
}

} // namespace

void BuilderActionParser::parseFile(const std::string &mod, const std::string &file, const toml::table &table, const bool modifyMode) {
    if (!table.contains("id") || !table["id"].is_string()) {
        Log::Warning("File {} has an builder action without an id", file);
        return;
    }
    const auto actionId = table["id"].as_string()->get();

    if (!modifyMode && (!table.contains("recipe") || !table["recipe"].is_string())) {
        Log::Warning("Builder action {} is missing a recipe", actionId);
        return;
    }
    const auto actionRecipe = table.contains("recipe") ? table["recipe"].as_string()->get() : "Empty";

    BuilderActionFactory factory(actionId, modifyMode);
    if (actionRecipe != "Empty" && !factory.setRecipe(actionRecipe)) {
        Log::Warning("Failed to find recipe {} for builder action {}", actionRecipe, actionId);
        return;
    }

    if (table.contains("path") && table["path"].is_string())
        factory.setLookupPath(table["path"].as_string()->get());

    if (table.contains("secondary_description") && table["secondary_description"].is_string())
        factory.setSecondaryDescription(table["secondary_description"].as_string()->get());

    if (table.contains("power_drain") && table["power_drain"].is_string())
        factory.addPowerDrainText(table["power_drain"].as_string()->get());
    if (table.contains("power_generation") && table["power_generation"].is_string())
        factory.addPowerGenerationText(table["power_generation"].as_string()->get());
    // Keep typo alias from older examples.
    if (table.contains("power_gain") && table["power_gain"].is_string())
        factory.addPowerGenerationText(table["power_gain"].as_string()->get());
    if (table.contains("remove_power_text") && table["remove_power_text"].is_boolean() && table["remove_power_text"].as_boolean()->get())
        factory.setRemovePowerText(true);

    if (table.contains("ghost_mesh") && table["ghost_mesh"].is_string()) {
        const auto path = NormalizeSoftPath(table["ghost_mesh"].as_string()->get());
        if (!factory.setGhostMeshSoftPath(path))
            Log::Warning("Builder action {} failed to set ghost_mesh={}", actionId, path);
    }

    if (table.contains("category") && table["category"].is_string()) {
        if (const auto cat = ParseMenuCategory(table["category"].as_string()->get()))
            factory.setMenuCategory(*cat);
        else
            Log::Warning("Builder action {} has unknown category {}", actionId, table["category"].as_string()->get());
    }

    if (table.contains("spawn_as_dynamic") && table["spawn_as_dynamic"].is_boolean())
        factory.setSpawnAsDynamic(table["spawn_as_dynamic"].as_boolean()->get());
    if (table.contains("deconstruct_only") && table["deconstruct_only"].is_boolean())
        factory.setDeconstructOnly(table["deconstruct_only"].as_boolean()->get());
    if (table.contains("render_ghost_overlay_separately") && table["render_ghost_overlay_separately"].is_boolean())
        factory.setRenderGhostOverlaySeparately(table["render_ghost_overlay_separately"].as_boolean()->get());
    if (table.contains("use_ghost_camera_offset_override") && table["use_ghost_camera_offset_override"].is_boolean())
        factory.setUseGhostCameraOffsetOverride(table["use_ghost_camera_offset_override"].as_boolean()->get());
    if (table.contains("ghost_camera_offset") && table["ghost_camera_offset"].is_number())
        factory.setGhostCameraOffsetOverride(static_cast<float>(table["ghost_camera_offset"].as_floating_point()->get()));
    if (table.contains("location_snap_size") && table["location_snap_size"].is_number())
        factory.setLocationSnapSize(static_cast<float>(table["location_snap_size"].as_floating_point()->get()));
    if (table.contains("interact_distance") && table["interact_distance"].is_number())
        factory.setInteractDistance(static_cast<float>(table["interact_distance"].as_floating_point()->get()));
    if (table.contains("snapping") && table["snapping"].is_string()) {
        if (const auto snap = ParseSnapping(table["snapping"].as_string()->get()))
            factory.setSnappingOverride(*snap);
        else
            Log::Warning("Builder action {} has unknown snapping {}", actionId, table["snapping"].as_string()->get());
    }

    (void)mod;
    if (const auto result = factory.registerBuilderAction(); result == nullptr)
        Log::Warning("Builder action {} failed to {} for an unknown reason", modifyMode ? "modify" : "register", actionId);
    else
        builderActions.insert(std::make_pair(actionId, result));
}

void BuilderActionParser::ParseBuilderActions() {
    for (const auto&[mod, path, toml] : FileTraversal::builderActionTables) {
        if (toml.contains("builder_action")) {
            if (!toml["builder_action"].is_array()) {
                Log::Warning("Malformed builder action file {} (builder_action)", path);
                return;
            }

            for (const auto& builderAction : *toml["builder_action"].as_array()) {
                if (!builderAction.is_table()) {
                    Log::Warning("Malformed builder action file {} (builder_action entry)", path);
                    return;
                }
                parseFile(mod, path, *builderAction.as_table(), false);
            }
        }

        if (toml.contains("builder_action_modify")) {
            if (!toml["builder_action_modify"].is_array()) {
                Log::Warning("Malformed builder action file {} (builder_action_modify)", path);
                return;
            }

            for (const auto& builderAction : *toml["builder_action_modify"].as_array()) {
                if (!builderAction.is_table()) {
                    Log::Warning("Malformed builder action file {} (builder_action_modify entry)", path);
                    return;
                }
                parseFile(mod, path, *builderAction.as_table(), true);
            }
        }
    }
}
