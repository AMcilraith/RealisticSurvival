//
// Helpers for FCraftingRecipeRequirement / FCraftingRecipeOutput arrays
// without relying on C++ TSoftObjectPtr sizes or FScriptArrayHelper.
//

#pragma once

#include "SoftObjectHelpers.hpp"
#include "ScriptArrayHelpers.hpp"
#include "CoreUObject/UObject/UnrealType.hpp"
#include "FText.hpp"
#include "UObject.hpp"

#include <string>
#include <vector>

namespace RecipeStructHelpers {
using namespace RC;
using namespace Unreal;

inline bool AddRequirement(UObject* Recipe, UObject* ItemType, int32 NumItems)
{
    if (!Recipe || !ItemType)
        return false;

    auto* ArrProp = static_cast<FArrayProperty*>(Recipe->GetPropertyByName(L"Requirements"));
    if (!ArrProp)
        return false;

    auto* StructProp = static_cast<FStructProperty*>(ArrProp->GetInner());
    if (!StructProp)
        return false;
    auto* UStruct = StructProp->GetStruct().Get();
    if (!UStruct)
        return false;
    auto* SoftProp = UStruct->GetPropertyByName(L"ItemType");
    auto* NumProp = UStruct->GetPropertyByName(L"NumItems");
    if (!SoftProp || !NumProp)
        return false;

    void* ArrayPtr = ArrProp->ContainerPtrToValuePtr<void>(Recipe);
    const int32 Index = ScriptArrayHelpers::AddConstructed(ArrayPtr, ArrProp->GetInner());
    if (Index == INDEX_NONE)
        return false;

    void* Elem = ScriptArrayHelpers::GetRawPtr(ArrayPtr, ArrProp->GetInner(), Index);
    SoftObjectHelpers::AssignFromObject(SoftProp, SoftProp->ContainerPtrToValuePtr<void>(Elem), ItemType);
    *NumProp->ContainerPtrToValuePtr<int32>(Elem) = NumItems;
    return true;
}

inline bool AddOutput(UObject* Recipe, UObject* ItemType, int32 NumItems)
{
    if (!Recipe || !ItemType)
        return false;

    auto* ArrProp = static_cast<FArrayProperty*>(Recipe->GetPropertyByName(L"Output"));
    if (!ArrProp)
        return false;

    auto* StructProp = static_cast<FStructProperty*>(ArrProp->GetInner());
    if (!StructProp)
        return false;
    auto* UStruct = StructProp->GetStruct().Get();
    if (!UStruct)
        return false;
    auto* SoftProp = UStruct->GetPropertyByName(L"ItemType");
    auto* NumProp = UStruct->GetPropertyByName(L"NumItems");
    if (!SoftProp || !NumProp)
        return false;

    void* ArrayPtr = ArrProp->ContainerPtrToValuePtr<void>(Recipe);
    const int32 Index = ScriptArrayHelpers::AddConstructed(ArrayPtr, ArrProp->GetInner());
    if (Index == INDEX_NONE)
        return false;

    void* Elem = ScriptArrayHelpers::GetRawPtr(ArrayPtr, ArrProp->GetInner(), Index);
    SoftObjectHelpers::AssignFromObject(SoftProp, SoftProp->ContainerPtrToValuePtr<void>(Elem), ItemType);
    *NumProp->ContainerPtrToValuePtr<int32>(Elem) = NumItems;
    return true;
}

inline void ClearArray(UObject* Obj, const wchar_t* PropName)
{
    auto* ArrProp = static_cast<FArrayProperty*>(Obj->GetPropertyByName(PropName));
    if (!ArrProp)
        return;
    ScriptArrayHelpers::Empty(ArrProp->ContainerPtrToValuePtr<void>(Obj), ArrProp->GetInner());
}

inline UObject* GetFirstOutputItem(UObject* Recipe)
{
    if (!Recipe)
        return nullptr;
    auto* ArrProp = static_cast<FArrayProperty*>(Recipe->GetPropertyByName(L"Output"));
    if (!ArrProp)
        return nullptr;
    auto* StructProp = static_cast<FStructProperty*>(ArrProp->GetInner());
    if (!StructProp)
        return nullptr;
    auto* UStruct = StructProp->GetStruct().Get();
    if (!UStruct)
        return nullptr;
    auto* SoftProp = UStruct->GetPropertyByName(L"ItemType");
    if (!SoftProp)
        return nullptr;
    void* ArrayPtr = ArrProp->ContainerPtrToValuePtr<void>(Recipe);
    if (ScriptArrayHelpers::Num(ArrayPtr) < 1)
        return nullptr;
    void* Elem = ScriptArrayHelpers::GetRawPtr(ArrayPtr, ArrProp->GetInner(), 0);
    if (!Elem)
        return nullptr;
    return SoftObjectHelpers::LoadSynchronous(SoftProp->ContainerPtrToValuePtr<void>(Elem));
}

/** Write unlock rules via reflection — never memcpy stub FUWERecipeUnlock* into game arrays. */
inline bool AssignObjectLikeProperty(FProperty* Prop, void* Dest, UObject* Object)
{
    if (!Prop || !Dest)
        return false;
    if (Prop->IsA<FSoftObjectProperty>() || Prop->IsA<FSoftClassProperty>())
        return SoftObjectHelpers::AssignFromObject(Prop, Dest, Object);
    if (Prop->IsA<FObjectPropertyBase>())
    {
        *reinterpret_cast<UObject**>(Dest) = Object;
        return true;
    }
    return SoftObjectHelpers::AssignFromObject(Prop, Dest, Object);
}

struct UnlockRuleEntryDesc
{
    uint8 EventType = 0;
    uint8 RequirementScope = 1;
    int32 RequiredCount = 1;
    UObject* EventAsset = nullptr;
};

inline bool ClearUnlockingRequirements(UObject* Recipe)
{
    ClearArray(Recipe, L"UpdatedUnlockingRequirements");
    return true;
}

inline bool AddUnlockingRuleSet(
    UObject* Recipe,
    const std::wstring& RuleName,
    const std::vector<UnlockRuleEntryDesc>& Entries)
{
    if (!Recipe)
        return false;

    auto* RulesArrProp = static_cast<FArrayProperty*>(Recipe->GetPropertyByName(L"UpdatedUnlockingRequirements"));
    if (!RulesArrProp)
        return false;

    auto* RuleStructProp = static_cast<FStructProperty*>(RulesArrProp->GetInner());
    if (!RuleStructProp)
        return false;
    auto* RuleStruct = RuleStructProp->GetStruct().Get();
    if (!RuleStruct)
        return false;

    void* RulesArray = RulesArrProp->ContainerPtrToValuePtr<void>(Recipe);
    const int32 RuleIndex = ScriptArrayHelpers::AddConstructed(RulesArray, RulesArrProp->GetInner());
    if (RuleIndex == INDEX_NONE)
        return false;

    void* RuleElem = ScriptArrayHelpers::GetRawPtr(RulesArray, RulesArrProp->GetInner(), RuleIndex);

    if (auto* NameProp = RuleStruct->GetPropertyByName(L"RuleName"))
    {
        const FText Text(RuleName.c_str());
        NameProp->CopyCompleteValue(NameProp->ContainerPtrToValuePtr<void>(RuleElem), &Text);
    }

    auto* EntriesProp = static_cast<FArrayProperty*>(RuleStruct->GetPropertyByName(L"Entries"));
    if (!EntriesProp)
        return false;
    auto* EntryStructProp = static_cast<FStructProperty*>(EntriesProp->GetInner());
    if (!EntryStructProp)
        return false;
    auto* EntryStruct = EntryStructProp->GetStruct().Get();
    if (!EntryStruct)
        return false;

    void* EntriesArray = EntriesProp->ContainerPtrToValuePtr<void>(RuleElem);
    for (const auto& Desc : Entries)
    {
        const int32 EntryIndex = ScriptArrayHelpers::AddConstructed(EntriesArray, EntriesProp->GetInner());
        if (EntryIndex == INDEX_NONE)
            continue;
        void* EntryElem = ScriptArrayHelpers::GetRawPtr(EntriesArray, EntriesProp->GetInner(), EntryIndex);

        if (auto* EventTypeProp = EntryStruct->GetPropertyByName(L"EventType"))
            *EventTypeProp->ContainerPtrToValuePtr<uint8>(EntryElem) = Desc.EventType;
        if (auto* ScopeProp = EntryStruct->GetPropertyByName(L"RequirementScope"))
            *ScopeProp->ContainerPtrToValuePtr<uint8>(EntryElem) = Desc.RequirementScope;
        if (auto* CountProp = EntryStruct->GetPropertyByName(L"RequiredCount"))
            *CountProp->ContainerPtrToValuePtr<int32>(EntryElem) = Desc.RequiredCount;
        if (Desc.EventAsset)
        {
            if (auto* AssetProp = EntryStruct->GetPropertyByName(L"EventAsset"))
                AssignObjectLikeProperty(AssetProp, AssetProp->ContainerPtrToValuePtr<void>(EntryElem), Desc.EventAsset);
        }
    }
    return true;
}
} // namespace RecipeStructHelpers
