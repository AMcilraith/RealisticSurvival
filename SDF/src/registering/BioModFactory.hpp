//
// Created by limo on 26.06.26.
//

#pragma once

#include <optional>
#include <string>
#include <vector>

#include "sdk/Types.hpp"

class BioModFactory {
    static std::vector<UUWEBioAbilityData*> registeredBioMods;

    bool modifyMode = false;

    std::string id;
    std::optional<std::string> name, description;

    std::optional<EUWEBioAbilityType> type;
    std::optional<UTexture2D*> icon;

public:
    explicit BioModFactory(std::string bioModId, bool isModify);

    void setName(const std::string& bioModName);
    void setDescription(const std::string& bioModDescription);
    void setType(EUWEBioAbilityType bioModType);

    bool setIcon(UTexture2D *bioModIcon);
    void setIcon(const TSoftObjectPtr<UTexture2D> &bioModIcon);

    [[nodiscard]] UUWEBioAbilityData* registerBioMod();
};
