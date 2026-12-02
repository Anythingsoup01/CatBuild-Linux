#include "CatBuildLinux/ShaderCompiler.h"

#include <shaderc/shaderc.hpp>

namespace CatBuildLinux {

namespace Pack = CatEngine::ShaderPack;

ShaderReport CompileShaders(const CatBuild::Request &request, Pack::Pack &pack) {
  ShaderReport report;
  shaderc::Compiler compiler;
  shaderc::CompileOptions options;
  options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_3);
  options.SetSourceLanguage(shaderc_source_language_glsl);
  if (request.OptimizeShaders)
    options.SetOptimizationLevel(shaderc_optimization_level_performance);

  for (const CatBuild::ShaderProgram &program : request.Shaders) {
    struct Stage {
      Pack::Stage Which;
      const std::string *Glsl;
      shaderc_shader_kind Kind;
      const char *Name;
    };
    const Stage stages[2] = {{Pack::Stage::Vertex, &program.Vertex, shaderc_vertex_shader, "vertex"},
                             {Pack::Stage::Fragment, &program.Fragment, shaderc_fragment_shader, "fragment"}};
    std::vector<uint32_t> words[2];
    std::string errors;
    size_t shared = 0;
    for (int s = 0; s < 2; ++s) {
      if (pack.FindSpirv(stages[s].Which, *stages[s].Glsl)) {
        ++shared; // (the same stage as another program's: the sprite vertex stage, say)
        continue;
      }
      const std::string label = program.Name + "." + stages[s].Name;
      shaderc::SpvCompilationResult result =
          compiler.CompileGlslToSpv(*stages[s].Glsl, stages[s].Kind, label.c_str(), options);
      if (result.GetCompilationStatus() != shaderc_compilation_status_success) {
        errors += result.GetErrorMessage();
        continue;
      }
      words[s].assign(result.cbegin(), result.cend());
    }
    if (!errors.empty()) {
      if (program.Required) {
        report.Error = "the engine's " + program.Name + " didn't compile:\n" + errors;
        return report;
      }
      report.Skipped.push_back(program.Name + ": " + errors.substr(0, errors.find('\n')));
      continue;
    }
    for (int s = 0; s < 2; ++s)
      if (!words[s].empty()) {
        pack.AddSpirv(stages[s].Which, *stages[s].Glsl, program.Name + "." + stages[s].Name, words[s]);
        ++report.Compiled;
      }
    report.Shared += shared;
  }
  for (const CatBuild::ShaderFile &file : request.ShaderFiles)
    pack.AddFile(file.Path, file.Text);
  return report;
}

} // namespace CatBuildLinux
