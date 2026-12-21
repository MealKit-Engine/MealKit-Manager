#pragma once

// Helpers every part of mkmanager's App uses (App.cpp and App*.cpp: one file per area of the window).

#include "App.h"

#include "Strings.h"
#include "Theme.h"

#include <mkkit/FuzzyMatch.h>
#include <mkkit/Status.h>
#include <mkkit/Controls.h>
#include <mkkit/Projects.h>
#include <mkkit/Language.h>

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <utility>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>

#include <mkcontract/User.h>

namespace mkmanager {
using mkkit::checkbox;

namespace detail {

// Checkbox and radio colors (engine docs/TOOL_DESIGN.md 3.1, 3.2): a gray 4 box on a gray 2 panel is about 1.25:1, so an unchecked
// box gets a gray 9 outline (gray 11 hovered) and a checked one the accent fill with a gray 12 mark. Same as MkRender tool/App.cpp

inline bool containsNoCase(const std::string& text, const char* needle) {
    if (!needle[0]) return true;
    auto it = std::search(text.begin(), text.end(), needle, needle + std::strlen(needle), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
    return it != text.end();
}

// The name becomes the exe name and the CMake target name (same rules as new_project.ps1)
inline bool validGameName(const char* name) {
    if (!std::isalpha(static_cast<unsigned char>(name[0]))) return false;
    for (const char* c = name; *c; ++c)
        if (!std::isalnum(static_cast<unsigned char>(*c)) && *c != '_') return false;
    return true;
}

inline bool fileExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(std::filesystem::path(std::u8string(path.begin(), path.end())), ec);
}

#ifdef _WIN32
inline constexpr const char* kPathSeparator = "\\";
#else
inline constexpr const char* kPathSeparator = "/";
#endif
inline std::string pathJoin(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    const char last = a.back();
    return (last == '\\' || last == '/') ? a + b : a + kPathSeparator + b;
}

// scripts\install.ps1, copied beside the exe by the build and cmake --install
inline std::string installerScript() {
    const char* base = SDL_GetBasePath();
    return pathJoin(base ? base : "", "install.ps1");
}

// manager_settings.txt: one "key value" per line; a key keeps its line when another is changed
inline std::string readSetting(const std::string& key) {
    for (const std::string& line : readList(pathJoin(userDirectory(), "manager_settings.txt")))
        if (line.rfind(key + " ", 0) == 0) return line.substr(key.size() + 1);
    return {};
}

inline void writeSetting(const std::string& key, const std::string& value) {
    const std::string file = pathJoin(userDirectory(), "manager_settings.txt");
    std::vector<std::string> lines;
    for (const std::string& line : readList(file))
        if (line.rfind(key + " ", 0) != 0) lines.push_back(line);
    if (!value.empty()) lines.push_back(key + " " + value);
    writeList(file, lines);
}

inline std::string defaultProjectLocation() {
    const std::string saved = readSetting("newProjectPath");
    if (!saved.empty()) return saved;
    if (const char* docs = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS)) return pathJoin(docs, "MealKit");
    return {};
}

inline void saveProjectLocation(const std::string& location) { writeSetting("newProjectPath", location); }

// The team's shared build cache (ccache remote storage, e.g. "http://builds.example:8080|layout=bazel" or "file:/mnt/team/ccache"): every build
// this Manager starts (Sync's game build) inherits it, so the compiler fetches what a team mate already built. Linux/macOS builds use ccache
// (the engine's cmake/MealKit.cmake); MSVC on Windows doesn't. A value already in the environment wins.
inline std::string buildCache() { return readSetting("buildCache"); }
inline void saveBuildCache(const std::string& value) { writeSetting("buildCache", value); }
inline void applyBuildCache() {
    const std::string value = buildCache();
    if (!value.empty()) SDL_setenv_unsafe("CCACHE_REMOTE_STORAGE", value.c_str(), 0);
}

inline void SDLCALL onFolderPicked(void* userdata, const char* const* filelist, int) {
    auto* target = static_cast<std::pair<std::mutex*, std::string*>*>(userdata);
    std::lock_guard<std::mutex> lock(*target->first);
    *target->second = (filelist && filelist[0]) ? filelist[0] : "";
}

// A dialog keeps the roomy padding of the page; the style's own padding is the tight one of tooltips and menus
inline bool beginDialog(const char* id, ImGuiWindowFlags flags) {
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f * dpi, 16.0f * dpi));
    const bool open = ImGui::BeginPopupModal(id, nullptr, flags);
    ImGui::PopStyleVar();
    return open;
}

inline std::pair<std::mutex*, std::string*> g_pickTarget;

} // namespace detail
using namespace detail;

} // namespace mkmanager
