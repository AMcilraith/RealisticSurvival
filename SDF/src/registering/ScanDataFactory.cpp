#include "ScanDataFactory.hpp"

#include <algorithm>
#include <ranges>

#include "sdk/SoftObjectHelpers.hpp"
#include "util/Finders.hpp"
#include "util/Log.hpp"
#include "util/RegistryHelper.hpp"
#include "UtfN.hpp"

using namespace RC;
using namespace Unreal;

std::vector<UUWEScanData*> ScanDataFactory::registeredScanData;

ScanDataFactory::ScanDataFactory(std::string id, const bool modifyMode)
    : id(std::move(id)), modifyMode(modifyMode) {
}

void ScanDataFactory::setScanDuration(float value) {
    scanDuration = value;
}

void ScanDataFactory::setNumRequired(int32 value) {
    numRequired = value;
}

void ScanDataFactory::setIsFragment(bool value) {
    isFragment = value;
}

void ScanDataFactory::setEncyclopediaEntry(const std::string& databankEntryId) {
    encyclopediaEntryId = databankEntryId;
}

void ScanDataFactory::setEncyclopediaSoftPath(const std::string& softPath) {
    encyclopediaSoftPath = UtfN::StringToWString(softPath);
}

void ScanDataFactory::setUnlockStoryGoal(const std::string& storyGoalId) {
    unlockStoryGoalId = storyGoalId;
}

UUWEScanData* ScanDataFactory::registerScanData() {
    const auto base = Finders::searchFirstOf<UUWEScanData>("UWEScanData");
    if (base == nullptr)
        return nullptr;

    const auto objectName = std::format("DA_{}_ScanData", id);
    const auto entry = modifyMode
        ? Finders::searchScanData(id)
        : RegistryHelper::FindOrConstructPersistent(base, objectName, "ScanData");
    if (entry == nullptr)
        return nullptr;
    if (!modifyMode)
        entry->SetPublishedStatus(EUWEPublishedStatus::Published);

    if (!modifyMode) {
        // Copy unknown fields from a vanilla template when creating new scans.
        SoftObjectHelpers::CopyObjectProperty(entry, L"EncyclopediaEntry", base);
        SoftObjectHelpers::CopyObjectProperty(entry, L"UnlockStoryGoal", base);
        if (auto* dur = entry->GetScanDuration(); dur && base->GetScanDuration())
            *dur = *base->GetScanDuration();
        if (auto* num = entry->GetNumRequired(); num && base->GetNumRequired())
            *num = *base->GetNumRequired();
    }

    if (scanDuration.has_value())
        entry->SetScanDuration(*scanDuration);
    if (numRequired.has_value())
        entry->SetNumRequired(*numRequired);
    if (isFragment.has_value())
        entry->SetbIsFragment(*isFragment);

    if (encyclopediaSoftPath.has_value()) {
        SoftObjectHelpers::AssignSoftPath(entry, L"EncyclopediaEntry", *encyclopediaSoftPath);
    } else if (encyclopediaEntryId.has_value()) {
        if (auto* databank = Finders::searchDatabankEntry(*encyclopediaEntryId))
            SoftObjectHelpers::AssignObjectProperty(entry, L"EncyclopediaEntry", databank);
        else
            Log::Warning("ScanData {}: encyclopedia entry {} not found", id, *encyclopediaEntryId);
    }

    if (unlockStoryGoalId.has_value()) {
        if (auto* goal = Finders::searchStoryGoal(*unlockStoryGoalId)) {
            if (auto* prop = entry->GetPropertyByName(L"UnlockStoryGoal")) {
                if (auto* slot = prop->ContainerPtrToValuePtr<UObject*>(entry))
                    *slot = goal;
            } else {
                SoftObjectHelpers::AssignObjectProperty(entry, L"UnlockStoryGoal", goal);
            }
        } else {
            Log::Warning("ScanData {}: unlock story goal {} not found", id, *unlockStoryGoalId);
        }
    }

    RegistryHelper::AddToRegistry(entry, "UWEScanData");
    if (std::ranges::find(registeredScanData, entry) == registeredScanData.end())
        registeredScanData.push_back(entry);

    Log::Verbose("ScanData {}: {}", modifyMode ? "modified" : "registered", id);
    return entry;
}
