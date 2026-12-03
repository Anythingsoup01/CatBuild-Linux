// ---------------------------------------------------------------------------------------------
// The Linux build platform: a game as a folder that runs on Linux.
//
//   <Output>/<Name>/
//     <Name>             the launcher: ./<Name> plays it
//     CatGame.yaml       what the player reads to find everything below
//     README.txt         how to run it, and the system packages it needs
//     bin/<Name>         the player, with every shader the game uses compiled into it (SPIR-V)
//     bin/Physics/       the physics engines
//     lib/               the engine and the script core
//     Resources/         the engine's fonts, icons... (not its shader sources: they're in bin/<Name>)
//     ScriptCore/        the script core's headers (only their type names are read)
//     Game/              the project: its .catproj and assets (no script sources, caches or
//                        editor state; packages' native sources, .cc / .c, stay)
//     Game/Scripts.so    the scripts, built
//
// A dedicated server (the "Server" device) is the same game with no window: the player runs
// headless from server.yaml (its port, players, tick rate and scene), on a machine with no GPU or
// display. It goes into <Output>/<Name>-Server/, beside the game's own build:
//
//   <Name>             the launcher: ./<Name> starts the server (CatRuntime --server-config server.yaml)
//   server.yaml        its settings (kept when the server is built again)
//   (no shaders: nothing is drawn)
//
// For the computer it's built on (Linux, the same architecture) it takes the editor's own player,
// engine and scripts. For another (from Windows, or for aarch64 on x86_64) it takes the engine's
// Linux binaries from a runtime folder: Runtime/linux-<arch>/ beside this library, or
// $CATBUILD_LINUX_RUNTIME (see the README).
// ---------------------------------------------------------------------------------------------

#include "CatBuildLinux/Files.h"
#include "CatBuildLinux/ShaderCompiler.h"

#include <CatEngine/Build/BuildPlatformAPI.h>
#include <CatEngine/Build/ShaderPack.h>

#include <algorithm>
#include <cstdlib>

