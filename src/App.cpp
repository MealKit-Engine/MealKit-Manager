// Manager window: commands, frame, header, project rename/move, Projects page.
#include "AppShared.h"
#include "DesktopEntries.h"
#include "ImageFile.h"
#include "Logo.h"
#include "ManagerLogo.h"

namespace mkmanager {

void App::buildCommands(const std::string& userDir) {
    // The selected project, while its page is shown; the command line's palette has no row focus to ask
    const auto selected = [this]() -> const Project* { return m_page == Page::Projects ? selectedProject() : nullptr; };
    const auto idle = [this] { return !m_job.running(); };
    const auto list = [this] { return m_listFocused; };
    const auto onSelected = [selected, idle] { const Project* p = selected(); return p && p->valid && idle(); };
    using namespace mkkit::keys;
    m_shell.setup(&tr, userDir, iconFont, {
        {.name = trn("New Project"), .chord = kNew, .enabled = idle, .run = [this] { m_openNew = true; }, .section = trn("File")},
        {.name = trn("Sign in to GitHub"), .enabled = idle, .run = [this] { m_openLogin = true; }, .section = trn("File")},
        {.name = trn("Get Game..."), .enabled = idle, .run = [this] { m_openGet = true; }, .section = trn("File")},
        {.name = trn("Import..."), .chord = kOpen, .enabled = idle, .run = [this] { pickFolder(0); }, .section = trn("File")},
        {.name = trn("Settings"), .chord = kSettings, .run = [this] { m_openSettings = true; }, .section = trn("File")},
        {.name = trn("Open in Editor"), .chord = ImGuiKey_Enter, .chord2 = ImGuiKey_KeypadEnter, .enabled = onSelected,
         .run = [this, selected] { if (const Project* p = selected()) requestRow(p->directory, RowAction::Open); }, .section = trn("Edit"),
         .keysApply = list},
        {.name = trn("Sync"), .enabled = onSelected, .run = [this, selected] { if (const Project* p = selected()) requestRow(p->directory, RowAction::Sync); },
         .section = trn("Edit")},
        {.name = trn("Rename"), .chord = kRename, .enabled = [this, selected, idle] { return selected() && idle() && canRename(*selected()); },
         .run = [this, selected] { if (const Project* p = selected()) startRename(*p); }, .section = trn("Edit"), .keysApply = list},
        {.name = trn("Remove from List"), .chord = kDelete, .enabled = [selected] { return selected() != nullptr; },
         .run = [this, selected] { if (const Project* p = selected()) m_pendingRemove = p->directory; }, .section = trn("Edit"),
         .keysApply = list},
        {.name = trn("Show Folder"), .enabled = [selected] { const Project* p = selected(); return p && p->valid; },
         .run = [selected] { if (const Project* p = selected()) SDL_OpenURL(("file:///" + p->directory).c_str()); }, .section = trn("Edit")},
        {.name = trn("Copy Path"), .enabled = [selected] { return selected() != nullptr; },
         .run = [selected] { if (const Project* p = selected()) SDL_SetClipboardText(p->directory.c_str()); }, .section = trn("Edit")},
        {.name = trn("Search"), .chord = kFind, .run = [this] { m_page = Page::Projects, m_focusSearch = true; }, .section = trn("Edit"),
         .flags = mkkit::kWhileTyping},
        {.name = trn("Projects"), .chord = ImGuiMod_Ctrl | ImGuiKey_1, .run = [this] { m_page = Page::Projects; }, .section = trn("View")},
        {.name = trn("Tools"), .chord = ImGuiMod_Ctrl | ImGuiKey_2, .run = [this] { m_page = Page::Tools; }, .section = trn("View")},
        {.name = trn("Refresh"), .chord = kRefresh, .run = [this] { reload(); }, .section = trn("View")},
    });
}

void App::paletteItems(const char* query, const mkkit::Palette::Add& add) {
    if (!m_job.running())
        for (const Project& p : m_catalog.projects()) {
            if (!p.valid) continue;
            const std::string directory = p.directory;
            add(p.name, tr("Open Project"),
                [this, directory] {
                    m_page = Page::Projects;
                    m_selected = directory;
                    requestRow(directory, RowAction::Open);
                },
                mkkit::fuzzyScore(p.name, query));
        }
    for (const ToolRowView& row : toolRows()) {
        if (!row.installed) continue;
        const std::string name = row.name;
        add(name, tr("Tools"),
            [this, name] {
                for (const ToolRowView& r : toolRows())
                    if (r.name == name && r.installed) return launchTool(*r.installed, toolProject());
            },
            mkkit::fuzzyScore(name, query));
    }
}

void App::init(const std::string& extraEngine, const std::string& userDir) {
    buildCommands(userDir);
    m_extraEngine = extraEngine;
    Engine probe;
    if (!extraEngine.empty() && readEngine(extraEngine, probe)) m_catalog.addEngine(extraEngine);
    reload();
    setLanguage(m_catalog.language());
    const std::string location = defaultProjectLocation();
    std::snprintf(m_newLocation, sizeof(m_newLocation), "%s", location.c_str());
    std::snprintf(m_buildCache, sizeof(m_buildCache), "%s", buildCache().c_str());
    if (!m_catalog.projects().empty()) m_selected = m_catalog.projects()[0].directory;
}

void App::reload() {
    m_catalog.load(m_extraEngine);
    m_installedLanguages = installedLanguages();
    m_gitFolders.clear();
    if (syncDesktopEntries && syncLinuxDesktopEntries(m_catalog, currentExecutablePath())) {
        const std::string appsDir = desktopApplicationsFolder();
        if (!appsDir.empty()) {
            std::string error;
            launchDetached({"update-desktop-database", appsDir}, error);
        }
    }
}

void App::frame() {
    mkkit::followLanguage();
    takePickedFolder();
    takePickedIcon();
    if (m_job.takeFinished()) {
        if (m_jobChecksToolchain) {
            m_jobChecksToolchain = false;
            m_toolchain = parseToolchain(m_job.output());
        } else if (m_jobListsReleases) { // release list: shows in the [Engines] tab
            m_jobListsReleases = false;
            m_releases = parseReleaseList(m_job.output());
            m_managerRelease = parseManagerRelease(m_job.output());
            m_toolReleases = parseToolReleases(m_job.output());
            m_languageReleases = parseLanguageReleases(m_job.output());
            writeAvailableToolsFile();
            m_releasesError = m_job.exitCode() != 0 ? m_job.output() : std::string();
        } else {
            finishJob();
        }
    }
    if (!m_job.running() && !m_toolQueue.empty()) { // [Update All]: the next tool once the last one finished
        const std::string next = m_toolQueue.front();
        m_toolQueue.erase(m_toolQueue.begin());
        installTool(next);
    }
    if (!m_toolchainRequested && !m_job.running()) {
        m_toolchainRequested = true;
        if (m_job.start(tr("Toolchain check"), powershellArgs(installerScript(), {"check"}))) m_jobChecksToolchain = true;
    }
    // The signed-in account's picture (a public file, cached in the user folder): fetched once per account
    if (!m_job.running() && m_toolchain.checked && !m_toolchain.githubAccount.empty() && m_avatarFor != m_toolchain.githubAccount) {
        m_avatarFor = m_toolchain.githubAccount;
        if (!mkcontract::pathExists(avatarFile()) &&
            m_job.start(tr("GitHub picture"), powershellArgs(installerScript(), {"avatar", "-Name", m_avatarFor, "-Out", avatarFile()}))) m_jobAvatar = true;
    }
    // Release list at start too: the [Projects] tab offers the engine a project is missing
    if (!m_releasesFetched && !m_job.running() && !releaseIndex().empty()) {
        m_releasesFetched = true;
        if (m_job.start(tr("Engine list"), powershellArgs(installerScript(), {"list", "-Index", releaseIndex()}))) m_jobListsReleases = true;
    }
    if (!m_askEngine.empty() && m_releasesFetched && !m_jobListsReleases) {
        for (const Release& r : m_releases)
            if (r.version == m_askEngine) requestEngineInstall(r);
        m_askEngine.clear();
    }
    drawWindow();
}

// No C++ compiler: game code (the game DLL) can't be built here. Shown on the [Projects] and [Engines] tabs
void App::toolchainBanner() {
    if (!m_toolchain.checked || (m_toolchain.compiler && m_toolchain.git && m_toolchain.lfs)) return;
    const ImVec4 warn = theme::warning();
    if (m_toolchain.compiler) { // only git is missing
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(warn, "%s", tr("git or git-lfs isn't installed: Get Game and Sync need them."));
        ImGui::SameLine();
        ImGui::BeginDisabled(m_job.running());
#ifdef _WIN32
        if (actionButton(kIconDownload, tr("Install git"), true)) startSetup("git");
        ImGui::SameLine();
#else
        ImGui::TextDisabled("%s", kInstallToolsCommand);
        ImGui::SameLine();
#endif
        if (iconButton(kIconRefresh, tr("Check Again"))) m_toolchainRequested = false;
        ImGui::EndDisabled();
        ImGui::Separator();
        return;
    }
    ImGui::TextColored(warn, "%s", tr("No C++ compiler on this PC: game code can't be built, so projects can't open in the editor."));
#ifdef _WIN32
    ImGui::TextUnformatted(tr("Install Visual Studio Build Tools with C++ (about 6 GB), from a terminal:"));
#else
    ImGui::TextUnformatted(tr("Install a C++ compiler, CMake and Ninja, from a terminal:"));
#endif
    static char line[256];
    std::snprintf(line, sizeof(line), "%s", kInstallToolsCommand);
    ImGui::SetNextItemWidth(-ImGui::CalcTextSize("Check Again ").x * 2.6f);
    ImGui::InputText("##winget", line, sizeof(line), ImGuiInputTextFlags_ReadOnly);
    ImGui::SameLine();
    if (iconButton(kIconCopy, tr("Copy"))) SDL_SetClipboardText(kInstallToolsCommand);
    ImGui::SameLine();
    ImGui::BeginDisabled(m_job.running());
#ifdef _WIN32
    if (actionButton(kIconDownload, tr("Install"), true, tr("Installs Visual Studio Build Tools with C++ through winget; Windows asks for permission."))) startSetup("compiler");
    ImGui::SameLine();
#endif
    if (iconButton(kIconRefresh, tr("Check Again"))) m_toolchainRequested = false;
    ImGui::EndDisabled();
    ImGui::TextDisabled("%s", tr("Without a compiler, use designer mode: open a project from the shared folder a programmer builds."));
    ImGui::Separator();
}

void App::finishJob() {
    if (m_jobAvatar) { // silent: the circle shows the picture once the file is there (or the first letter if the download failed)
        m_jobAvatar = false;
        m_avatarLoaded.clear();
        return;
    }
    if (m_locksJob != LocksJob::None) {
        finishLocks();
        return;
    }
    if (m_historyJob != HistoryJob::None) {
        finishHistory();
        return;
    }
    if (m_jobShare) {
        finishShare();
        return;
    }
    if (m_jobSetup) { // git or the compiler was installed: look again (a new git isn't on this process's PATH yet)
        m_jobSetup = false;
        m_toolchainRequested = false;
#ifdef _WIN32
        if (m_job.exitCode() == 0) {
            const char* programFiles = std::getenv("ProgramFiles");
            const std::string cmd = std::string(programFiles ? programFiles : "C:\\Program Files") + "\\Git\\cmd";
            const char* path = std::getenv("PATH");
            SDL_setenv_unsafe("PATH", (cmd + ";" + (path ? path : "")).c_str(), 1);
        }
#endif
        setStatus(m_job.exitCode() == 0 ? tr("Installed.") : trf("Install failed: %s", m_job.output().c_str()), m_job.exitCode() != 0);
        return;
    }
    if (m_jobLogout) {
        m_jobLogout = false;
        m_toolchainRequested = false;
        setStatus(m_job.exitCode() == 0 ? tr("Signed out of GitHub.") : trf("Sign-out failed: %s", m_job.output().c_str()), m_job.exitCode() != 0);
        return;
    }
    if (m_jobLogin) { // signed in: run again what asked for it
        m_jobLogin = false;
        if (m_job.exitCode() != 0) {
            setStatus(trf("Sign-in failed: %s", m_job.output().c_str()), true);
            m_loginRetrySync.clear();
            m_loginRetryGet = false;
            return;
        }
        setStatus(tr("Signed in to GitHub."), false);
        m_toolchainRequested = false; // read the account name again
        if (!m_loginRetrySync.empty()) {
            const std::string folder = std::exchange(m_loginRetrySync, std::string());
            for (const Project& p : m_catalog.projects())
                if (sameDirectory(p.directory, folder)) {
                    startSync(p);
                    break;
                }
        } else if (std::exchange(m_loginRetryGet, false)) {
            startGetGame();
        }
        return;
    }
    if (m_jobGet) { // "got <folder> (engine <version>)" is the command's last line: select the new game
        m_jobGet = false;
        const std::string output = m_job.output();
        if (m_job.exitCode() == 6) {
            m_loginRetryGet = true;
            m_openLogin = true;
            setStatus(tr("This game needs a GitHub sign-in."), true);
            return;
        }
        const size_t at = output.rfind("got ");
        if (m_job.exitCode() == 0 && at != std::string::npos) {
            const size_t end = output.find(" (engine", at);
            if (end != std::string::npos) m_selected = normalizeDirectory(output.substr(at + 4, end - at - 4));
        }
    }
    if (!m_jobSync.empty()) {
        finishSync();
        reload();
        return;
    }
    const bool ok = m_job.exitCode() == 0;
    setStatus(ok ? trf("%s: done", m_job.label().c_str()) : trf("%s: failed (exit code %d)", m_job.label().c_str(), m_job.exitCode()), !ok);
    m_jobOutput = ok ? std::string() : m_job.output();
    if (ok && !m_jobAdd.empty()) {
        m_catalog.addRecent(m_jobAdd);
        m_selected = normalizeDirectory(m_jobAdd);
    }
    m_jobAdd.clear();
    if (!m_jobMoveFrom.empty()) {
        if (ok) {
            m_catalog.replaceProject(m_jobMoveFrom, m_jobMoveTo);
            m_selected = normalizeDirectory(m_jobMoveTo);
            setStatus(trf("Moved to %s", m_jobMoveTo.c_str()), false);
        }
        m_jobMoveFrom.clear();
        m_jobMoveTo.clear();
    }
    if (m_jobUpdatesManager) { // new files are in place: start the new Manager and quit this one
        m_jobUpdatesManager = false;
        std::string error;
        if (ok && launchDetached({mkcontract::joinPath(mkcontract::joinPath(userDirectory(), "manager"), std::string("MealKitManager") + kExeSuffix)}, error))
            quitRequested = true;
        else if (ok)
            setStatus(trf("Updated, but the new Manager didn't start: %s", error.c_str()), true);
    }
    if (m_jobChangesLanguage) {
        m_jobChangesLanguage = false;
        m_installedLanguages = installedLanguages();
        if (ok) setStatus(tr("Language packs changed. The editor shows them the next time it starts."), false);
    }
    if (!m_jobInstallsTool.empty()) {
        const std::string tool = m_jobInstallsTool;
        m_jobInstallsTool.clear();
        if (tool == m_openAfterInstall) {
            const std::string project = m_openAfterInstallProject;
            m_openAfterInstall.clear();
            m_openAfterInstallProject.clear();
            if (ok) {
                reload();
                if (const Tool* t = m_catalog.installedTool(tool)) launchTool(*t, project);
            }
        }
    }
    if (m_jobInstallsEngine) {
        m_jobInstallsEngine = false;
        const std::string folder = installedFolder(m_job.output());
        if (ok && !folder.empty()) m_catalog.addEngine(folder);
        if (!ok) m_toolQueue.clear(); // tools picked with the engine wait for it: nothing to match without it
    }
    reload();
}

App::~App() {
    for (auto& [folder, texture] : m_icons)
        if (texture) SDL_DestroyTexture(texture);
    if (m_logo) SDL_DestroyTexture(m_logo);
    if (m_managerLogo) SDL_DestroyTexture(m_managerLogo);
    for (auto& [name, texture] : m_toolIcons)
        if (texture) SDL_DestroyTexture(texture);
}

SDL_Texture* App::logoTexture() {
    if (m_logoLoaded || !renderer) return m_logo;
    m_logoLoaded = true;
    if (SDL_Surface* surface = SDL_LoadPNG_IO(SDL_IOFromConstMem(kLogoPng, sizeof(kLogoPng)), true)) {
        m_logo = SDL_CreateTextureFromSurface(renderer, surface);
        if (m_logo) SDL_SetTextureScaleMode(m_logo, SDL_SCALEMODE_LINEAR);
        SDL_DestroySurface(surface);
    }
    return m_logo;
}

SDL_Texture* App::managerLogoTexture() {
    if (m_managerLogoLoaded || !renderer) return m_managerLogo;
    m_managerLogoLoaded = true;
    if (SDL_Surface* surface = SDL_LoadPNG_IO(SDL_IOFromConstMem(kManagerLogoPng, sizeof(kManagerLogoPng)), true)) {
        m_managerLogo = SDL_CreateTextureFromSurface(renderer, surface);
        if (m_managerLogo) SDL_SetTextureScaleMode(m_managerLogo, SDL_SCALEMODE_LINEAR);
        SDL_DestroySurface(surface);
    }
    return m_managerLogo;
}

namespace {
std::mutex g_iconMutex;
void SDLCALL onIconPicked(void* userdata, const char* const* filelist, int) {
    std::lock_guard<std::mutex> lock(g_iconMutex);
    *static_cast<std::string*>(userdata) = (filelist && filelist[0]) ? filelist[0] : "";
}
} // namespace

// Click on the selected row's icon: pick a PNG, copied into the project as icon.png (docs/UX_REVIEW.md 3.2)
void App::pickIcon(const std::string& project) {
    {
        std::lock_guard<std::mutex> lock(g_iconMutex);
        m_iconFor = project;
        m_pickedIcon = "\x01";
    }
    static const SDL_DialogFileFilter filter = {"PNG", "png"};
    SDL_ShowOpenFileDialog(onIconPicked, &m_pickedIcon, window, &filter, 1, project.c_str(), false);
}

void App::takePickedIcon() {
    std::string picked, project;
    {
        std::lock_guard<std::mutex> lock(g_iconMutex);
        if (m_iconFor.empty() || m_pickedIcon == "\x01") return;
        picked = m_pickedIcon;
        project.swap(m_iconFor);
    }
    if (picked.empty()) return;
    std::string error;
    if (!setProjectIcon(project, picked, error)) {
        setStatus(trf("Cannot change the icon: %s", error.c_str()), true);
        return;
    }
    auto found = m_icons.find(project);
    if (found != m_icons.end()) {
        if (found->second) SDL_DestroyTexture(found->second);
        m_icons.erase(found);
    }
    reload();
}

void App::resetIcon(const std::string& project) {
    std::string error;
    if (!setProjectIcon(project, "", error)) {
        setStatus(trf("Cannot change the icon: %s", error.c_str()), true);
        return;
    }
    auto found = m_icons.find(project);
    if (found != m_icons.end()) {
        if (found->second) SDL_DestroyTexture(found->second);
        m_icons.erase(found);
    }
    reload();
}

void App::setStatus(const std::string& text, bool error) {
    m_status = text;
    m_statusError = error;
    m_statusTime = ImGui::GetTime();
}

// The status strip shows only while a job the user started runs (the start-up toolchain check and release list stay silent),
// for a few seconds after a success, and until closed after a failure
bool App::statusVisible() const {
    if (m_job.running()) return !m_jobChecksToolchain && !m_jobListsReleases && !m_jobAvatar && m_locksJob == LocksJob::None && m_historyJob == HistoryJob::None;
    if (m_status.empty()) return false;
    return m_statusError || ImGui::GetTime() - m_statusTime < 4.0;
}

bool App::managerUpdateAvailable() const {
    return !m_managerRelease.version.empty() && versionLess(MKMANAGER_VERSION, m_managerRelease.version);
}

void App::drawWindow() {
    // Not while a popup is open: it has the keys (the palette is one too, the kit leaves it alone)
    m_shell.frame([this](const char* query, const mkkit::Palette::Add& add) { paletteItems(query, add); },
                  ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId));
    m_listFocused = false;

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    // The top bar sits flush on the window edge like the other tools' menu bars; the page fills the rest
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::Begin("##manager", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar(2);
    header();
    const bool strip = statusVisible();
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    const float stripHeight = strip ? ImGui::GetFrameHeightWithSpacing() + 4.0f * dpi : 0.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * dpi, 12.0f * dpi));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * dpi, 8.0f * dpi));
    const bool page = ImGui::BeginChild("##page", ImVec2(0, -stripHeight), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar(3);
    if (page) {
        switch (m_page) {
        case Page::Projects: projectsTab(); break;
        case Page::Tools: toolsTab(); break;
        }
    }
    ImGui::EndChild();
    if (strip) {
        ImGui::SetCursorPos(ImVec2(12.0f * dpi, ImGui::GetCursorPosY() + 2.0f * dpi));
        statusBar();
    }
    newProjectPopup();
    syncDialog();
    getGameDialog();
    loginDialog();
    locksDialog();
    historyDialog();
    shareDialog();
    accountDialog();
    loginWaitDialog();
    settingsPopup();
    engineInstallPopup();
    modsDialog();
    renamePopup();
    movePopup();
    ImGui::End();
}

