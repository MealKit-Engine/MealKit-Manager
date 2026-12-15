// Manager window: [Sync] of a project (docs: engine notes/COLLABORATION_PROPOSAL "Sync") and its conflict choice dialog.
// The sync itself runs as a job of its own process (MealKitManager --sync, main.cpp): the status bar, the busy state and the output
// view of every other job come with it. This file starts it, reads its SYNC lines (Sync.h) and asks which file to keep when both sides changed one.
#include "AppShared.h"

namespace mkmanager {
namespace {

std::string managerExe() {
    const char* base = SDL_GetBasePath();
    return pathJoin(base ? base : "", std::string("MealKitManager") + kExeSuffix);
}

std::string trimmedCopy(const char* text) {
    std::string out = text;
    while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back()))) out.pop_back();
    size_t start = 0;
    while (start < out.size() && std::isspace(static_cast<unsigned char>(out[start]))) ++start;
    return out.substr(start);
}

std::string folderName(const std::string& directory) {
    std::string name = directory;
    while (!name.empty() && (name.back() == '/' || name.back() == '\\')) name.pop_back();
    const size_t slash = name.find_last_of("/\\");
    return slash == std::string::npos ? name : name.substr(slash + 1);
}

} // namespace

bool App::isGitProject(const std::string& directory) {
    auto found = m_gitFolders.find(directory);
    if (found != m_gitFolders.end()) return found->second;
    return m_gitFolders[directory] = mkcontract::pathExists(pathJoin(directory, ".git"));
}

void App::startSetup(const char* what) {
    if (!m_job.start(trf("Installing %s", what), powershellArgs(installerScript(), {"setup", "-Name", what}))) return;
    m_jobSetup = true;
    m_jobOutput.clear();
    setStatus(trf("Installing %s...", what), false);
}

void App::startLogin() {
    std::remove(loginCodeFile().c_str()); // no code from an earlier sign-in
    if (!m_job.start(tr("Sign in to GitHub"), {managerExe(), "--login", "--login-code-file", loginCodeFile()})) return;
    m_jobLogin = true;
    m_loginCode.clear();
    m_openLoginWait = true;
    m_jobOutput.clear();
    setStatus(tr("Finish signing in to GitHub in the browser window..."), false);
}

void App::startLogout() {
    if (!m_job.start(tr("Sign out of GitHub"), {managerExe(), "--logout"})) return;
    m_jobLogout = true;
    m_jobOutput.clear();
    setStatus(tr("Signing out of GitHub..."), false);
}

