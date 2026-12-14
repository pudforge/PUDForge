#include "mods/install_apply.h"

#include <cstdio>
#include <fstream>
#include <random>
#include <sstream>

#include "file_write.h"
#include "mods/hashing.h"
#include "mods/mod_package.h"
#include "mods/net_json.h"
#include "mods/path_safety.h"

namespace fs = std::filesystem;

namespace pfe::mods {
namespace {

template <class T>
void putPath(std::vector<std::pair<std::string, T>>& list, const std::string& key, T value) {
    for (auto& [k, v] : list)
        if (equalsIgnoreCase(k, key)) {
            v = std::move(value);
            return;
        }
    list.emplace_back(key, std::move(value));
}

template <class T>
void erasePath(std::vector<std::pair<std::string, T>>& list, std::string_view key) {
    for (auto it = list.begin(); it != list.end(); ++it)
        if (equalsIgnoreCase(it->first, key)) {
            list.erase(it);
            return;
        }
}

bool readText(const fs::path& file, std::string& out) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::stringstream s;
    s << in.rdbuf();
    out = s.str();
    return bool(in) || in.eof();
}

std::string randomTag() {
    std::random_device rd;
    char buf[20];
    std::snprintf(buf, sizeof buf, "%08x%08x", rd(), rd());
    return buf;
}

// One change to the game folder, as it can be taken back.
struct Undo {
    std::string path;
    fs::path game;
    fs::path aside;              // what was there before, moved aside; empty: nothing was there
    bool storedOriginal = false;  // this apply put the stock copy in the vault
};

}  // namespace

// ------------------------------------------------------------------ the game folder

bool GameFolder::open(const fs::path& folder, GameFolder& out, std::string& error) {
    out = GameFolder{};
    if (folder.empty()) return error = "No folder given.", false;
    std::error_code ec;
    fs::path candidate = fs::absolute(folder, ec).lexically_normal();
    if (!candidate.has_filename() && candidate.has_parent_path() && candidate != candidate.root_path()) candidate = candidate.parent_path();
    // The user pointing at x86, or x86/Data, rather than the root.
    for (int i = 0; i < 2; ++i) {
        if (fs::is_directory(candidate / "x86" / "Data", ec)) break;
        const fs::path parent = candidate.parent_path();
        if (parent.empty() || parent == candidate) break;
        candidate = parent;
    }
    if (!fs::is_directory(candidate, ec)) return error = "Folder does not exist: " + pathUtf8(candidate), false;
    if (!fs::is_directory(candidate / "x86" / "Data", ec))
        return error = "That folder is not a Warcraft II Remastered install (no x86\\Data inside).", false;
    if (!fs::is_regular_file(candidate / "x86" / "Warcraft II.exe", ec))
        return error = "Found x86\\Data but no x86\\Warcraft II.exe. Is the install complete?", false;
    out.root = candidate;
    return true;
}

bool GameFolder::resolve(std::string_view relativePath, fs::path& full, std::string& error) const {
    if (resolveUnder(dataRoot(), relativePath, full, error)) return true;
    error = "Unsafe game path '" + std::string(relativePath) + "': " + error;
    return false;
}

bool GameFolder::canWrite(std::string& error) const {
    const fs::path probe = dataRoot() / (".war2mod-write-probe-" + randomTag() + ".tmp");
    {
        std::ofstream out(probe, std::ios::binary);
        if (!out) return error = "No write access to the game folder.", false;
    }
    std::error_code ec;
    fs::remove(probe, ec);
    return true;
}

// ------------------------------------------------------------------ the library

bool Installer::load(std::string& error) {
    InstallState s;
    if (!InstallState::load(vault_.statePath(), s, error)) return false;
    if (s.gameRoot.empty()) s.gameRoot = pathUtf8(game_.root);
    state_ = std::move(s);
    return true;
}

bool Installer::save(std::string& error) const { return state_.save(vault_.statePath(), error); }

