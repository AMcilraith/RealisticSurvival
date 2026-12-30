cmake_minimum_required(VERSION 3.22)

# Match ProximityVoice / RE-UE4SS xwin cross-compile on Linux when not already set.
if(UNIX)
    if(NOT CMAKE_TOOLCHAIN_FILE)
        set(UE4SS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/RE-UE4SS")
        if(NOT EXISTS "${UE4SS_ROOT}/cmake/toolchains/xwin-clang-cl-toolchain.cmake")
            message(FATAL_ERROR "RE-UE4SS not found at ${UE4SS_ROOT}")
        endif()
        set(CMAKE_TOOLCHAIN_FILE "${UE4SS_ROOT}/cmake/toolchains/xwin-clang-cl-toolchain.cmake")
    endif()
    add_compile_options("/clang:-Wno-c++11-narrowing")
    add_compile_options("/clang:-Wno-narrowing")
    # tomlplusplus uses SSE2 intrinsics when TOML_ENABLE_SIMD is on.
    # Some clang-cl cross configs can leave unresolved intrinsic stubs,
    # so force /arch:SSE2 to keep the symbol set linkable.
    add_compile_options("/arch:SSE2")
    # As a safety net, disable tomlplusplus SIMD entirely for this build.
    # It avoids unresolved intrinsics when the cross link environment
    # doesn't provide the corresponding builtins.
    add_compile_definitions(TOML_ENABLE_SIMD=0)
    add_compile_options("-w")
else()
    add_compile_options("/w")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(TARGET SDF)
project(${TARGET})

# Shared RE-UE4SS (workspace third_party) — not a vendored Dumper-7 SDK
if(NOT DEFINED UE4SS_ROOT)
    set(UE4SS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/RE-UE4SS")
endif()
if(NOT EXISTS "${UE4SS_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR "RE-UE4SS not found at ${UE4SS_ROOT}. Expected RealisticSurvival/third_party/RE-UE4SS")
endif()

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Game__Shipping__Win64 CACHE STRING "UE4SS-style config" FORCE)
endif()

option(SDF_USE_PREBUILT_UE4SS
        "Link an already-built UE4SS.lib and skip compiling RE-UE4SS (use SDF/build.sh --bootstrap once)"
        ON)
set(_sdf_ue4ss_implib "Game__Shipping__Win64/lib/UE4SS.lib")
if(UE4SS_PREBUILT_DIR)
    if(NOT EXISTS "${UE4SS_PREBUILT_DIR}/${_sdf_ue4ss_implib}")
        message(FATAL_ERROR "UE4SS_PREBUILT_DIR has no ${_sdf_ue4ss_implib}: ${UE4SS_PREBUILT_DIR}")
    endif()
else()
    set(UE4SS_PREBUILT_DIR "${CMAKE_BINARY_DIR}")
endif()
set(_sdf_ue4ss_implib "${UE4SS_PREBUILT_DIR}/${_sdf_ue4ss_implib}")
if(SDF_USE_PREBUILT_UE4SS AND EXISTS "${_sdf_ue4ss_implib}")
    message(STATUS "SDF: using prebuilt UE4SS (${_sdf_ue4ss_implib})")
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PrebuiltUE4SS.cmake")
    sdf_import_prebuilt_ue4ss()
else()
    if(SDF_USE_PREBUILT_UE4SS)
        message(STATUS "SDF: UE4SS.lib not found; compiling RE-UE4SS (one-time bootstrap)")
    else()
        message(STATUS "SDF: compiling RE-UE4SS from source (SDF_USE_PREBUILT_UE4SS=OFF)")
    endif()
    add_subdirectory("${UE4SS_ROOT}" "${CMAKE_BINARY_DIR}/RE-UE4SS")
endif()
add_subdirectory(libs)

# Optional local overrides (SN2_LOCATION, etc.)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/config.cmake")
    include("${CMAKE_CURRENT_SOURCE_DIR}/config.cmake")
endif()

# Default install/copy destination: modpack SN2-DF layout
if(NOT SN2_LOCATION)
    set(SN2_LOCATION "$ENV{SN2_LOCATION}")
endif()
if(NOT SN2_LOCATION)
    set(SN2_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/../Packaged/SN2-DF")
    message(STATUS "SN2_LOCATION unset; using Packaged/SN2-DF: ${SN2_LOCATION}")
else()
    message(STATUS "SN2_LOCATION is set to ${SN2_LOCATION}")
endif()

add_library(${TARGET} SHARED
        src/Mod.cpp

        src/api/cpp/SDF.cpp
        src/api/cpp/SDFRecipe.cpp
        src/api/cpp/SDFCategory.cpp

        src/api/lua/LuaStatics.cpp
        src/api/lua/SDF.cpp
        src/api/lua/SDFRecipe.cpp

        src/registering/RecipeFactory.cpp
        src/registering/ItemTypeFactory.cpp
        src/registering/BuilderActionFactory.cpp
        src/registering/CategoryFactory.cpp
        src/registering/DatabankEntryFactory.cpp
        src/registering/StoryGoalRuleFactory.cpp
        src/registering/BioModFactory.cpp
        src/registering/ScanDataFactory.cpp

        src/parsing/generic/IconParser.cpp
        src/parsing/generic/StoryGoalRuleParser.cpp
        src/parsing/FileTraversal.cpp
        src/parsing/CategoryParser.cpp
        src/parsing/RecipeParser.cpp
        src/parsing/ItemTypeParser.cpp
        src/parsing/BuilderActionParser.cpp
        src/parsing/StoryGoalParser.cpp
        src/parsing/DatabankEntryParser.cpp
        src/parsing/ScanDataParser.cpp

        src/util/Hooks.cpp
        src/util/RegistryHelper.cpp
        src/util/Finders.cpp
        src/util/SoftPathRemapper.cpp
)

target_link_libraries(${TARGET} PUBLIC UE4SS)
target_include_directories(${TARGET} PRIVATE src include ${HEADER_ONLY_INCLUDE})
# UE4SS v4 headers call std::numeric_limits<>::max(); windows.h's min/max macros break that.
target_compile_definitions(${TARGET} PRIVATE NOMINMAX)

# UE4SS.dll embeds Unreal and re-exports used symbols. Propagating Unreal.lib to the
# mod link line causes lld-link duplicate symbols. Keep Unreal off the link line, but
# copy Unreal (+ transitive) INTERFACE includes so headers still resolve.
#
# IMPORTANT: Unreal/include/Unreal is also on the include path (for bare
# "UObjectGlobals.hpp" style includes). That directory has a Common.hpp which
# must NOT shadow UE4SS/include/Common.hpp (defines RC_UE4SS_API). Put UE4SS
# include dirs first.
if(TARGET Unreal)
    get_target_property(_ue4ss_iface UE4SS INTERFACE_LINK_LIBRARIES)
    if(_ue4ss_iface)
        list(REMOVE_ITEM _ue4ss_iface Unreal)
        set_property(TARGET UE4SS PROPERTY INTERFACE_LINK_LIBRARIES "${_ue4ss_iface}")
    endif()
    get_target_property(_unreal_inc Unreal INTERFACE_INCLUDE_DIRECTORIES)
    if(_unreal_inc)
        target_include_directories(${TARGET} PRIVATE ${_unreal_inc})
    endif()
    foreach(_dep IN ITEMS ASMHelper Function Constructs SinglePassSigScanner File Helpers String DynamicOutput)
        if(TARGET ${_dep})
            get_target_property(_dep_inc ${_dep} INTERFACE_INCLUDE_DIRECTORIES)
            if(_dep_inc)
                target_include_directories(${TARGET} PRIVATE ${_dep_inc})
            endif()
        endif()
    endforeach()
endif()
target_include_directories(${TARGET} BEFORE PRIVATE
        "${UE4SS_ROOT}/UE4SS/include"
        "${UE4SS_ROOT}/UE4SS/generated_include"
)

set_target_properties(${TARGET} PROPERTIES
        OUTPUT_NAME "main"
        PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

set(SDF_PACKAGED_DLL_DIR
        "${SN2_LOCATION}/Subnautica2/Binaries/Win64/ue4ss/Mods/${TARGET}/dlls"
)

add_custom_command(TARGET ${TARGET} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SDF_PACKAGED_DLL_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:${TARGET}>
                "${SDF_PACKAGED_DLL_DIR}/main.dll"
        COMMENT "Copying SDF main.dll to ${SDF_PACKAGED_DLL_DIR}"
)

# Full release package (build_release.sh layout) next to the DLL, then SDF.zip from it.
set(SDF_PACKAGE_DIR "${SN2_LOCATION}/Subnautica2/Binaries/Win64/ue4ss/Mods/${TARGET}")
add_custom_command(TARGET ${TARGET} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E touch "${SDF_PACKAGE_DIR}/enabled.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/src/api/types" "${SDF_PACKAGE_DIR}/types"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SDF_PACKAGE_DIR}/license"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" "${SDF_PACKAGE_DIR}/license/LICENSE"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/libs/tomlplusplus/LICENSE"
                "${SDF_PACKAGE_DIR}/license/LICENSE_tomlplusplus"
        COMMAND ${CMAKE_COMMAND} -E rm -f "${CMAKE_CURRENT_SOURCE_DIR}/SDF.zip"
        COMMAND ${CMAKE_COMMAND} -E tar cf "${CMAKE_CURRENT_SOURCE_DIR}/SDF.zip" --format=zip ${TARGET}
        WORKING_DIRECTORY "${SN2_LOCATION}/Subnautica2/Binaries/Win64/ue4ss/Mods"
        COMMENT "Packaging SDF into ${SDF_PACKAGE_DIR} and SDF.zip"
)

# Optional extra install roots (same layout as SN2_LOCATION), e.g. a test modpack.
foreach(_extra_root IN LISTS SDF_EXTRA_COPY_LOCATIONS)
    set(_extra_dir "${_extra_root}/Subnautica2/Binaries/Win64/ue4ss/Mods/${TARGET}/dlls")
    add_custom_command(TARGET ${TARGET} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${_extra_dir}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:${TARGET}>
                    "${_extra_dir}/main.dll"
            COMMENT "Copying SDF main.dll to ${_extra_dir}"
    )
endforeach()
