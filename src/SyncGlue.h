#pragma once

// What a sync needs from this PC: the git program and, for one project, the engine it asks for and the engine's build script.
// The Sync class (Sync.h) knows none of it; this is the part that talks to the installed engines and install.ps1.
#include "Sync.h"

namespace mkmanager {

// A Sync of this project folder: git through runProcess, the exact engine version of its mealkit.project installed when missing
// (scripts\\install.ps1 engine), the game code built with that engine's tools\\build.ps1 (the Editor configuration the editor loads)
Sync makeProjectSync(const std::string& directory);

} // namespace mkmanager
