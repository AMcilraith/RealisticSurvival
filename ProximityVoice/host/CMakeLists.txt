cmake_minimum_required(VERSION 3.16)
project(pv_voice_host LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(PV_NATIVE "${CMAKE_CURRENT_SOURCE_DIR}/../native")
set(DISCORD_SOCIAL_SDK_ROOT "${PV_NATIVE}/third_party/discord_social_sdk"
    CACHE PATH "Discord Social SDK root (optional for p2p-only builds)")

add_executable(pv_voice_host
  src/main.cpp
  src/ipc_server.cpp
  src/peer_net.cpp
  src/audio_engine.cpp
  ${PV_NATIVE}/src/config.cpp
  ${PV_NATIVE}/src/discord_bridge.cpp
  ${PV_NATIVE}/src/token_cache.cpp
  ${PV_NATIVE}/src/shell_open_hook.cpp
)

# Wine HTTPS open helper — captures Discord Authorize URL for Linux xdg-open.
if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Windows")
  add_executable(pv_url_relay src/url_relay.cpp)
  target_link_libraries(pv_url_relay PRIVATE shell32)
  if(MINGW OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # Fully static CRT/pthread so Wine does not need mingw DLLs on PATH.
    target_link_options(pv_url_relay PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
  set_target_properties(pv_url_relay PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
  )
endif()

target_include_directories(pv_voice_host PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party
  ${PV_NATIVE}/include
  ${PV_NATIVE}/src
)

# Discord Social SDK — preferred backend (no user ports; Discord relays voice).
set(PV_HOST_HAS_DISCORD FALSE)
if(EXISTS "${DISCORD_SOCIAL_SDK_ROOT}/include/discordpp.h")
  set(_PV_SDK_INC "${DISCORD_SOCIAL_SDK_ROOT}/include")
  set(DISCORD_PARTNER_LIB "")
  if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Windows")
    if(EXISTS "${DISCORD_SOCIAL_SDK_ROOT}/mingw/libdiscord_partner_sdk.dll.a")
      set(DISCORD_PARTNER_LIB "${DISCORD_SOCIAL_SDK_ROOT}/mingw/libdiscord_partner_sdk.dll.a")
    elseif(EXISTS "${DISCORD_SOCIAL_SDK_ROOT}/lib/release/discord_partner_sdk.lib")
      set(DISCORD_PARTNER_LIB "${DISCORD_SOCIAL_SDK_ROOT}/lib/release/discord_partner_sdk.lib")
    endif()
  else()
    find_library(DISCORD_PARTNER_LIB
      NAMES discord_partner_sdk
      PATHS
        "${DISCORD_SOCIAL_SDK_ROOT}/lib/release"
        "${DISCORD_SOCIAL_SDK_ROOT}/lib"
        "${DISCORD_SOCIAL_SDK_ROOT}/bin/release"
      NO_DEFAULT_PATH
    )
  endif()
  if(DISCORD_PARTNER_LIB)
    set(PV_HOST_HAS_DISCORD TRUE)
    target_compile_definitions(pv_voice_host PRIVATE PV_HAS_DISCORD_SDK=1)
    target_include_directories(pv_voice_host PRIVATE "${_PV_SDK_INC}")
    target_link_libraries(pv_voice_host PRIVATE "${DISCORD_PARTNER_LIB}")
    message(STATUS "pv_voice_host: Discord Social SDK → ${DISCORD_PARTNER_LIB}")
  else()
    message(STATUS "pv_voice_host: Discord headers found but no link library — p2p only")
  endif()
else()
  message(STATUS "pv_voice_host: no Discord Social SDK — p2p only")
endif()

if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Windows")
  target_link_libraries(pv_voice_host PRIVATE ws2_32 shell32)
  if(MINGW OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # Fully static CRT/pthread so Wine does not need mingw DLLs on PATH.
    # discord_partner_sdk.dll remains a dynamic dependency (ships beside the exe).
    target_link_options(pv_voice_host PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
else()
  target_link_libraries(pv_voice_host PRIVATE pthread dl m)
endif()

set_target_properties(pv_voice_host PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

set(PV_HOST_OUT
  "${CMAKE_CURRENT_SOURCE_DIR}/../../Packaged/ProximityVoice/host"
)
add_custom_command(TARGET pv_voice_host POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${PV_HOST_OUT}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:pv_voice_host>
          "${PV_HOST_OUT}/$<TARGET_FILE_NAME:pv_voice_host>"
  COMMENT "Copying pv_voice_host to Packaged/ProximityVoice/host/"
)

if(TARGET pv_url_relay)
  add_custom_command(TARGET pv_url_relay POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${PV_HOST_OUT}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:pv_url_relay>
            "${PV_HOST_OUT}/$<TARGET_FILE_NAME:pv_url_relay>"
    COMMENT "Copying pv_url_relay.exe to Packaged/ProximityVoice/host/"
  )
  add_dependencies(pv_voice_host pv_url_relay)
endif()

if(PV_HOST_HAS_DISCORD AND EXISTS "${DISCORD_SOCIAL_SDK_ROOT}/bin/release/discord_partner_sdk.dll")
  add_custom_command(TARGET pv_voice_host POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${DISCORD_SOCIAL_SDK_ROOT}/bin/release/discord_partner_sdk.dll"
            "${PV_HOST_OUT}/discord_partner_sdk.dll"
    COMMENT "Copying discord_partner_sdk.dll next to host"
  )
endif()

# Always try to ship libwinpthread next to the host as a Wine safety net.
set(_PV_WINPTHREAD "")
if(CMAKE_CXX_COMPILER)
  execute_process(
    COMMAND ${CMAKE_CXX_COMPILER} -print-file-name=libwinpthread-1.dll
    OUTPUT_VARIABLE _PV_WINPTHREAD
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
  )
endif()
if(NOT _PV_WINPTHREAD OR _PV_WINPTHREAD STREQUAL "libwinpthread-1.dll" OR NOT EXISTS "${_PV_WINPTHREAD}")
  file(GLOB _PV_WINPTHREAD_CANDIDATES
    "/home/linuxbrew/.linuxbrew/Cellar/mingw-w64/*/toolchain-x86_64/x86_64-w64-mingw32/bin/libwinpthread-1.dll"
    "/usr/x86_64-w64-mingw32/bin/libwinpthread-1.dll"
    "/usr/lib/gcc/x86_64-w64-mingw32/*/libwinpthread-1.dll"
  )
  if(_PV_WINPTHREAD_CANDIDATES)
    list(GET _PV_WINPTHREAD_CANDIDATES 0 _PV_WINPTHREAD)
  endif()
endif()
if(_PV_WINPTHREAD AND EXISTS "${_PV_WINPTHREAD}")
  message(STATUS "pv_voice_host: will ship ${_PV_WINPTHREAD}")
  add_custom_command(TARGET pv_voice_host POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_PV_WINPTHREAD}"
            "${PV_HOST_OUT}/libwinpthread-1.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_PV_WINPTHREAD}"
            "$<TARGET_FILE_DIR:pv_voice_host>/libwinpthread-1.dll"
    COMMENT "Copying libwinpthread-1.dll next to host (Wine runtime)"
  )
endif()
