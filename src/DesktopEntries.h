#pragma once

#include "Catalog.h"

#include <string>

namespace mkmanager {

/// Returns the user's freedesktop applications directory (or empty outside Linux / when HOME is unset).
std::string desktopApplicationsFolder();

/// Returns the running executable path on Linux (empty elsewhere or if unreadable).
std::string currentExecutablePath();

/// Writes or refreshes Linux `.desktop` entries for MealKit Manager, MealKit Editor, and discovered tools so dock icons
/// and application search match them. Returns true if any entry file was created or updated.
bool syncLinuxDesktopEntries(const Catalog& catalog, const std::string& selfExePath, const std::string& applicationsDir = {});

} // namespace mkmanager