// Top bar (one menu-bar height, like the other tools): logo and name (About, opens the MealKit Engine page), the Projects | Tools
// tabs, settings on the right
void App::header() {
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    const float height = ImGui::GetFrameHeight() + 6.0f * dpi;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(origin, ImVec2(origin.x + width, origin.y + height), ImGui::GetColorU32(theme::gray(1)));

    // Logo + "MealKit Manager"
    const float inset = 12.0f * dpi;
    const float logo = height - 12.0f * dpi;
    const char* title = "MealKit Manager";
    float titleWidth;
    {
        theme::FontScope font(theme::kBody, true);
        titleWidth = ImGui::CalcTextSize(title).x;
    }
    const ImVec2 aboutMin(origin.x + inset - 4.0f * dpi, origin.y + 3.0f * dpi);
    const ImVec2 aboutSize(logo + 8.0f * dpi + titleWidth + 8.0f * dpi, height - 6.0f * dpi);
    ImGui::SetCursorScreenPos(aboutMin);
    if (ImGui::InvisibleButton("##about", aboutSize)) SDL_OpenURL("https://github.com/MealKit-Engine/");
    if (ImGui::IsItemHovered()) {
        draw->AddRectFilled(aboutMin, ImVec2(aboutMin.x + aboutSize.x, aboutMin.y + aboutSize.y), ImGui::GetColorU32(theme::gray(3)), theme::kFieldRounding);
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    ImGui::SetItemTooltip("%s", tr("About MealKit Engine"));
    if (SDL_Texture* texture = managerLogoTexture()) {
        const ImVec2 at(origin.x + inset, origin.y + (height - logo) * 0.5f);
        draw->AddImage(ImTextureRef(reinterpret_cast<ImTextureID>(texture)), at, ImVec2(at.x + logo, at.y + logo));
    }
    float x = origin.x + inset + logo + 8.0f * dpi;
    {
        theme::FontScope font(theme::kBody, true);
        draw->AddText(ImVec2(x, origin.y + (height - ImGui::GetTextLineHeight()) * 0.5f), ImGui::GetColorU32(theme::gray(12)), title);
    }
    x += titleWidth + 28.0f * dpi;

    // Tabs: plain text, the current one in strong text over the accent underline (the suite's tab look)
    struct Item {
        Page page;
        const char* label;
        std::string keys;
    };
    const Item items[] = {{Page::Projects, tr("Projects"), m_shell.commands.shortcutOf("Projects")}, {Page::Tools, tr("Tools"), m_shell.commands.shortcutOf("Tools")}};
    for (const Item& item : items) {
        const bool current = m_page == item.page;
        const float padX = 10.0f * dpi;
        const ImVec2 text = ImGui::CalcTextSize(item.label);
        const ImVec2 min(x, origin.y), size(text.x + padX * 2, height);
        ImGui::SetCursorScreenPos(min);
        ImGui::PushID(item.label);
        if (ImGui::InvisibleButton("##tab", size)) m_page = item.page;
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        if (!item.keys.empty()) ImGui::SetItemTooltip("%s", item.keys.c_str());
        if (hovered && !current) draw->AddRectFilled(ImVec2(min.x, min.y + 3.0f * dpi), ImVec2(min.x + size.x, min.y + size.y - 3.0f * dpi), ImGui::GetColorU32(theme::gray(3)), theme::kFieldRounding);
        draw->AddText(ImVec2(min.x + padX, min.y + (height - text.y) * 0.5f),
                      ImGui::GetColorU32(current ? mkkit::textStrong() : theme::gray(11)), item.label);
        if (current) draw->AddRectFilled(ImVec2(min.x + padX * 0.5f, min.y + height - 2.0f * dpi), ImVec2(min.x + size.x - padX * 0.5f, min.y + height), ImGui::GetColorU32(theme::accent()));
        if (item.page == Page::Tools) { // a dot while a tool update waits (docs/UX_REVIEW.md 3.6)
            bool update = false;
            for (const ToolRowView& row : toolRows()) update |= toolUpdatable(row);
            if (update) draw->AddCircleFilled(ImVec2(min.x + size.x - 4.0f * dpi, min.y + height * 0.5f - 6.0f * dpi), 3.0f * dpi, ImGui::GetColorU32(theme::accent()));
        }
        x += size.x + 2.0f * dpi;
    }

    const float button = height - 6.0f * dpi;
    // Profile circle left of Settings: the GitHub account git signs in with (the first letter), a grey circle with a dot when nobody is
    if (m_toolchain.checked && m_toolchain.git) {
        const float diameter = button - 6.0f * dpi;
        const ImVec2 box(origin.x + width - inset - button * 2.0f - 2.0f * dpi, origin.y + 3.0f * dpi);
        ImGui::SetCursorScreenPos(box);
        if (ImGui::InvisibleButton("##account", ImVec2(button, button))) m_openAccount = true;
        const bool hover = ImGui::IsItemHovered();
        const bool signedIn = !m_toolchain.githubAccount.empty();
        const ImVec2 center(box.x + button * 0.5f, box.y + button * 0.5f);
        const float radius = diameter * 0.5f + (hover ? 1.0f * dpi : 0.0f);
        SDL_Texture* picture = signedIn ? avatarTexture() : nullptr;
        if (picture) {
            draw->AddImageRounded(ImTextureRef(reinterpret_cast<ImTextureID>(picture)), ImVec2(center.x - radius, center.y - radius), ImVec2(center.x + radius, center.y + radius),
                                  ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, radius);
        } else {
            draw->AddCircleFilled(center, radius, ImGui::GetColorU32(signedIn ? theme::accent() : theme::gray(5)));
        }
        if (signedIn && !picture) {
            theme::FontScope font(theme::kBody, true);
            std::string letter(1, static_cast<char>(std::toupper(static_cast<unsigned char>(m_toolchain.githubAccount[0]))));
            const ImVec2 t = ImGui::CalcTextSize(letter.c_str());
            draw->AddText(ImVec2(center.x - t.x * 0.5f, center.y - t.y * 0.5f), IM_COL32(255, 255, 255, 255), letter.c_str());
        } else if (!signedIn) {
            draw->AddCircle(center, diameter * 0.5f * 0.45f, ImGui::GetColorU32(theme::gray(11)), 0, 1.5f * dpi);
            draw->AddCircleFilled(ImVec2(box.x + button - 5.0f * dpi, box.y + 5.0f * dpi), 3.0f * dpi, ImGui::GetColorU32(theme::warning()));
        }
        ImGui::SetItemTooltip("%s", signedIn ? trf("GitHub: %s", m_toolchain.githubAccount.c_str()).c_str() : tr("GitHub: not signed in"));
    }

    // Settings: the tooltip is only its shortcut; a dot while a newer Manager waits (Settings > General has [Update and Restart])
    const ImVec2 gear(origin.x + width - inset - button + 4.0f * dpi, origin.y + 3.0f * dpi);
    ImGui::SetCursorScreenPos(gear);
    if (ImGui::InvisibleButton("##settings", ImVec2(button, button))) {
        if (managerUpdateAvailable()) m_settingsPage = SettingsPage::General;
        m_openSettings = true;
    }
    if (ImGui::IsItemHovered()) draw->AddRectFilled(gear, ImVec2(gear.x + button, gear.y + button), ImGui::GetColorU32(theme::gray(3)), theme::kFieldRounding);
    const std::string settingsKeys = m_shell.commands.shortcutOf("Settings");
    if (managerUpdateAvailable()) ImGui::SetItemTooltip("%s\n%s", settingsKeys.c_str(), trf("MealKit Manager %s is available.", m_managerRelease.version.c_str()).c_str());
    else ImGui::SetItemTooltip("%s", settingsKeys.c_str());
    {
        const char* glyph = iconFont ? kIconSettings : "*";
        const ImVec2 g = ImGui::CalcTextSize(glyph);
        draw->AddText(ImVec2(gear.x + (button - g.x) * 0.5f, gear.y + (button - g.y) * 0.5f), ImGui::GetColorU32(theme::gray(11)), glyph);
    }
    if (managerUpdateAvailable()) draw->AddCircleFilled(ImVec2(gear.x + button - 5.0f * dpi, gear.y + 5.0f * dpi), 3.0f * dpi, ImGui::GetColorU32(theme::accent()));

    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + height));
}

