#pragma once

// MkManager screen: a launcher (docs/UX_REVIEW.md). A header with the Projects | Tools switch and the settings button (General, Engines),
// the page below it, and a status strip only while a job runs or after one failed. Window/fonts/loop are in main.cpp.
#include "Catalog.h"
#include "History.h"
#include "Share.h"
#include "Lfs.h"
#include "Job.h"
#include "Sync.h"

#include <mkcontract/Modules.h>
#include <mkkit/ProjectIcons.h>
#include <mkkit/Shell.h>

#include <map>
#include <mutex>
#include <set>
#include <string>

struct SDL_Window;
struct SDL_Renderer;
struct SDL_Texture;
struct ImVec2;

namespace mkmanager {

struct SuiteTool; // App.cpp: the MealKit tool family the Tools page always lists

// Fluent UI System Icons glyphs, one per action across the suite (engine docs/TOOL_DESIGN.md "Glyphs")
inline constexpr const char* kIconRemove = "\xEE\xAF\x90";     // subtract remove from a list
inline constexpr const char* kIconUp = "\xEF\x86\x9B";         // arrow_up upgrade
inline constexpr const char* kIconCopy = "\xEF\x8C\xAB";
inline constexpr const char* kIconLaunch = "\xEF\x96\x82";     // open open in its program
inline constexpr const char* kIconFolderOpen = "\xEF\x90\xAE"; // folder_open show in Explorer
inline constexpr const char* kIconDownload = "\xEF\x85\x90";   // arrow_download install
inline constexpr const char* kIconSync = "\xEF\x86\x90";       // arrow_sync update
inline constexpr const char* kIconBuild = "\xEE\xBA\x86";      // wrench
inline constexpr const char* kIconOutput = "\xEF\x8D\xB8";     // document
inline constexpr const char* kIconAdd = "\xEF\x84\x89";
inline constexpr const char* kIconFolder = "\xEF\x90\x98";
inline constexpr const char* kIconRefresh = "\xEF\x84\xBD";    // arrow_clockwise
inline constexpr const char* kIconStar = "\xEF\x9C\x8F";
inline constexpr const char* kIconStarFilled = "\xEE\xAE\xAA"; // star_emphasis
inline constexpr const char* kIconMore = "\xEE\xA0\xA4";     // more_horizontal
inline constexpr const char* kIconSearch = "\xEF\x9A\x8F";
inline constexpr const char* kIconProjects = "\xEE\x9D\xA2"; // library Library
inline constexpr const char* kIconEngines = "\xEE\x9A\x8A";  // games Game
inline constexpr const char* kIconTools = "\xEE\xBA\x87";    // wrench_screwdriver DeveloperTools
inline constexpr const char* kIconSettings = "\xEF\x9A\xA9"; // settings Setting
inline constexpr const char* kIconCancel = "\xEF\x8D\xA9";   // dismiss close, dismiss
inline constexpr const char* kIconEdit = "\xEF\x8F\x9D";     // edit edit, rename
inline constexpr const char* kIconView = "\xEE\x97\xB2";        // eye show hidden items
inline constexpr const char* kIconHide = "\xEE\x97\xB5";        // eye_off hide them again

class App {
public:
    bool iconFont = false; // module icons can be drawn (loadFonts merged an icon font)
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr; // project icons are textures on it
    ~App();
    bool quitRequested = false; // after an update started the new Manager
    bool syncDesktopEntries = false; // true in interactive desktop runs: keeps Linux .desktop entries up to date

