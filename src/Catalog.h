#pragma once

// What MealKit Manager handles: projects, installed engines, tools. A data layer that knows nothing about windows/ImGui (tested by tests/CatalogTests.cpp).
// Connects to the engine only through files. The shared ones (the user folder and its lists, tool manifests) are read with the
// tool contract library mkcontract (MealKit-Contract, third_party/mkcontract, its docs/CONTRACT.md), the same code the engine editor uses. Read here:
//   mealkit.project in the project folder         name, engine (engine folder), engineVersion, created lines
//   engine folder                                 VERSION, build\<os>\Editor\bin\MealKitEditor.exe (or build\Editor\bin before 0.9.13), tools\new_project.ps1
#include <mkcontract/Files.h>
#include <mkcontract/Live.h>
#include <mkcontract/Tool.h>
#include <mkcontract/User.h>

#include <string>
#include <vector>

namespace mkmanager {

// Executable suffix of this OS (engine editor, tools, Manager itself)
#ifdef _WIN32
inline constexpr const char* kExeSuffix = ".exe";
#else
inline constexpr const char* kExeSuffix = "";
#endif
// The OS folder of an engine's build trees, build/<os>/<config> (engine tools/build_dirs.ps1)
#if defined(_WIN32)
inline constexpr const char* kBuildOs = "windows";
#elif defined(__APPLE__)
inline constexpr const char* kBuildOs = "macos";
#else
inline constexpr const char* kBuildOs = "linux";
#endif

// Package platform of the release index: entries without one are Windows (the index's format 1 before Linux)
inline constexpr const char* kDefaultPlatform = "windows-x64";
#ifdef _WIN32
inline constexpr const char* kPlatform = "windows-x64";
#else
inline constexpr const char* kPlatform = "linux-x64";
#endif

struct Project {
    std::string directory;
    std::string name;
    std::string engine;        // engine line of mealkit.project (blank if absent: the engine repo itself or a sample inside it)
    std::string engineVersion; // engine version that created or upgraded the project
    std::string created;
    long long modified = 0;    // newest change in the folder (unix seconds; projectModified), 0 if unknown
    std::string icon;          // mealkit.project "icon" (relative path; blank = icon.png)
    bool valid = false;        // the folder has mealkit.project with a name
    bool favorite = false;
    bool temp = false;         // inside %TEMP% (isTempFolder): kept out of the way in the list
};

// Newest write time among mealkit.project and the files two levels down (build/, export/ and dot folders skipped), unix seconds
long long projectModified(const std::string& directory);

struct Engine {
    std::string directory;
    std::string version;   // VERSION file
    std::string editorExe; // built editor (blank if none)
    bool valid = false;    // has VERSION and tools\new_project.ps1
};

using Tool = mkcontract::ToolManifest;

inline constexpr uint32_t kLiveProtocol = mkcontract::live::kProtocol; // live connection contract version this Manager knows

using mkcontract::normalizeDirectory;
using mkcontract::readKey;
using mkcontract::readList;
using mkcontract::sameDirectory;
using mkcontract::userDirectory;
using mkcontract::writeList;

// An engine in the suite release index (engine tools\release_index.ps1), as scripts\install.ps1 list prints it
struct Release {
    std::string version;
    std::string url;
    std::string sha256;
    unsigned long long size = 0;
    std::string platform = kDefaultPlatform; // "windows-x64" or "linux-x64"; the index leaves it out for Windows
};
// "engine<TAB>version<TAB>size<TAB>url<TAB>sha256[<TAB>platform]" lines; other lines are skipped. Entries of other platforms are dropped
std::vector<Release> parseReleaseList(const std::string& output);
// A tool in the release index: its live protocol and the engine MINORs it works with (engine docs/DECISIONS.md "How the Manager installs")
struct ToolRelease {
    std::string name;
    std::string version;
    std::string url;
    std::string sha256;
    unsigned long long size = 0;
    uint32_t protocol = 0;
    std::vector<std::string> engines; // "0.9"
    std::string summary, icon;        // from the tool's manifest (optional)
    std::string platform = kDefaultPlatform;
};
// "tool<TAB>name<TAB>version<TAB>size<TAB>url<TAB>sha256<TAB>protocol<TAB>engines[<TAB>summary<TAB>icon[<TAB>platform]]" lines (engines comma separated); other platforms dropped
std::vector<ToolRelease> parseToolReleases(const std::string& output);
// An editor language pack in the release index (engine tools\release_index.ps1 "languages"):
// "language<TAB>code<TAB>name<TAB>version<TAB>size<TAB>url<TAB>sha256" lines; other lines are skipped. The same on every platform
struct LanguageRelease {
    std::string code, name, version, url, sha256;
    unsigned long long size = 0;
};
std::vector<LanguageRelease> parseLanguageReleases(const std::string& output);
// Where installed language packs go: <user folder>\languages\<code>.txt (the editor scans it next to its own engine/res/strings)
std::string languagesRoot();
// A pack in that folder: the file's "#name = " and "#version = " header lines (name is the code, version blank, when a line is missing)
struct InstalledLanguage {
    std::string code, name, version;
};
std::vector<InstalledLanguage> installedLanguages(const std::string& root = languagesRoot());
// Mods of a game (engine docs/MODDING.md): packs "<id>.pak" with a "<id>.pak.info" manifest in <game data>/<game name>/mods, where the game
// finds them. The Manager copies a mod pack in, switches it off through the game's mods/disabled.txt (one id per line) and deletes it. A game reads the
// folder at start, so a change counts from the next run. The game checks the pack itself when it mounts it; the Manager only checks that the file is a pack
struct InstalledMod {
    std::string id, version, title;
    std::string file;     // the .pak
    int order = 0;
    bool disabled = false; // its id is in disabled.txt
    std::string scripts;   // the manifest's scripts line ("hud.wasm, extra.wasm": view scripts the pack carries, written by --make-mod), blank if none
    std::string needs;     // the manifest's needs line as written ("base-mod, ui-pack >= 1.2"), blank if none
};
// What the installed mods say about each other's "needs": a needed mod that is switched off, or older than asked for. A mod not found among the installed
// ones may be a game pack the Manager can't see, so that is no problem. A mod that is itself off has none. The game decides at start; this is the early warning
struct ModNeedProblem {
    std::string mod, need;
    std::string minVersion, installed; // set when the need is too old
    bool off = false;                  // the needed mod is switched off
};
std::vector<ModNeedProblem> modNeedProblems(const std::vector<InstalledMod>& mods);
// The engine's model cook tool for mod folders (mealkit_modcook, built with the engine's development builds): build/<os>/<config>/bin/mealkit_modcook, blank if
// the engine has none built
std::string modCookTool(const Engine& engine);
// Where games keep their user data: %LOCALAPPDATA%, $XDG_DATA_HOME or ~/.local/share, ~/Library/Application Support (the engine's userDataDirectory)
std::string gameDataRoot();
// <root>/<game name>/mods (the folder is not created here)
std::string modsFolderOf(const std::string& gameName, const std::string& root = gameDataRoot());
// The packs in a mods folder, sorted by order then id; a pack without a manifest has its file name as id
std::vector<InstalledMod> installedMods(const std::string& modsFolder);
// Copies pakFile (and the .pak.info beside it, or a minimal one with the id) into modsFolder. Replaces an installed mod of the same id
// (an update). false and a reason if the file isn't a MealKit pack or its id isn't valid
bool installMod(const std::string& pakFile, const std::string& modsFolder, InstalledMod& installed, std::string& error);
// Deletes the pack and its manifest, and the id from disabled.txt
bool removeMod(const std::string& modsFolder, const std::string& id, std::string& error);
// Adds or removes the id in disabled.txt (other lines and comments stay)
bool setModDisabled(const std::string& modsFolder, const std::string& id, bool disabled, std::string& error);

// Where installed tools go: <user folder>\tools\<tool> (where the editor's [Tools] menu and this Manager look)
std::string toolsRoot();
// The folder is inside this PC's temp folder (%TEMP%): throwaway and test projects the project list keeps out of the way
bool isTempFolder(const std::string& directory);
// The index's MealKit Manager entry, "manager<TAB>version<TAB>size<TAB>url<TAB>sha256[<TAB>platform]" (version blank if none or for another platform)
Release parseManagerRelease(const std::string& output);
// Folder from the "installed<TAB><folder>" line of install.ps1 engine (blank if none)
std::string installedFolder(const std::string& output);
// Release index location: MEALKIT_RELEASE_INDEX (url or path; set to blank for none), else the published index of MealKit-Releases
std::string releaseIndex();
// Folder name a cloned game gets: the last part of its git address without ".git" ("https://github.com/x/FuseTag.git" -> "FuseTag"); blank if none
std::string repoFolderName(const std::string& address);
// Where installed engines go: <user folder>\engines (%LOCALAPPDATA%\MealKit\engines)
std::string enginesRoot();

// What this PC has for building game code (scripts\install.ps1 check)
struct Toolchain {
    bool checked = false;
    bool compiler = false; // Visual Studio or Build Tools with the C++ x64 tools
    std::string githubAccount; // who git is signed in to GitHub as (blank: nobody, or not known)
    bool lfs = true;           // git-lfs is installed (true until a check says otherwise)
    bool git = true;       // git is what Get Game and Sync run (true until a check says otherwise: old install.ps1 has no git line)
    std::string visualStudio;
    bool dxc = false; // the engine downloads DXC on the first build (cmake/Dxc.cmake)
    std::string dxcPath;
};
Toolchain parseToolchain(const std::string& output);

// A project template an engine offers (engine tools\new_project.ps1 -Template <id>): the built-in ones and the engine's locked samples
struct TemplateCard {
    std::string id;       // "arena", "empty", "empty2d" or "coop"
    std::string preview;  // templates/previews/<id>.png of the engine ("" if the engine has none)
    std::string sample;   // the sample repo name for arena (sandbox) and coop, "" for the empty templates
    std::string tag;      // the sample's locked version (samples.lock), "" for the empty templates
    std::string commit;
};
struct EngineTemplates {
    std::vector<TemplateCard> cards;
    bool sampleRepos = false; // the engine's new_project.ps1 takes a sample repo address or folder for -Template (it has samples.lock)
    bool modules = false;     // its new_project.ps1 takes -Modules <names> (source modules to add)
};
// Reads only files of the engine folder: samples.lock ("sample <name> <url> <tag> <commit>"), templates/empty, templates/empty2d, templates/previews.
// Engines before samples.lock offer arena (and empty from 0.7.21); coop, empty2d and sample repos only where their files are there
EngineTemplates engineTemplates(const std::string& engineDirectory);
// Installs Visual Studio Build Tools with the C++ workload (shown to copy when no compiler is found)
#ifdef _WIN32
inline constexpr const char* kInstallToolsCommand =
    "winget install Microsoft.VisualStudio.2022.BuildTools --override \"--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended\"";
#else
inline constexpr const char* kInstallToolsCommand = "sudo apt install build-essential cmake ninja-build git git-lfs"; // Debian/Ubuntu; other distros have the same packages
#endif

// "0.9.4" → "0.9" (blank if not a version)
std::string minorOf(const std::string& version);
// true if version a < b, comparing the numbers
bool versionLess(const std::string& a, const std::string& b);
// The newest release of the same MINOR as an installed engine that is newer than it (the list is newest first); nullptr if it is up to date
const Release* newerEngineRelease(const std::string& installedVersion, const std::vector<Release>& releases);
// Sets the first "key value" line of mealkit.project (added at the end when missing; a blank value removes it). Other lines,
// comments and line endings are kept
bool setProjectKey(const std::string& projectDirectory, const std::string& key, const std::string& value);
// Points the project's engine line at this folder (the project's build.bat reads it)
inline bool setProjectEngine(const std::string& projectDirectory, const std::string& engineDirectory) {
    return setProjectKey(projectDirectory, "engine", engineDirectory);
}
// Copies a PNG into the project as icon.png and writes the icon line; a blank file goes back to the default (line removed, icon.png deleted)
bool setProjectIcon(const std::string& projectDirectory, const std::string& pngFile, std::string& error);

bool readProject(const std::string& directory, Project& out);
bool readEngine(const std::string& directory, Engine& out);

class Catalog {
public:
    // extraEngine: command line --engine (that editor opened Manager)
    void load(const std::string& extraEngine = {});

