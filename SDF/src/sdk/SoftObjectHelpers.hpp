//
// Safe soft-pointer helpers for UE5 (SN2).
// UE4SS's C++ TSoftObjectPtr / FSoftObjectPath still mirror the UE4 layout
// (AssetPathName:FName). Game memory uses FTopLevelAssetPath. Never assign
// C++ TSoftObjectPtr into UObject property memory — use these helpers instead.
//
// Also avoid UE4SS UKismetSystemLibrary::Conv_* returns: UE_RETURN_PROPERTY
// bit_casts into the C++ (too-small) TSoftObjectPtr.
//

#pragma once

#include "UObjectGlobals.hpp"
#include "CoreUObject/UObject/UnrealType.hpp"
#include "CoreUObject/UObject/Class.hpp"
#include "SoftObjectPtr.hpp"
#include "UnrealFlags.hpp"
#include "UObject.hpp"
#include "ScriptArrayHelpers.hpp"

#include <malloc.h>
#include <string>

namespace SoftObjectHelpers {
using namespace RC;
using namespace Unreal;

namespace detail {
inline UObject* KismetSelf()
{
    return UObjectGlobals::StaticFindObject(nullptr, nullptr, STR("/Script/Engine.Default__KismetSystemLibrary"));
}

inline void DestroyParms(UFunction* Function, void* ParamData)
{
    if (!Function || !ParamData)
        return;
    for (FProperty* Prop : Function->ForEachProperty())
    {
        if (!Prop->HasAnyPropertyFlags(CPF_Parm))
            continue;
        // Destroy owned parm values (including return) so FString insides of soft paths free.
        if (Prop->HasAnyPropertyFlags(CPF_OutParm) && !Prop->HasAnyPropertyFlags(CPF_ReturnParm))
            continue;
        Prop->DestroyValue_InContainer(ParamData);
    }
}

/** Copy CompleteValue from a Kismet soft-ref return into Dest using DestProp's size. */
inline bool AssignFromKismetConv(FProperty* DestProp, void* Dest, UObject* Object, const wchar_t* FunctionPath, const wchar_t* InputPropName)
{
    if (!DestProp || !Dest)
        return false;

    auto* Function = UObjectGlobals::StaticFindObject<UFunction*>(nullptr, nullptr, FunctionPath);
    auto* Self = KismetSelf();
    if (!Function || !Self)
        return false;

    const auto ParamSize = Function->GetParmsSize();
    auto* ParamData = static_cast<uint8*>(_malloca(ParamSize));
    FMemory::Memzero(ParamData, ParamSize);

    auto* InputProp = Function->FindProperty(FName(InputPropName, FNAME_Find));
    auto* ReturnProp = Function->GetReturnProperty();
    if (!InputProp || !ReturnProp)
    {
        _freea(ParamData);
        return false;
    }

    *InputProp->ContainerPtrToValuePtr<UObject*>(ParamData) = Object;
    Self->ProcessEvent(Function, ParamData);
    DestProp->CopyCompleteValue(Dest, ReturnProp->ContainerPtrToValuePtr<void>(ParamData));

    DestroyParms(Function, ParamData);
    _freea(ParamData);
    return true;
}
} // namespace detail

/**
 * Dereference a C++ TSoftObjectPtr without calling Get()/LoadSynchronous().
 * Those may ResolveObject via UE4-layout FSoftObjectPath and crash on UE5.
 * Only returns the object if WeakPtr is already valid (already loaded).
 */
template <class T>
inline T* GetLoadedOnly(const TSoftObjectPtr<T>& Soft)
{
    // TSoftObjectPtr is a thin wrapper around FSoftObjectPtr SoftObjectPtr (only member).
    const auto* Inner = reinterpret_cast<const FSoftObjectPtr*>(&Soft);
    return reinterpret_cast<T*>(Inner->WeakPtr.Get());
}

inline UObject* GetLoadedOnly(const TSoftObjectPtr<>& Soft)
{
    return GetLoadedOnly<UObject>(Soft);
}

/** Assign a live UObject into a SoftObjectProperty (or SoftClassProperty) value slot. */
inline bool AssignFromObject(FProperty* SoftProperty, void* SoftValuePtr, UObject* Object)
{
    if (!SoftProperty || !SoftValuePtr)
        return false;

    if (SoftProperty->IsA<FSoftClassProperty>())
    {
        return detail::AssignFromKismetConv(
            SoftProperty,
            SoftValuePtr,
            Object,
            STR("/Script/Engine.KismetSystemLibrary:Conv_ClassToSoftClassReference"),
            STR("Class"));
    }

    return detail::AssignFromKismetConv(
        SoftProperty,
        SoftValuePtr,
        Object,
        STR("/Script/Engine.KismetSystemLibrary:Conv_ObjectToSoftObjectReference"),
        STR("Object"));
}

/** Copy one soft-ref value to another using the property's real ElementSize. */
inline bool CopyValue(FProperty* SoftProperty, void* Dest, const void* Src)
{
    if (!SoftProperty || !Dest || !Src)
        return false;
    SoftProperty->CopyCompleteValue(Dest, Src);
    return true;
}

/** Resolve a soft-ref in game memory to a loaded UObject (never via C++ TSoftObjectPtr methods). */
inline UObject* LoadSynchronous(const void* SoftValuePtr)
{
    if (!SoftValuePtr)
        return nullptr;

    auto* Function = UObjectGlobals::StaticFindObject<UFunction*>(
        nullptr, nullptr, STR("/Script/Engine.KismetSystemLibrary:Conv_SoftObjectReferenceToObject"));
    auto* Self = detail::KismetSelf();
    if (!Function || !Self)
        return nullptr;

    const auto ParamSize = Function->GetParmsSize();
    auto* ParamData = static_cast<uint8*>(_malloca(ParamSize));
    FMemory::Memzero(ParamData, ParamSize);

    auto* SoftIn = Function->FindProperty(FName(STR("SoftObject"), FNAME_Find));
    auto* ReturnProp = Function->GetReturnProperty();
    if (!SoftIn || !ReturnProp)
    {
        _freea(ParamData);
        return nullptr;
    }

    SoftIn->CopyCompleteValue(SoftIn->ContainerPtrToValuePtr<void>(ParamData), SoftValuePtr);
    Self->ProcessEvent(Function, ParamData);
    UObject* Result = *ReturnProp->ContainerPtrToValuePtr<UObject*>(ParamData);

    detail::DestroyParms(Function, ParamData);
    _freea(ParamData);
    return Result;
}

inline UObject* LoadSynchronous(FProperty* SoftProperty, void* SoftValuePtr)
{
    (void)SoftProperty;
    return LoadSynchronous(static_cast<const void*>(SoftValuePtr));
}

/**
 * Force-load a soft object reference (disc I/O). Prefer over LoadSynchronous when the
 * package may not be resident yet — Conv_SoftObjectReferenceToObject only returns Get().
 */
inline UObject* LoadAssetBlocking(const void* SoftValuePtr)
{
    if (!SoftValuePtr)
        return nullptr;

    auto* Function = UObjectGlobals::StaticFindObject<UFunction*>(
        nullptr, nullptr, STR("/Script/Engine.KismetSystemLibrary:LoadAsset_Blocking"));
    auto* Self = detail::KismetSelf();
    if (!Function || !Self)
        return nullptr;

    const auto ParamSize = Function->GetParmsSize();
    auto* ParamData = static_cast<uint8*>(_malloca(ParamSize));
    FMemory::Memzero(ParamData, ParamSize);

    // Parameter is named "Asset" in LoadAsset_Blocking(TSoftObjectPtr Asset).
    auto* SoftIn = Function->FindProperty(FName(STR("Asset"), FNAME_Find));
    auto* ReturnProp = Function->GetReturnProperty();
    if (!SoftIn || !ReturnProp)
    {
        _freea(ParamData);
        return nullptr;
    }

    SoftIn->CopyCompleteValue(SoftIn->ContainerPtrToValuePtr<void>(ParamData), SoftValuePtr);
    Self->ProcessEvent(Function, ParamData);
    UObject* Result = *ReturnProp->ContainerPtrToValuePtr<UObject*>(ParamData);

    detail::DestroyParms(Function, ParamData);
    _freea(ParamData);
    return Result;
}

/** Assign soft property on a UObject by name from a live object. */
inline bool AssignObjectProperty(UObject* Container, const wchar_t* PropertyName, UObject* Value)
{
    if (!Container)
        return false;
    auto* Prop = Container->GetPropertyByName(PropertyName);
    if (!Prop)
        return false;
    return AssignFromObject(Prop, Prop->ContainerPtrToValuePtr<void>(Container), Value);
}

/** Write a soft-object path string into a SoftObject property (no force-load). */
inline bool AssignSoftPath(UObject* Container, const wchar_t* PropertyName, const wchar_t* SoftPath)
{
    if (!Container || !PropertyName || !SoftPath || !SoftPath[0])
        return false;
    auto* Prop = Container->GetPropertyByName(PropertyName);
    if (!Prop)
        return false;
    try {
        Prop->ImportText_Direct(
            SoftPath, Prop->ContainerPtrToValuePtr<void>(Container), nullptr, PPF_None, nullptr);
        return true;
    } catch (...) {
        return false;
    }
}

inline bool AssignSoftPath(UObject* Container, const wchar_t* PropertyName, const std::wstring& SoftPath)
{
    return AssignSoftPath(Container, PropertyName, SoftPath.c_str());
}

/** Copy any reflected property by name between two UObjects (same name on both). */
inline bool CopyObjectProperty(UObject* DestContainer, const wchar_t* PropertyName, UObject* SrcContainer)
{
    if (!DestContainer || !SrcContainer)
        return false;
    auto* DestProp = DestContainer->GetPropertyByName(PropertyName);
    auto* SrcProp = SrcContainer->GetPropertyByName(PropertyName);
    if (!DestProp || !SrcProp)
        return false;
    return CopyValue(DestProp, DestProp->ContainerPtrToValuePtr<void>(DestContainer), SrcProp->ContainerPtrToValuePtr<void>(SrcContainer));
}

/** Export soft-ref path as string (safe vs AssetPathName on UE5). */
inline FString ToPathString(FProperty* SoftProperty, const void* SoftValuePtr)
{
    FString Out;
    if (!SoftProperty || !SoftValuePtr)
        return Out;
    SoftProperty->ExportTextItem_Direct(Out, SoftValuePtr, nullptr, nullptr, PPF_None, nullptr);
    return Out;
}

/**
 * Force-load a UObject from a soft path string without using UE4-layout FSoftObjectPath.
 * Uses SoftObjectProperty ImportText + Kismet Conv_SoftObjectReferenceToObject (UE5-safe).
 */
inline UObject* LoadBySoftPath(const wchar_t* SoftPath)
{
    if (!SoftPath || !SoftPath[0])
        return nullptr;

    // UE4SS StaticFindObject throws GetPackageNameFromLongName ("Name wasn't long")
    // for paths that contain '/' but no '.' (package-only forms).
    const std::wstring Path(SoftPath);
    const bool HasSlash = Path.find(L'/') != std::wstring::npos;
    const bool HasDot = Path.find(L'.') != std::wstring::npos;
    if (!HasSlash || HasDot) {
        try {
            if (auto* existing = UObjectGlobals::StaticFindObject(nullptr, nullptr, SoftPath))
                return existing;
        } catch (...) {
        }
    }

    FProperty* SoftProp = nullptr;
    if (auto* CatClass = UObjectGlobals::StaticFindObject<UClass*>(
            nullptr, nullptr, STR("/Script/UWECrafting.UWECraftingRecipeCategory")))
        SoftProp = CatClass->FindProperty(FName(STR("ParentCategory"), FNAME_Find));
    if (!SoftProp) {
        if (auto* RecipeClass = UObjectGlobals::StaticFindObject<UClass*>(
                nullptr, nullptr, STR("/Script/UWECrafting.UWECraftingRecipe")))
            SoftProp = RecipeClass->FindProperty(FName(STR("Category"), FNAME_Find));
    }
    if (!SoftProp)
        return nullptr;

    // Prefer a dotted soft path for ImportText (ObjectPath.AssetName).
    std::wstring ImportPath = Path;
    if (HasSlash && !HasDot) {
        const auto Slash = Path.find_last_of(L'/');
        if (Slash != std::wstring::npos && Slash + 1 < Path.size()) {
            const auto AssetName = Path.substr(Slash + 1);
            ImportPath = Path + L"." + AssetName;
        }
    }

    void* SoftValue = SoftProp->AllocateAndInitializeValue();
    if (!SoftValue)
        return nullptr;

    SoftProp->ImportText_Direct(ImportPath.c_str(), SoftValue, nullptr, PPF_None, nullptr);
    // LoadAsset_Blocking force-loads; Conv_SoftObjectReferenceToObject only returns Get().
    UObject* Result = nullptr;
    try {
        Result = LoadAssetBlocking(SoftValue);
        if (!Result)
            Result = LoadSynchronous(SoftValue);
    } catch (...) {
        Result = nullptr;
    }
    SoftProp->DestroyAndFreeValue(SoftValue);
    return Result;
}

inline UObject* LoadBySoftPath(const std::wstring& SoftPath)
{
    return LoadBySoftPath(SoftPath.c_str());
}

/**
 * Append a soft UObject reference into a TArray soft-ptr property without using C++ TSoftObjectPtr.
 * Skips if an existing element already soft-references the same object path.
 */
inline bool ArrayAddSoftObject(UObject* Container, const wchar_t* ArrayPropertyName, UObject* Value)
{
    if (!Container || !Value)
        return false;
    auto* ArrProp = static_cast<FArrayProperty*>(Container->GetPropertyByName(ArrayPropertyName));
    if (!ArrProp)
        return false;

    void* ArrayPtr = ArrProp->ContainerPtrToValuePtr<void>(Container);
    auto* Inner = ArrProp->GetInner();

    const auto WantedName = Value->GetName();
    const int32 Existing = ScriptArrayHelpers::Num(ArrayPtr);
    for (int32 i = 0; i < Existing; ++i) {
        const FString Path = ToPathString(Inner, ScriptArrayHelpers::GetRawPtr(ArrayPtr, Inner, i));
        const auto* Chars = Path.GetCharArray().GetData();
        if (!Chars)
            continue;
        if (StringType(Chars).find(WantedName) != StringType::npos)
            return true;
    }

    const int32 Index = ScriptArrayHelpers::AddConstructed(ArrayPtr, Inner);
    if (Index == INDEX_NONE)
        return false;
    return AssignFromObject(Inner, ScriptArrayHelpers::GetRawPtr(ArrayPtr, Inner, Index), Value);
}

/**
 * Append a class to a TArray<TSoftClassPtr> property from its path ("/Game/X/GE_Y.GE_Y_C").
 * Loads the class first so a mistyped path fails here instead of when the item is used.
 */
inline bool ArrayAddSoftClassPath(UObject* Container, const wchar_t* ArrayPropertyName, const std::wstring& ClassPath)
{
    if (!Container || ClassPath.empty())
        return false;
    auto* ArrProp = static_cast<FArrayProperty*>(Container->GetPropertyByName(ArrayPropertyName));
    if (!ArrProp || !ArrProp->GetInner()->IsA<FSoftClassProperty>())
        return false;
    auto* Class = LoadBySoftPath(ClassPath);
    if (!Class || !Class->IsA<UClass>())
        return false;
    return ArrayAddSoftObject(Container, ArrayPropertyName, Class);
}
} // namespace SoftObjectHelpers