    void init(const std::string& extraEngine, const std::string& userDir);
    mkkit::Shell& shell() { return m_shell; } // command line --command, --palette
    void frame();
    const Catalog& catalog() const { return m_catalog; }
    // Start with the settings' Engines page open (--engines) or on the Tools page (--tools): screen checks
    void showEngines() {
        m_openSettings = true;
        m_settingsPage = SettingsPage::Engines;
    }
    void showToolsPage() { m_page = Page::Tools; }
    void showSettings() { m_openSettings = true; } // --settings: General
    void showNewProject() { m_openNew = true; }     // --new-dialog
    void showGetGame() { m_openGet = true; }        // --get-dialog
    void showLogin() { m_openLogin = true; }        // --login-dialog
    void showAccount() { m_openAccount = true; }    // --account-dialog
    void showShare(const std::string& folder) { requestRow(folder, RowAction::Share); } // --share-dialog <folder>
    void showHistory(const std::string& folder) { requestRow(folder, RowAction::History); } // --history-dialog <folder>
    void showLocks(const std::string& folder) { requestRow(folder, RowAction::Locks); } // --locks-dialog <folder>
    // --sync-dialog <file,file>: the conflict dialog with these files (screen check; applying it would run a sync of no folder)
    void showSyncConflicts(const std::vector<std::string>& files) {
        m_syncFiles = files;
        m_syncChoice.assign(files.size(), 0);
        m_openSyncDialog = true;
    }
    void showMods(const std::string& project) { m_askMods = project; } // --mods-dialog <project folder>: the Mods dialog (screen check)
    void showEngineInstall(const std::string& version) { m_askEngine = version; } // --ask-engine <version>: the install dialog (screen check)

private:
    enum class Page { Projects, Tools };
    Page m_page = Page::Projects;
    // Commands: shortcuts, palette and the shortcuts window (engine docs/TOOL_DESIGN.md section 4 "Commands")
    void buildCommands(const std::string& userDir);
    void paletteItems(const char* query, const mkkit::Palette::Add& add);
    mkkit::Shell m_shell;
    bool m_listFocused = false; // Enter, Delete and F2 act on the focused project list
    void header();
    // Settings (a modal: General, Engines). Occasional things live here instead of pages
    enum class SettingsPage { General, Engines };
    SettingsPage m_settingsPage = SettingsPage::General;
    bool m_openSettings = false;
    void settingsPopup();
    void generalSettings();
    bool managerUpdateAvailable() const;
    // icon + label button of an occasional screen (TOOL_DESIGN section 1); primary = the page's one accent-filled button
    bool actionButton(const char* glyph, const std::string& label, bool primary = false, const char* tooltip = nullptr);
    float actionWidth(const char* glyph, const std::string& label) const; // what actionButton draws with: size rows by this
    void pageTitle(const char* title);
    mkkit::ProjectIcons m_projectIcons;           // each project's icon, else the MealKit logo
    std::map<std::string, SDL_Texture*> m_icons; // template pictures by file (templateTexture)
    SDL_Texture* m_managerLogo = nullptr; // the Manager's own logo (ManagerLogo.h), the top bar
    bool m_managerLogoLoaded = false;
    SDL_Texture* managerLogoTexture();
    // Icon file dialog (returns on another thread): the project it is for, then the picked PNG ("\x01" while waiting)
    std::string m_iconFor;
    std::string m_pickedIcon;
    void pickIcon(const std::string& project);
    void takePickedIcon();
    // Mods of a project's game (Catalog.h "Mods of a game"): [Mods...] in the project's menu opens the dialog; the pack file dialog returns on another thread
    std::string m_modsProject, m_modsGame; // the project folder and the game's name (mealkit.project name); blank = closed
    std::string m_modsFolder;
    std::vector<InstalledMod> m_mods;
    std::string m_pickedMod;            // the picked .pak ("\x01" while the dialog is open)
    std::string m_modConfirmRemove;     // the id whose [Delete] was pressed once
    std::string m_askMods;
    std::string m_modCookTool;          // the project's engine's mealkit_modcook (blank: not built)
    void openMods(const Project& project);
    void modsDialog();
    void pickMod();
    void resetIcon(const std::string& project);
    // Tools page (docs/UX_REVIEW.md 3.6): the suite's own tools (always shown), installed tools and the release index's tools merged by name
    struct ToolRowView {
        std::string name;
        const SuiteTool* suite = nullptr;     // one of the MealKit tool family (built-in summary and app icon)
        const Tool* installed = nullptr;
        const ToolRelease* release = nullptr; // the newest that matches an installed engine, else the newest listed
        bool matches = false;
        bool editor = false; // MkEditor: comes with an engine, so the card shows the engine of the chosen project (editorCard)
    };
    std::map<std::string, SDL_Texture*> m_toolIcons; // suite tools' app icons (ToolIcons.h), by name
    SDL_Texture* suiteIcon(const SuiteTool& tool);
    void toolCard(const ToolRowView& row, ImVec2 pos, ImVec2 size, const std::string& project, const Project* projectInfo);
    void editorCard(ImVec2 pos, ImVec2 size, const Project* project);
    void cardFrame(ImVec2 pos, ImVec2 size, SDL_Texture* icon, const std::string& name, const std::string& state, const ImVec4& stateColor, bool ready, const std::string& summary);
    std::vector<ToolRowView> toolRows() const;
    bool toolUpdatable(const ToolRowView& row) const;
    void installTool(const std::string& name);
    void launchTool(const Tool& tool, const std::string& project);
    std::string toolProject() const;
    void writeAvailableToolsFile();
    bool canOpenWith() const;                          // a tool is installed or can be
    void openWithItems(const Project& p, bool busy);   // the row's tools button
    void openWithMenu(const Project& p, bool busy);    // the same under "Open with Tool" in the project menu
    void toolProjectPicker(const Project* project);    // the Tools page: which project [Open] uses
    std::vector<std::string> m_toolQueue; // tools waiting to install ([Update All])
    bool m_jobChangesLanguage = false;    // the running job installs or removes an editor language pack
    std::string m_jobInstallsTool;        // the running job installs this tool
    std::string m_openAfterInstall, m_openAfterInstallProject;
    std::string m_confirmUninstall;
    // Renaming in place (docs/UX_REVIEW.md 3.2): click the selected row's name or F2, Enter asks, then the engine's tools\rename_project.ps1
    std::string m_renaming;  // project folder whose name is being edited
    char m_renameText[64] = {};
    bool m_renameFocus = false;
    bool m_renameActive = false;
    std::string m_confirmRenameFor, m_confirmRenameTo;
    void startRename(const Project& p);
    void renamePopup();
    bool canRename(const Project& p) const;
    bool editorOpen(const std::string& project) const;
    // Moving (docs/UX_REVIEW.md 3.2): click the selected row's folder, pick where it goes, confirm, then the engine's tools\move_project.ps1
    std::string m_pickProject;                  // the project a folder pick (4, 5) is for
    std::string m_confirmMoveFor, m_confirmMoveTo;
    std::string m_jobMoveFrom, m_jobMoveTo;     // the running move job: the list is repointed when it succeeds
    bool canMove(const Project& p) const;
    void movePopup();
    void projectTile(const Project& p, float size);
    void reload();
    void finishJob();
    void languagePacks(); // [Settings] > General: editor language packs to install, update and remove
    void drawWindow();
    void projectsTab();
    void enginesTab();
    void toolsTab();
    void newProjectPopup();
    void statusBar();
    void openProject(const Project& project);
    void installEngine(const Release& release);
    // Engine install asks which tools for that engine come along (docs/UX_REVIEW.md 3.6); straight to installEngine when none fit
    void requestEngineInstall(const Release& release);
    void engineInstallPopup();
    Release m_engineToInstall;
    std::string m_askEngine;
    std::vector<std::pair<std::string, bool>> m_engineTools; // tool name, checked
    std::vector<const ToolRelease*> toolsForEngine(const std::string& version) const;
    void runScript(const std::string& label, const std::string& script, const std::vector<std::string>& args,
                   const std::string& addOnSuccess = {});
    void pickFolder(int purpose, const std::string& project = {}); // 0 import project, 1 add engine, 2 new project location, 3 default location (settings),
    //                                                         4 find a missing project (project = its listed folder), 5 move a project into a folder
    void takePickedFolder();

