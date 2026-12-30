cmake_minimum_required(VERSION 3.22)
project(ProximityVoiceWorkspace)

# UE4SS (cloned via SSH into repo third_party/). Pass -DUE4SS_ROOT=.../RE-UE4SS-v4 for the
# UE 5.7 game build (UE4SS v4); a mod built against v3 headers does not match v4's UE4SS.dll.
if(NOT DEFINED UE4SS_ROOT)
  set(UE4SS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/RE-UE4SS")
endif()
if(NOT EXISTS "${UE4SS_ROOT}/CMakeLists.txt")
  message(FATAL_ERROR "RE-UE4SS not found at ${UE4SS_ROOT}. Clone: git clone --recurse-submodules git@github.com:UE4SS-RE/RE-UE4SS.git third_party/RE-UE4SS")
endif()

# -DUE4SS_PREBUILT_DIR=<dir> links an already-built UE4SS instead of compiling it.
if(UE4SS_PREBUILT_DIR)
  include("${CMAKE_CURRENT_SOURCE_DIR}/../SDF/cmake/PrebuiltUE4SS.cmake")
  sdf_import_prebuilt_ue4ss()
else()
  add_subdirectory("${UE4SS_ROOT}" "${CMAKE_BINARY_DIR}/RE-UE4SS")
endif()
add_subdirectory(ue4ss_mod)
