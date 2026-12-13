#include "mods/project_doc.h"

#include <algorithm>
#include <cctype>

#include "file_write.h"
#include "mods/mod_manifest.h"
#include "mods/mod_package.h"
#include "mods/path_safety.h"

namespace fs = std::filesystem;

namespace pfe::mods {
namespace {

std::string lowerExt(const fs::path& p) {
    std::string e = pathUtf8(p.extension());
    for (char& c : e) c = char(std::tolower(static_cast<unsigned char>(c)));
    return e;
}

std::string plural(size_t n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

bool folderEmptyOrMissing(const fs::path& folder) {
    std::error_code ec;
    if (!fs::exists(folder, ec)) return true;
    return fs::is_directory(folder, ec) && fs::is_empty(folder, ec);
}

// Every regular file under `root` as a game path.
std::vector<std::pair<std::string, long long>> filesUnder(const fs::path& root) {
    std::vector<std::pair<std::string, long long>> out;
    std::error_code ec;
    if (root.empty() || !fs::is_directory(root, ec)) return out;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_regular_file(e2)) continue;
        const std::string rel = normalizePath(pathUtf8(it->path().lexically_relative(root)));
        std::string why;
        if (isSafeRelativePath(rel, why)) out.push_back({rel, (long long)it->file_size(e2)});
    }
    return out;
}

}  // namespace

// ------------------------------------------------------------------ paths

bool isProjectFile(const fs::path& path) { return lowerExt(path) == ModProject::kExtension; }
bool isModPackageFile(const fs::path& path) { return lowerExt(path) == ModPackage::kExtension; }

