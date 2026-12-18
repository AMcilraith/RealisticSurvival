# Header-only deps used by SDF. Game SDK access is via UE4SS reflection
# stubs under src/sdk/ — no Dumper-7 CppSDK.

set(HEADER_ONLY_INCLUDE
        "${CMAKE_CURRENT_SOURCE_DIR}/tomlplusplus/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/UTF-N/UTF-N"
        PARENT_SCOPE)