namespace CatBuildLinux {

namespace {

const std::vector<std::string> kArchitectures = {"x86_64", "aarch64"};
const std::string kServerDevice = "Server";

// The engine's Linux binaries a game is made from.
struct Binaries {
  fs::path Runtime, EngineLibrary, ScriptCoreLibrary, PhysicsDirectory;
};

bool IsNative(const CatBuild::Request &request, const std::string &arch) {
  return request.HostOS == "Linux" && request.HostArchitecture == arch;
}

// The runtime folders a build for another computer looks in (Runtime/linux-<arch>).
std::vector<fs::path> RuntimeFolders(const std::string &arch) {
  std::vector<fs::path> places;
  if (const char *env = std::getenv("CATBUILD_LINUX_RUNTIME"); env && *env)
    places.push_back(fs::path(env) / ("linux-" + arch));
  if (const fs::path self = OwnLibrary(); !self.empty())
    places.push_back(self.parent_path() / "Runtime" / ("linux-" + arch));
  return places;
}

Binaries RuntimeFolderBinaries(const fs::path &dir) {
  return {dir / "bin/CatRuntime", dir / "lib/libCatEngine.so", dir / "lib/libCatScriptCore.so", dir / "bin/Physics"};
}

bool Complete(const Binaries &b) {
  std::error_code ec;
  return fs::exists(b.Runtime, ec) && fs::exists(b.EngineLibrary, ec) && fs::exists(b.ScriptCoreLibrary, ec);
}

// The editor's own (a native build), or a runtime folder's. Empty Runtime, and `error`, if
// there are none.
Binaries FindBinaries(const CatBuild::Request &request, const std::string &arch, std::string &error) {
  std::error_code ec;
  if (IsNative(request, arch)) {
    Binaries b{request.Runtime, request.EngineLibrary, request.ScriptCoreLibrary, request.PhysicsDirectory};
    if (b.Runtime.empty() || !fs::exists(b.Runtime, ec))
      error = "the player isn't built (cmake --build build --target CatRuntime)";
    else if (b.EngineLibrary.empty() || !fs::exists(b.EngineLibrary, ec))
      error = "couldn't find the engine's library";
    else if (!fs::exists(b.ScriptCoreLibrary, ec))
      error = "the script core isn't built (" + b.ScriptCoreLibrary.string() + ")";
    if (!error.empty())
      b.Runtime.clear();
    return b;
  }
  const std::vector<fs::path> places = RuntimeFolders(arch);
  for (const fs::path &dir : places)
    if (Binaries b = RuntimeFolderBinaries(dir); Complete(b))
      return b;
  error = "no Linux " + arch + " runtime to build with: this computer is " + request.HostOS + " " +
          request.HostArchitecture + ". Put the engine's Linux " + arch + " binaries (bin/CatRuntime, lib/libCatEngine.so, " +
          "lib/libCatScriptCore.so, bin/Physics) in " +
          (places.empty() ? std::string("Runtime/linux-" + arch) : places.back().string()) +
          " or $CATBUILD_LINUX_RUNTIME/linux-" + arch + " (see CatBuild-Linux's README)";
  return {};
}

// What leaves debug information out of the engine's binaries: this system's strip for its own
// architecture, else llvm-strip (any architecture), else a cross binutils' strip.
fs::path FindStrip(const CatBuild::Request &request, const std::string &arch) {
  std::vector<std::string> names;
  if (IsNative(request, arch))
    names.push_back("strip");
  names.push_back("llvm-strip");
  names.push_back(arch + "-linux-gnu-strip");
  for (const std::string &name : names)
    if (fs::path found = FindProgram(name); !found.empty())
      return found;
  return {};
}

std::string LauncherScript(const std::string &title, const std::string &name) {
  return "#!/bin/sh\n"
         "# " + title + " (built with CatEngine)\n"
         "cd \"$(dirname \"$(readlink -f \"$0\")\")\" || exit 1\n"
         "export LD_LIBRARY_PATH=\"$PWD/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}\"\n"
         "exec ./bin/" + name + " \"$@\"\n";
}

std::string ServerLauncherScript(const std::string &title, const std::string &name) {
  return "#!/bin/sh\n"
         "# " + title + ": the dedicated server (built with CatEngine). Settings: server.yaml.\n"
         "cd \"$(dirname \"$(readlink -f \"$0\")\")\" || exit 1\n"
         "export LD_LIBRARY_PATH=\"$PWD/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}\"\n"
         "exec ./bin/" + name + " --server-config server.yaml \"$@\"\n";
}

// A new server's settings (CatEngine's Network::ServerConfig).
std::string DefaultServerConfig(const std::string &name) {
  return "# A CatEngine dedicated server: ./" + name + " reads this.\n"
         "# Port: the UDP port clients connect to (forward it on your router to play over the internet).\n"
         "# MaxClients: players at once. TickRate: updates a second (1-120).\n"
         "# Scene: the scene it plays (its name; empty: the start scene). Headless: no window.\n"
         "Port: 27015\n"
         "MaxClients: 64\n"
         "TickRate: 30\n"
         "Scene: \"\"\n"
         "Headless: true\n";
}

std::string ServerReadme(const std::string &title, const std::string &name) {
  return title + ": dedicated server\n\n"
         "Start it with ./" + name + " on any Linux machine or host you run: no GPU, display,\n"
         "Steam account or relay is needed. Players connect to its address (the game's\n"
         "Network::Connect, or ./" + name + " --connect <address>:<port> on the game's own build).\n\n"
         "Its settings are in server.yaml (port, players, tick rate, scene); the command line can\n"
         "change one for a run: --port N, --max-clients N, --tick-rate N; --net-stats logs ping,\n"
         "bandwidth and packet loss every few seconds. Ctrl+C (or SIGTERM) stops it.\n\n"
         "To keep it running as a service (systemd), /etc/systemd/system/" + name + ".service:\n"
         "  [Unit]\n"
         "  Description=" + title + " server\n"
         "  After=network-online.target\n"
         "  [Service]\n"
         "  ExecStart=/path/to/this/folder/" + name + "\n"
         "  Restart=on-failure\n"
         "  User=<a user of yours>\n"
         "  [Install]\n"
         "  WantedBy=multi-user.target\n"
         "then: systemctl enable --now " + name + "\n\n"
         "Over the internet: forward the UDP port (server.yaml's Port) to this machine.\n\n"
         "It needs these system libraries (the player links them even with nothing to draw):\n"
         "  GLFW 3, Vulkan loader, OpenGL, shaderc, glslang/SPIRV-Tools, yaml-cpp, libffi, libdwarf,\n"
         "  libelf, zlib, GTK 3, protobuf, OpenSSL.\n"
         "  Arch:   pacman -S glfw vulkan-icd-loader shaderc yaml-cpp libffi libdwarf libelf gtk3 protobuf openssl\n"
         "  Debian: apt install libglfw3 libvulkan1 libshaderc1 libyaml-cpp0.8 libffi8 libdwarf1 libelf1 libgtk-3-0\n"
         "          libprotobuf32 libssl3\n";
}

std::string Readme(const std::string &title, const std::string &name, bool builtOnWindows) {
  std::string text = title + "\n\n"
                     "Run it with ./" + name + " (or open it from a file manager).\n\n";
  if (builtOnWindows)
    text += "It was built on Windows, which keeps no Linux permissions: if it won't start, run\n"
            "  chmod +x " + name + " bin/" + name + "\n"
            "in this folder first.\n\n";
  text += "It needs these system libraries (most Linux desktops have them; package names vary):\n"
          "  GLFW 3, Vulkan (loader and a driver) or OpenGL, shaderc, glslang/SPIRV-Tools,\n"
          "  yaml-cpp, libffi, libdwarf, libelf, zlib, GTK 3, protobuf, OpenSSL.\n"
          "  Arch:   pacman -S glfw vulkan-icd-loader shaderc yaml-cpp libffi libdwarf libelf gtk3 protobuf openssl\n"
          "  Debian: apt install libglfw3 libvulkan1 libshaderc1 libyaml-cpp0.8 libffi8 libdwarf1 libelf1 libgtk-3-0\n"
          "          libprotobuf32 libssl3\n";
  return text;
}

} // namespace

class LinuxPlatform : public CatBuild::Platform {
public:
  std::vector<CatBuild::Target> GetTargets(const CatBuild::Host &host) override {
    std::vector<CatBuild::Target> targets;
    for (const std::string &arch : kArchitectures) {
      CatBuild::Target t;
      t.Architecture = arch;
      t.DisplayName = "Linux " + arch;
      // Either renderer; scripts are compiled by the editor, so only for the computer it runs on.
      t.Renderers = {"Vulkan", "OpenGL"};
      t.Scripts = host.OS == "Linux" && host.Architecture == arch;
      t.Requirements = {"Linux " + arch + " with glibc", "A Vulkan 1.3 or OpenGL 4.5 GPU (the project's renderer)"};
      std::error_code ec;
      if (host.OS == "Linux" && host.Architecture == arch) {
        t.DisplayName += " (this computer)";
        t.Available = fs::exists(host.EngineBuild / "CatRuntime/CatRuntime", ec);
        t.Unavailable = "the player isn't built (cmake --build build --target CatRuntime)";
      } else {
        t.Available = false;
        for (const fs::path &dir : RuntimeFolders(arch))
          t.Available |= Complete(RuntimeFolderBinaries(dir));
        t.Unavailable = "no Linux " + arch + " runtime: put the engine's Linux " + arch +
                        " binaries in CatBuild-Linux's Runtime/linux-" + arch + " (see its README)";
      }
      if (t.Available)
        t.Unavailable.clear();
      // The same, as a dedicated server: headless, so any renderer (none is used).
      CatBuild::Target server = t;
      server.Device = kServerDevice;
      server.DisplayName = "Linux " + arch + " dedicated server" + (host.OS == "Linux" && host.Architecture == arch ? " (this computer)" : "");
      server.Renderers = {};
      server.Requirements = {"Linux " + arch + " with glibc", "No GPU or display (headless)"};
      targets.push_back(std::move(t));
      targets.push_back(std::move(server));
    }
    return targets;
  }