bool Installer::addPackage(const fs::path& package, std::string& modId, std::string& error) {
    ModPackage pkg;
    if (!ModPackage::open(package, pkg, error)) return false;
    const std::vector<std::string> problems = pkg.verifyPayload();
    if (!problems.empty()) {
        error = "Package did not pass verification:";
        for (const std::string& p : problems) error += "\n  - " + p;
        return false;
    }
    const ModManifest& m = pkg.manifest;
    if (!vault_.ensureFolders(error) || !vault_.importPackage(m.id, package, error)) return false;
    InstalledMod* existing = state_.find(m.id);
    InstalledMod fresh;
    InstalledMod& record = existing ? *existing : fresh;
    record.id = existing ? existing->id : m.id;
    record.name = m.name;
    record.version = m.version;
    record.author = m.author;
    record.description = m.description;
    record.builtWith = m.builtWith;
    record.providedPaths.clear();
    for (const ModFileEntry& f : m.files) record.providedPaths.push_back(normalizePath(f.path));
    if (!existing) {
        record.addedUtc = utcNowStamp();
        // Adding changes nothing on disk, so it turns nothing on: what is on stays what is applied. (RuneFoundry added
        // a mod switched on, so a library list read it as playing before any apply.) Adding one again keeps its state.
        record.enabled = false;
        state_.mods.push_back(std::move(fresh));
    }
    modId = m.id;
    return true;
}

void Installer::removeMod(std::string_view modId) {
    for (auto it = state_.mods.begin(); it != state_.mods.end(); ++it)
        if (equalsIgnoreCase(it->id, modId)) {
            state_.mods.erase(it);
            return;
        }
}

void Installer::setOnlyEnabled(const std::string* modId) {
    for (InstalledMod& m : state_.mods) m.enabled = modId && equalsIgnoreCase(m.id, *modId);
}

const InstalledMod* Installer::activeMod() const {
    for (const InstalledMod& m : state_.mods)
        if (m.enabled) return &m;
    return nullptr;
}

