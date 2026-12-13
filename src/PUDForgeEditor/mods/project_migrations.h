#pragma once

// Every structural change the .w2proj format has had, oldest first, and how to bring an older file across it
// (RuneFoundry's ProjectMigrations). There are none yet: every change so far was additive.
//
// Renaming, moving or reinterpreting a field means a step here, a fixture test with the file as the previous release
// wrote it (test/fixtures/mods/), and a new kModFormatRelease so the stamp tells the two apart. An optional field
// with a sensible default needs no step.

#include <functional>
#include <string>
#include <vector>

#include "json.h"

namespace pfe::mods {

// `introduced` is the first release that writes the new shape: a file stamped older gets the step. `summary` is
// shown when the author is asked to upgrade, in their words. `apply` edits the raw JSON before it is read, which is
// what lets a step move a field that no longer has a member.
struct ProjectMigration {
    std::string introduced;
    std::string summary;
    std::function<void(Json&)> apply;
};

struct ProjectUpgradeCheck {
    std::string fileVersion;  // the stamp as the file has it; empty: 0.6.2 or earlier
    bool isNewerThanEditor = false;
    bool needsUpgrade = false;
    std::vector<ProjectMigration> steps;

    // How the file's release reads to a person.
    std::string fileVersionText() const;
};

const std::vector<ProjectMigration>& allProjectMigrations();

// What opening a project's JSON would involve, before anything is written. `steps` replaces the real list (tests).
ProjectUpgradeCheck checkProjectUpgrade(const Json& project, const std::vector<ProjectMigration>* steps = nullptr);

// Runs the pending steps, in order, on the raw JSON.
void applyProjectMigrations(Json& project, const ProjectUpgradeCheck& check);

}  // namespace pfe::mods
