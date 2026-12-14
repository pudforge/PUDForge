// Save and Test (docs/MOD_PROJECTS.md 3.10; RuneFoundry's F5): the project built into a folder of this run's own, then
// handed to the Mods window's work: added to the library, made the one mod played, applied (with Windows' permission
// when the game folder needs it), and the game started straight into the mission the Campaign workspace shows. The
// watcher follows the start as it does Play's. Ctrl+F5: F5 is Mirror Left and Right.

#include <cstdlib>

#include "app_commands.h"
#include "dialogs.h"
#include "mods/mods_app.h"
#include "mods/project_tab.h"
#include "text.h"
#include "ui_text.h"

namespace pfapp {
namespace fs = std::filesystem;

namespace {

Document* testableProject() {
    Document* d = app().activeDoc();
    return d && d->project && !d->project->building ? d : nullptr;
}

void saveAndTest() {
    Document* d = testableProject();
    if (!d) return;
    if (app().settingsOff) return;  // (a snapshot never starts the game)
    if (gameRunning())
        return message(pfe::tr(L"Save and test"), pfe::tr(L"Warcraft II is running. Close the game first: the files a mod replaces are in use while it runs."));
    std::error_code ec;
    const fs::path folder = fs::temp_directory_path(ec) / "PUDForge" / "test";
    fs::create_directories(folder, ec);
    const auto& p = d->project->project;
    const std::string id = p.id.empty() ? std::string("test") : p.id;
    const std::string dest = utf8Of(folder / pathOf(id + ".w2mod"));
    const std::string scenario = d->project->testScenario;
    buildProjectTo(*d, dest, [scenario](const std::string& built) { startModTest(pathOf(built), scenario); });
}

void addTestCommands() {
    defineCommand("project.test", "Save and &test", "File", {"Ctrl+F5"}, saveAndTest, [] { return testableProject() != nullptr; });
    commandWhyNot("project.test", [] { return std::string("Open a mod project first"); });
}

MoreCommands reg(addTestCommands);

}  // namespace

}  // namespace pfapp