ApplyResult Installer::apply(const std::function<void(const ApplyProgress&)>& progress, const std::atomic<bool>* cancel) {
    ApplyResult result;
    std::string error;
    auto refuse = [&](std::string why) {
        result.succeeded = false;
        result.failureMessage = std::move(why);
        return result;
    };
    if (!game_.canWrite(error)) return refuse(error);
    if (!vault_.ensureFolders(error)) return refuse(error);

    std::vector<std::pair<std::string, ModPackage>> packages;
    for (const InstalledMod& mod : state_.mods) {
        if (!mod.enabled) continue;
        const fs::path file = vault_.packagePath(mod.id);
        std::error_code ec;
        if (file.empty() || !fs::is_regular_file(file, ec)) {
            result.warnings.push_back("'" + mod.name + "' is on, but its package is missing from the vault, so it was skipped.");
            continue;
        }
        ModPackage pkg;
        if (!ModPackage::open(file, pkg, error)) return refuse(error);
        packages.emplace_back(mod.id, std::move(pkg));
    }
    std::vector<std::pair<std::string, const ModManifest*>> manifests;
    for (const auto& [id, pkg] : packages) manifests.emplace_back(id, &pkg.manifest);
    const DesiredFiles desired = desiredFiles(state_, manifests);

    auto full = [&](const std::string& path) {
        fs::path f;
        std::string ignored;
        return game_.resolve(path, f, ignored) ? f : fs::path{};
    };
    auto gameHas = [&](const std::string& path) {
        const fs::path f = full(path);
        std::error_code ec;
        return !f.empty() && fs::is_regular_file(f, ec);
    };
    std::vector<fs::path> toHash;
    for (const std::string& p : pathsToHash(state_, desired, gameHas)) toHash.push_back(full(p));
    const std::map<fs::path, std::string> hashes = sha256Files(toHash);
    PlanFacts facts;
    facts.gameHas = gameHas;
    facts.gameSha = [&](const std::string& path) -> std::optional<std::string> {
        const fs::path f = full(path);
        if (auto it = hashes.find(f); it != hashes.end()) return it->second;
        std::string hex;
        if (!f.empty() && sha256File(f, hex)) return hex;
        return std::nullopt;
    };
    facts.vaultHas = [&](const std::string& path) { return vault_.hasOriginal(path); };
    const InstallPlan plan = planInstall(state_, desired, facts);

    InstallState next = state_;
    std::vector<Undo> journal;
    std::vector<std::string> forgetLater;
    const int total = int(plan.steps.size());
    int done = 0;

    auto rollBack = [&] {
        for (auto it = journal.rbegin(); it != journal.rend(); ++it) {
            std::error_code ec;
            if (!it->aside.empty()) {
                fs::rename(it->aside, it->game, ec);
            } else if (fs::is_regular_file(it->game, ec)) {  // (a file this apply made; never a folder)
                fs::remove(it->game, ec);
            }
            std::string why = ec ? ec.message() : std::string();
            if (it->storedOriginal) vault_.forgetOriginal(it->path, why);
            if (!why.empty()) result.warnings.push_back("Could not roll back '" + it->path + "': " + why);
        }
    };
    auto fail = [&](std::string why) {
        rollBack();
        // State was not saved, so the file still describes disk.
        InstallState disk;
        std::string ignored;
        if (InstallState::load(vault_.statePath(), disk, ignored)) {
            if (disk.gameRoot.empty()) disk.gameRoot = pathUtf8(game_.root);
            state_ = std::move(disk);
        }
        return refuse(std::move(why));
    };
    // The file at `game` moved aside, so it can come back; empty when there was none.
    auto moveAside = [&](const fs::path& game, fs::path& aside) {
        aside.clear();
        std::error_code ec;
        if (!fs::is_regular_file(game, ec)) return true;
        fs::path candidate = game;
        candidate += ".pudforge-undo";
        for (int n = 1; fs::exists(candidate, ec); ++n) {
            candidate = game;
            candidate += ".pudforge-undo-" + std::to_string(n);
        }
        fs::rename(game, candidate, ec);
        if (ec) return error = "Could not move " + pathUtf8(game) + " aside: " + ec.message(), false;
        aside = candidate;
        return true;
    };

    for (const PlanStep& step : plan.steps) {
        if (cancel && cancel->load()) {
            result.cancelled = true;
            return fail("Canceled. The game folder was put back as it was.");
        }
        if (progress) progress({done, total, step.path});
        ++done;
        fs::path game;
        if (!game_.resolve(step.path, game, error)) return fail(error);
        Undo undo{step.path, game, {}, false};
        switch (step.action) {
        case PlanAction::KeepModded:
            result.warnings.push_back("No vault copy of '" + step.path + "'. Left the modded file in place rather than deleting game content.");
            continue;
        case PlanAction::Delete:
            if (!moveAside(game, undo.aside)) return fail(error);
            journal.push_back(undo);
            erasePath(next.applied, step.path), erasePath(next.owners, step.path);
            ++result.filesDeleted;
            continue;
        case PlanAction::Restore:
            if (!moveAside(game, undo.aside)) return fail(error);
            journal.push_back(undo);
            if (!vault_.restoreOriginal(step.path, game, error)) return fail(error);
            forgetLater.push_back(step.path);
            erasePath(next.applied, step.path), erasePath(next.owners, step.path);
            ++result.filesRestored;
            continue;
        case PlanAction::Write: break;
        }
        std::optional<std::string> originalSha = step.originalSha;
        if (step.storeOriginal) {
            const bool kept = vault_.hasOriginal(step.path);
            if (!vault_.storeOriginal(step.path, game, error)) return fail(error);
            undo.storedOriginal = !kept;
            originalSha = vault_.originalSha(step.path);
            if (step.drifted)
                result.warnings.push_back("'" + step.path +
                                          "' differs from the copy this mod was built against. The game may have been patched since. Backed it up "
                                          "anyway.");
        }
        if (!moveAside(game, undo.aside)) {
            if (undo.storedOriginal) vault_.forgetOriginal(step.path, error);
            return fail(error);
        }
        journal.push_back(undo);
        const ModPackage* pkg = nullptr;
        for (const auto& [id, p] : packages)
            if (equalsIgnoreCase(id, step.modId)) pkg = &p;
        if (!pkg || !pkg->extractFile(step.entry, game, error)) return fail(pkg ? error : "The package of '" + step.modId + "' is not open.");
        AppliedFile applied;
        applied.path = step.path;
        applied.moddedSha256 = step.entry.sha256;
        applied.hadOriginal = step.hadOriginal;
        if (step.hadOriginal) applied.originalSha256 = originalSha;
        putPath(next.applied, step.path, std::move(applied));
        putPath(next.owners, step.path, step.modId);
        ++result.filesWritten;
    }
    if (progress) progress({total, total, "Saving state"});
    if (!next.save(vault_.statePath(), error)) return fail(error);
    state_ = std::move(next);
    // Committed: what was moved aside goes, and the kept copies no mod displaces any more.
    for (const Undo& u : journal) {
        std::error_code ec;
        if (!u.aside.empty() && !fs::remove(u.aside, ec))
            result.warnings.push_back("Could not delete " + pathUtf8(u.aside) + (ec ? ": " + ec.message() : std::string()));
    }
    for (const std::string& path : forgetLater)
        if (!vault_.forgetOriginal(path, error)) result.warnings.push_back(error);
    return result;
}

