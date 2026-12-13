#pragma once

// The one thing two programs must not do at once (RuneFoundry's VaultLock). PUDForge, RuneFoundry while it is still
// installed, and the elevated helper share one vault, one state.json and one game folder. An apply moves the game's
// files into the vault and a mod's into their place, and a second apply over the same half-finished state can back
// up a mod's file as though it were the game's, after which removing the mod restores the wrong bytes with no copy
// left to fix it. So an apply holds a machine-wide lock for its few seconds, and a second caller is told to wait.
//
// On Windows it is RuneFoundry's own named mutex (Vault::kMutexName, "Global\" so it holds across sessions and
// elevation), so PUDForge and RuneFoundry never apply at once. Elsewhere a locked file in the temporary folder.
// It is not reentrant across threads and is released by the thread that took it.

#include <string>

#include "mods/vault.h"

namespace pfe::mods {

class VaultLock {
public:
    // What to tell someone who could not get in.
    static constexpr const char* kBusyMessage = "Another program is applying a mod right now. Wait for it to finish and try again.";

    // Waits up to `timeoutMs` for the other program, then gives up rather than hanging. `name`: tests use one of their
    // own. A lock left by a program that died mid-apply is taken (the vault may be half-written then, and the caller is
    // the one who can repair it); a system with no lock at all works as one program did.
    explicit VaultLock(int timeoutMs, const char* name = Vault::kMutexName);
    ~VaultLock();
    VaultLock(const VaultLock&) = delete;
    VaultLock& operator=(const VaultLock&) = delete;

    bool acquired() const { return held_; }

private:
    [[maybe_unused]] void* handle_ = nullptr;  // Windows: the mutex
    [[maybe_unused]] int fd_ = -1;             // elsewhere: the lock file
    bool held_ = false;
};

}  // namespace pfe::mods
