//
// Heap FScriptArray helpers that avoid FScriptArrayHelper.
// FScriptArrayHelper's WithScriptArray template instantiates the MemoryImage
// allocator path, which dllimports FMemoryImageAllocatorBase::ResizeAllocation
// that UE4SS does not export to mod DLLs.
//

#pragma once

#include "CoreUObject/UObject/UnrealType.hpp"
#include "Containers/ScriptArray.hpp"
#include "UObject.hpp"

namespace ScriptArrayHelpers {
using namespace RC;
using namespace Unreal;

inline FScriptArray* AsArray(void* ArrayPtr)
{
    return reinterpret_cast<FScriptArray*>(ArrayPtr);
}

inline const FScriptArray* AsArray(const void* ArrayPtr)
{
    return reinterpret_cast<const FScriptArray*>(ArrayPtr);
}

inline int32 Num(const void* ArrayPtr)
{
    return AsArray(ArrayPtr)->Num();
}

inline uint8* GetRawPtr(void* ArrayPtr, FProperty* Inner, int32 Index)
{
    auto* Arr = AsArray(ArrayPtr);
    if (!Arr || Index < 0 || Index >= Arr->Num())
        return nullptr;
    return static_cast<uint8*>(Arr->GetData()) + static_cast<size_t>(Index) * Inner->GetElementSize();
}

/** Append one default-constructed element; returns its index, or INDEX_NONE on failure. */
inline int32 AddConstructed(void* ArrayPtr, FProperty* Inner)
{
    if (!ArrayPtr || !Inner)
        return INDEX_NONE;

    auto* Arr = AsArray(ArrayPtr);
    const int32 ElementSize = Inner->GetElementSize();
    const uint32 Alignment = Inner->GetMinAlignment();
    const int32 Index = Arr->Add(1, ElementSize, Alignment);
    Inner->InitializeValue(static_cast<uint8*>(Arr->GetData()) + static_cast<size_t>(Index) * ElementSize);
    return Index;
}

inline void Empty(void* ArrayPtr, FProperty* Inner)
{
    if (!ArrayPtr || !Inner)
        return;

    auto* Arr = AsArray(ArrayPtr);
    const int32 OldNum = Arr->Num();
    const int32 ElementSize = Inner->GetElementSize();
    const uint32 Alignment = Inner->GetMinAlignment();
    for (int32 i = 0; i < OldNum; ++i)
        Inner->DestroyValue(static_cast<uint8*>(Arr->GetData()) + static_cast<size_t>(i) * ElementSize);
    Arr->Empty(0, ElementSize, Alignment);
}

inline void RemoveAt(void* ArrayPtr, FProperty* Inner, int32 Index, int32 Count = 1)
{
    if (!ArrayPtr || !Inner || Count <= 0)
        return;

    auto* Script = AsArray(ArrayPtr);
    if (Index < 0 || Index + Count > Script->Num())
        return;

    const int32 ElementSize = Inner->GetElementSize();
    const uint32 Alignment = Inner->GetMinAlignment();
    for (int32 i = 0; i < Count; ++i)
        Inner->DestroyValue(static_cast<uint8*>(Script->GetData()) + static_cast<size_t>(Index + i) * ElementSize);
    Script->Remove(Index, Count, ElementSize, Alignment);
}
} // namespace ScriptArrayHelpers
