#pragma once

// The game's GLSL compiled to SPIR-V (shaderc), with the options the engine compiles with:
// Vulkan 1.3, optimized for speed (unless the engine shipped is a debug build: Request::OptimizeShaders).

#include <CatEngine/Build/BuildPlatformAPI.h>
#include <CatEngine/Build/ShaderPack.h>

#include <string>
#include <vector>

namespace CatBuildLinux {

struct ShaderReport {
  size_t Compiled = 0;   // stages compiled into the pack
  size_t Shared = 0;     // stages more than one program has (in the pack once)
  std::vector<std::string> Skipped; // a project's shaders that didn't compile (name: why)
  std::string Error;     // an engine shader that didn't compile: the build fails
};

// Compiles every program into `pack` (and puts the engine's shader files in it as text).
ShaderReport CompileShaders(const CatBuild::Request &request, CatEngine::ShaderPack::Pack &pack);

} // namespace CatBuildLinux
