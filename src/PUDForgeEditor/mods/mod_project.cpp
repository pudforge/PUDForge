#include "mods/mod_project.h"

#include <algorithm>
#include <fstream>
#include <sstream>

#include "file_write.h"
#include "mods/format_release.h"
#include "mods/mod_package.h"
#include "mods/net_json.h"
#include "mods/path_safety.h"

namespace fs = std::filesystem;

namespace pfe::mods {
namespace {

const char* const kKnownKeys[] = {"schema",  "editorVersion", "writtenBy",    "id",           "name",       "version",    "author", "description",
                                  "website", "contentFolder", "previewImage", "lastGameRoot", "objectives", "thresholds", "scenarios"};

bool readJsonFile(const fs::path& file, Json& out, std::string& error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return error = "Cannot read " + pathUtf8(file) + ".", false;
    std::stringstream buffer;
    buffer << in.rdbuf();
    std::string why;
    if (!parseJson(buffer.str(), out, why) || out.type != Json::Type::Object) return error = "Project file is empty or malformed.", false;
    return true;
}

bool text(const Json& j, const char* key, std::string& out, std::string& error) {
    switch (readString(j, key, out)) {
    case Field::Null: out.clear(); return true;
    case Field::WrongType: return error = "Project file is malformed: \"" + std::string(key) + "\" is not text.", false;
    default: return true;
    }
}

}  // namespace

fs::path gameDataFolder(const fs::path& gameRoot) { return gameRoot / "x86" / "Data"; }

fs::path ModProject::contentRoot() const { return (projectDirectory() / u8path(contentFolder)).lexically_normal(); }

bool ModProject::create(const fs::path& projectPath, const std::string& name, ModProject& out, std::string& error) {
    out = ModProject{};
    std::error_code ec;
    out.projectPath = fs::absolute(projectPath, ec).lexically_normal();
    out.name = name;
    out.id = suggestModId(name);
    out.contentFolder = pathUtf8(out.projectPath.stem()) + "-content";
    fs::create_directories(out.contentRoot(), ec);
    if (ec) return error = "Cannot make the folder " + pathUtf8(out.contentRoot()) + " (" + ec.message() + ").", false;
    return out.save(error);
}

bool ModProject::checkUpgrade(const fs::path& projectPath, ProjectUpgradeCheck& out, std::string& error) {
    Json json;
    if (!readJsonFile(projectPath, json, error)) return false;
    out = checkProjectUpgrade(json);
    return true;
}

bool ModProject::load(const fs::path& projectPath, ModProject& out, std::string& error) {
    out = ModProject{};
    Json json;
    if (!readJsonFile(projectPath, json, error)) return false;
    const ProjectUpgradeCheck check = checkProjectUpgrade(json);
    if (check.isNewerThanEditor)
        return error = "This project was saved by a newer release of the mod project format (" + check.fileVersion +
                       "), and this PUDForge writes " + kModFormatRelease +
                       ". Update PUDForge to open it; opening it here could lose what this version does not understand.",
               false;
    applyProjectMigrations(json, check);

    long long schema = out.schema;
    if (readInt(json, "schema", schema) == Field::WrongType) return error = "Project file is malformed: \"schema\" is not a whole number.", false;
    out.schema = int(schema);
    const std::pair<const char*, std::string*> strings[] = {
        {"id", &out.id},       {"name", &out.name},       {"version", &out.version},
        {"author", &out.author}, {"description", &out.description}, {"website", &out.website},
        {"contentFolder", &out.contentFolder}, {"previewImage", &out.previewImage}, {"lastGameRoot", &out.lastGameRoot}};
    for (const auto& [key, field] : strings)
        if (!text(json, key, *field, error)) return false;
    std::string why;
    if (const Json* v = json.get("objectives"); v && !slotNumbersFromJson(*v, out.objectives, why)) return error = "Project file is malformed: " + why, false;
    if (const Json* v = json.get("thresholds"); v && !slotNumbersFromJson(*v, out.thresholds, why)) return error = "Project file is malformed: " + why, false;
    if (const Json* v = json.get("scenarios"); v && !slotRulesFromJson(*v, out.scenarios, why)) return error = "Project file is malformed: " + why, false;
    if (!check.needsUpgrade) {
        for (const JsonField& f : json.fields)
            if (std::none_of(std::begin(kKnownKeys), std::end(kKnownKeys), [&](const char* k) { return f.first == k; })) out.otherFields.push_back(f);
    }

    std::error_code ec;
    out.projectPath = fs::absolute(projectPath, ec).lexically_normal();
    // What the file says, not this build: it is only this build's once it is saved.
    out.editorVersion = check.fileVersion;
    fs::create_directories(out.contentRoot(), ec);
    return true;
}

bool ModProject::commitUpgrade(fs::path& backup, std::string& error) {
    const std::string label = editorVersion.find_first_not_of(" \t\r\n") == std::string::npos ? "0.6.2-or-earlier" : editorVersion;
    backup = projectPath;
    backup += u8path("." + label + ".bak");
    std::error_code ec;
    fs::copy_file(projectPath, backup, fs::copy_options::overwrite_existing, ec);
    if (ec) return error = "Cannot keep a copy of the project as " + pathUtf8(backup) + " (" + ec.message() + ").", false;
    return save(error);
}

std::string ModProject::toJson() const {
    Json j = jsonObject();
    jsonAdd(j, "schema", jsonNumber(schema));
    jsonAdd(j, "editorVersion", jsonString(kModFormatRelease));
    jsonAdd(j, "writtenBy", jsonString(writtenBy()));
    jsonAdd(j, "id", jsonString(id));
    jsonAdd(j, "name", jsonString(name));
    jsonAdd(j, "version", jsonString(version));
    jsonAdd(j, "author", jsonString(author));
    jsonAdd(j, "description", jsonString(description));
    jsonAdd(j, "website", jsonString(website));
    jsonAdd(j, "contentFolder", jsonString(contentFolder));
    jsonAdd(j, "previewImage", jsonString(previewImage));
    jsonAdd(j, "lastGameRoot", jsonString(lastGameRoot));
    jsonAdd(j, "objectives", slotNumbersToJson(objectives));
    jsonAdd(j, "thresholds", slotNumbersToJson(thresholds));
    jsonAdd(j, "scenarios", slotRulesToJson(scenarios));
    for (const JsonField& f : otherFields) jsonAdd(j, f.first, f.second);
    return netJsonText(j);
}

bool ModProject::save(std::string& error) {
    if (!writeFile(projectPath, toJson(), error)) return false;
    editorVersion = kModFormatRelease;
    return true;
}

bool ModProject::setObjective(int slot, std::optional<int> objective) {
    if (objectiveFor(slot) == objective) return false;
    if (objective) setSlot(objectives, slot, *objective);
    else removeSlot(objectives, slot);
    return true;
}

bool ModProject::setThreshold(int slot, std::optional<int> threshold) {
    if (thresholdFor(slot) == threshold) return false;
    if (threshold) setSlot(thresholds, slot, *threshold);
    else removeSlot(thresholds, slot);
    return true;
}

bool ModProject::setScenario(int slot, const ScenarioRules* rules) {
    if (!rules || rules->isEmpty()) return removeSlot(scenarios, slot);
    if (const ScenarioRules* now = scenarioFor(slot); now && *now == *rules) return false;
    setSlot(scenarios, slot, *rules);
    return true;
}

bool ModProject::resolveContentPath(std::string_view relativePath, fs::path& full, std::string& error) const {
    if (resolveUnder(contentRoot(), relativePath, full, error)) return true;
    error = "Unsafe project path '" + std::string(relativePath) + "': " + error;
    return false;
}

bool ModProject::hasOverride(std::string_view relativePath) const {
    fs::path full;
    std::string error;
    std::error_code ec;
    return resolveContentPath(relativePath, full, error) && fs::is_regular_file(full, ec);
}

std::vector<std::string> ModProject::enumerateOverrides() const {
    std::vector<std::string> out;
    std::error_code ec;
    const fs::path root = contentRoot();
    if (!fs::is_directory(root, ec)) return out;
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string relative = normalizePath(pathUtf8(it->path().lexically_relative(root)));
        std::string why;
        if (isSafeRelativePath(relative, why)) out.push_back(relative);
    }
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return lessIgnoreCase(a, b); });
    return out;
}