    Catalog m_catalog;
    std::string m_extraEngine;
    Job m_job;
    std::string m_jobAdd; // project folder to add to the recent list if the job succeeds
    std::string m_status;
    bool m_statusError = false;
    std::string m_jobOutput; // output of a failed job (expanded from the status line)
    double m_statusTime = 0.0; // when m_status was set: a success fades after a few seconds, a failure stays until closed
    void setStatus(const std::string& text, bool error);
    bool statusVisible() const;

    std::string m_selected;

    // [Engines] tab: engines in the release index (scripts\install.ps1 list), installed with install.ps1 engine
    std::vector<Release> m_releases;
    std::string m_releasesError;
    bool m_releasesFetched = false;
    bool m_jobListsReleases = false;
    bool m_jobInstallsEngine = false;
    Release m_managerRelease; // the index's Manager entry (update check)
    std::vector<LanguageRelease> m_languageReleases;   // the index's editor language packs ([Settings] > General)
    std::vector<InstalledLanguage> m_installedLanguages; // <user folder>/languages, read at start and after each change
    std::vector<ToolRelease> m_toolReleases; // the index's tools ([Tools] tab)
    bool m_jobUpdatesManager = false;

    // C++ compiler and DXC on this PC (install.ps1 check, once at start and on [Check Again])
    Toolchain m_toolchain;
    bool m_toolchainRequested = false;
    bool m_jobChecksToolchain = false;
    void toolchainBanner();