    const std::vector<Project>& projects() const { return m_projects; }
    const std::vector<Engine>& engines() const { return m_engines; }
    const std::vector<Tool>& tools() const { return m_tools; }
    const std::string& language() const { return m_language; }

    // Engine that opens the project: the folder in the engine line, or if absent the project folder or its nearest parent that is an engine (engine repo and its samples). nullptr if not found
    // When the engine line's folder isn't an engine here (a project made on another PC), an engine of the same MINOR as engineVersion:
    // that exact version, else the newest patch (engine docs/DECISIONS.md "How the Manager installs"). byVersion is set then.
    const Engine* engineFor(const Project& project, bool* byVersion = nullptr) const;
    // Engine in the release list for a project whose engine wasn't found (same MINOR as engineVersion). nullptr if none
    static const Release* releaseFor(const Project& project, const std::vector<Release>& releases);
    // Whether it needs upgrading to this engine (project engineVersion != engine VERSION)
    bool needsUpgrade(const Project& project) const;
    // Whether an engine of this version is already in the list
    bool hasEngineVersion(const std::string& version) const;
    // A tool release is offered when it speaks this Manager's live protocol and works with an engine in the list
    bool toolMatches(const ToolRelease& tool) const;
    // The installed tool of that name (nullptr if none)
    const Tool* installedTool(const std::string& name) const;

    void addRecent(const std::string& directory);
    void removeRecent(const std::string& directory); // removed only from the list (the folder stays)
    void setFavorite(const std::string& directory, bool favorite);
    // A project now lives in another folder (moved, or found again): the list points there, at the top, and keeps its favorite mark
    void replaceProject(const std::string& from, const std::string& to);
    void addEngine(const std::string& directory);

private:
    std::vector<Project> m_projects;
    std::vector<Engine> m_engines;
    std::vector<Tool> m_tools;
    std::string m_language = "ko";
};

} // namespace mkmanager
