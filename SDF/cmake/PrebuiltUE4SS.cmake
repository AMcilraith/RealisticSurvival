# Import a previously built UE4SS.dll/.lib so a mod does not add_subdirectory(RE-UE4SS).
# UE4SS_PREBUILT_DIR holds UE4SS.lib and the FetchContent _deps headers: a bootstrap build dir
# (the default is this CMAKE_BINARY_DIR), or the output of "Tools/ue4ss-cache.ps1 stage".

function(sdf_import_prebuilt_ue4ss)
    if(NOT UE4SS_PREBUILT_DIR)
        set(UE4SS_PREBUILT_DIR "${CMAKE_BINARY_DIR}")
    endif()
    set(_implib "${UE4SS_PREBUILT_DIR}/Game__Shipping__Win64/lib/UE4SS.lib")
    set(_dll "${UE4SS_PREBUILT_DIR}/Game__Shipping__Win64/bin/UE4SS.dll")
    if(NOT EXISTS "${_implib}")
        message(FATAL_ERROR "Missing ${_implib}. Run SDF/build.sh --bootstrap once.")
    endif()

    add_library(UE4SS SHARED IMPORTED GLOBAL)
    set_target_properties(UE4SS PROPERTIES
            IMPORTED_IMPLIB "${_implib}"
            IMPORTED_LOCATION "${_dll}"
    )

    file(READ "${UE4SS_ROOT}/UE4SS/generated_src/version.cache" _ver_raw)
    string(STRIP "${_ver_raw}" _ver_raw)
    string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)\\.([0-9]+)\\.([0-9]+)" _ "${_ver_raw}")
    set(_major "${CMAKE_MATCH_1}")
    set(_minor "${CMAKE_MATCH_2}")
    set(_hotfix "${CMAKE_MATCH_3}")
    set(_pre "${CMAKE_MATCH_4}")
    set(_beta "${CMAKE_MATCH_5}")

    set(_gitsha "prebuilt")
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(
                COMMAND ${GIT_EXECUTABLE} rev-parse --short HEAD
                WORKING_DIRECTORY "${UE4SS_ROOT}"
                OUTPUT_VARIABLE _gitsha
                OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET
        )
    endif()

    target_compile_definitions(UE4SS INTERFACE
            DISABLE_PROFILER
            HAS_INPUT
            IMGUI_IMPL_WIN32_DISABLE_GAMEPAD
            IS_SUPERLUMINAL=0
            IS_TRACY=0
            OVERRIDE_PLATFORM_HEADER_NAME=Windows
            PLATFORM_MICROSOFT
            PLATFORM_WINDOWS
            RC_LUA_RAW_BUILD_STATIC
            RC_STRING_BUILD_STATIC
            UBT_COMPILED_PLATFORM=Win64
            UE4SS_CONFIGURATION="Game__Shipping__Win64"
            UE4SS_LIB_BETA_STARTED=1
            UE4SS_LIB_BUILD_GITSHA="${_gitsha}"
            UE4SS_LIB_IS_BETA=1
            UE4SS_LIB_VERSION_BETA=${_beta}
            UE4SS_LIB_VERSION_HOTFIX=${_hotfix}
            UE4SS_LIB_VERSION_MAJOR=${_major}
            UE4SS_LIB_VERSION_MINOR=${_minor}
            UE4SS_LIB_VERSION_PRERELEASE=${_pre}
            UE_BUILD_SHIPPING
            UE_GAME
            UNICODE
            WINVER=0x0A00
            ZYCORE_STATIC_BUILD
            ZYDIS_STATIC_BUILD
            _UNICODE
            _WIN32_WINNT=0x0A00
            ASMTK_STATIC
            ASMJIT_STATIC
    )

    set(_incs
            "${UE4SS_ROOT}/UE4SS/include"
            "${UE4SS_ROOT}/UE4SS/generated_include"
            "${UE4SS_ROOT}/deps/first/Unreal/include"
            "${UE4SS_ROOT}/deps/first/Unreal/generated_include"
            "${UE4SS_ROOT}/deps/first/Unreal/include/Unreal"
            "${UE4SS_ROOT}/deps/first/Unreal/include/Unreal/Core"
            "${UE4SS_ROOT}/deps/first/ASMHelper/include"
            "${UE4SS_ROOT}/deps/first/Function/include"
            "${UE4SS_ROOT}/deps/first/Constructs/include"
            "${UE4SS_ROOT}/deps/first/SinglePassSigScanner/include"
            "${UE4SS_ROOT}/deps/first/File/include"
            "${UE4SS_ROOT}/deps/first/Helpers/include"
            "${UE4SS_ROOT}/deps/first/String/include"
            "${UE4SS_ROOT}/deps/first/DynamicOutput/include"
            "${UE4SS_ROOT}/deps/first/LuaMadeSimple/include"
            "${UE4SS_ROOT}/deps/first/LuaRaw/include"
            "${UE4SS_ROOT}/deps/first/IniParser/include"
            "${UE4SS_ROOT}/deps/first/ParserBase/include"
            "${UE4SS_ROOT}/deps/first/JSON/include"
            "${UE4SS_ROOT}/deps/first/Input/include"
            "${UE4SS_ROOT}/deps/first/MProgram/include"
            "${UE4SS_ROOT}/deps/first/ScopedTimer/include"
            "${UE4SS_ROOT}/deps/first/Profiler/include"
            "${UE4SS_PREBUILT_DIR}/_deps/fmt-src/include"
            "${UE4SS_PREBUILT_DIR}/_deps/glaze-src/include"
            "${UE4SS_PREBUILT_DIR}/_deps/imgui-src"
            "${UE4SS_PREBUILT_DIR}/_deps/imguitextedit-src"
            "${UE4SS_PREBUILT_DIR}/_deps/iconfontcppheaders-src"
            "${UE4SS_PREBUILT_DIR}/_deps/glfw-src/include"
            "${UE4SS_PREBUILT_DIR}/_deps/polyhook2-src"
            "${UE4SS_PREBUILT_DIR}/_deps/zydis-src/include"
            "${UE4SS_PREBUILT_DIR}/_deps/zydis-build"
            "${UE4SS_PREBUILT_DIR}/_deps/zydis-src/src"
            "${UE4SS_PREBUILT_DIR}/_deps/zydis-src/dependencies/zycore/include"
            "${UE4SS_PREBUILT_DIR}/_deps/zydis-build/zycore"
            "${UE4SS_PREBUILT_DIR}/_deps/zydis-src/dependencies/zycore/src"
            "${UE4SS_PREBUILT_DIR}/_deps/polyhook2-src/asmtk/src"
            "${UE4SS_PREBUILT_DIR}/_deps/polyhook2-src/asmjit/src"
    )
    target_include_directories(UE4SS INTERFACE ${_incs})

    # UE4SS.lib is an import lib; static deps used by SDF objs are not re-exported.
    set(_libdir "${UE4SS_PREBUILT_DIR}/Game__Shipping__Win64/lib")
    foreach(_dep LuaRaw fmt PolyHook_2 Zydis Zycore asmjit asmtk DynamicOutput Helpers File Input)
        set(_p "${_libdir}/${_dep}.lib")
        if(NOT EXISTS "${_p}")
            message(FATAL_ERROR "Missing ${_p}")
        endif()
        target_link_libraries(UE4SS INTERFACE "${_p}")
    endforeach()

    # A source build passes all of this on through UE4SS's PUBLIC options (its CompilerOptions modules).
    target_compile_features(UE4SS INTERFACE cxx_std_23)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        target_compile_options(UE4SS INTERFACE
                /utf-8 /permissive- /Zc:lambda /Zc:preprocessor /Zc:inline /Zc:strictStrings
                /Gy /O2 /Ob2 /DNDEBUG /D_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
        target_link_options(UE4SS INTERFACE /INCREMENTAL:NO /OPT:REF /OPT:ICF)
        target_link_libraries(UE4SS INTERFACE
                d3dcompiler dxgi d3d11 dbghelp psapi ws2_32 ntdll userenv)
    endif()

    set(SDF_UE4SS_HEADER_INCS
            "${UE4SS_ROOT}/UE4SS/include"
            "${UE4SS_ROOT}/UE4SS/generated_include"
            PARENT_SCOPE)
endfunction()
