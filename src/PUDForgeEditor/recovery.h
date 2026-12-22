#pragma once
// Copies of the maps with unsaved changes, so that a crash, a power loss or a forced restart costs a moment's work and
// not an evening's. The program writes one while it runs and takes it away when the map is saved or closed; what is
// still there at a start is what the last run did not get to save. The user's own file is never written.
//
// A copy is two files in one folder: <key>.pud, the map, and <key>.json, what it is a copy of. The .json is written
// last and removed first: a .pud with no .json is a copy that was cut off, and nothing offers it.
//
// Two PUDForges can run at once and share the folder. Each has a session, whose name starts its copies' keys, and holds
// <session>.lock while it runs: the system lets go of the lock however the program ends, so a copy whose session is
// still locked belongs to a program at work, not to a crash.

#include <cstdint>
#include <filesystem>
#include <memory>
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

class RecoverySession {
public:
    // Makes the folder and takes the lock.
    RecoverySession(const std::filesystem::path& folder, int64_t now);
    ~RecoverySession();
    RecoverySession(const RecoverySession&) = delete;
    RecoverySession& operator=(const RecoverySession&) = delete;
    std::string newKey();

private:
    struct Lock;
    friend bool recoveryInUse(const std::filesystem::path& folder, const std::string& key);
    std::filesystem::path file_;
    std::string name_;
    int count_ = 0;
    std::unique_ptr<Lock> lock_;
};
// Whether the program that wrote the copy still runs.
bool recoveryInUse(const std::filesystem::path& folder, const std::string& key);
// Writes the copy (the one with this key before it goes). False: `error` says why, and the copy before stays.
bool writeRecovery(const std::filesystem::path& folder, const RecoveryCopy& copy, std::string_view map, std::string& error);
// The whole copies in the folder, oldest first (none when there is no folder).
std::vector<RecoveryCopy> recoveryCopies(const std::filesystem::path& folder);
// The map of a copy; empty when it cannot be read.
std::string readRecovery(const std::filesystem::path& folder, const std::string& key);
void removeRecovery(const std::filesystem::path& folder, const std::string& key);

}  // namespace pfe
