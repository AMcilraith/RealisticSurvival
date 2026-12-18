cmake_minimum_required(VERSION 3.16)
project(ProximityVoice LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(ProximityVoice SHARED
  src/api.cpp
  src/config.cpp
  src/dllmain.cpp
  src/uwe_voice_bridge.cpp
)

target_include_directories(ProximityVoice
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(ProximityVoice PRIVATE PV_BUILDING_DLL)

if(MSVC)
  target_compile_definitions(ProximityVoice PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

set_target_properties(ProximityVoice PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
  ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
if(WIN32)
  set_target_properties(ProximityVoice PROPERTIES
    OUTPUT_NAME "main"
    PREFIX ""
  )
  target_link_libraries(ProximityVoice PRIVATE user32 shell32)
  if(MINGW OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_options(ProximityVoice PRIVATE
      -static-libgcc
      -static-libstdc++
      -static
    )
  endif()
else()
  set_target_properties(ProximityVoice PROPERTIES OUTPUT_NAME "ProximityVoice")
endif()

if(CMAKE_CROSSCOMPILING)
  set(PV_BUILD_HOST_TESTS OFF)
else()
  set(PV_BUILD_HOST_TESTS ON)
endif()

set(PV_PACKAGED_DLL_DIR
  "${CMAKE_CURRENT_SOURCE_DIR}/../../Packaged/ProximityVoice/Subnautica2/Binaries/Win64/ue4ss/Mods/ProximityVoice/dlls"
  CACHE PATH "Destination for main.dll after Windows build")

add_custom_command(TARGET ProximityVoice POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${PV_PACKAGED_DLL_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:ProximityVoice>
          "${PV_PACKAGED_DLL_DIR}/$<IF:$<BOOL:${WIN32}>,main.dll,$<TARGET_FILE_NAME:ProximityVoice>>"
  COMMAND ${CMAKE_COMMAND} -E rm -f "${PV_PACKAGED_DLL_DIR}/discord_partner_sdk.dll"
  COMMENT "Copying ProximityVoice native UWEVoiceChat artifact to Packaged/.../dlls/"
)

if(PV_BUILD_HOST_TESTS)
  add_executable(pv_smoke_test src/smoke_test.cpp)
  target_link_libraries(pv_smoke_test PRIVATE ProximityVoice)
  target_include_directories(pv_smoke_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)

  add_executable(pv_dsp_selftest src/dsp_selftest.cpp)
  target_include_directories(pv_dsp_selftest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
endif()
