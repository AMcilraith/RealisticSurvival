//
// Created by Limo on 13/06/2026.
//

#include "DatabankEntryFactory.hpp"

#include <algorithm>
#include <ranges>

#include "sdk/SoftObjectHelpers.hpp"
#include "util/RegistryHelper.hpp"
#include "util/Finders.hpp"
#include "util/Log.hpp"

#include "Containers/Array.hpp"
#include "api/cpp/SDF.hpp"
#include "UtfN.hpp"

using namespace RC;
using namespace Unreal;

std::vector<UUWEDatabankEntry*> DatabankEntryFactory::registeredDatabankEntries;

DatabankEntryFactory::DatabankEntryFactory(const std::string &id, const bool modifyMode)
    : id(id), modifyMode(modifyMode) {
}

void DatabankEntryFactory::setTitle(const std::string &newTitle) {
    title = newTitle;
}

void DatabankEntryFactory::setText(const std::string &newText) {
    text = newText;
}

void DatabankEntryFactory::addCategory(const std::string &category) {
    categoriesModified = true;
    categories.push_back(category);
}

bool DatabankEntryFactory::setIcon(const UTexture2D *newIcon) {
    if (newIcon == nullptr)
        return false;
    iconModified = true;
    icon = const_cast<UTexture2D*>(newIcon);
    return true;
}

void DatabankEntryFactory::setIcon(const TSoftObjectPtr<UTexture2D> &newIcon) {
    iconModified = true;
    icon = SoftObjectHelpers::GetLoadedOnly(newIcon);
}

bool DatabankEntryFactory::setUnlockCondition(const std::string &ruleId) {
    return setUnlockCondition(Finders::searchStoryGoalRule(ruleId));
}

bool DatabankEntryFactory::setUnlockCondition(UUWEStoryGoalRule *goalRule) {
    if (goalRule == nullptr)
        return false;
    unlockCondition = goalRule;
    unlockConditionModified = true;
    return true;
}

bool DatabankEntryFactory::setHideCondition(const std::string &goalId) {
    return setHideCondition(Finders::searchStoryGoal(goalId));
}

bool DatabankEntryFactory::setHideCondition(UUWEStoryGoal *goal) {
    if (goal == nullptr)
        return false;
    hideCondition = goal;
    hideConditionModified = true;
    return true;
}

bool DatabankEntryFactory::setAudioSoftPath(const std::string& softPath) {
    if (softPath.empty())
        return false;
    audioSoftPath = UtfN::StringToWString(softPath);
    audioModified = true;
    if (auto* loaded = SoftObjectHelpers::LoadBySoftPath(*audioSoftPath))
        audioObject = loaded;
    return true;
}

bool DatabankEntryFactory::setAudioObject(UObject* sound) {
    if (sound == nullptr)
        return false;
    audioObject = sound;
    audioModified = true;
    return true;
}

bool DatabankEntryFactory::setTriggeredDialogue(UUWEDialogueStoryEvent* dialogue) {
    if (dialogue == nullptr)
        return false;
    triggeredDialogue = dialogue;
    dialogueModified = true;
    return true;
}

bool DatabankEntryFactory::setTriggeredDialoguePath(const std::string& softPath) {
    if (softPath.empty())
        return false;
    auto* loaded = SoftObjectHelpers::LoadBySoftPath(UtfN::StringToWString(softPath));
    if (!loaded)
        return false;
    return setTriggeredDialogue(reinterpret_cast<UUWEDialogueStoryEvent*>(loaded));
}

namespace {

bool AssignAudioToLiveProperty(UUWEDatabankEntry* entry, UObject* audio, const std::optional<std::wstring>& softPath) {
    static constexpr const wchar_t* kAudioProps[] = {
        L"EntryAudio",
        L"Audio",
        L"VoiceOver",
        L"Narration",
        L"NarrationAudio",
        L"Sound",
        L"SoundWave",
        L"PDAAudio",
        L"LogAudio",
    };

    for (const wchar_t* name : kAudioProps) {
        if (!entry->GetPropertyByName(name))
            continue;
        if (audio && SoftObjectHelpers::AssignObjectProperty(entry, name, audio)) {
            Log::Verbose("Databank audio assigned via property {}", UtfN::WStringToString(std::wstring(name)));
            return true;
        }
        if (softPath.has_value() && SoftObjectHelpers::AssignSoftPath(entry, name, *softPath)) {
            Log::Verbose("Databank audio soft-path assigned via property {}", UtfN::WStringToString(std::wstring(name)));
            return true;
        }
    }
    return false;
}

} // namespace

UUWEDatabankEntry *DatabankEntryFactory::registerDatabankEntry() {
    const auto base = Finders::searchFirstOf<UUWEDatabankEntry>("UWEDatabankEntry");
    if (base == nullptr)
        return nullptr;

    const auto entry = modifyMode
        ? Finders::searchDatabankEntry(id)
        : RegistryHelper::FindOrConstructPersistent(base, std::format("DA_{}_DatabankEntry", id), "Databank");
    if (entry == nullptr)
        return nullptr;
    if (!modifyMode)
        entry->SetPublishedStatus(EUWEPublishedStatus::Published);

    if (iconModified && icon != nullptr)
        entry->SetEntryImage(icon);
    if (!modifyMode || title.has_value())
        entry->SetEntryTitle(FText(UtfN::StringToWString(title.value_or("Empty")).c_str()));
    if (!modifyMode || text.has_value())
        entry->SetEntryText(FText(UtfN::StringToWString(text.value_or("Empty")).c_str()));

    if (categoriesModified) {
        const auto categoryList = entry->GetCategories();
        if (categoryList->Num() > 0)
            categoryList->Empty();

        categoryList->ResizeTo(static_cast<int32_t>(categories.size()));
        for (const auto &category : categories)
            categoryList->Add(Unreal::FText(UtfN::StringToWString(category).c_str()));
    }

    if (unlockConditionModified)
        entry->SetUnlockingRequirements(unlockCondition);
    if (hideConditionModified)
        entry->SetHideOnStoryGoal(hideCondition);

    if (audioModified) {
        if (!AssignAudioToLiveProperty(entry, audioObject, audioSoftPath))
            Log::Warning(
                "Databank entry {}: no known audio soft property accepted the path "
                "(probed EntryAudio/Audio/VoiceOver/...). Dump UUWEDatabankEntry props in-game if needed.",
                id);
    }

    if (dialogueModified && triggeredDialogue != nullptr) {
        entry->SetTriggeredDialogue(triggeredDialogue);
        SoftObjectHelpers::AssignObjectProperty(entry, L"TriggeredDialogue", triggeredDialogue);
    }

    RegistryHelper::AddToRegistry(entry, "UWEDatabankEntry");
    if (std::ranges::find(registeredDatabankEntries, entry) == registeredDatabankEntries.end())
        registeredDatabankEntries.push_back(entry);

    Log::Verbose("Databank entry {}: {}", modifyMode ? "modified" : "registered", id);
    SDF_Impl::TriggerCreateAsset(SDF::Category, id, entry);
    return entry;
}