void App::pageTitle(const char* title) {
    theme::FontScope font(theme::kSubtitle, true);
    ImGui::TextUnformatted(title);
}

std::string App::avatarFile() const { return pathJoin(userDirectory(), "github_" + m_avatarFor + ".png"); }

SDL_Texture* App::avatarTexture() {
    const std::string account = m_toolchain.githubAccount;
    if (account.empty() || !renderer) return nullptr;
    if (m_avatarLoaded == account) return m_avatar;
    m_avatarLoaded = account;
    if (m_avatar) SDL_DestroyTexture(m_avatar);
    m_avatar = nullptr;
    if (SDL_Surface* surface = loadPicture(pathJoin(userDirectory(), "github_" + account + ".png"))) { // GitHub serves a JPEG whatever the name says
        m_avatar = SDL_CreateTextureFromSurface(renderer, surface);
        if (m_avatar) SDL_SetTextureScaleMode(m_avatar, SDL_SCALEMODE_LINEAR);
        SDL_DestroySurface(surface);
    }
    return m_avatar;
}

bool App::actionButton(const char* glyph, const std::string& label, bool primary, const char* tooltip) {
    return mkkit::actionButton(glyph, label.c_str(), {.primary = primary, .iconFont = iconFont, .tooltip = tooltip});
}

