#include "mods/install_plan.h"

#include <algorithm>

#include "mods/path_safety.h"

namespace pfe::mods {
namespace {

const DesiredFile* findDesired(const DesiredFiles& desired, std::string_view path) {
    for (const auto& [p, d] : desired)
        if (equalsIgnoreCase(p, path)) return &d;
    return nullptr;
}

// Already on disk as the mod wrote it: the same mod owns it, with the same bytes, and the file still hashes to them.
bool upToDate(const InstallState& state, const std::string& path, const DesiredFile& want, const PlanFacts* facts) {
    const AppliedFile* prior = state.appliedFile(path);
    const std::string* owner = state.owner(path);
    if (!prior || !owner || !equalsIgnoreCase(*owner, want.modId) || !equalsIgnoreCase(prior->moddedSha256, want.entry.sha256)) return false;
    if (!facts) return true;  // (pathsToHash: worth hashing)
    if (!facts->gameHas(path)) return false;
    const std::optional<std::string> sha = facts->gameSha(path);
    return sha && equalsIgnoreCase(*sha, prior->moddedSha256);
}

bool checksBase(const DesiredFile& want) { return want.entry.baseSha256 && want.entry.baseSha256->size() == 64; }

}  // namespace

DesiredFiles desiredFiles(const InstallState& state, const std::vector<std::pair<std::string, const ModManifest*>>& manifests) {
    DesiredFiles out;
    for (const InstalledMod& mod : state.mods) {
        if (!mod.enabled) continue;
        const ModManifest* manifest = nullptr;
        for (const auto& [id, m] : manifests)
            if (equalsIgnoreCase(id, mod.id)) manifest = m;
        if (!manifest) continue;
        for (const ModFileEntry& entry : manifest->files) {
            const std::string path = normalizePath(entry.path);
            DesiredFile want{mod.id, entry};
            auto it = std::find_if(out.begin(), out.end(), [&](const auto& p) { return equalsIgnoreCase(p.first, path); });
            if (it != out.end()) it->second = std::move(want);
            else out.emplace_back(path, std::move(want));
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return lessIgnoreCase(a.first, b.first); });
    return out;
}

std::vector<std::string> pathsToHash(const InstallState& state, const DesiredFiles& desired, const std::function<bool(const std::string&)>& gameHas) {
    std::vector<std::string> out;
    for (const auto& [path, want] : desired) {
        const bool known = state.appliedFile(path) != nullptr;
        if ((known && upToDate(state, path, want, nullptr)) || (!known && checksBase(want)))
            if (gameHas(path)) out.push_back(path);
    }
    return out;
}

InstallPlan planInstall(const InstallState& state, const DesiredFiles& desired, const PlanFacts& facts) {
    InstallPlan plan;
    // 1. Take back everything no enabled mod claims any more.
    for (const auto& [path, applied] : state.applied) {
        if (findDesired(desired, path)) continue;
        PlanStep step;
        step.path = path;
        step.action = !applied.hadOriginal ? PlanAction::Delete : facts.vaultHas(path) ? PlanAction::Restore : PlanAction::KeepModded;
        plan.steps.push_back(std::move(step));
    }
    // 2. Write what the enabled mods claim where the disk does not hold it already.
    for (const auto& [path, want] : desired) {
        if (upToDate(state, path, want, &facts)) {
            ++plan.upToDate;
            continue;
        }
        PlanStep step;
        step.action = PlanAction::Write;
        step.path = path;
        step.modId = want.modId;
        step.entry = want.entry;
        if (const AppliedFile* prior = state.appliedFile(path)) {
            // Under the loader's control already: the stock copy went to the vault when it was first displaced.
            step.hadOriginal = prior->hadOriginal;
            step.originalSha = prior->originalSha256;
        } else if (facts.gameHas(path)) {
            step.hadOriginal = step.storeOriginal = true;
            if (checksBase(want)) {
                const std::optional<std::string> sha = facts.gameSha(path);
                step.drifted = sha && !equalsIgnoreCase(*sha, *want.entry.baseSha256);
            }
        }
        plan.steps.push_back(std::move(step));
    }
    return plan;
}

}  // namespace pfe::mods
