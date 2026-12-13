#pragma once

// The undo history of a mod project's files (RuneFoundry's UndoStack and OverrideUndo; StarDraft's DAT-102 to
// DAT-104): each step is a name and the bytes of the files it touched, before and after. Undo writes the before bytes
// back (or removes an override the step made), redo the after bytes. 200 steps; a new step after an undo drops the
// steps that were undone.
//
// Overrides are written at once, not on save (DAT-88, as RuneFoundry did), so the history is what makes a replace
// that went wrong recoverable: undo after two replacements of one file goes back to the first, which Reset to the game's
// copy cannot. A copy of a large file lives in a session folder (`spillFolder`) rather than in memory, never in the
// project.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "mods/mod_project.h"

namespace pfe::mods {

class ProjectHistory {
  public:
    static constexpr size_t kMaxSteps = 200;
    static constexpr size_t kSpillBytes = 256 * 1024;  // a copy this big or bigger goes to the spill folder

    // `spillFolder` empty: every copy in memory.
    explicit ProjectHistory(std::filesystem::path spillFolder = {});
    ~ProjectHistory();
    ProjectHistory(const ProjectHistory&) = delete;
    ProjectHistory& operator=(const ProjectHistory&) = delete;

    // Runs `change` (which writes or removes overrides of `paths`, game paths), and keeps what each was before and is
    // after as the step `name`. A change that returns false, or that changed no file, keeps no step.
    bool record(ModProject& project, std::string name, const std::vector<std::string>& paths, const std::function<bool()>& change);

    bool canUndo() const { return at_ > 0; }
    bool canRedo() const { return at_ < steps_.size(); }
    // The step an undo or a redo would take ("Replace Art/unit.png"); empty: none.
    std::string undoName() const { return canUndo() ? steps_[at_ - 1].name : std::string(); }
    std::string redoName() const { return canRedo() ? steps_[at_].name : std::string(); }
    // The game paths an undo or a redo would write (empty: none), so a page that shows one of them reads it again.
    std::vector<std::string> undoPaths() const { return canUndo() ? pathsOf(steps_[at_ - 1]) : std::vector<std::string>(); }
    std::vector<std::string> redoPaths() const { return canRedo() ? pathsOf(steps_[at_]) : std::vector<std::string>(); }
    bool undo(ModProject& project, std::string& error);
    bool redo(ModProject& project, std::string& error);
    size_t size() const { return steps_.size(); }
    void clear();

  private:
    struct FileState {
        std::string path;  // the game path
        bool present = false;
        std::string bytes;               // in memory, or
        std::filesystem::path spill;     // in the spill folder
    };
    struct Step {
        std::string name;
        std::vector<FileState> before, after;
    };
    static std::vector<std::string> pathsOf(const Step& s) {
        std::vector<std::string> out;
        for (const FileState& f : s.after) out.push_back(f.path);
        return out;
    }
    bool capture(const ModProject& project, const std::string& path, FileState& out);
    bool restore(ModProject& project, const std::vector<FileState>& states, std::string& error) const;
    void dropFiles(const Step& s);

    std::filesystem::path spill_;
    std::vector<Step> steps_;
    size_t at_ = 0;     // steps before this are done
    uint64_t next_ = 0; // the spill file names
};

}  // namespace pfe::mods