SDL_Texture* App::projectIcon(const Project& p) {
    auto found = m_icons.find(p.directory);
    if (found != m_icons.end()) return found->second;
    SDL_Texture* texture = nullptr;
    if (renderer && p.valid) {
        std::string icon = p.icon.empty() ? std::string("icon.png") : p.icon;
        std::replace(icon.begin(), icon.end(), '\\', '/');
        if (SDL_Surface* surface = SDL_LoadPNG(pathJoin(p.directory, icon).c_str())) {
            texture = SDL_CreateTextureFromSurface(renderer, surface);
            if (texture) SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
            SDL_DestroySurface(surface);
        }
    }
    m_icons[p.directory] = texture;
    return texture;
}

// The project's icon, or a rounded tile with its first letter (the suite icon family: one mark on a colored square)
void App::projectTile(const Project& p, float size) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float rounding = size * 0.22f; // the same curve at any size
    SDL_Texture* texture = projectIcon(p);
    if (!texture && p.valid) texture = logoTexture();
    if (texture) {
        draw->AddImageRounded(ImTextureRef(reinterpret_cast<ImTextureID>(texture)), pos, ImVec2(pos.x + size, pos.y + size), ImVec2(0, 0), ImVec2(1, 1),
                              IM_COL32_WHITE, rounding);
    } else {
        draw->AddRectFilled(pos, ImVec2(pos.x + size, pos.y + size), ImGui::GetColorU32(theme::gray(5)), rounding);
        const std::string letter = "?"; // a missing project, or the logo didn't load
        theme::FontScope font(theme::kSubtitle, true);
        const ImVec2 text = ImGui::CalcTextSize(letter.c_str());
        draw->AddText(ImVec2(pos.x + (size - text.x) * 0.5f, pos.y + (size - text.y) * 0.5f), IM_COL32_WHITE, letter.c_str());
    }
    ImGui::Dummy(ImVec2(size, size));
}

