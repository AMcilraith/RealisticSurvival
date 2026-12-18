//
// Created by limo on 26.06.26.
//

#include "BioModFactory.hpp"

#include <algorithm>
#include <ranges>

#include "FText.hpp"
#include "sdk/SoftObjectHelpers.hpp"
#include "util/Finders.hpp"
#include "util/Log.hpp"
#include "util/RegistryHelper.hpp"
#include "UtfN.hpp"

using namespace RC;
using namespace Unreal;

std::vector<UUWEBioAbilityData*> BioModFactory::registeredBioMods;

BioModFactory::BioModFactory(std::string bioModId, const bool isModify)
    : modifyMode(isModify), id(std::move(bioModId)) {
    if (!isModify)
        setIcon(Finders::searchTexture("T_DefaultImage"));
}

void BioModFactory::setName(const std::string &bioModName) {
    name = bioModName;
}

void BioModFactory::setDescription(const std::string &bioModDescription) {
    description = bioModDescription;
}

void BioModFactory::setType(EUWEBioAbilityType bioModType) {
    type = bioModType;
}

bool BioModFactory::setIcon(UTexture2D *bioModIcon) {
    if (bioModIcon == nullptr)
        return false;
    icon = bioModIcon;
    return true;
}

void BioModFactory::setIcon(const TSoftObjectPtr<UTexture2D> &bioModIcon) {
    icon = SoftObjectHelpers::GetLoadedOnly(bioModIcon);
}

UUWEBioAbilityData* BioModFactory::registerBioMod() {
    const auto base = Finders::searchFirstOf<UUWEBioAbilityData>("UWEBioAbilityData");
    if (base == nullptr)
        return nullptr;

    const auto bioMod = modifyMode
        ? Finders::searchBioAbilityData(id)
        : RegistryHelper::FindOrConstructPersistent(base, "DA_" + id + "_BioAbilityData", "BioMods");
    if (bioMod == nullptr)
        return nullptr;

    if (!modifyMode) {
        bioMod->SetPublishedStatus(EUWEPublishedStatus::Published);
        bioMod->SetAbilityTag(FGameplayTag(UtfN::StringToWString(std::format("Biomods.BioAbility.{}", id))));
    }

    if (!modifyMode || name.has_value())
        bioMod->SetName_0(FText(UtfN::StringToWString(name.value_or("Invalid")).c_str()));
    if (!modifyMode || description.has_value())
        bioMod->SetDescription(FText(UtfN::StringToWString(description.value_or("Invalid")).c_str()));

    if (!modifyMode || type.has_value())
        bioMod->SetBioAbilityType(type.value_or(EUWEBioAbilityType::Passive));
    if (icon.has_value() && *icon != nullptr)
        bioMod->SetIcon(*icon);

    RegistryHelper::AddToRegistry(bioMod, "UWEBioAbilityData");
    if (std::ranges::find(registeredBioMods, bioMod) == registeredBioMods.end())
        registeredBioMods.push_back(bioMod);

    Log::Verbose("BioMod {}: {}", modifyMode ? "modified" : "registered", id);
    return bioMod;
}
