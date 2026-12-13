#pragma once

// Many files hashed at once (RuneFoundry's Hashing.Sha256Files). A file's hash depends on no other file's, so this is
// one place where going wide costs nothing: RuneFoundry measured the whole installed game, 2,518 MB in 1,952 files, at
// 3,007 ms one at a time and 418 ms this way, which is the difference between Verify feeling broken and instant.

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace pfe::mods {

// Lowercase hex by the path given (a path given twice is hashed once). A file that cannot be read is left out rather
// than failing the rest: every caller has something better to say about a missing file. Callers keep their own order
// by looking results up, so what they report does not depend on which thread finished first.
std::map<std::filesystem::path, std::string> sha256Files(const std::vector<std::filesystem::path>& files);

}  // namespace pfe::mods