  CatBuild::Result Build(const CatBuild::Request &request) override {
    CatBuild::Result result;
    auto fail = [&](const std::string &why) {
      result.Succeeded = false;
      result.Error = why;
      return result;
    };
    auto step = [&](const std::string &what) {
      if (request.Step)
        request.Step(what);
    };
    const std::string arch = request.Architecture.empty() ? kArchitectures.front() : request.Architecture;
    if (std::find(kArchitectures.begin(), kArchitectures.end(), arch) == kArchitectures.end())
      return fail("Linux builds are x86_64 or aarch64, not " + arch);
    const bool native = IsNative(request, arch);
    const bool server = request.Device == kServerDevice;
    if (!request.Device.empty() && !server)
      return fail("Linux builds are for any device or a dedicated server (\"" + kServerDevice + "\"), not " + request.Device);

    // ---- What goes in: everything must be there before anything is written ----
    std::string error;
    const Binaries binaries = FindBinaries(request, arch, error);
    if (binaries.Runtime.empty())
      return fail(error);
    const bool hasScripts = !request.ScriptsLibrary.empty();
    if (hasScripts && !native)
      // The scripts are built by the editor's compiler, for the editor's computer.
      return fail("the scripts can only be built for Linux " + arch + " on Linux " + arch +
                  " for now (this computer is " + request.HostOS + " " + request.HostArchitecture + ")");

    // ---- Shaders: compiled now, into the executable (a server draws nothing: none) ----
    CatEngine::ShaderPack::Pack pack;
    if (!server) {
      step("Compiling shaders");
      const ShaderReport shaders = CompileShaders(request, pack);
      if (!shaders.Error.empty())
        return fail(shaders.Error);
      result.Notes.push_back(std::to_string(shaders.Compiled) + " shader stages compiled into the game (" +
                             std::to_string(request.Shaders.size()) + " shaders, " +
                             std::to_string(pack.Files.size()) + " shader files)");
      for (const std::string &skipped : shaders.Skipped)
        result.Notes.push_back("Shader left out (it doesn't compile): " + skipped);
    }

    // ---- The folder: a fresh one (only ever replacing a previous build) ----
    std::error_code ec;
    const fs::path folder = request.OutputDirectory / (server ? request.Name + "-Server" : request.Name);
    // (A server's settings, as its owner edited them, outlive the build they came with.)
    std::string keptServerConfig;
    if (server && fs::exists(folder / "server.yaml", ec))
      keptServerConfig = ReadText(folder / "server.yaml");
    if (fs::exists(folder, ec)) {
      if (!fs::exists(folder / "CatGame.yaml", ec) && !fs::is_empty(folder, ec))
        return fail(folder.string() + " already exists and isn't a game build: pick another folder");
      fs::remove_all(folder, ec);
      if (ec)
        return fail("couldn't replace the previous build: " + ec.message());
    }

    const fs::path executable = folder / "bin" / request.Name;
    try {
      size_t files = 0;
      // The player and its libraries.
      step("Copying the player");
      fs::create_directories(folder / "bin");
      fs::create_directories(folder / "lib");
      fs::copy_file(binaries.Runtime, executable);
      fs::copy_file(binaries.EngineLibrary, folder / "lib" / binaries.EngineLibrary.filename());
      fs::copy_file(binaries.ScriptCoreLibrary, folder / "lib/libCatScriptCore.so");
      files += 3;
      // The physics engines (their manifests and libraries; not the test program).
      if (fs::exists(binaries.PhysicsDirectory, ec))
        CopyTree(binaries.PhysicsDirectory, folder / "bin/Physics",
                 [](const fs::path &rel, bool dir) {
                   const std::string ext = rel.extension().string();
                   return dir || (ext != ".physics" && ext != ".so");
                 },
                 files);

      // The engine's resources: not the editor's tools, nor the shader sources (in the executable).
      step("Copying the engine's resources");
      CopyTree(request.EngineRoot / "Resources", folder / "Resources",
               [](const fs::path &rel, bool) {
                 const fs::path first = *rel.begin();
                 return first == "Tools" || first == "Shader" || rel.filename().string().ends_with("~");
               },
               files);
      // The script core's headers: only their type names are read (so they aren't taken for
      // scripts).
      CopyTree(request.ScriptCoreHeaders, folder / "ScriptCore",
               [](const fs::path &rel, bool dir) { return !dir && rel.extension() != ".h" && rel.extension() != ".hpp"; },
               files);

      // The game: its project file and assets, without the scripts' sources (they're built),
      // caches or editor state. Other sources stay: a package's native code (.cc / .c) is
      // built where the game runs.
      step("Copying the game's assets");
      fs::create_directories(folder / "Game");
      fs::copy_file(request.ProjectFile, folder / "Game" / request.ProjectFile.filename());
      const fs::path assetsRelative = fs::relative(request.AssetDirectory, request.ProjectDirectory);
      CopyTree(request.AssetDirectory, folder / "Game" / assetsRelative,
               [](const fs::path &rel, bool dir) {
                 for (const auto &part : rel)
                   if (part.string().starts_with(".")) // .capy .cache .clangd .editor .build
                     return true;
                 if (dir)
                   return false;
                 const std::string ext = rel.extension().string();
                 const std::string file = rel.filename().string();
                 return ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".tmp" || file == "compile_commands.json" ||
                        file.ends_with("~");
               },
               files);
      if (hasScripts) {
        fs::copy_file(request.ScriptsLibrary, folder / "Game/Scripts.so"); // (not stripped: its classes are read from its debug info)
        ++files;
      }

      // Smaller: the engine's and the physics engines' debug information left out. Before the
      // shaders go into the executable: strip drops what follows its last section.
      if (request.Release) {
        step("Stripping debug information");
        std::vector<fs::path> stripped = {executable, folder / "lib" / binaries.EngineLibrary.filename()};
        if (fs::exists(folder / "bin/Physics", ec))
          for (const auto &entry : fs::directory_iterator(folder / "bin/Physics"))
            if (entry.path().extension() == ".so")
              stripped.push_back(entry.path());
        const fs::path strip = FindStrip(request, arch);
        size_t done = 0;
        for (const fs::path &binary : stripped)
          done += !strip.empty() && Run(strip, {"--strip-debug", binary.string()}) ? 1 : 0;
        result.Notes.push_back(done == stripped.size()
                                   ? "Debug information stripped (" + strip.filename().string() + ")"
                                   : "Couldn't strip debug information (no strip or llvm-strip for " + arch + "): the build is larger");
      }

      // The shaders, into the executable.
      if (!server) {
        step("Building the shaders into the executable");
        if (!CatEngine::ShaderPack::AppendTo(executable, pack))
          return fail("couldn't write the shaders into " + executable.string());
      }

      // How it's found and started.
      step("Writing the launcher");
      std::string manifest;
      manifest += "# Written by CatEngine's Build (Linux " + arch + (server ? ", dedicated server" : "") +
                  "): what the player plays, and where everything is.\n";
      manifest += "Name: \"" + request.Title + "\"\n";
      manifest += "Project: Game/" + request.ProjectFile.filename().string() + "\n";
      if (hasScripts)
        manifest += "Scripts: Game/Scripts.so\n";
      manifest += "ScriptCore: lib/libCatScriptCore.so\n";
      manifest += "ScriptCoreHeaders: ScriptCore\n";
      WriteText(folder / "CatGame.yaml", manifest);
      if (server) {
        WriteText(folder / request.Name, ServerLauncherScript(request.Title, request.Name));
        WriteText(folder / "server.yaml", keptServerConfig.empty() ? DefaultServerConfig(request.Name) : keptServerConfig);
        WriteText(folder / "README.txt", ServerReadme(request.Title, request.Name));
        result.Notes.push_back(keptServerConfig.empty() ? "A dedicated server: its settings are in server.yaml"
                                                        : "A dedicated server: server.yaml kept from the previous build");
      } else {
        WriteText(folder / request.Name, LauncherScript(request.Title, request.Name));
        WriteText(folder / "README.txt", Readme(request.Title, request.Name, request.HostOS == "Windows"));
      }
      MakeExecutable(executable);
      MakeExecutable(folder / request.Name);
      if (request.HostOS == "Windows")
        result.Notes.push_back("Built on Windows: on Linux, chmod +x " + request.Name + " bin/" + request.Name +
                               " (or copy it there in an archive that keeps permissions)");
      result.Notes.push_back(std::to_string(files) + " files copied");
    } catch (const std::exception &e) {
      return fail(std::string("couldn't write the build: ") + e.what());
    }

    result.Succeeded = true;
    result.Folder = folder;
    if (native)
      result.Launcher = folder / request.Name; // (it runs here)
    return result;
  }
};

} // namespace CatBuildLinux

CATBUILD_DECLARE_PLATFORM(CatBuildLinux::LinuxPlatform)