bool findProjectFile(const fs::path& pathOrFolder, fs::path& project, std::string& error) {
    std::error_code ec;
    if (fs::is_regular_file(pathOrFolder, ec)) {
        if (!isProjectFile(pathOrFolder)) return error = pathUtf8(pathOrFolder.filename()) + " is not a mod project (.w2proj).", false;
        project = pathOrFolder;
        return true;
    }
    if (!fs::is_directory(pathOrFolder, ec)) return error = pathUtf8(pathOrFolder) + " is not there.", false;
    std::vector<fs::path> found;
    for (fs::directory_iterator it(pathOrFolder, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file() && isProjectFile(it->path())) found.push_back(it->path());
    if (found.empty()) return error = "The folder " + pathUtf8(pathOrFolder) + " has no mod project (.w2proj) in it.", false;
    if (found.size() > 1) {
        std::sort(found.begin(), found.end());
        std::string names;
        for (const fs::path& f : found) names += (names.empty() ? "" : ", ") + pathUtf8(f.filename());
        return error = "The folder " + pathUtf8(pathOrFolder) + " has more than one mod project (" + names + "): open one of them.", false;
    }
    project = found.front();
    return true;
}

int openDocumentOf(const std::vector<std::string>& open, const fs::path& file) {
    std::error_code ec;
    const fs::path want = fs::absolute(file, ec).lexically_normal();
    for (size_t i = 0; i < open.size(); ++i) {
        if (open[i].empty()) continue;
        const fs::path have = fs::absolute(u8path(open[i]), ec).lexically_normal();
        if (equalsIgnoreCase(pathUtf8(have), pathUtf8(want)) || (fs::exists(have, ec) && fs::equivalent(have, want, ec))) return int(i);
    }
    return -1;
}

// ------------------------------------------------------------------ open

bool openProject(const fs::path& file, const std::function<bool(const ProjectUpgradeCheck&)>& askUpgrade, ModProject& out, fs::path& backup,
                 bool& declined, std::string& error) {
    declined = false;
    backup.clear();
    ProjectUpgradeCheck check;
    if (!ModProject::checkUpgrade(file, check, error)) return false;
    // (load refuses a newer project with its own words, and writes nothing)
    if (!ModProject::load(file, out, error)) return false;
    if (!check.needsUpgrade) return true;
    if (!askUpgrade || !askUpgrade(check)) {
        declined = true;
        return error = "The project was not opened: it stays as it was, for the release that wrote it.", false;
    }
    return out.commitUpgrade(backup, error);
}

// ------------------------------------------------------------------ new

std::string projectNameProblem(const std::string& name) {
    if (name.find_first_not_of(" \t") == std::string::npos) return "Type a name for the project";
    if (name.find_first_of("\\/:*?\"<>|") != std::string::npos) return "A name cannot hold \\ / : * ? \" < > |";
    for (unsigned char c : name)
        if (c < 0x20) return "A name cannot hold a control character";
    if (name.back() == ' ' || name.back() == '.') return "A name cannot end with a space or a dot";
    std::string why;
    if (!isSafeRelativePath(name, why)) return "Windows keeps this name for a device: choose another";
    return {};
}

NewProjectPlan planNewProject(const NewProjectChoice& choice) {
    NewProjectPlan plan;
    plan.problem = projectNameProblem(choice.name);
    if (!plan.problem.empty()) return plan;  // (no folder to show for a name that cannot be one)
    const std::string id = choice.id.empty() ? suggestModId(choice.name) : choice.id;
    if (!isValidModId(id)) plan.problem = "The id must be 2 to 64 of a-z, 0-9, '.', '_' and '-', starting with a letter or a digit";
    if (plan.problem.empty() && choice.location.empty()) plan.problem = "Choose the folder the project goes in";
    const std::string name = choice.name;
    plan.folder = choice.location / u8path(name);
    plan.projectFile = plan.folder / u8path(name + ModProject::kExtension);
    plan.contentFolder = plan.folder / u8path(name + "-content");
    if (plan.problem.empty()) {
        std::error_code ec;
        if (fs::exists(plan.folder, ec) && !fs::is_directory(plan.folder, ec)) plan.problem = "A file has this name in the folder: choose another name";
        else if (!folderEmptyOrMissing(plan.folder)) plan.problem = "The folder " + pathUtf8(plan.folder) + " exists and is not empty: choose another name";
    }
    plan.files = {{name + "/", "The project's folder", true},
                  {name + "/" + name + ModProject::kExtension, "The project file: the mod's name, version, author and campaign rules", false},
                  {name + "/" + name + "-content/", "The mod's files: each one replaces the game's file at the same place in x86/Data", true}};
    return plan;
}

bool createNewProject(const NewProjectChoice& choice, ModProject& out, std::string& error) {
    const NewProjectPlan plan = planNewProject(choice);
    if (!plan.problem.empty()) return error = plan.problem + ".", false;
    if (!ModProject::create(plan.projectFile, choice.name, out, error)) return false;
    out.id = choice.id.empty() ? suggestModId(choice.name) : choice.id;
    out.author = choice.author;
    return out.save(error);
}

// ------------------------------------------------------------------ import

bool scanImport(const fs::path& source, ImportScan& out, std::string& error) {
    out = ImportScan{};
    out.source = source;
    auto part = [&](ImportPartId id, const char* name, std::string what, bool available, std::string why = {}) {
        ImportPart p;
        p.id = id, p.name = name, p.what = std::move(what), p.available = available, p.why = std::move(why), p.selected = available;
        out.parts.push_back(std::move(p));
    };
    if (isModPackageFile(source)) {
        out.kind = ImportKind::Package;
        ModPackage pkg;
        if (!ModPackage::open(source, pkg, error)) return false;
        const ModManifest& m = pkg.manifest;
        out.name = m.name, out.id = m.id, out.author = m.author, out.version = m.version, out.description = m.description, out.website = m.website;
        out.release = m.builtWith;
        part(ImportPartId::Details, "Details", "Name, version, author, description, website", true);
        part(ImportPartId::Files, "Files", plural(m.files.size(), "file", "files"), !m.files.empty(), "The mod has no files");
        const size_t rules = m.objectives.size() + m.thresholds.size() + m.scenarios.size();
        part(ImportPartId::Rules, "Campaign rules", plural(rules, "mission setting", "mission settings"), rules > 0, "The mod changes no mission's rules");
        part(ImportPartId::Cover, "Cover picture", "preview.png", pkg.hasPreview(), "The mod has no cover picture");
        return true;
    }
    fs::path file;
    if (!findProjectFile(source, file, error)) return false;
    out.kind = ImportKind::Project;
    out.source = file;
    ModProject p;
    if (!ModProject::load(file, p, error)) return false;  // (in memory: the source is never written)
    out.name = p.name, out.id = p.id, out.author = p.author, out.version = p.version, out.description = p.description, out.website = p.website;
    out.release = p.editorVersion;
    part(ImportPartId::Details, "Details", "Name, version, author, description, website", true);
    const size_t files = p.enumerateOverrides().size();
    part(ImportPartId::Files, "Files", plural(files, "file", "files"), files > 0, "The project's content folder is empty");
    const size_t rules = p.objectives.size() + p.thresholds.size() + p.scenarios.size();
    part(ImportPartId::Rules, "Campaign rules", plural(rules, "mission setting", "mission settings"), rules > 0, "The project changes no mission's rules");
    std::error_code ec;
    const bool cover = !p.previewImage.empty() && fs::is_regular_file(p.projectDirectory() / u8path(p.previewImage), ec);
    part(ImportPartId::Cover, "Cover picture", p.previewImage, cover, p.previewImage.empty() ? "The project has no cover picture" : "The cover picture is not there");
    return true;
}

bool importProject(const ImportScan& scan, const NewProjectChoice& target, ModProject& out, std::vector<std::string>& report, std::string& error) {
    report.clear();
    auto selected = [&](ImportPartId id) {
        for (const ImportPart& p : scan.parts)
            if (p.id == id) return p.available && p.selected;
        return false;
    };
    auto note = [&](ImportPartId id, const std::string& came) {
        for (const ImportPart& p : scan.parts)
            if (p.id == id) report.push_back(p.name + ": " + (!p.available ? "none (" + p.why + ")" : !p.selected ? std::string("not selected") : came));
    };
    // Nothing is made until the source has read: a package that does not open makes no folder.
    ModPackage pkg;
    ModProject from;
    if (scan.kind == ImportKind::Package) {
        if (!ModPackage::open(scan.source, pkg, error)) return false;
    } else if (!ModProject::load(scan.source, from, error)) {
        return false;
    }
    NewProjectChoice choice = target;
    if (choice.id.empty()) choice.id = isValidModId(scan.id) ? scan.id : suggestModId(choice.name);
    if (!createNewProject(choice, out, error)) return false;

    if (selected(ImportPartId::Details)) {
        out.version = scan.version.empty() ? out.version : scan.version;
        if (choice.author.empty()) out.author = scan.author;
        out.description = scan.description;
        out.website = scan.website;
    }
    note(ImportPartId::Details, "came over");

    size_t copied = 0;
    if (selected(ImportPartId::Files)) {
        if (scan.kind == ImportKind::Package) {
            for (const ModFileEntry& f : pkg.manifest.files) {
                fs::path dest;
                if (!out.resolveContentPath(f.path, dest, error)) return false;
                if (!pkg.extractFile(f, dest, error)) return error = f.path + ": " + error, false;
                ++copied;
            }
        } else {
            for (const std::string& path : from.enumerateOverrides()) {
                fs::path src;
                if (!from.resolveContentPath(path, src, error) || !out.importOverride(path, src, error)) return false;
                ++copied;
            }
        }
    }
    note(ImportPartId::Files, plural(copied, "file came over", "files came over"));

    if (selected(ImportPartId::Rules)) {
        if (scan.kind == ImportKind::Package) {
            out.objectives = pkg.manifest.objectives, out.thresholds = pkg.manifest.thresholds, out.scenarios = pkg.manifest.scenarios;
        } else {
            out.objectives = from.objectives, out.thresholds = from.thresholds, out.scenarios = from.scenarios;
            out.otherFields = from.otherFields;
        }
    }
    note(ImportPartId::Rules, "came over");

    if (selected(ImportPartId::Cover)) {
        std::string relative;
        if (scan.kind == ImportKind::Package) {
            std::vector<uint8_t> png;
            if (pkg.readPreview(png)) {
                relative = "cover.png";
                if (!writeFile(out.projectDirectory() / relative, std::string_view(reinterpret_cast<const char*>(png.data()), png.size()), error)) return false;
            }
        } else if (!adoptCover(out, from.projectDirectory() / u8path(from.previewImage), relative, error)) {
            return false;
        }
        out.previewImage = relative;
    }
    note(ImportPartId::Cover, "came over");
    out.lastGameRoot = scan.kind == ImportKind::Project ? from.lastGameRoot : std::string();
    return out.save(error);
}

// ------------------------------------------------------------------ details

bool ProjectDetails::operator==(const ProjectDetails& o) const {
    return name == o.name && version == o.version && author == o.author && id == o.id && website == o.website && description == o.description &&
           previewImage == o.previewImage;
}

ProjectDetails detailsOf(const ModProject& p) { return {p.name, p.version, p.author, p.id, p.website, p.description, p.previewImage}; }

void setDetails(ModProject& p, const ProjectDetails& d) {
    p.name = d.name, p.version = d.version, p.author = d.author, p.id = d.id, p.website = d.website, p.description = d.description;
    p.previewImage = d.previewImage;
}

std::vector<std::string> detailsProblems(const ProjectDetails& d) {
    ModManifest m;
    m.id = d.id, m.name = d.name, m.version = d.version, m.author = d.author, m.description = d.description, m.website = d.website;
    std::vector<std::string> out = m.validateMetadata();
    // (the details alone have no files: whether the mod has any is the build's question, not the details')
    out.erase(std::remove_if(out.begin(), out.end(), [](const std::string& p) { return p.rfind("Mod contains no files", 0) == 0; }), out.end());
    return out;
}

bool adoptCover(const ModProject& project, const fs::path& picture, std::string& relative, std::string& error) {
    std::error_code ec;
    if (!fs::is_regular_file(picture, ec)) return error = pathUtf8(picture) + " is not there.", false;
    const fs::path dir = project.projectDirectory();
    const fs::path rel = fs::absolute(picture, ec).lexically_normal().lexically_relative(dir);
    // Beside the project already (or under it): kept where it is.
    if (!rel.empty() && pathUtf8(rel).rfind("..", 0) != 0) {
        relative = normalizePath(pathUtf8(rel));
        return true;
    }
    relative = "cover" + lowerExt(picture);
    fs::copy_file(picture, dir / u8path(relative), fs::copy_options::overwrite_existing, ec);
    if (ec) return error = "Cannot copy the picture into the project (" + ec.message() + ").", false;
    return true;
}

// ------------------------------------------------------------------ files

std::vector<ProjectFile> listProjectFiles(const ModProject& project, const fs::path& gameData) {
    std::vector<ProjectFile> rows;
    for (const auto& [path, size] : filesUnder(gameData)) {
        ProjectFile f;
        f.path = path, f.inGame = true, f.gameSize = size;
        rows.push_back(std::move(f));
    }
    std::sort(rows.begin(), rows.end(), [](const ProjectFile& a, const ProjectFile& b) { return lessIgnoreCase(a.path, b.path); });
    for (const auto& [path, size] : filesUnder(project.contentRoot())) {
        auto at = std::lower_bound(rows.begin(), rows.end(), path, [](const ProjectFile& r, const std::string& p) { return lessIgnoreCase(r.path, p); });
        if (at != rows.end() && equalsIgnoreCase(at->path, path)) {
            at->inMod = true, at->modSize = size;
            continue;
        }
        ProjectFile f;
        f.path = path, f.inMod = true, f.modSize = size;
        rows.insert(at, std::move(f));
    }
    return rows;
}

std::vector<ProjectFile> filterProjectFiles(const std::vector<ProjectFile>& rows, const std::string& filter, bool onlyMod) {
    std::vector<std::string> words;
    std::string w;
    for (char c : filter + " ") {
        if (c == ' ') {
            if (!w.empty()) words.push_back(w), w.clear();
        } else {
            w += char(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    std::vector<ProjectFile> out;
    for (const ProjectFile& r : rows) {
        if (onlyMod && !r.inMod) continue;
        std::string low = r.path;
        for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (std::all_of(words.begin(), words.end(), [&](const std::string& x) { return low.find(x) != std::string::npos; })) out.push_back(r);
    }
    return out;
}

std::string fileKindOf(const std::string& path) {
    const std::string e = lowerExt(u8path(path));
    if (e == ".png" || e == ".pcx" || e == ".grp" || e == ".bmp" || e == ".jpg" || e == ".dds") return "Picture";
    if (e == ".json") return "Table";
    if (e == ".wav" || e == ".ogg" || e == ".mp3" || e == ".flac") return "Sound";
    if (e == ".pud") return "Map";
    if (e == ".webm" || e == ".mp4" || e == ".smk" || e == ".bik" || e == ".avi") return "Movie";
    if (e == ".tbl" || e == ".txt" || e == ".ini" || e == ".cfg") return "Text";
    return "Data";
}

fs::path previewSource(const ModProject& project, const fs::path& gameData, const Vault* vault, const std::string& path) {
    fs::path mine;
    std::string why;
    std::error_code ec;
    if (project.resolveContentPath(path, mine, why) && fs::is_regular_file(mine, ec)) return mine;
    if (gameData.empty()) return {};
    fs::path stock;
    if (vault) stock = vault->stockFile(gameData, path);
    else resolveUnder(gameData, path, stock, why);
    return !stock.empty() && fs::is_regular_file(stock, ec) ? stock : fs::path();
}

fs::path findGameRoot(const fs::path& from) {
    std::error_code ec;
    if (from.empty()) return {};
    fs::path at = fs::absolute(from, ec).lexically_normal();
    if (!at.has_filename()) at = at.parent_path();
    for (int up = 0; up < 6 && !at.empty(); ++up) {
        if (fs::is_directory(at / "x86" / "Data", ec)) return at;
        const fs::path parent = at.parent_path();
        if (parent == at) break;
        at = parent;
    }
    return {};
}

}  // namespace pfe::mods