std::vector<std::string> Installer::verify() const {
    std::vector<std::string> problems;
    std::vector<fs::path> files;
    for (const auto& [path, applied] : state_.applied) {
        fs::path f;
        std::string ignored;
        std::error_code ec;
        if (game_.resolve(path, f, ignored) && fs::is_regular_file(f, ec)) files.push_back(f);
    }
    const std::map<fs::path, std::string> hashes = sha256Files(files);
    for (const auto& [path, applied] : state_.applied) {
        fs::path f;
        std::string error;
        if (!game_.resolve(path, f, error)) {
            problems.push_back(path + ": " + error);
            continue;
        }
        const auto it = hashes.find(f);
        if (it == hashes.end()) {
            problems.push_back(path + ": missing from the game folder.");
            continue;
        }
        if (!equalsIgnoreCase(it->second, applied.moddedSha256)) problems.push_back(path + ": changed outside PUDForge (a game patch or a hand edit).");
        if (applied.hadOriginal && !vault_.hasOriginal(path))
            problems.push_back(path + ": its backup is missing from the vault, so removing the mod cannot restore it.");
    }
    return problems;
}

// ------------------------------------------------------------------ the elevated helper

std::string ApplyRequest::toJson() const {
    Json j = jsonObject();
    jsonAdd(j, "GameRoot", jsonString(gameRoot));
    jsonAdd(j, "VaultRoot", jsonString(vaultRoot));
    jsonAdd(j, "CallerSid", callerSid ? jsonString(*callerSid) : Json{});
    jsonAdd(j, "ModId", modId ? jsonString(*modId) : Json{});
    return netJsonText(j);
}

bool ApplyRequest::fromJson(std::string_view text, ApplyRequest& out, std::string& error) {
    out = ApplyRequest{};
    Json j;
    if (!parseJson(text, j, error)) return false;
    if (j.type != Json::Type::Object) return error = "The request is not an object.", false;
    if (readString(j, "GameRoot", out.gameRoot) == Field::WrongType || readString(j, "VaultRoot", out.vaultRoot) == Field::WrongType)
        return error = "The request's folders are not text.", false;
    std::string s;
    if (readString(j, "CallerSid", s) == Field::Ok) out.callerSid = s;
    if (readString(j, "ModId", s) == Field::Ok) out.modId = s;
    return true;
}

ApplyResponse ApplyResponse::of(const ApplyResult& r) {
    ApplyResponse out;
    out.succeeded = r.succeeded;
    out.failureMessage = r.failureMessage;
    out.filesWritten = r.filesWritten, out.filesRestored = r.filesRestored, out.filesDeleted = r.filesDeleted;
    out.warnings = r.warnings;
    return out;
}

