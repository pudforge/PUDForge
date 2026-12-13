#include "mods/project_history.h"

#include <fstream>
#include <sstream>

#include "file_write.h"

namespace fs = std::filesystem;

namespace pfe::mods {
namespace {

bool readAll(const fs::path& file, std::string& out) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::stringstream b;
    b << in.rdbuf();
    out = b.str();
    return true;
}

}  // namespace

ProjectHistory::ProjectHistory(fs::path spillFolder) : spill_(std::move(spillFolder)) {}

ProjectHistory::~ProjectHistory() { clear(); }

void ProjectHistory::dropFiles(const Step& s) {
    std::error_code ec;
    for (const auto* list : {&s.before, &s.after})
        for (const FileState& f : *list)
            if (!f.spill.empty()) fs::remove(f.spill, ec);
}

void ProjectHistory::clear() {
    for (const Step& s : steps_) dropFiles(s);
    steps_.clear();
    at_ = 0;
}

bool ProjectHistory::capture(const ModProject& project, const std::string& path, FileState& out) {
    out = FileState{};
    out.path = path;
    fs::path full;
    std::string error;
    if (!project.resolveContentPath(path, full, error)) return false;
    std::error_code ec;
    out.present = fs::is_regular_file(full, ec);
    if (!out.present) return true;
    const auto size = fs::file_size(full, ec);
    if (!spill_.empty() && !ec && size >= kSpillBytes) {
        fs::create_directories(spill_, ec);
        out.spill = spill_ / ("step-" + std::to_string(next_++) + ".bin");
        fs::copy_file(full, out.spill, fs::copy_options::overwrite_existing, ec);
        if (!ec) return true;
        out.spill.clear();
    }
    return readAll(full, out.bytes);
}

bool ProjectHistory::restore(ModProject& project, const std::vector<FileState>& states, std::string& error) const {
    for (const FileState& f : states) {
        if (!f.present) {
            if (project.hasOverride(f.path) && !project.removeOverride(f.path, error)) return false;
            continue;
        }
        if (!f.spill.empty()) {
            if (!project.importOverride(f.path, f.spill, error)) return false;
        } else if (!project.writeOverride(f.path, f.bytes, error)) {
            return false;
        }
    }
    return true;
}

bool ProjectHistory::record(ModProject& project, std::string name, const std::vector<std::string>& paths, const std::function<bool()>& change) {
    Step s;
    s.name = std::move(name);
    for (const std::string& p : paths) {
        FileState f;
        if (!capture(project, p, f)) return change();  // (a path the project refuses: the change says why, unrecorded)
        s.before.push_back(std::move(f));
    }
    const bool ok = change();
    for (const std::string& p : paths) {
        FileState f;
        capture(project, p, f);
        s.after.push_back(std::move(f));
    }
    bool same = true;
    for (size_t i = 0; i < s.before.size() && same; ++i) {
        const FileState &a = s.before[i], &b = s.after[i];
        if (a.present != b.present) same = false;
        else if (a.present) {
            std::string x = a.bytes, y = b.bytes;
            if (!a.spill.empty()) readAll(a.spill, x);
            if (!b.spill.empty()) readAll(b.spill, y);
            same = x == y;
        }
    }
    if (!ok || same) {
        dropFiles(s);
        return ok;
    }
    // A new step drops what was undone: it described a future that no longer follows from here.
    for (size_t i = at_; i < steps_.size(); ++i) dropFiles(steps_[i]);
    steps_.resize(at_);
    steps_.push_back(std::move(s));
    if (steps_.size() > kMaxSteps) {
        dropFiles(steps_.front());
        steps_.erase(steps_.begin());
    }
    at_ = steps_.size();
    return true;
}

bool ProjectHistory::undo(ModProject& project, std::string& error) {
    if (!canUndo()) return false;
    if (!restore(project, steps_[at_ - 1].before, error)) return false;
    --at_;
    return true;
}

bool ProjectHistory::redo(ModProject& project, std::string& error) {
    if (!canRedo()) return false;
    if (!restore(project, steps_[at_].after, error)) return false;
    ++at_;
    return true;
}

}  // namespace pfe::mods