bool ModProject::importOverride(std::string_view relativePath, const fs::path& source, std::string& error) {
    fs::path target;
    if (!resolveContentPath(relativePath, target, error)) return false;
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    fs::copy_file(source, target, fs::copy_options::overwrite_existing, ec);
    if (ec) return error = "Cannot copy " + pathUtf8(source) + " into the project (" + ec.message() + ").", false;
    return true;
}

bool ModProject::writeOverride(std::string_view relativePath, const std::string& bytes, std::string& error) {
    fs::path target;
    if (!resolveContentPath(relativePath, target, error)) return false;
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    return writeFile(target, bytes, error);
}

bool ModProject::removeOverride(std::string_view relativePath, std::string& error) {
    fs::path target;
    if (!resolveContentPath(relativePath, target, error)) return false;
    std::error_code ec;
    fs::remove(target, ec);
    if (ec) return error = "Cannot delete " + pathUtf8(target) + " (" + ec.message() + ").", false;
    const fs::path root = contentRoot();
    const std::string rootText = pathUtf8(root);
    for (fs::path dir = target.parent_path(); dir != root && pathUtf8(dir).size() > rootText.size() && equalsIgnoreCase(pathUtf8(dir).substr(0, rootText.size()), rootText);
         dir = dir.parent_path()) {
        if (!fs::is_directory(dir, ec) || !fs::is_empty(dir, ec)) break;
        fs::remove(dir, ec);
    }
    return true;
}

