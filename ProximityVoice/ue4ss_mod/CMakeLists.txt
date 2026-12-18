cmake_minimum_required(VERSION 3.22)

set(TARGET ProximityVoice)
project(${TARGET})

set(PV_NATIVE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../native")

add_library(${TARGET} SHARED
  src/dllmain.cpp
  ${PV_NATIVE_DIR}/src/api.cpp
  ${PV_NATIVE_DIR}/src/config.cpp
  ${PV_NATIVE_DIR}/src/uwe_voice_bridge.cpp
)

target_include_directories(${TARGET} PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${PV_NATIVE_DIR}/include
  ${PV_NATIVE_DIR}/src
)

target_compile_definitions(${TARGET} PRIVATE PV_BUILDING_DLL)
# UE4SS v4 headers call std::numeric_limits<>::max(); windows.h's min/max macros break that.
target_compile_definitions(${TARGET} PRIVATE NOMINMAX)

target_link_libraries(${TARGET} PUBLIC UE4SS)
if(WIN32)
  target_link_libraries(${TARGET} PRIVATE user32 shell32)
endif()

# Emit main.dll for UE4SS Mods/ProximityVoice/dlls/
set_target_properties(${TARGET} PROPERTIES
  OUTPUT_NAME "main"
  PREFIX ""
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

set(PV_PACKAGED_DLL_DIR
  "${CMAKE_CURRENT_SOURCE_DIR}/../../Packaged/ProximityVoice/Subnautica2/Binaries/Win64/ue4ss/Mods/ProximityVoice/dlls"
)

add_custom_command(TARGET ${TARGET} POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${PV_PACKAGED_DLL_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${TARGET}> "${PV_PACKAGED_DLL_DIR}/main.dll"
  COMMAND ${CMAKE_COMMAND} -E rm -f "${PV_PACKAGED_DLL_DIR}/discord_partner_sdk.dll"
  COMMENT "Copying native UWEVoiceChat main.dll to Packaged/ProximityVoice/.../dlls/"
)
