// The game and the vault the Mods window works on. The install is looked for where the user already pointed
// PUDForge (the game data, the Remastered artwork: project_tab.cpp's remasteredRoot), then where the vault says it
// was last used, then where Battle.net puts it; the Mods window can choose another, kept in the settings.

#include <cstdlib>

#include "app.h"
#include "mods/mods_app.h"
#include "mods/project_tab.h"
#include "text.h"
#include "ui_text.h"

namespace pfapp {
namespace fs = std::filesystem;
namespace mods = pfe::mods;

namespace {

bool tryRoot(const fs::path& root, mods::GameFolder& out) {
    if (root.empty()) return false;
    std::string ignored;
    return mods::GameFolder::open(root, out, ignored);
}

}  // namespace

pfe::mods::Vault modVaultInUse() {
    mods::Vault v;
    if (app().settingsOff) {
        // A snapshot never reads the user's vault: its own, or one that is not there (an empty library).
        const char* given = std::getenv("PUDFORGE_MOD_VAULT");
        v.root = given && *given ? pathOf(given) : fs::temp_directory_path() / "pudforge-snapshot-no-vault";
        return v;
    }
    v.root = mods::defaultVaultRoot();
    return v;
}

bool modGame(pfe::mods::GameFolder& out, std::string& why) {
    if (app().settingsOff) {
        const char* given = std::getenv("PUDFORGE_MOD_GAME");
        if (given && *given && tryRoot(pathOf(given), out)) return true;
        why = narrow(pfe::tr(L"No Warcraft II Remastered install was found"));
        return false;
    }
    if (tryRoot(pathOf(app().text("Mods/GameRoot")), out)) return true;
    if (tryRoot(remasteredRoot(), out)) return true;
    // Where RuneFoundry last applied a mod: the install the vault's originals belong to.
    {
        mods::InstallState state;
        std::string error;
        const mods::Vault v = modVaultInUse();
        std::error_code ec;
        if (fs::exists(v.statePath(), ec) && mods::InstallState::load(v.statePath(), state, error) && tryRoot(pathOf(state.gameRoot), out))
            return true;
    }
#ifdef _WIN32
    for (const char* p : {"C:/Program Files (x86)/Warcraft II Remastered", "C:/Program Files/Warcraft II Remastered"})
        if (tryRoot(fs::path(p).make_preferred(), out)) return true;
#endif
    why = narrow(pfe::tr(L"No Warcraft II Remastered install was found. Choose its folder (the one with x86 in it)."));
    return false;
}

void setModGame(const std::filesystem::path& root) { app().setText("Mods/GameRoot", utf8Of(root)); }

}  // namespace pfapp
