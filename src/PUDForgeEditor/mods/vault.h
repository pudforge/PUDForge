#pragma once

// The backup vault's layout and where it is (RuneFoundry's BackupVault): the stock copy of every game file a mod
// displaced, the installed packages, and state.json.
//
// PUDForge keeps RuneFoundry's vault where it is, by the same names: a user's mods installed with RuneFoundry show in
// PUDForge, and two vaults over one game folder would each back up the other's files as originals (docs/MOD_PROJECTS.md
// 3.4). It mirrors x86/Data, so copying originals/ over the game's Data folder restores a clean install by hand.
// What goes in and out of it is install_apply.*'s to decide; these are the moves themselves.

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace pfe::mods {

struct Vault {
    static constexpr const char* kFolderName = "RuneFoundry";
    // What the loader was called before RuneFoundry: a name on disk, kept whatever the code is called.
    static constexpr const char* kFormerFolderName = "War2ModLoader";
    // The named mutex both programs take before an apply, so they never apply at once.
    static constexpr const char* kMutexName = "Global\\RuneFoundry.Vault";

    std::filesystem::path root;

    std::filesystem::path originalsRoot() const { return root / "originals"; }
    std::filesystem::path packagesRoot() const { return root / "packages"; }
    std::filesystem::path statePath() const { return root / "state.json"; }
    // The game's executable as it was before the loader first changed anything.
    std::filesystem::path executablePath() const { return root / "executable" / "Warcraft II.exe"; }

    // Where a stock file is kept; empty, with `error`, when the path is not safe.
    std::filesystem::path originalPath(std::string_view relativePath, std::string& error) const;
    // The kept stock copy, when there is one.
    std::optional<std::filesystem::path> originalFile(std::string_view relativePath) const;
    // A mod's package in the vault; empty when the id is not a valid mod id.
    std::filesystem::path packagePath(std::string_view modId) const;

    // The game's own copy of a file: the vault's, if a mod displaced it, else the game folder's (`gameData`, the
    // install's x86/Data). Reading the game folder directly would show one mod's work while another is applied.
    std::filesystem::path stockFile(const std::filesystem::path& gameData, std::string_view relativePath) const;

    // originals/ and packages/, made when missing (RuneFoundry made them whenever it opened a vault).
    bool ensureFolders(std::string& error) const;

    bool hasOriginal(std::string_view relativePath) const { return originalFile(relativePath).has_value(); }
    // Copies a stock file in, unless a copy is kept already: a second mod displacing the same file must not replace
    // the stock copy with the first mod's output. Through a new file and a rename, so a cut-off copy never counts.
    bool storeOriginal(std::string_view relativePath, const std::filesystem::path& gameFile, std::string& error) const;
    // Puts the kept copy back over `gameFile` (through a new file beside it and a rename).
    bool restoreOriginal(std::string_view relativePath, const std::filesystem::path& gameFile, std::string& error) const;
    std::optional<std::string> originalSha(std::string_view relativePath) const;
    // Drops a kept copy once no mod displaces that path, and the folders that leaves empty.
    bool forgetOriginal(std::string_view relativePath, std::string& error) const;

    // The vault's own copy of a package, so the user's file can move or be deleted.
    bool importPackage(std::string_view modId, const std::filesystem::path& source, std::string& error) const;
    bool removePackage(std::string_view modId) const;

    bool hasExecutable() const;
    // Keeps the executable as it was, once: never replaced afterwards.
    bool storeExecutable(const std::filesystem::path& source, std::string& error) const;

    // Whether this program can still change what is in the vault. It can lose that: everything a run with
    // administrator rights makes under ProgramData belongs to Administrators and is read-only to everyone else, and
    // putting a mod away means deleting a kept original, not only reading it. Making a new file is not the test
    // (ProgramData lets anyone add one); opening the state file and a kept original for writing is. A file in use
    // says nothing about rights and passes.
    bool canWrite(std::string& error) const;
    // The kept originals' size in bytes.
    unsigned long long originalsSize() const;
};

// Which folder under `sharedFolder` (ProgramData) holds the vault: RuneFoundry, unless only the former name exists,
// because a vault made under it holds the only copies of the files an applied mod displaced.
std::filesystem::path chooseVaultRoot(const std::filesystem::path& sharedFolder, const std::function<bool(const std::filesystem::path&)>& exists);

// ProgramData's vault on Windows (%ProgramData%\RuneFoundry); empty elsewhere, where nothing installs into a game.
std::filesystem::path defaultVaultRoot();

}  // namespace pfe::mods