    char m_search[128] = {};

    // [Projects] tab list: column sort (-1 = recent order; favorites stay on top) and keyboard
    int m_sortColumn = -1;
    bool m_sortAscending = true;
    bool m_showHidden = false; // the list also shows projects whose folder is gone or that live in %TEMP%
    bool m_focusSearch = false;
    // Changes picked while drawing the list, applied after it (reload rebuilds the list, so pointers into it die)
    std::string m_pendingRemove;
    std::string m_pendingFavorite;
    bool m_pendingFavoriteOn = false;
    // Row actions (the row's buttons, Enter, double-click and the menu), run after the list is drawn
    enum class RowAction { Open, Upgrade, InstallEngine, FindEngine, Locate, Sync, Locks, History, Share, BackToMain };
    std::string m_pendingAction;
    RowAction m_pendingKind = RowAction::Open;
    void requestRow(const std::string& folder, RowAction kind) {
        m_pendingAction = folder;
        m_pendingKind = kind;
    }
    // [Sync] (AppSync.cpp): the job runs "MkManager --sync <folder>"; conflicts open a dialog with a choice per file
    std::string m_jobSync;                 // project folder of the running sync job
    std::string m_syncFolder;              // the folder whose merge waits for the choices
    std::vector<std::string> m_syncFiles;  // conflicted files
    std::vector<int> m_syncChoice;         // 0 = mine, 1 = received, per file
    bool m_openSyncDialog = false;
    // [Get Game]: a git address and a folder; the job runs "MkManager --get" (clone, add to the list, install the engine it pins)
    bool m_openGet = false;
    bool m_jobGet = false;
    char m_getAddress[512] = {};
    char m_getLocation[512] = {};
    void getGameDialog();
    // Asset locks (Git LFS): who holds which file, lock and unlock. Every step is a "MkManager --locks/--lock/--unlock/--lockable" job
    enum class LocksJob { None, List, Lockable, Act };
    LocksJob m_locksJob = LocksJob::None;
    bool m_locksListed = false; // the list has been read (a start is refused while another job runs, so the window retries)
    bool m_openLocks = false;
    std::string m_locksFolder;
    std::vector<LfsLock> m_locks;
    std::vector<std::string> m_lockable;
    bool m_lockableLoaded = false;
    char m_locksFilter[128] = {};
    std::string m_locksMessage;
    void locksDialog();
    void startLocksJob(LocksJob what, const std::vector<std::string>& args);
    void finishLocks();
    // Review: my work on a branch with a pull request ("MkManager --share" / "--back-to-main" jobs)
    enum class ShareStage { Ask, Running, Result };
    bool m_openShare = false;
    bool m_jobShare = false;
    bool m_shareBack = false;
    ShareStage m_shareStage = ShareStage::Ask;
    std::string m_shareFolder;
    char m_shareTitle[128] = {};
    ShareResult m_shareResult;
    void shareDialog();
    void startShare(bool back);
    void finishShare();
    // Change history and going back: every step is a "MkManager --history/--history-files/--restore" job
    enum class HistoryJob { None, List, Files, Act };
    HistoryJob m_historyJob = HistoryJob::None;
    bool m_openHistory = false;
    bool m_historyListed = false; // as m_locksListed: a refused start is retried by the window
    std::string m_historyFolder;
    std::vector<HistoryEntry> m_history;
    int m_historySelected = -1;
    std::vector<HistoryChange> m_historyFiles;
    bool m_historyFilesLoaded = false;
    bool m_historyConfirm = false; // asked "go back to this?"
    std::string m_historyMessage;
    bool m_historyMessageGood = false;
    void historyDialog();
    void startHistoryJob(HistoryJob what, const std::vector<std::string>& args);
    void finishHistory();
    void selectHistory(int index);
    // Sign in to GitHub: the sync/get that needed it runs again once the login is done
    bool m_openLogin = false;
    bool m_jobLogin = false;
    bool m_openLoginWait = false;
    std::string m_loginCode;
    bool m_jobSetup = false;
    std::string m_loginRetrySync; // project folder to sync again, or blank
    bool m_loginRetryGet = false;
    bool m_openAccount = false;
    bool m_jobAvatar = false;
    std::string m_avatarFor;         // the account whose picture was asked for (once per account and start)
    SDL_Texture* m_avatar = nullptr; // its picture, loaded from the user folder
    std::string m_avatarLoaded;
    std::string avatarFile() const;
    SDL_Texture* avatarTexture();
    bool m_jobLogout = false;
    void accountDialog(); // the profile circle in the header opens it: who is signed in, sign in/out, git
    void startLogout();
    void loginDialog();
    void loginWaitDialog(); // while the browser sign-in runs: the one-time code and a button to the page
    std::string loginCodeFile() const;
    void startLogin();
    void startSetup(const char* what); // "git" or "compiler": install.ps1 setup

