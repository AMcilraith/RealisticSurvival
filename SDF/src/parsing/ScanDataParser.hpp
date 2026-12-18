#pragma once

#include "sdk/Types.hpp"
#include "toml++/toml.hpp"

#include <map>
#include <string>

class ScanDataParser {
    static std::map<std::string, UUWEScanData*> scanDataEntries;

    static void parseFile(const std::string& mod, const std::string& file, const toml::table& table, bool modifyMode);

public:
    static void ParseScanData();
};
