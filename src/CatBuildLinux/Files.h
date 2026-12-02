#pragma once

// Files and programs, the same on a Linux or a Windows host.

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace CatBuildLinux {

namespace fs = std::filesystem;

// Copies `from` into `to`, less what `skip` says (given the path relative to `from`, and whether
// it's a folder). Counts the files copied into `files`.
void CopyTree(const fs::path &from, const fs::path &to, const std::function<bool(const fs::path &, bool)> &skip,
              size_t &files);

void WriteText(const fs::path &path, const std::string &text);
std::string ReadText(const fs::path &path);
// rwxr-xr-x. (Nothing on a Windows host: the files keep no Unix permissions there; see the
// README.)
void MakeExecutable(const fs::path &path);

// A program on the PATH (with PATHEXT's extensions on Windows), or empty.
fs::path FindProgram(const std::string &name);
// Runs `program` with `arguments` (each quoted), its output dropped. True when it exits 0.
bool Run(const fs::path &program, const std::vector<std::string> &arguments);

// This library's own file (where its Runtime/ templates are looked for).
fs::path OwnLibrary();

} // namespace CatBuildLinux