// The header's profile circle: the account, sign in or out, and git (what a sign-in needs)
void App::accountDialog() {
    if (m_openAccount) {
        ImGui::OpenPopup("##account");
        m_openAccount = false;
    }
    if (!beginDialog("##account", ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) return;
    const float width = 420.0f * ImGui::GetStyle().FontScaleDpi;
    {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(tr("GitHub account"));
    }
    const bool signedIn = !m_toolchain.githubAccount.empty();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    if (!m_toolchain.git) {
        ImGui::TextColored(theme::warning(), "%s", tr("git isn't installed: Get Game and Sync need it."));
    } else if (signedIn) {
        ImGui::TextUnformatted(trf("Signed in as %s", m_toolchain.githubAccount.c_str()).c_str());
        ImGui::TextDisabled("%s", tr("Private games and uploading your changes use this account."));
    } else {
        ImGui::TextUnformatted(tr("Not signed in."));
        ImGui::TextDisabled("%s", tr("Sign in to receive private games and to upload your changes."));
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    bool close = false;
    ImGui::BeginDisabled(m_job.running());
#ifdef _WIN32
    if (!m_toolchain.git && actionButton(kIconDownload, tr("Install git"), true)) {
        startSetup("git");
        close = true;
    }
#endif
    if (m_toolchain.git) {
        if (actionButton(kIconSync, signedIn ? tr("Sign in again") : tr("Sign in"), !signedIn)) {
            startLogin();
            close = true;
        }
        if (signedIn) {
            ImGui::SameLine();
            if (actionButton(kIconRemove, tr("Sign out"))) {
                startLogout();
                close = true;
            }
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (actionButton(kIconCancel, tr("Close")) || mkkit::cancelPressed()) close = true;
    if (close) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

std::string App::loginCodeFile() const { return pathJoin(userDirectory(), "login_code.txt"); }

// While the sign-in runs: the browser may have opened by itself (Git Credential Manager), or GitHub's device page needs the code shown here
void App::loginWaitDialog() {
    if (m_openLoginWait) {
        ImGui::OpenPopup("##loginwait");
        m_openLoginWait = false;
    }
    if (!beginDialog("##loginwait", ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (!m_jobLogin) { // finished (the result is already in the status line)
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const float width = 460.0f * ImGui::GetStyle().FontScaleDpi;
    {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(tr("Sign in to GitHub"));
    }
    std::string code = m_loginCode;
    if (code.empty()) {
        const std::vector<std::string> lines = readList(loginCodeFile());
        if (!lines.empty()) code = m_loginCode = lines[0];
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    if (code.empty()) {
        ImGui::TextDisabled("%s", tr("A browser window should open to sign in. Waiting..."));
    } else {
        ImGui::TextDisabled("%s", tr("Open the GitHub page and type this code:"));
        {
            theme::FontScope font(theme::kSubtitle, true);
            ImGui::TextUnformatted(code.c_str());
        }
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    if (!code.empty()) {
        if (actionButton(kIconCopy, tr("Copy"))) SDL_SetClipboardText(code.c_str());
        ImGui::SameLine();
        if (actionButton(kIconSync, tr("Open GitHub"), true)) SDL_OpenURL("https://github.com/login/device");
    }
    ImGui::TextDisabled("%s", tr("This window closes when you are signed in."));
    ImGui::EndPopup();
}

// The repository wants a login: one question, then the same action runs again
void App::loginDialog() {
    if (m_openLogin) {
        ImGui::OpenPopup("##login");
        m_openLogin = false;
    }
    if (!beginDialog("##login", ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) return;
    const float width = 460.0f * ImGui::GetStyle().FontScaleDpi;
    {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(tr("Sign in to GitHub"));
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextDisabled("%s", tr("This game is private, or your account can't upload to it yet. Sign in with the GitHub account that has access; a browser window opens."));
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    bool close = false;
    ImGui::BeginDisabled(m_job.running());
    if (actionButton(kIconSync, tr("Sign in"), true)) {
        startLogin();
        close = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (actionButton(kIconCancel, tr("Cancel")) || mkkit::cancelPressed()) {
        m_loginRetrySync.clear();
        m_loginRetryGet = false;
        close = true;
    }
    if (close) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::startGetGame() {
    const std::string address = trimmedCopy(m_getAddress);
    if (!m_job.start(tr("Get Game"), {managerExe(), "--get", address, "--path", m_getLocation})) return;
    m_jobGet = true;
    m_jobOutput.clear();
    setStatus(trf("Getting %s...", repoFolderName(address).c_str()), false);
}

// [Get Game]: where a game comes from (its git address) and which folder it goes into; the engine it pins comes with it
void App::getGameDialog() {
    if (m_openGet) {
        ImGui::OpenPopup("##get");
        m_openGet = false;
        if (!m_getLocation[0]) std::snprintf(m_getLocation, sizeof(m_getLocation), "%s", defaultProjectLocation().c_str());
    }
    if (!beginDialog("##get", ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) return;
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    const ImGuiStyle& style = ImGui::GetStyle();
    const float width = 520.0f * dpi;
    {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(tr("Get Game"));
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextDisabled("%s", tr("Paste the git address of the game. The game comes to this PC with the engine version it needs."));
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::SetNextItemWidth(width);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::InputTextWithHint("##address", tr("git address, like https://github.com/name/Game.git"), m_getAddress, sizeof(m_getAddress));
    ImGui::SetNextItemWidth(width - ImGui::GetFrameHeight() - style.ItemSpacing.x);
    ImGui::InputText("##getlocation", m_getLocation, sizeof(m_getLocation));
    ImGui::SameLine();
    if (iconButton(kIconFolder, tr("Location"))) pickFolder(6);

    const std::string folder = repoFolderName(trimmedCopy(m_getAddress));
    const std::string target = folder.empty() || !m_getLocation[0] ? std::string() : pathJoin(m_getLocation, folder);
    const bool exists = !target.empty() && mkcontract::pathExists(target);
    ImGui::AlignTextToFramePadding();
    if (exists) ImGui::TextColored(theme::warning(), "%s", trf("%s already exists. Choose another name or location.", target.c_str()).c_str());
    else if (!target.empty()) ImGui::TextDisabled("%s", trf("Creates %s", target.c_str()).c_str());
    else ImGui::NewLine();
    ImGui::Spacing();
    bool close = false;
    ImGui::BeginDisabled(m_job.running() || target.empty() || exists);
    if (actionButton(kIconDownload, tr("Get Game"), true)) {
        startGetGame();
        close = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (actionButton(kIconCancel, tr("Cancel")) || mkkit::cancelPressed()) close = true;
    if (close) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::startSync(const Project& project) {
    if (!m_job.start(tr("Sync"), {managerExe(), "--sync", project.directory})) return;
    m_jobSync = project.directory;
    m_jobOutput.clear();
    setStatus(trf("Syncing %s...", project.name.c_str()), false);
}

// The conflict dialog's answer (or its cancel) goes to a second run of the same command: the merge is still open in the folder
void App::continueSync(bool cancel) {
    std::vector<std::string> args = {managerExe(), cancel ? "--sync-abort" : "--sync", m_syncFolder};
    if (!cancel)
        for (size_t i = 0; i < m_syncFiles.size(); ++i) args.insert(args.end(), {m_syncChoice[i] == 0 ? "--mine" : "--received", m_syncFiles[i]});
    if (!m_job.start(tr("Sync"), args)) return;
    m_jobSync = m_syncFolder;
    m_jobOutput.clear();
    setStatus(trf("Syncing %s...", folderName(m_syncFolder).c_str()), false);
}

void App::finishSync() {
    const SyncResult result = parseSyncResult(m_job.output());
    const std::string folder = m_jobSync;
    m_jobSync.clear();
    const std::string name = folderName(folder);
    m_jobOutput.clear();
    switch (result.state) {
    case SyncState::Done:
        setStatus(trf("Synced %s: %d received, %d sent", name.c_str(), result.received, result.sent), false);
        break;
    case SyncState::Conflicts:
        m_syncFolder = folder;
        m_syncFiles = result.conflicts;
        m_syncChoice.assign(m_syncFiles.size(), 0); // keeping my own is the default: nothing of mine is lost by a click on Apply
        m_openSyncDialog = true;
        setStatus(tr("Both sides changed some files: choose which to keep."), false);
        break;
    case SyncState::BuildFailed:
        setStatus(tr("The new code from the others doesn't build. This PC keeps its last working version and your changes are saved. Send the output to a programmer."), true);
        m_jobOutput = m_job.output();
        break;
    case SyncState::Offline:
        setStatus(tr("No connection: your changes are saved on this PC and the last build still works."), true);
        m_jobOutput = m_job.output();
        break;
    case SyncState::LoginNeeded:
        setStatus(tr("GitHub asked for a sign-in: your changes are saved on this PC."), true);
        m_loginRetrySync = folder;
        m_openLogin = true;
        break;
    case SyncState::PushFailed:
        setStatus(trf("Received and built, but uploading failed: %s", result.detail.c_str()), true);
        m_jobOutput = m_job.output();
        break;
    default:
        setStatus(trf("Sync failed: %s", result.detail.empty() ? m_job.output().c_str() : result.detail.c_str()), true);
        m_jobOutput = m_job.output();
        break;
    }
}

void App::syncDialog() {
    if (m_openSyncDialog) {
        ImGui::OpenPopup("##sync");
        m_openSyncDialog = false;
    }
    if (!beginDialog("##sync", ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) return;
    {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(tr("Files changed on both sides"));
    }
    ImGui::TextDisabled("%s", tr("Pick which version of each file to keep. The other one is dropped."));
    ImGui::Spacing();
    for (size_t i = 0; i < m_syncFiles.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(m_syncFiles[i].c_str());
        ImGui::SameLine(std::max(ImGui::GetContentRegionAvail().x * 0.55f, 260.0f * ImGui::GetStyle().FontScaleDpi));
        ImGui::RadioButton(tr("Mine"), &m_syncChoice[i], 0);
        ImGui::SameLine();
        ImGui::RadioButton(tr("Received"), &m_syncChoice[i], 1);
        ImGui::PopID();
    }
    ImGui::Spacing();
    bool close = false;
    if (actionButton(kIconSync, tr("Apply and Sync"), true)) {
        continueSync(false);
        close = true;
    }
    ImGui::SameLine();
    if (actionButton(kIconCancel, tr("Cancel")) || mkkit::cancelPressed()) {
        continueSync(true); // back to before the merge; the next sync asks again
        close = true;
    }
    if (close) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

} // namespace mkmanager