const Project* App::selectedProject() const {
    for (const Project& p : m_catalog.projects())
        if (sameDirectory(m_selected, p.directory)) return &p;
    return nullptr;
}

// "<glyph> label" with the editor's icon glyphs (Fluent UI System Icons) when the icon font is loaded
float App::actionWidth(const char* glyph, const std::string& label) const {
    return mkkit::actionButtonWidth(glyph, label.c_str(), {.iconFont = iconFont});
}

std::string App::iconLabel(const char* glyph, const char* label) const {
    return iconFont ? std::string(glyph) + "  " + label : std::string(label);
}

bool App::iconButton(const char* glyph, const std::string& name, bool small, const char* detail, const std::string& suffix) {
    const bool clicked =
        mkkit::iconButton(glyph, name.c_str(), {.iconFont = iconFont, .small = small, .square = false, .detail = detail, .suffix = suffix.c_str()});
    // Every icon action has a second way in: a right-click item with its name (TOOL_DESIGN section 1)
    bool picked = false;
    if (ImGui::BeginPopupContextItem()) {
        picked = ImGui::MenuItem(iconLabel(glyph, name.c_str()).c_str());
        ImGui::EndPopup();
    }
    return clicked || picked;
}

void App::removeMissingProjects() {
    int removed = 0;
    for (const Project& p : m_catalog.projects())
        if (!p.valid) {
            m_catalog.removeRecent(p.directory);
            ++removed;
        }
    setStatus(trf("Removed %d missing project(s) from the list", removed), false);
    reload();
}