ApplyResult ApplyResponse::toResult() const {
    ApplyResult r;
    r.succeeded = succeeded;
    r.failureMessage = failureMessage;
    r.filesWritten = filesWritten, r.filesRestored = filesRestored, r.filesDeleted = filesDeleted;
    r.warnings = warnings;
    return r;
}

std::string ApplyResponse::toJson() const {
    Json j = jsonObject();
    jsonAdd(j, "Succeeded", jsonBool(succeeded));
    jsonAdd(j, "FailureMessage", failureMessage.empty() ? Json{} : jsonString(failureMessage));
    jsonAdd(j, "FilesWritten", jsonNumber(filesWritten));
    jsonAdd(j, "FilesRestored", jsonNumber(filesRestored));
    jsonAdd(j, "FilesDeleted", jsonNumber(filesDeleted));
    Json list = jsonArray();
    for (const std::string& w : warnings) list.items.push_back(jsonString(w));
    jsonAdd(j, "Warnings", std::move(list));
    return netJsonText(j);
}

bool ApplyResponse::fromJson(std::string_view text, ApplyResponse& out, std::string& error) {
    out = ApplyResponse{};
    Json j;
    if (!parseJson(text, j, error)) return false;
    if (j.type != Json::Type::Object) return error = "The response is not an object.", false;
    readBool(j, "Succeeded", out.succeeded);
    readString(j, "FailureMessage", out.failureMessage);
    long long n = 0;
    if (readInt(j, "FilesWritten", n) == Field::Ok) out.filesWritten = int(n);
    if (readInt(j, "FilesRestored", n) == Field::Ok) out.filesRestored = int(n);
    if (readInt(j, "FilesDeleted", n) == Field::Ok) out.filesDeleted = int(n);
    if (const Json* list = j.get("Warnings"); list && list->type == Json::Type::Array)
        for (const Json& w : list->items)
            if (w.type == Json::Type::String) out.warnings.push_back(w.s);
    return true;
}

fs::path responsePathFor(const fs::path& request) {
    fs::path p = request;
    p += ".result";
    return p;
}

int executeApplyRequest(const fs::path& requestFile, const std::function<void(const fs::path&, const std::string&)>& repairVault) {
    ApplyResponse response;
    [&] {
        std::string text, error;
        ApplyRequest request;
        if (!readText(requestFile, text) || text.empty()) return void(response.failureMessage = "The request file was empty.");
        if (!ApplyRequest::fromJson(text, request, error)) return void(response.failureMessage = error);
        GameFolder game;
        if (!GameFolder::open(u8path(request.gameRoot), game, error)) return void(response.failureMessage = error);
        const Vault vault{u8path(request.vaultRoot)};
        if (request.vaultRoot.empty() || !vault.ensureFolders(error)) return void(response.failureMessage = error.empty() ? "No vault given." : error);
        // Not being able to widen the vault's rules is no reason to refuse: the helper itself can write regardless.
        if (repairVault) repairVault(vault.root, request.callerSid.value_or(std::string()));
        Installer installer(game, vault);
        if (!installer.load(error)) return void(response.failureMessage = error);
        installer.setOnlyEnabled(request.modId ? &*request.modId : nullptr);
        response = ApplyResponse::of(installer.apply());
    }();
    std::string ignored;
    // (nothing to report a failed write to: the caller reads the silence as a failure)
    writeFile(responsePathFor(requestFile), response.toJson(), ignored);
    return response.succeeded ? 0 : 1;
}

ApplyResponse readApplyResponse(const fs::path& requestFile) {
    const fs::path file = responsePathFor(requestFile);
    ApplyResponse out;
    std::string text, error;
    if (!readText(file, text) || text.empty()) {
        out.failureMessage = "The elevated helper ended without saying what it did. Check the game folder with Verify Files before playing.";
        return out;
    }
    if (!ApplyResponse::fromJson(text, out, error)) out.succeeded = false, out.failureMessage = "The helper's answer is unreadable: " + error;
    std::error_code ec;
    fs::remove(file, ec);
    return out;
}

}  // namespace pfe::mods
