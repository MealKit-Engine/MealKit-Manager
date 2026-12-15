#include "SyncGlue.h"

#include "AppShared.h"
#include "Catalog.h"
#include "Job.h"

namespace mkmanager {
namespace {

// The installed engine of exactly this version (blank version: whichever the project would open with)
const Engine* exactEngine(const Catalog& catalog, const Project& project) {
    if (project.engineVersion.empty()) return catalog.engineFor(project);
    for (const Engine& e : catalog.engines())
        if (e.version == project.engineVersion) return &e;
    return nullptr;
}

bool installEngineVersion(const std::string& version, std::string& log) {
    const std::string index = releaseIndex();
    if (index.empty()) {
        log = "No release index to install engine " + version + " from (MEALKIT_RELEASE_INDEX is blank).\n";
        return false;
    }
    std::string output;
    const int code = runProcess(powershellArgs(installerScript(), {"engine", "-Index", index, "-Version", version, "-Root", enginesRoot()}), output);
    log += output;
    const std::string folder = installedFolder(output);
    if (code != 0 || folder.empty()) return false;
    Catalog().addEngine(folder);
    return true;
}

} // namespace

Sync makeProjectSync(const std::string& directory) {
    SyncHooks hooks;
    hooks.ensureEngine = [](const std::string& version, std::string& log) {
        Catalog catalog;
        catalog.load();
        for (const Engine& e : catalog.engines())
            if (e.version == version) return true;
        return installEngineVersion(version, log);
    };
    hooks.build = [directory](std::string& log) {
        Catalog catalog;
        catalog.load();
        Project project;
        if (!readProject(directory, project)) {
            log = "No mealkit.project in " + directory + "\n";
            return false;
        }
        const Engine* engine = exactEngine(catalog, project);
        if (!engine) {
            log = "Engine " + project.engineVersion + " isn't installed here.\n";
            return false;
        }
        // The installed engine's own script builds the game against it; mealkit.project's engine line (a folder of another PC) isn't needed
        const int code = runProcess(powershellArgs(pathJoin(engine->directory, "tools/build.ps1"), {"-Project", directory, "-Config", "Editor"}), log);
        return code == 0;
    };
    return Sync(directory, runProcess, hooks);
}

} // namespace mkmanager