// The engine's own sample projects (no engine line: they live in the engine repo) can't be renamed (rename_project.ps1 refuses too)
bool App::canRename(const Project& p) const {
    const Engine* engine = p.valid ? m_catalog.engineFor(p) : nullptr;
    return engine && !p.engine.empty() && fileExists(pathJoin(engine->directory, "tools/rename_project.ps1"));
}

// An editor running on the project (its live info file and a live process)
bool App::editorOpen(const std::string& project) const {
    for (const mkcontract::live::Instance& i : mkcontract::live::findInstances(project))
        if (i.kind == "editor" && processAlive(i.pid)) return true;
    return false;
}

bool App::canMove(const Project& p) const {
    const Engine* engine = p.valid ? m_catalog.engineFor(p) : nullptr;
    return engine && !p.engine.empty() && fileExists(pathJoin(engine->directory, "tools/move_project.ps1"));
}

void App::movePopup() {
    if (!m_confirmMoveFor.empty() && !ImGui::IsPopupOpen("##move")) ImGui::OpenPopup("##move");
    if (!beginDialog("##move", ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) return;
    const Project* project = nullptr;
    for (const Project& p : m_catalog.projects())
        if (sameDirectory(p.directory, m_confirmMoveFor)) project = &p;
    {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(tr("Move the project folder?"));
    }
    ImGui::TextUnformatted(m_confirmMoveFor.c_str());
    ImGui::TextUnformatted(("-> " + m_confirmMoveTo).c_str());
    ImGui::TextDisabled("%s", tr("The build folder is deleted (it holds absolute paths): the game is rebuilt when it opens."));
    ImGui::Spacing();
    bool close = false;
    if (actionButton(kIconFolder, tr("Move"), true) && project) {
        const Engine* engine = m_catalog.engineFor(*project);
        if (editorOpen(project->directory)) setStatus(trf("Close the editor of %s first, then move it.", project->name.c_str()), true);
        else if (engine) {
            m_jobMoveFrom = project->directory;
            m_jobMoveTo = m_confirmMoveTo;
            runScript(trf("Move %s", project->name.c_str()), pathJoin(engine->directory, "tools/move_project.ps1"),
                      {"-Project", project->directory, "-To", m_confirmMoveTo});
            if (!m_job.running()) m_jobMoveFrom.clear();
        }
        close = true;
    }
    ImGui::SameLine();
    if (actionButton(kIconCancel, tr("Cancel")) || mkkit::cancelPressed()) close = true;
    if (close) {
        m_confirmMoveFor.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void App::startRename(const Project& p) {
    if (!canRename(p)) return;
    m_renaming = p.directory;
    std::snprintf(m_renameText, sizeof(m_renameText), "%s", p.name.c_str());
    m_renameFocus = true;
    m_renameActive = false;
}

void App::renamePopup() {
    if (!m_confirmRenameFor.empty() && !ImGui::IsPopupOpen("##rename")) ImGui::OpenPopup("##rename");
    if (!beginDialog("##rename", ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) return;
    const Project* project = nullptr;
    for (const Project& p : m_catalog.projects())
        if (sameDirectory(p.directory, m_confirmRenameFor)) project = &p;
    if (project) {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(trf("Rename %s to %s?", project->name.c_str(), m_confirmRenameTo.c_str()).c_str());
    }
    ImGui::TextDisabled("%s", tr("The exe name changes too, and the build folder is deleted: the game is rebuilt when it opens."));
    ImGui::Spacing();
    bool close = false;
    if (actionButton(kIconEdit, tr("Rename"), true) && project) {
        const Engine* engine = m_catalog.engineFor(*project);
        if (editorOpen(project->directory)) setStatus(trf("Close the editor of %s first, then rename it.", project->name.c_str()), true);
        else if (engine)
            runScript(trf("Rename %s", project->name.c_str()), pathJoin(engine->directory, "tools/rename_project.ps1"),
                      {"-Project", project->directory, "-Name", m_confirmRenameTo});
        close = true;
    }
    ImGui::SameLine();
    if (actionButton(kIconCancel, tr("Cancel")) || mkkit::cancelPressed()) close = true;
    if (close) {
        m_confirmRenameFor.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// Grouped by what the actions touch: opening | the folder on disk | the project's name and place | its icon | the list
void App::projectMenu(const Project& p, bool busy) {
    ImGui::BeginDisabled(busy || !p.valid);
    if (ImGui::MenuItem(tr("Open in Editor"), m_shell.commands.shortcutOf("Open in Editor").c_str())) requestRow(p.directory, RowAction::Open);
    if (ImGui::MenuItem(tr("Sync"))) requestRow(p.directory, RowAction::Sync);
    if (isGitProject(p.directory) && ImGui::MenuItem(tr("History..."))) requestRow(p.directory, RowAction::History);
    if (isGitProject(p.directory) && ImGui::MenuItem(tr("Share for review..."))) requestRow(p.directory, RowAction::Share);
    if (isGitProject(p.directory) && ImGui::MenuItem(tr("Back to main"))) requestRow(p.directory, RowAction::BackToMain);
    if (repoUsesLfs(p.directory) && ImGui::MenuItem(tr("Locks..."))) requestRow(p.directory, RowAction::Locks);
    ImGui::EndDisabled();
    openWithMenu(p, busy);
    ImGui::Separator();
    ImGui::BeginDisabled(!p.valid);
    if (ImGui::MenuItem(tr("Show Folder"))) SDL_OpenURL(("file:///" + p.directory).c_str());
    ImGui::EndDisabled();
    if (ImGui::MenuItem(tr("Copy Path"))) SDL_SetClipboardText(p.directory.c_str());
    ImGui::Separator();
    ImGui::BeginDisabled(busy || !canRename(p));
    if (ImGui::MenuItem(tr("Rename"), m_shell.commands.shortcutOf("Rename").c_str())) startRename(p);
    ImGui::EndDisabled();
    if (p.valid) {
        ImGui::BeginDisabled(busy || !canMove(p));
        if (ImGui::MenuItem(tr("Move Folder..."))) pickFolder(5, p.directory);
        ImGui::EndDisabled();
    } else if (ImGui::MenuItem(tr("Find Folder..."))) {
        pickFolder(4, p.directory);
    }
    ImGui::Separator();
    ImGui::BeginDisabled(!p.valid);
    if (ImGui::MenuItem(tr("Change Icon..."))) pickIcon(p.directory);
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!p.valid);
    if (ImGui::MenuItem(tr("Mods..."))) openMods(p);
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!p.valid || p.icon.empty());
    if (ImGui::MenuItem(tr("Use Default Icon"))) resetIcon(p.directory);
    ImGui::EndDisabled();
    ImGui::Separator();
    if (ImGui::MenuItem(tr("Favorite"), nullptr, p.favorite)) {
        m_pendingFavorite = p.directory;
        m_pendingFavoriteOn = !p.favorite;
    }
    if (ImGui::MenuItem(tr("Remove from List"), m_shell.commands.shortcutOf("Remove from List").c_str())) m_pendingRemove = p.directory;
}

void App::projectsTab() {
    toolchainBanner();
    const bool busy = m_job.running();
    const std::vector<Project>& projects = m_catalog.projects();
    const std::string importLabel = iconLabel(kIconFolder, tr("Import..."));

    // Nothing in the list yet: say what to do instead of showing an empty table
    if (projects.empty()) {
        mkkit::emptyState(tr("Make a new game, or import a folder that has mealkit.project."), [&] {
            ImGui::BeginDisabled(busy);
            if (actionButton(kIconAdd, tr("New Project"), true)) m_openNew = true;
            ImGui::SameLine();
            if (actionButton(kIconDownload, tr("Get Game..."), false, tr("Receive a game from its git address, with the engine it needs."))) m_openGet = true;
            ImGui::SameLine();
            if (actionButton(kIconFolder, tr("Import..."))) pickFolder(0);
            ImGui::EndDisabled();
        });
        return;
    }

    // Projects whose folder is gone and throwaway ones in %TEMP% stay out of the list until asked for (favorites always show)
    int missing = 0, temp = 0;
    for (const Project& p : projects) {
        if (p.favorite) continue;
        if (!p.valid) ++missing;
        else if (p.temp) ++temp;
    }

    int shown = 0;
    for (const Project& p : projects) shown += (containsNoCase(p.name, m_search) || containsNoCase(p.directory, m_search)) ? 1 : 0;
    const char* sorts[] = {tr("Recent"), tr("Name"), tr("Modified"), tr("Created")};
    const int sortColumns[] = {-1, 1, 4, 3}; // m_sortColumn: -1 recent order, 1 name, 4 modified, 3 created
    const int sortIndex = m_sortColumn < 0 ? 0 : m_sortColumn == 1 ? 1 : m_sortColumn == 4 ? 2 : 3;
    const ImGuiStyle& style = ImGui::GetStyle();
    float sortWidth = 0.0f;
    for (const char* label : sorts) sortWidth = std::max(sortWidth, ImGui::CalcTextSize(label).x);
    sortWidth += ImGui::GetFrameHeight() + style.FramePadding.x * 2;
    // The page's actions end the search row (one toolbar line, docs/UX_REVIEW.md 3.1)
    // Both buttons sit beside each other (Import, then New Project) with the item spacing between and after the sort box
    const float actionsWidth = actionWidth(kIconAdd, tr("New Project")) + actionWidth(kIconFolder, tr("Import...")) + actionWidth(kIconDownload, tr("Get Game...")) +
                               style.ItemSpacing.x * 3;
    const std::string searchHint = iconLabel(kIconSearch, trf("Search (%s)", m_shell.commands.shortcutOf("Search").c_str()).c_str());
    mkkit::searchField("##search", searchHint.c_str(), m_search, sizeof(m_search),
                       {.shown = shown, .total = static_cast<int>(projects.size()), .focus = std::exchange(m_focusSearch, false),
                        .width = ImGui::GetContentRegionAvail().x - sortWidth - actionsWidth - style.ItemSpacing.x});
    ImGui::SameLine();
    ImGui::SetNextItemWidth(sortWidth);
    if (ImGui::BeginCombo("##sort", sorts[sortIndex])) {
        for (int i = 0; i < 4; ++i)
            if (ImGui::Selectable(sorts[i], i == sortIndex)) {
                m_sortColumn = sortColumns[i];
                m_sortAscending = sortColumns[i] == 1; // newest first for the dates
            }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("%s", tr("Sort (favorites stay on top)"));
    ImGui::SameLine();
    ImGui::BeginDisabled(busy);
    if (actionButton(kIconDownload, tr("Get Game..."), false, tr("Receive a game from its git address, with the engine it needs."))) m_openGet = true;
    ImGui::SameLine();
    if (actionButton(kIconFolder, tr("Import..."), false, tr("Add a folder that has mealkit.project to the list."))) pickFolder(0);
    ImGui::SameLine();
    if (actionButton(kIconAdd, tr("New Project"), true, m_shell.commands.shortcutOf("New Project").c_str())) m_openNew = true;
    ImGui::EndDisabled();
    ImGui::Dummy(ImVec2(0, 2.0f));
    if (missing + temp > 0 && !m_search[0]) {
        // One quiet line, not a red warning: these are leftovers, not something wrong with the user's games
        std::string what;
        if (missing > 0) what = trf("folder gone %d", missing);
        if (temp > 0) what += (what.empty() ? "" : ", ") + trf("temp folder %d", temp);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::gray(11), "%s", (m_showHidden ? trf("Showing %d hidden project(s) (%s)", missing + temp, what.c_str())
                                                                : trf("%d project(s) hidden (%s)", missing + temp, what.c_str()))
                                                      .c_str());
        ImGui::SameLine();
        if (iconButton(m_showHidden ? kIconHide : kIconView, m_showHidden ? tr("Hide") : tr("Show"), true,
                       tr("Projects whose folder is gone, or that live in the temp folder"), m_showHidden ? tr("Hide") : tr("Show")))
            m_showHidden = !m_showHidden;
        if (missing > 0) {
            ImGui::SameLine();
            if (iconButton(kIconRemove, tr("Remove Missing from List"), true,
                           tr("Takes projects whose folder or mealkit.project is gone off the list (nothing is deleted)."), tr("Remove Missing from List")))
                removeMissingProjects();
        }
    }

    projectList(busy);

    // Changes picked in the list, now that it isn't being drawn
    if (!m_pendingFavorite.empty()) {
        m_catalog.setFavorite(m_pendingFavorite, m_pendingFavoriteOn);
        m_pendingFavorite.clear();
        reload();
    }
    if (!m_pendingRemove.empty()) {
        m_catalog.removeRecent(m_pendingRemove);
        setStatus(trf("Removed %s from the list (the folder is kept)", m_pendingRemove.c_str()), false);
        m_pendingRemove.clear();
        reload();
    }
    if (!m_pendingAction.empty()) {
        const std::string folder = m_pendingAction;
        const RowAction action = m_pendingKind;
        m_pendingAction.clear();
        for (const Project& p : m_catalog.projects()) {
            if (!sameDirectory(p.directory, folder) || !p.valid) continue;
            if (action == RowAction::Open) openProject(p);
            else if (action == RowAction::Sync) startSync(p);
            else if (action == RowAction::Share) {
                m_shareFolder = p.directory;
                m_shareBack = false;
                m_shareStage = ShareStage::Ask;
                m_shareTitle[0] = 0;
                m_shareResult = {};
                m_openShare = true;
            }
            else if (action == RowAction::BackToMain) {
                m_shareFolder = p.directory;
                startShare(true);
            }
            else if (action == RowAction::History) {
                m_historyFolder = p.directory;
                m_history.clear();
                m_historyFiles.clear();
                m_historySelected = -1;
                m_historyFilesLoaded = false;
                m_historyListed = false;
                m_historyConfirm = false;
                m_historyMessage.clear();
                m_openHistory = true;
                startHistoryJob(HistoryJob::List, {"--history", p.directory});
            }
            else if (action == RowAction::Locks) {
                m_locksFolder = p.directory;
                m_locks.clear();
                m_lockable.clear();
                m_lockableLoaded = false;
                m_locksListed = false;
                m_locksMessage.clear();
                m_locksFilter[0] = 0;
                m_openLocks = true;
                startLocksJob(LocksJob::List, {"--locks", p.directory});
            }
            else if (action == RowAction::Upgrade) {
                if (const Engine* engine = m_catalog.engineFor(p))
                    runScript(tr("Upgrade"), pathJoin(engine->directory, "tools/upgrade_project.ps1"), {"-Project", p.directory});
            } else if (action == RowAction::Locate) {
                pickFolder(4, p.directory);
            } else if (action == RowAction::InstallEngine) {
                if (const Release* release = Catalog::releaseFor(p, m_releases)) requestEngineInstall(*release);
            }
            break;
        }
    }
}

} // namespace mkmanager
