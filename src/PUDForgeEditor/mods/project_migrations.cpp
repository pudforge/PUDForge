#include "mods/project_migrations.h"

#include "mods/format_release.h"

namespace pfe::mods {

std::string ProjectUpgradeCheck::fileVersionText() const {
    return fileVersion.find_first_not_of(" \t\r\n") == std::string::npos ? "0.6.2 or earlier" : fileVersion;
}

const std::vector<ProjectMigration>& allProjectMigrations() {
    // The shape of a step, for the first real one:
    //   {"0.8.0", "Victory rules move under each mission instead of beside them.", [](Json& j) { ... }},
    static const std::vector<ProjectMigration> steps;
    return steps;
}

ProjectUpgradeCheck checkProjectUpgrade(const Json& project, const std::vector<ProjectMigration>* steps) {
    ProjectUpgradeCheck check;
    check.fileVersion = project.str("editorVersion");
    check.isNewerThanEditor = isNewerThanFormat(check.fileVersion);
    if (!check.isNewerThanEditor) {
        for (const ProjectMigration& step : steps ? *steps : allProjectMigrations())
            if (compareRelease(check.fileVersion, step.introduced) < 0) check.steps.push_back(step);
    }
    check.needsUpgrade = !check.isNewerThanEditor && compareRelease(check.fileVersion, kModFormatRelease) < 0;
    return check;
}

void applyProjectMigrations(Json& project, const ProjectUpgradeCheck& check) {
    for (const ProjectMigration& step : check.steps)
        if (step.apply) step.apply(project);
}

}  // namespace pfe::mods
