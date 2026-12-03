# CatBuild-Linux

[CatEngine](https://github.com/Anythingsoup01/CatEngine-CPP)'s Linux build platform: what
**File > Build Game > Linux** makes a game with. It's a shared library the editor loads, like
the physics engines in CatPhysics, and it builds and runs on Linux and Windows hosts.

Each operating system a game can be built for is a build platform of its own, in a repository of
its own (`CatBuild-<Platform>`). The interface they share is in the engine:
`CatEngine/Build/BuildPlatformAPI.h` (standard library only).

## What it makes

```
<Output>/<Name>/
  <Name>             the launcher: ./<Name> plays it
  CatGame.yaml       what the player reads to find everything below
  README.txt         how to run it, and the system packages it needs
  bin/<Name>         the player, with every shader the game uses compiled into it
  bin/Physics/       the physics engines
  lib/               the engine and the script core
  Resources/         the engine's fonts, icons... (not its shader sources: they're in bin/<Name>)
  ScriptCore/        the script core's headers (only their type names are read)
  Game/              the project: its .catproj and assets, less script sources, caches and editor
                     state (packages' native sources, .cc / .c, stay: they're built where it runs)
  Game/Scripts.so    the scripts, built
```

Architectures: `x86_64` and `aarch64`.

### Dedicated servers

Each architecture has a second target, the **dedicated server** (device `Server`): the same game
with no window, for a machine or host you run (no GPU, display, Steam account or relay). It goes
into `<Output>/<Name>-Server/`, beside the game's own build, without shaders (nothing is drawn):

```
<Output>/<Name>-Server/
  <Name>             the launcher: ./<Name> starts the server (CatRuntime --server-config server.yaml)
  server.yaml        Port, MaxClients, TickRate, Scene, Headless (kept when it's built again)
  README.txt         running it, as a systemd service too, and the packages it needs
  ...                the rest as above
```

From the command line: `CatEditor Game.catproj --build Linux --device Server [--arch x86_64] [--out DIR]`.
Players connect to its address (`Network::Connect("host:port")`, or the game's `--connect host:port`).

## Shaders in the executable

The editor gathers the exact GLSL of every shader the game compiles: the engine's 2D shaders,
its mesh and shadow shaders, and each `.catshader` in the project, packages' included. It also
gathers every file in the engine's `Resources/Shader`. This platform compiles each stage to
SPIR-V with shaderc, using the options the engine compiles with:
- Vulkan 1.3.
- Optimized for speed, unless the engine it ships is a debug build.

The pack is appended to the player executable after it's stripped (`CatEngine/Build/ShaderPack.h`
has the format). When the game starts, the engine reads the pack back. A stage whose GLSL is in
the pack isn't compiled again, and shader files are read from the pack, not from disk. A shader
the game makes while it runs is still compiled then.

How shader errors are handled:
- One of the engine's own shaders that doesn't compile fails the build.
- A project's shader that doesn't compile is left out, with a note in the Console. It fails when
  the game uses it, as it would in the editor.

## Building for this computer, and for another

**For the computer it runs on** (Linux, same architecture), it takes the editor's own player,
engine, script core and physics engines, and the scripts the editor built.

**For another computer** (from Windows, or `aarch64` from `x86_64`), it needs the engine's Linux
binaries for that architecture in a runtime folder. It looks in
`Runtime/linux-<arch>/` beside this library, or in `$CATBUILD_LINUX_RUNTIME/linux-<arch>/`:

```
Runtime/linux-x86_64/
  bin/CatRuntime
  bin/Physics/        *.physics, *.so
  lib/libCatEngine.so
  lib/libCatScriptCore.so
```

Copy those from a Linux build of CatEngine: `build/CatRuntime/CatRuntime`, `build/Physics/`,
`build/CatEngine/libCatEngine.so` and `build/CatScriptCore/libCatScriptCore.so`.

Two limits when building for another computer:
- Scripts are compiled by the editor, for the editor's computer, so a project with scripts can't
  be built for another one yet.
- Built on Windows, the launcher and player have no Unix permissions. On Linux, run
  `chmod +x <Name> bin/<Name>`, or move the folder in an archive that keeps permissions.

Debug information is stripped with `strip` (for this computer's architecture), `llvm-strip`, or
`<arch>-linux-gnu-strip`, whichever is found first. With none, the build is just larger.

## Building it

CatHub installs it with an engine: tick it when installing a version, or add it on the
version's page. It's built against that engine into `<engine>/build/BuildPlatforms/Linux/bin`,
with its manifest `Linux.catbuild`, and shows in the editor's Build panel while it's flagged
Visible there.

By hand (working on it):

```sh
cmake -B build -DCATENGINE_SOURCE_DIR=<CatEngine>/CatEngine/src
cmake --build build
```

Then point the editor at it: `CE_BUILD_PLATFORMS_PATH=<here>/build/BuildPlatforms`.

It needs shaderc:
- **Linux:** the `shaderc` package (Arch: `pacman -S shaderc`).
- **Windows:** the Vulkan SDK, which has `shaderc_combined`.
