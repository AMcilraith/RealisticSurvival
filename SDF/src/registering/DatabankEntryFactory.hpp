//
// Created by Limo on 13/06/2026.
//

#pragma once

#include "sdk/Types.hpp"

#include <optional>
#include <string>
#include <vector>

class DatabankEntryFactory {
    static std::vector<UUWEDatabankEntry*> registeredDatabankEntries;

    std::string id;
    std::optional<std::string> title;
    std::optional<std::string> text;

    std::vector<std::string> categories;
    UTexture2D* icon = nullptr;

    UUWEStoryGoalRule* unlockCondition = nullptr;
    UUWEStoryGoal* hideCondition = nullptr;

    std::optional<std::wstring> audioSoftPath;
    UObject* audioObject = nullptr;
    UUWEDialogueStoryEvent* triggeredDialogue = nullptr;

    bool modifyMode = false;
    bool iconModified = false;
    bool categoriesModified = false;
    bool unlockConditionModified = false;
    bool hideConditionModified = false;
    bool audioModified = false;
    bool dialogueModified = false;

    friend class Hooks;

public:
    explicit DatabankEntryFactory(const std::string &id, bool modifyMode);

    void setTitle(const std::string &newTitle);
    void setText(const std::string &newText);
    void addCategory(const std::string &category);

    bool setIcon(const UTexture2D *newIcon);
    void setIcon(const TSoftObjectPtr<UTexture2D> &newIcon);

    bool setUnlockCondition(const std::string &ruleId);
    bool setUnlockCondition(UUWEStoryGoalRule* goalRule);

    bool setHideCondition(const std::string &goalId);
    bool setHideCondition(UUWEStoryGoal* goal);

    /** Soft path to a cooked USoundBase / USoundWave (preferred for saves). */
    bool setAudioSoftPath(const std::string& softPath);
    bool setAudioObject(UObject* sound);
    bool setTriggeredDialogue(UUWEDialogueStoryEvent* dialogue);
    bool setTriggeredDialoguePath(const std::string& softPath);

    UUWEDatabankEntry* registerDatabankEntry();
};
