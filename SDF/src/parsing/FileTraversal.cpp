//
// Created by Limo on 23/05/2026.
//

#include "parsing/FileTraversal.hpp"

#include "util/Log.hpp"

#include <exception>

namespace fs = std::filesystem;

std::vector<ScannedFile> FileTraversal::categoryTables;
std::vector<ScannedFile> FileTraversal::recipeTables;
std::vector<ScannedFile> FileTraversal::storyGoalTables;
std::vector<ScannedFile> FileTraversal::databankEntryTables;
std::vector<ScannedFile> FileTraversal::itemTypeTables;
std::vector<ScannedFile> FileTraversal::builderActionTables;
std::vector<ScannedFile> FileTraversal::scanDataTables;

static std::string trim(const std::string &text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};

    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

void FileTraversal::ScanFiles() {
    Log::Verbose("Starting file traversal");

    try {
    std::ifstream mods("ue4ss\\Mods\\mods.txt");
    std::vector<std::string> enabledMods{};
    std::string line;

    while (std::getline(mods, line)) {
        const auto trimmed = trim(line);
        if (trimmed.starts_with(";") || trimmed.empty())
            continue;

        const auto colonPos = trimmed.find(":");
        std::string modName = trim(trimmed.substr(0, colonPos));

        if (std::string status = trim(trimmed.substr(colonPos + 1)); status == "1")
            enabledMods.push_back(modName);
    }

    for (const auto& mod : fs::directory_iterator("ue4ss\\Mods")) {
        if (!mod.is_directory())
            continue;

        std::string modName = mod.path().filename().string();
        if (!std::ranges::contains(enabledMods, modName) && !fs::exists(mod.path() / "enabled.txt"))
            continue;

        const auto path = mod.path() / "SDF";
        if (!fs::exists(path) || !fs::is_directory(path))
            continue;

        Log::Verbose("SDF folder found in mod {}", modName);
        // skip_permission_denied + no follow_directory_symlink: Wine can turn
        // Z:\bin\X11 links into endless X11\X11\... paths and blow up while applying.
        std::error_code ec;
        const auto opts = fs::directory_options::skip_permission_denied;
        for (auto it = fs::recursive_directory_iterator(path, opts, ec);
             !ec && it != fs::recursive_directory_iterator();
             it.increment(ec)) {
            if (ec) {
                Log::Warning("SDF scan interrupted under {}: {}", path.string(), ec.message());
                break;
            }
            try {
                if (it->is_symlink(ec) || !it->is_regular_file(ec))
                    continue;
            } catch (const fs::filesystem_error&) {
                continue;
            } catch (...) {
                continue;
            }

            if (!it->path().filename().string().ends_with(".toml"))
                continue;

            try {
                toml::table toml = toml::parse_file(it->path().string());
                ScannedFile scan(modName, it->path().string(), toml);

                if (toml.contains("category") || toml.contains("category_modify") || toml.contains("category_delete"))
                    categoryTables.push_back(scan);
                if (toml.contains("recipe") || toml.contains("recipe_modify") || toml.contains("recipe_delete") ||
                    toml.contains("recipe_register"))
                    recipeTables.push_back(scan);
                if (toml.contains("item_type") || toml.contains("item_type_modify") ||
                    toml.contains("item_type_register") || toml.contains("item_modify"))
                    itemTypeTables.push_back(scan);
                if (toml.contains("builder_action") || toml.contains("builder_action_modify"))
                    builderActionTables.push_back(scan);
                if (toml.contains("scan_data") || toml.contains("scan_data_modify"))
                    scanDataTables.push_back(scan);
                if (toml.contains("databank_entry") || toml.contains("databank_entry_modify"))
                    databankEntryTables.push_back(scan);
                if (toml.contains("story_goal"))
                    storyGoalTables.push_back(scan);
            } catch (const toml::parse_error& e) {
                Log::Warning("Failed to parse file {}: {}", it->path().string(), e.what());
            } catch (const fs::filesystem_error& e) {
                Log::Warning("Skipped SDF file {}: {}", it->path().string(), e.what());
            } catch (const std::exception& e) {
                Log::Warning("SDF scan skipped {}: {}", it->path().string(), e.what());
            } catch (...) {
                Log::Warning("SDF scan skipped {} (unknown)", it->path().string());
            }
        }
    }
    } catch (const std::exception& e) {
        Log::Warning("SDF file traversal aborted: {}", e.what());
    } catch (...) {
        Log::Warning("SDF file traversal aborted (unknown)");
    }
}

void FileTraversal::DeleteCache() {
    categoryTables.clear();
    recipeTables.clear();
    storyGoalTables.clear();
    databankEntryTables.clear();
    itemTypeTables.clear();
    builderActionTables.clear();
    scanDataTables.clear();
}
