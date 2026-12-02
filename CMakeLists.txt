# CatBuild-Linux: CatEngine's Linux build platform, a shared library the editor loads to build
# games for Linux. Builds on Linux and Windows hosts.
#
# Inside CatEngine (CatEngine/CatBuild-Linux), the engine's CMake adds it. On its own:
#   cmake -B build -DCATENGINE_SOURCE_DIR=<CatEngine>/CatEngine/src && cmake --build build
# and point the editor at it: CE_BUILD_PLATFORMS_PATH=<here>/build/BuildPlatforms.
cmake_minimum_required(VERSION 3.20)
project(CatBuildLinux LANGUAGES CXX)

if(NOT DEFINED CATBUILD_OUTPUT_DIR)
  set(CATBUILD_OUTPUT_DIR "${CMAKE_BINARY_DIR}/BuildPlatforms")
endif()
# The engine's headers: only CatEngine/Build/BuildPlatformAPI.h and ShaderPack.h (standard
# library only) are used.
if(NOT DEFINED CATENGINE_SOURCE_DIR)
  set(CATENGINE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../CatEngine/src")
endif()
if(NOT EXISTS "${CATENGINE_SOURCE_DIR}/CatEngine/Build/BuildPlatformAPI.h")
  message(FATAL_ERROR "CatBuild-Linux: set CATENGINE_SOURCE_DIR to CatEngine's CatEngine/src")
endif()

# shaderc compiles the game's GLSL to SPIR-V. Windows: the Vulkan SDK's shaderc_combined;
# Linux: the system's shaderc.
find_package(Vulkan QUIET COMPONENTS shaderc_combined)
if(TARGET Vulkan::shaderc_combined)
  set(CATBUILD_SHADERC Vulkan::shaderc_combined)
else()
  find_path(SHADERC_INCLUDE_DIR shaderc/shaderc.hpp)
  find_library(SHADERC_LIBRARY NAMES shaderc_shared shaderc_combined shaderc)
  if(NOT SHADERC_INCLUDE_DIR OR NOT SHADERC_LIBRARY)
    message(FATAL_ERROR "CatBuild-Linux needs shaderc (Linux: the shaderc package; Windows: the Vulkan SDK)")
  endif()
  add_library(CatBuildShaderc INTERFACE)
  target_include_directories(CatBuildShaderc INTERFACE "${SHADERC_INCLUDE_DIR}")
  target_link_libraries(CatBuildShaderc INTERFACE "${SHADERC_LIBRARY}")
  set(CATBUILD_SHADERC CatBuildShaderc)
endif()

add_library(CatBuildLinux SHARED
  src/CatBuildLinux/LinuxPlatform.cpp
  src/CatBuildLinux/ShaderCompiler.cpp
  src/CatBuildLinux/Files.cpp
)
set_target_properties(CatBuildLinux PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  CXX_VISIBILITY_PRESET hidden # (only its two entry points)
  VISIBILITY_INLINES_HIDDEN ON
  PREFIX ""
  OUTPUT_NAME Linux
  LIBRARY_OUTPUT_DIRECTORY "${CATBUILD_OUTPUT_DIR}"
  RUNTIME_OUTPUT_DIRECTORY "${CATBUILD_OUTPUT_DIR}") # (a .dll on Windows)
target_include_directories(CatBuildLinux PRIVATE src "${CATENGINE_SOURCE_DIR}")
target_link_libraries(CatBuildLinux PRIVATE ${CATBUILD_SHADERC})
if(MSVC)
  target_compile_options(CatBuildLinux PRIVATE /utf-8 /W4)
else()
  target_compile_options(CatBuildLinux PRIVATE -Wall -Wextra)
endif()

# The manifest the engine finds it by.
file(GENERATE OUTPUT "${CATBUILD_OUTPUT_DIR}/Linux.catbuild" CONTENT
"Name=Linux
DisplayName=Linux
Architectures=x86_64,aarch64
Description=A folder that runs on Linux: the player, the engine, the game's assets and scripts, its shaders compiled into the executable
Library=$<TARGET_FILE_NAME:CatBuildLinux>
")

if(NOT TARGET CatBuildPlatforms)
  add_custom_target(CatBuildPlatforms) # builds every build platform
endif()
add_dependencies(CatBuildPlatforms CatBuildLinux)