bool ModProject::seedFromGame(std::string_view relativePath, const fs::path& gameRoot, const Vault* vault, std::string& error) {
    fs::path source;
    if (vault) source = vault->stockFile(gameDataFolder(gameRoot), relativePath);
    else resolveUnder(gameDataFolder(gameRoot), relativePath, source, error);
    std::error_code ec;
    if (source.empty() || !fs::is_regular_file(source, ec)) return error = "'" + std::string(relativePath) + "' is not in the game folder.", false;
    return importOverride(relativePath, source, error);
}

std::string ModProject::hashOf(const fs::path& file) const {
    std::error_code ec;
    const uintmax_t size = fs::file_size(file, ec);
    if (ec) return {};
    const fs::file_time_type written = fs::last_write_time(file, ec);
    if (auto it = hashes_.find(file); it != hashes_.end() && it->second.size == size && it->second.written == written) return it->second.sha;
    std::string sha;
    if (!sha256File(file, sha)) return {};
    hashes_[file] = {size, written, sha};
    return sha;
}

std::vector<std::string> ModProject::findUnchangedOverrides(const fs::path& gameRoot, const Vault* vault, const std::set<std::string>* appliedPaths) const {
    std::vector<std::string> unchanged;
    for (const std::string& relativePath : enumerateOverrides()) {
        bool applied = false;
        if (appliedPaths)
            for (const std::string& p : *appliedPaths) applied = applied || equalsIgnoreCase(p, relativePath);

        std::string stock;
        if (auto original = vault ? vault->originalFile(relativePath) : std::nullopt) {
            // Present but unreadable happens (an elevated run can leave the vault owned by Administrators), and
            // "cannot tell" is not "identical".
            stock = hashOf(*original);
            if (stock.empty()) continue;
        } else if (applied) {
            continue;  // applied with nothing displaced: the mod added it
        } else {
            fs::path gamePath;
            std::string why;
            std::error_code ec;
            if (!resolveUnder(gameDataFolder(gameRoot), relativePath, gamePath, why) || !fs::is_regular_file(gamePath, ec)) continue;
            stock = hashOf(gamePath);
            if (stock.empty()) continue;
        }
        fs::path mine;
        std::string why;
        if (resolveContentPath(relativePath, mine, why) && stock == hashOf(mine)) unchanged.push_back(relativePath);
    }
    return unchanged;
}

ModManifest ModProject::buildManifest(const fs::path* gameRoot, const Vault* vault) const {
    ModManifest m;
    m.id = id;
    m.name = name;
    m.version = version;
    m.author = author;
    m.description = description;
    m.website = website;
    m.createdUtc = utcNowStamp();
    m.builtAgainst = gameRoot ? pathUtf8(*gameRoot) : lastGameRoot;
    m.objectives = objectives;
    m.thresholds = thresholds;
    m.scenarios = scenarios;
    for (const std::string& relativePath : enumerateOverrides()) {
        ModFileEntry entry;
        entry.path = relativePath;
        if (gameRoot) {
            fs::path stock;
            std::string why;
            if (vault) stock = vault->stockFile(gameDataFolder(*gameRoot), relativePath);
            else resolveUnder(gameDataFolder(*gameRoot), relativePath, stock, why);
            std::error_code ec;
            std::string sha;
            if (!stock.empty() && fs::is_regular_file(stock, ec) && sha256File(stock, sha)) entry.baseSha256 = sha;
            else entry.isNew = true;
        }
        m.files.push_back(std::move(entry));
    }
    return m;
}

}  // namespace pfe::mods
