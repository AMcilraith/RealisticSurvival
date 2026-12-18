#pragma once

#include "sdk/Types.hpp"

#include <optional>
#include <string>
#include <vector>

class ScanDataFactory {
    std::string id;
    std::optional<float> scanDuration;
    std::optional<int32> numRequired;
    std::optional<bool> isFragment;
    std::optional<std::string> encyclopediaEntryId;
    std::optional<std::string> unlockStoryGoalId;
    std::optional<std::wstring> encyclopediaSoftPath;

    bool modifyMode = false;

public:
    // Exposed so Hooks can append custom scans into GetAllScanData on every peer.
    static std::vector<UUWEScanData*> registeredScanData;

    explicit ScanDataFactory(std::string id, bool modifyMode);

    void setScanDuration(float value);
    void setNumRequired(int32 value);
    void setIsFragment(bool value);
    void setEncyclopediaEntry(const std::string& databankEntryId);
    void setEncyclopediaSoftPath(const std::string& softPath);
    void setUnlockStoryGoal(const std::string& storyGoalId);

    UUWEScanData* registerScanData();
};
