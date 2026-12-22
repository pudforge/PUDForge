#pragma once
// Copies of the maps with unsaved changes, so that a crash, a power loss or a forced restart costs a moment's work and
// not an evening's. The program writes one while it runs and takes it away when the map is saved or closed; what is
// still there at a start is what the last run did not get to save. The user's own file is never written.
//
// A copy is two files in one folder: <key>.pud, the map, and <key>.json, what it is a copy of. The .json is written
// last and removed first: a .pud with no .json is a copy that was cut off, and nothing offers it.

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace pfe {

struct RecoveryCopy {
    std::string key;
    std::string path;  // the map's own file, UTF-8; empty: it was never saved
    std::string name;  // what its tab said
    int64_t time = 0;  // seconds since 1970
};

// A key no other copy has: the time and a count.
std::string newRecoveryKey(int64_t now);
// Writes the copy (the one with this key before it goes). False: `error` says why, and the copy before stays.
bool writeRecovery(const std::filesystem::path& folder, const RecoveryCopy& copy, std::string_view map, std::string& error);
// The whole copies in the folder, oldest first (none when there is no folder).
std::vector<RecoveryCopy> recoveryCopies(const std::filesystem::path& folder);
// The map of a copy; empty when it cannot be read.
std::string readRecovery(const std::filesystem::path& folder, const std::string& key);
void removeRecovery(const std::filesystem::path& folder, const std::string& key);

}  // namespace pfe
