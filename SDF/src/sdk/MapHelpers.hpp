//
// Helpers for TMap properties (e.g. TunableData: TMap<FGameplayTag, float>).
//

#pragma once

#include "sdk/Fixed.hpp"
#include "CoreUObject/UObject/UnrealType.hpp"
#include "Containers/Map.hpp"
#include "UObject.hpp"

#include "util/Log.hpp"

#include <malloc.h>
#include <map>
#include <string>

namespace MapHelpers {
using namespace RC;
using namespace Unreal;

inline FGameplayTag MakeGameplayTag(const std::wstring& TagName)
{
    return FGameplayTag(TagName);
}

inline std::wstring NormalizeTunableTag(const std::string& Key)
{
    static constexpr const char* Prefix = "ItemType.TunableData.";
    if (Key.rfind(Prefix, 0) == 0)
        return std::wstring(Key.begin(), Key.end());
    std::string Full = std::string(Prefix) + Key;
    return std::wstring(Full.begin(), Full.end());
}

/** Empty a reflected TMap on a UObject. */
inline bool EmptyMap(UObject* Container, const wchar_t* MapPropertyName)
{
    if (!Container)
        return false;
    auto* MapProp = static_cast<FMapProperty*>(Container->GetPropertyByName(MapPropertyName));
    if (!MapProp)
        return false;

    // Prefer property ClearValue so pair destructors run — raw FScriptMap::Empty
    // can leave stale pairs if layout/hash state is off (UE5 / Wine), which makes
    // a later LoadMapPost apply append duplicate TunableData entries.
    void* Data = MapProp->ContainerPtrToValuePtr<void>(Container);
    MapProp->DestroyValue(Data);
    MapProp->InitializeValue(Data);
    return true;
}

/** Deep-copy a map (or any) property by name from Src onto Dest. */
inline bool CopyMapProperty(UObject* Dest, UObject* Src, const wchar_t* MapPropertyName)
{
    if (!Dest || !Src)
        return false;
    auto* DestProp = Dest->GetPropertyByName(MapPropertyName);
    auto* SrcProp = Src->GetPropertyByName(MapPropertyName);
    if (!DestProp || !SrcProp)
        return false;
    DestProp->CopyCompleteValue(DestProp->ContainerPtrToValuePtr<void>(Dest), SrcProp->ContainerPtrToValuePtr<void>(Src));
    return true;
}

/**
 * Set (or add) an entry in TMap<FGameplayTag, float>.
 * @return true if the value was written.
 */
inline bool SetGameplayTagFloat(UObject* Container, const wchar_t* MapPropertyName, const FGameplayTag& Key, float Value)
{
    if (!Container)
        return false;
    auto* MapProp = static_cast<FMapProperty*>(Container->GetPropertyByName(MapPropertyName));
    if (!MapProp)
        return false;

    auto* KeyProp = MapProp->GetKeyProp();
    auto* ValueProp = MapProp->GetValueProp();
    auto* Map = MapProp->ContainerPtrToValuePtr<FScriptMap>(Container);
    const auto& Layout = MapProp->GetMapLayout();

    // Never pass our stub FGameplayTag* as a game key — use a property-sized scratch buffer.
    const int32 KeySize = KeyProp->GetElementSize();
    if (KeySize < static_cast<int32>(sizeof(FName)))
        return false;

    auto* KeyScratch = static_cast<uint8*>(_malloca(static_cast<size_t>(KeySize)));
    FMemory::Memzero(KeyScratch, KeySize);
    KeyProp->InitializeValue(KeyScratch);
    *reinterpret_cast<FName*>(KeyScratch) = Key.TagName;

    auto GetKeyHash = [KeyProp](const void* Src) -> uint32 { return KeyProp->GetValueTypeHash(Src); };
    auto KeysEqual = [KeyProp](const void* A, const void* B) -> bool { return KeyProp->Identical(A, B); };

    const int32 Existing = Map->FindPairIndex(KeyScratch, Layout, GetKeyHash, KeysEqual);
    if (Existing != INDEX_NONE)
    {
        void* Pair = Map->GetData(Existing, Layout);
        ValueProp->CopyCompleteValue(static_cast<uint8*>(Pair) + Layout.ValueOffset, &Value);
        KeyProp->DestroyValue(KeyScratch);
        _freea(KeyScratch);
        return true;
    }

    const int32 Added = Map->AddUninitialized(Layout);
    void* Pair = Map->GetData(Added, Layout);
    FMemory::Memzero(Pair, Layout.SetLayout.Size);
    KeyProp->InitializeValue(Pair);
    ValueProp->InitializeValue(static_cast<uint8*>(Pair) + Layout.ValueOffset);
    KeyProp->CopyCompleteValue(Pair, KeyScratch);
    ValueProp->CopyCompleteValue(static_cast<uint8*>(Pair) + Layout.ValueOffset, &Value);
    Map->Rehash(Layout, GetKeyHash);
    KeyProp->DestroyValue(KeyScratch);
    _freea(KeyScratch);
    return true;
}

/** Apply TOML-style short or full tunable keys onto TunableData. */
inline int ApplyTunableData(UObject* ItemType, const std::map<std::string, float>& Entries, bool ReplaceAll)
{
    if (!ItemType || Entries.empty())
        return 0;

    if (ReplaceAll)
        EmptyMap(ItemType, L"TunableData");

    int Applied = 0;
    for (const auto& [Key, Value] : Entries)
    {
        const auto Tag = MakeGameplayTag(NormalizeTunableTag(Key));
        if (SetGameplayTagFloat(ItemType, L"TunableData", Tag, Value))
            ++Applied;
        else
            Log::Warning("Failed to set TunableData entry {}", Key);
    }
    return Applied;
}

/** Append a tag into a FGameplayTagContainer property (GameplayTags). */
inline bool AddGameplayTagToContainer(UObject* Container, const wchar_t* PropertyName, const FGameplayTag& Tag)
{
    if (!Container)
        return false;
    auto* Prop = Container->GetPropertyByName(PropertyName);
    if (!Prop)
        return false;

    auto* TagContainer = Prop->ContainerPtrToValuePtr<FGameplayTagContainer>(Container);
    // Avoid duplicates
    for (int32 i = 0; i < TagContainer->GameplayTags.Num(); ++i)
    {
        if (TagContainer->GameplayTags[i].TagName == Tag.TagName)
            return true;
    }
    TagContainer->GameplayTags.Add(Tag);
    return true;
}

inline bool EmptyGameplayTagContainer(UObject* Container, const wchar_t* PropertyName)
{
    if (!Container)
        return false;
    auto* Prop = Container->GetPropertyByName(PropertyName);
    if (!Prop)
        return false;
    auto* TagContainer = Prop->ContainerPtrToValuePtr<FGameplayTagContainer>(Container);
    TagContainer->GameplayTags.Empty();
    TagContainer->ParentTags.Empty();
    return true;
}
} // namespace MapHelpers
