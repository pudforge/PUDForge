#pragma once

// What a Mod Project tab does that has no window in it (docs/MOD_PROJECTS.md 3.5 and 3.7; StarDraft's PRJ-6 to PRJ-8,
// PRJ-84 to PRJ-86, PRJ-95 to PRJ-104): which project a path means, opening one with the upgrade question, making a
// new one, importing a RuneFoundry project or a .w2mod into a new one, and the rows of the Files workspace. The app
// (PUDForgeApp/mods/) asks the questions and shows the pages; the rules are here, so they have tests
// (Tests/test_mod_project.cpp).

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "mods/mod_project.h"
#include "mods/project_migrations.h"
#include "mods/vault.h"

namespace pfe::mods {

// ------------------------------------------------------------------ paths

// The extensions, in any case.
bool isProjectFile(const std::filesystem::path& path);
bool isModPackageFile(const std::filesystem::path& path);
// The .w2proj a path means: the file itself, or the one .w2proj in a folder. False with `error` when there is none,
// or a folder has more than one (which one would be a guess).
bool findProjectFile(const std::filesystem::path& pathOrFolder, std::filesystem::path& project, std::string& error);

// The index of the open document that is the project `file` (`open`: each open tab's path), or -1: opening a project
// that is open already shows its tab (PRJ-73, SHL-48), whether it was named by its file or its folder.
int openDocumentOf(const std::vector<std::string>& open, const std::filesystem::path& file);

// ------------------------------------------------------------------ open

// Opens a project of any release (RuneFoundry's rule, 3.5): a current one at once; an older one only after `askUpgrade`
// says yes, which writes it upgraded and keeps "<name>.w2proj.<old>.bak" (`backup`); a newer one never. `declined`:
// the user said no to the upgrade, and nothing was written.
bool openProject(const std::filesystem::path& file, const std::function<bool(const ProjectUpgradeCheck&)>& askUpgrade, ModProject& out,
                 std::filesystem::path& backup, bool& declined, std::string& error);

// ------------------------------------------------------------------ new

// PRJ-7 for a mod project: a name that is not empty, has none of \ / : * ? " < > |, does not end in a space or a dot
// (Windows drops them) and is not a device name. Empty: the name is fine.
std::string projectNameProblem(const std::string& name);

struct NewProjectChoice {
    std::string name;
    std::string id;      // empty: suggestModId(name)
    std::string author;
    std::filesystem::path location;  // the folder the project's folder is made in
};
// What the New page shows before Create (PRJ-86): the folder it makes and each file in it, with what it is.
struct PlannedFile {
    std::string path;  // relative to the location, forward slashes
    std::string what;  // English, as pfe::tr takes it
    bool folder = false;
};
struct NewProjectPlan {
    std::filesystem::path folder, projectFile, contentFolder;
    std::vector<PlannedFile> files;
    std::string problem;  // the first problem, English; empty: Create can make it
};
// `<location>/<name>/<name>.w2proj` and `<name>-content/`. The folder must not exist, or be empty.
NewProjectPlan planNewProject(const NewProjectChoice& choice);
bool createNewProject(const NewProjectChoice& choice, ModProject& out, std::string& error);

// ------------------------------------------------------------------ import

// A new project from a RuneFoundry project (any release) or from a .w2mod. The source is only read (PRJ-99): a .w2proj
// is loaded and upgraded in memory and its content folder copied; a .w2mod's payload is extracted with its hashes
// checked.
enum class ImportKind { Project, Package };
enum class ImportPartId { Details, Files, Rules, Cover };
struct ImportPart {
    ImportPartId id = ImportPartId::Details;
    std::string name;    // English
    std::string what;    // what it holds ("12 files"), English
    bool available = true;  // false: the source has none; `why` says so (PRJ-97's None)
    std::string why;
    bool selected = true;   // the user can leave a part out (PRJ-98)
};
struct ImportScan {
    ImportKind kind = ImportKind::Project;
    std::filesystem::path source;
    std::string name, id, author, version, description, website;
    std::string release;  // the format release the source was written by ("0.6.5-alpha"); empty: 0.6.2 or earlier
    std::vector<ImportPart> parts;
};
bool scanImport(const std::filesystem::path& source, ImportScan& out, std::string& error);
// Makes the project `target` describes from the parts selected in `scan`. `report` lists what came over and what did
// not, with the reason (PRJ-103), English.
bool importProject(const ImportScan& scan, const NewProjectChoice& target, ModProject& out, std::vector<std::string>& report, std::string& error);

// ------------------------------------------------------------------ details

// The Project workspace's fields: a working copy until Apply writes the .w2proj.
struct ProjectDetails {
    std::string name, version, author, id, website, description, previewImage;
    bool operator==(const ProjectDetails& o) const;
    bool operator!=(const ProjectDetails& o) const { return !(*this == o); }
};
ProjectDetails detailsOf(const ModProject& project);
void setDetails(ModProject& project, const ProjectDetails& details);
// What a build would refuse in the details (ModManifest::validateMetadata's), English, one line each.
std::vector<std::string> detailsProblems(const ProjectDetails& details);
// The cover picture as the project file keeps it: a file beside the project, copied in as "cover.<ext>" when it is
// elsewhere. False with `error` when it cannot be copied.
bool adoptCover(const ModProject& project, const std::filesystem::path& picture, std::string& relative, std::string& error);

// ------------------------------------------------------------------ files

// A row of the Files workspace: a game path that the game has, the project has, or both.
struct ProjectFile {
    std::string path;          // relative to x86/Data, forward slashes
    bool inGame = false;       // the game ships it (the vault's original counts)
    bool inMod = false;        // the project has its own copy
    long long gameSize = -1, modSize = -1;
};
// Every file of the game's data folder (`gameData`, the install's x86/Data; empty: none) and of the project's content
// folder, one row each, sorted without case.
std::vector<ProjectFile> listProjectFiles(const ModProject& project, const std::filesystem::path& gameData);
// The rows that hold every word of `filter` in their path (any case), and with `onlyMod` only the project's ("In
// this mod").
std::vector<ProjectFile> filterProjectFiles(const std::vector<ProjectFile>& rows, const std::string& filter, bool onlyMod);
// What kind of file a path is, by its extension, English: "Picture", "Table", "Sound", "Map", "Movie", "Text", "Data".
std::string fileKindOf(const std::string& path);
// The file a preview reads for a path: the project's copy, else the game's own (the vault's original before the game
// folder's, never another mod's). Empty when neither has it.
std::filesystem::path previewSource(const ModProject& project, const std::filesystem::path& gameData, const Vault* vault, const std::string& path);

// The game's install root that holds x86/Data, from any folder at or under it (the data folder PUDForge uses, an
// Art/hd folder). Empty when there is none.
std::filesystem::path findGameRoot(const std::filesystem::path& from);

}  // namespace pfe::mods