    void startGetGame();
    std::map<std::string, bool> m_gitFolders; // project folder -> has .git (read once per reload: the row's Sync button)
    bool isGitProject(const std::string& directory);
    void startSync(const Project& project);
    void continueSync(bool cancel);
    void finishSync();
    void syncDialog();
    void projectList(bool busy);
    const Project* selectedProject() const;
    void projectMenu(const Project& p, bool busy);
    void removeMissingProjects();
    std::string iconLabel(const char* glyph, const char* label) const;
    // Icon-only button with its name (and an optional second line) in the tooltip; the name when there's no icon font.
    // suffix is shown after the glyph (a count or a version)
    bool iconButton(const char* glyph, const std::string& name, bool small = false, const char* detail = nullptr, const std::string& suffix = {});

    bool m_openNew = false;
    char m_newName[64] = "MyGame";
    int m_newTemplate = 0; // index into the engine's template cards; one past the last = another sample repo (new_project.ps1 -Template <address or folder>)
    char m_newSampleRepo[512] = {};
    SDL_Texture* templateTexture(const std::string& file); // a template card's picture (cached in m_icons by file)
    void templateCards(const EngineTemplates& templates);
    char m_newLocation[512] = {};
    char m_buildCache[512] = {};
    int m_newEngine = 0;
    // Source modules to add to the new project (new_project.ps1 -Modules): the registry list of the chosen engine (module.ps1 search -Tsv), read in the background

    // Folder picker dialog (returns from another thread)
    std::mutex m_pickMutex;
    std::string m_picked;
    int m_pickPurpose = -1;
};

} // namespace mkmanager
