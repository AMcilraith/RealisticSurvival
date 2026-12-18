#include "parsing/ScanDataParser.hpp"

#include "parsing/FileTraversal.hpp"
#include "registering/ScanDataFactory.hpp"
#include "util/Log.hpp"

std::map<std::string, UUWEScanData*> ScanDataParser::scanDataEntries{};

namespace {

std::string NormalizeSoftPath(std::string path) {
    if (path.starts_with("PATH ") || path.starts_with("path "))
        path = path.substr(5);
    while (!path.empty() && path.front() == ' ')
        path.erase(path.begin());
    return path;
}

} // namespace

void ScanDataParser::parseFile(const std::string& mod, const std::string& file, const toml::table& table, const bool modifyMode) {
    (void)mod;
    if (!table.contains("id") || !table["id"].is_string()) {
        Log::Warning("File {} has a scan_data entry without an id", file);
        return;
    }
    const auto id = table["id"].as_string()->get();

    ScanDataFactory factory(id, modifyMode);

    if (table.contains("scan_duration") && table["scan_duration"].is_number())
        factory.setScanDuration(static_cast<float>(table["scan_duration"].as_floating_point()->get()));
    if (table.contains("num_required") && table["num_required"].is_integer())
        factory.setNumRequired(static_cast<int32>(table["num_required"].as_integer()->get()));
    if (table.contains("is_fragment") && table["is_fragment"].is_boolean())
        factory.setIsFragment(table["is_fragment"].as_boolean()->get());

    if (table.contains("encyclopedia") && table["encyclopedia"].is_string())
        factory.setEncyclopediaEntry(table["encyclopedia"].as_string()->get());
    if (table.contains("encyclopedia_path") && table["encyclopedia_path"].is_string())
        factory.setEncyclopediaSoftPath(NormalizeSoftPath(table["encyclopedia_path"].as_string()->get()));
    if (table.contains("unlock_story_goal") && table["unlock_story_goal"].is_string())
        factory.setUnlockStoryGoal(table["unlock_story_goal"].as_string()->get());

    if (const auto result = factory.registerScanData(); result == nullptr)
        Log::Warning("ScanData {} failed to {}", id, modifyMode ? "modify" : "register");
    else
        scanDataEntries.insert(std::make_pair(id, result));
}

void ScanDataParser::ParseScanData() {
    for (const auto& [mod, path, toml] : FileTraversal::scanDataTables) {
        if (toml.contains("scan_data")) {
            if (!toml["scan_data"].is_array()) {
                Log::Warning("Malformed scan_data file {}", path);
                return;
            }
            for (const auto& entry : *toml["scan_data"].as_array()) {
                if (!entry.is_table()) {
                    Log::Warning("Malformed scan_data entry in {}", path);
                    return;
                }
                parseFile(mod, path, *entry.as_table(), false);
            }
        }
        if (toml.contains("scan_data_modify")) {
            if (!toml["scan_data_modify"].is_array()) {
                Log::Warning("Malformed scan_data_modify file {}", path);
                return;
            }
            for (const auto& entry : *toml["scan_data_modify"].as_array()) {
                if (!entry.is_table()) {
                    Log::Warning("Malformed scan_data_modify entry in {}", path);
                    return;
                }
                parseFile(mod, path, *entry.as_table(), true);
            }
        }
    }
}
