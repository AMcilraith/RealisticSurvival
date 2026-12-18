//
// Created by limo on 7/8/26.
//

#pragma once

#include "SoftObjectHelpers.hpp"
#include "FProperty.hpp"
#include "UObject.hpp"

#define ClassBase(Package, Name) \
public: \
    static UClass* StaticClass() { \
        const auto found = UObjectGlobals::StaticFindObject(nullptr, nullptr, L"/Script/"#Package"."#Name); \
        return reinterpret_cast<UClass*>(found); \
    } \
    static U##Name* DefaultObject() { \
        const auto found = UObjectGlobals::StaticFindObject(nullptr, nullptr, L"/Script/"#Package".Default__"#Name); \
        return reinterpret_cast<U##Name*>(found); \
    } \
    static UFunction* StaticFunction(const std::wstring &name) { \
        const auto found = UObjectGlobals::StaticFindObject(nullptr, nullptr, L"/Script/"#Package"."#Name":" + name); \
        return reinterpret_cast<UFunction*>(found); \
    } \
    \
    bool Is##Name() { \
        /* TODO: Type and Null Check */ \
        return false; \
    }

#define ClassProperty(Name, T) \
    T* Get##Name() { \
        auto* Prop = GetPropertyByName(STR(#Name)); \
        return Prop ? Prop->ContainerPtrToValuePtr<T>(this) : nullptr; \
    } \
    \
    void Set##Name(T value) { \
        if (auto* Slot = Get##Name()) \
            *Slot = value; \
    }

/** Soft object/class properties: never assign via C++ TSoftObjectPtr (UE4 layout ≠ UE5 game memory). */
#define ClassSoftProperty(Name, T) \
    FProperty* Get##Name##Property() { \
        return GetPropertyByName(STR(#Name)); \
    } \
    void* Get##Name##Raw() { \
        return Get##Name##Property()->ContainerPtrToValuePtr<void>(this); \
    } \
    T* Get##Name##Loaded() { \
        return reinterpret_cast<T*>(SoftObjectHelpers::LoadSynchronous(Get##Name##Raw())); \
    } \
    void Set##Name(T* value) { \
        SoftObjectHelpers::AssignFromObject(Get##Name##Property(), Get##Name##Raw(), reinterpret_cast<UObject*>(value)); \
    } \
    void Copy##Name##From(UObject* sourceObject) { \
        SoftObjectHelpers::CopyObjectProperty(this, STR(#Name), sourceObject); \
    }

#define ClassSoftClassProperty(Name) \
    FProperty* Get##Name##Property() { \
        return GetPropertyByName(STR(#Name)); \
    } \
    void* Get##Name##Raw() { \
        return Get##Name##Property()->ContainerPtrToValuePtr<void>(this); \
    } \
    UClass* Get##Name##Loaded() { \
        return reinterpret_cast<UClass*>(SoftObjectHelpers::LoadSynchronous(Get##Name##Raw())); \
    } \
    void Set##Name(UClass* value) { \
        SoftObjectHelpers::AssignFromObject(Get##Name##Property(), Get##Name##Raw(), value); \
    } \
    void Copy##Name##From(UObject* sourceObject) { \
        SoftObjectHelpers::CopyObjectProperty(this, STR(#Name), sourceObject); \
    }

#define ClassFunctionRet0(Name, T) \
    struct Name##_Params { \
        T ReturnValue; \
    }; \
    \
    T Invoke##Name() { \
        Name##_Params params {}; \
        ProcessEvent(GetFunctionByName(STR(#Name)), &params); \
        return params.ReturnValue; \
    }


#define ClassFunctionRet1(Name, T, T1, N1) \
    struct Name##_Params { \
        T1 n1; \
        T ReturnValue; \
    }; \
    \
    T Invoke##Name(T1 N1) { \
        Name##_Params params { \
            .n1 = N1, \
        }; \
        ProcessEvent(GetFunctionByName(STR(#Name)), &params); \
        return params.ReturnValue; \
    }


#define ClassFunctionRet2(Name, T, T1, N1, T2, N2) \
    struct Name##_Params { \
        T1 n1; \
        T2 n2; \
        T ReturnValue; \
    }; \
    \
    T Invoke##Name(T1 N1, T2 N2) { \
        Name##_Params params { \
            .n1 = N1, \
            .n2 = N2, \
        }; \
        ProcessEvent(GetFunctionByName(STR(#Name)), &params); \
        return params.ReturnValue; \
    }
