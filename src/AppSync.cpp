// Manager window: [Sync] of a project (docs: engine notes/archive/COLLABORATION_PROPOSAL "Sync") and its conflict choice dialog.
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
    if (!m_toolchain.git || !m_toolchain.lfs) {
        ImGui::TextColored(theme::warning(), "%s", tr("git or git-lfs isn't installed: Get Game and Sync need them."));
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
    if ((!m_toolchain.git || !m_toolchain.lfs) && actionButton(kIconDownload, tr("Install git"), true)) {
        startSetup("git");
        close = true;
    }
#endif
    if (m_toolchain.git && m_toolchain.lfs) {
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

void App::startLocksJob(LocksJob what, const std::vector<std::string>& args) {
    std::vector<std::string> command = {managerExe()};
    command.insert(command.end(), args.begin(), args.end());
    if (!m_job.start(tr("Locks"), command)) return;
    m_locksJob = what;
}

void App::finishLocks() {
    const LocksJob what = std::exchange(m_locksJob, LocksJob::None);
    const std::string output = m_job.output();
    if (m_job.exitCode() == 6) { // asked for a sign-in: the locks live on the server
        m_locksMessage = tr("GitHub asked for a sign-in.");
        m_openLogin = true;
        return;
    }
    if (m_job.exitCode() != 0) {
        m_locksMessage = output.empty() ? tr("The lock command failed.") : output;
        if (what == LocksJob::Act) startLocksJob(LocksJob::List, {"--locks", m_locksFolder}); // show what the server says now
        return;
    }
    if (what == LocksJob::List) {
        m_locks = parseLockLines(output);
        m_locksListed = true;
        if (!m_lockableLoaded) startLocksJob(LocksJob::Lockable, {"--lockable", m_locksFolder});
    } else if (what == LocksJob::Lockable) {
        m_lockable.clear();
        for (size_t at = 0; at < output.size();) {
            const size_t end = output.find('\n', at);
            const std::string line = output.substr(at, end == std::string::npos ? std::string::npos : end - at);
            if (line.rfind("PATH ", 0) == 0) m_lockable.push_back(line.substr(5));
            if (end == std::string::npos) break;
            at = end + 1;
        }
        m_lockableLoaded = true;
    } else { // a lock or unlock went through: read the list again
        m_locksMessage.clear();
        startLocksJob(LocksJob::List, {"--locks", m_locksFolder});
    }
}

// The Locks window of a game: locked files with their owners (mine can be unlocked), and the lockable files to lock
void App::locksDialog() {
    if (m_openLocks) {
        ImGui::OpenPopup("##locks");
        m_openLocks = false;
    }
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowSize(ImVec2(620.0f * dpi, 520.0f * dpi), ImGuiCond_Appearing);
    if (!beginDialog("##locks", ImGuiWindowFlags_NoTitleBar)) return;
    {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(trf("Locks: %s", folderName(m_locksFolder).c_str()).c_str());
    }
    ImGui::TextDisabled("%s", tr("Lock a file before you edit it: nobody else can change it until you unlock it."));
    if (!m_locksListed && m_locksJob == LocksJob::None && !m_job.running() && m_locksMessage.empty())
        startLocksJob(LocksJob::List, {"--locks", m_locksFolder}); // the first start was refused while another job ran
    const bool busy = m_job.running();
    if (!m_locksMessage.empty()) ImGui::TextColored(theme::warning(), "%s", m_locksMessage.c_str());
    ImGui::Spacing();

    ImGui::TextUnformatted(trf("Locked files (%d)", static_cast<int>(m_locks.size())).c_str());
    const float listHeight = 150.0f * dpi;
    if (ImGui::BeginChild("##lockedlist", ImVec2(0, listHeight), ImGuiChildFlags_Borders)) {
        if (m_locks.empty()) ImGui::TextDisabled("%s", busy ? tr("Loading...") : tr("Nothing is locked."));
        for (size_t i = 0; i < m_locks.size(); ++i) {
            const LfsLock& lock = m_locks[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(lock.path.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s", lock.mine ? tr("you") : lock.owner.c_str());
            if (lock.mine) {
                ImGui::SameLine(ImGui::GetContentRegionMax().x - 90.0f * dpi);
                ImGui::BeginDisabled(busy);
                if (iconButton(kIconRemove, tr("Unlock"), true)) startLocksJob(LocksJob::Act, {"--unlock", m_locksFolder, lock.path});
                ImGui::EndDisabled();
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::Spacing();

    ImGui::TextUnformatted(tr("Lock a file"));
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##lockfilter", tr("Part of the file name"), m_locksFilter, sizeof(m_locksFilter));
    if (ImGui::BeginChild("##lockablelist", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 1.4f), ImGuiChildFlags_Borders)) {
        if (!m_lockableLoaded) ImGui::TextDisabled("%s", tr("Loading..."));
        else if (m_lockable.empty()) ImGui::TextDisabled("%s", tr("This game has no lockable files yet."));
        int shown = 0;
        for (size_t i = 0; i < m_lockable.size() && shown < 60; ++i) {
            const std::string& path = m_lockable[i];
            if (!containsNoCase(path, m_locksFilter)) continue;
            const bool locked = std::any_of(m_locks.begin(), m_locks.end(), [&](const LfsLock& l) { return l.path == path; });
            ++shown;
            ImGui::PushID(static_cast<int>(i));
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(path.c_str());
            if (!locked) {
                ImGui::SameLine(ImGui::GetContentRegionMax().x - 90.0f * dpi);
                ImGui::BeginDisabled(busy);
                if (iconButton(kIconAdd, tr("Lock"), true)) startLocksJob(LocksJob::Act, {"--lock", m_locksFolder, path});
                ImGui::EndDisabled();
            }
            ImGui::PopID();
        }
        if (shown == 60) ImGui::TextDisabled("%s", tr("Type part of the name to narrow the list."));
    }
    ImGui::EndChild();
    ImGui::BeginDisabled(busy);
    if (actionButton(kIconRefresh, tr("Refresh"))) {
        m_lockableLoaded = false;
        startLocksJob(LocksJob::List, {"--locks", m_locksFolder});
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (actionButton(kIconCancel, tr("Close")) || mkkit::cancelPressed()) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::startShare(bool back) {
    std::vector<std::string> command = {managerExe(), back ? "--back-to-main" : "--share", m_shareFolder};
    if (!back && m_shareTitle[0]) command.insert(command.end(), {"--title", m_shareTitle});
    if (!m_job.start(back ? tr("Back to main") : tr("Share for review"), command)) return;
    m_jobShare = true;
    m_shareBack = back;
    m_shareStage = ShareStage::Running;
    m_shareResult = {};
    m_openShare = true;
}

void App::finishShare() {
    m_jobShare = false;
    m_shareResult = parseShare(m_job.output());
    if (m_job.exitCode() == 6) { // asked for a sign-in: the push needs it
        m_shareResult.loginNeeded = true;
        m_openLogin = true;
    }
    m_shareStage = ShareStage::Result;
}

// [Share for review...]: a title, then the branch and the pull request link
void App::shareDialog() {
    if (m_openShare) {
        ImGui::OpenPopup("##share");
        m_openShare = false;
    }
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowSize(ImVec2(560.0f * dpi, 0), ImGuiCond_Appearing);
    if (!beginDialog("##share", ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) return;
    {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(trf(m_shareBack ? "Back to main: %s" : "Share for review: %s", folderName(m_shareFolder).c_str()).c_str());
    }
    if (m_shareStage == ShareStage::Ask) {
        ImGui::TextWrapped("%s", tr("Your work goes to its own branch with a pull request, so the others can look at it before it reaches everyone. Describe it in a few words."));
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##sharetitle", tr("What is this change?"), m_shareTitle, sizeof(m_shareTitle));
        ImGui::BeginDisabled(m_job.running());
        if (actionButton(kIconUp, tr("Share"))) startShare(false);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (actionButton(kIconCancel, tr("Cancel")) || mkkit::cancelPressed()) ImGui::CloseCurrentPopup();
    } else if (m_shareStage == ShareStage::Running) {
        ImGui::TextDisabled("%s", m_shareBack ? tr("Going back...") : tr("Sharing..."));
    } else if (m_shareResult.ok && m_shareBack) {
        ImGui::TextWrapped("%s", trf("Back on %s. Press Sync to bring in what was merged.", m_shareResult.branch.c_str()).c_str());
        if (actionButton(kIconCancel, tr("Close")) || mkkit::cancelPressed()) ImGui::CloseCurrentPopup();
    } else if (m_shareResult.ok) {
        ImGui::TextWrapped("%s", trf("Shared on the branch %s.", m_shareResult.branch.c_str()).c_str());
        if (!m_shareResult.url.empty()) {
            ImGui::TextWrapped("%s", m_shareResult.opened ? tr("The pull request:") : tr("Open this page to create the pull request:"));
            ImGui::TextColored(theme::accent(), "%s", m_shareResult.url.c_str());
            if (actionButton(kIconLaunch, tr("Open"))) SDL_OpenURL(m_shareResult.url.c_str());
            ImGui::SameLine();
            if (actionButton(kIconCopy, tr("Copy"))) SDL_SetClipboardText(m_shareResult.url.c_str());
            ImGui::SameLine();
        }
        ImGui::TextDisabled("%s", tr("Press Sync to keep sending more work to it. Back to main, once it is merged."));
        if (actionButton(kIconCancel, tr("Close")) || mkkit::cancelPressed()) ImGui::CloseCurrentPopup();
    } else {
        ImGui::TextColored(theme::warning(), "%s", m_shareResult.loginNeeded ? tr("GitHub asked for a sign-in.") : m_shareResult.detail.c_str());
        if (actionButton(kIconCancel, tr("Close")) || mkkit::cancelPressed()) ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void App::startHistoryJob(HistoryJob what, const std::vector<std::string>& args) {
    std::vector<std::string> command = {managerExe()};
    command.insert(command.end(), args.begin(), args.end());
    if (!m_job.start(tr("History"), command)) return;
    m_historyJob = what;
}

void App::selectHistory(int index) {
    m_historySelected = index;
    m_historyConfirm = false;
    m_historyFiles.clear();
    m_historyFilesLoaded = false;
    if (index >= 0 && index < static_cast<int>(m_history.size()))
        startHistoryJob(HistoryJob::Files, {"--history-files", m_historyFolder, m_history[index].hash});
}

void App::finishHistory() {
    const HistoryJob what = std::exchange(m_historyJob, HistoryJob::None);
    const std::string output = m_job.output();
    if (m_job.exitCode() != 0) {
        m_historyMessage = output.empty() ? tr("The history command failed.") : output;
        m_historyMessageGood = false;
        if (what == HistoryJob::Act) startHistoryJob(HistoryJob::List, {"--history", m_historyFolder});
        return;
    }
    if (what == HistoryJob::List) {
        m_history = parseHistoryLines(output);
        m_historyListed = true;
        m_historySelected = -1;
        m_historyFiles.clear();
        m_historyFilesLoaded = false;
    } else if (what == HistoryJob::Files) {
        m_historyFiles = parseChangeLines(output);
        m_historyFilesLoaded = true;
    } else { // went back: the new entry is on top
        m_historyMessage = tr("Done. It is a new entry at the top; press Sync to share it.");
        m_historyMessageGood = true;
        m_historyConfirm = false;
        startHistoryJob(HistoryJob::List, {"--history", m_historyFolder});
    }
}

// The History window of a game: every saved step (newest first), the files of the one picked, and going back to it (a new entry; nothing is deleted)
void App::historyDialog() {
    if (m_openHistory) {
        ImGui::OpenPopup("##history");
        m_openHistory = false;
    }
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowSize(ImVec2(680.0f * dpi, 560.0f * dpi), ImGuiCond_Appearing);
    if (!beginDialog("##history", ImGuiWindowFlags_NoTitleBar)) return;
    {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(trf("History: %s", folderName(m_historyFolder).c_str()).c_str());
    }
    ImGui::TextDisabled("%s", tr("Going back adds a new entry with the old state. Nothing is deleted, and your unsaved changes are kept as an entry first."));
    if (!m_historyListed && m_historyJob == HistoryJob::None && !m_job.running() && m_historyMessage.empty())
        startHistoryJob(HistoryJob::List, {"--history", m_historyFolder}); // the first start was refused while another job ran
    const bool busy = m_job.running();
    if (!m_historyMessage.empty()) ImGui::TextColored(m_historyMessageGood ? theme::good() : theme::warning(), "%s", m_historyMessage.c_str());
    ImGui::Spacing();

    if (ImGui::BeginChild("##historylist", ImVec2(0, 220.0f * dpi), ImGuiChildFlags_Borders)) {
        if (m_history.empty()) ImGui::TextDisabled("%s", busy ? tr("Loading...") : tr("No history yet."));
        for (int i = 0; i < static_cast<int>(m_history.size()); ++i) {
            const HistoryEntry& e = m_history[i];
            ImGui::PushID(i);
            if (ImGui::Selectable("##row", i == m_historySelected, 0, ImVec2(0, ImGui::GetTextLineHeightWithSpacing()))) selectHistory(i);
            ImGui::SameLine();
            ImGui::TextDisabled("%s", e.date.c_str());
            ImGui::SameLine();
            std::string subject = e.subject;
            if (subject.size() > 52) { // keep the author in view: cut at a character boundary
                size_t cut = 52;
                while (cut > 0 && (static_cast<unsigned char>(subject[cut]) & 0xC0) == 0x80) --cut;
                subject = subject.substr(0, cut) + "...";
            }
            ImGui::TextUnformatted(subject.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s", e.author.c_str());
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::Spacing();

    const bool picked = m_historySelected >= 0 && m_historySelected < static_cast<int>(m_history.size());
    if (picked) ImGui::TextUnformatted(trf("Changed in this step (%d)", static_cast<int>(m_historyFiles.size())).c_str());
    else ImGui::TextDisabled("%s", tr("Pick a step to see what it changed."));
    if (ImGui::BeginChild("##historyfiles", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 2.2f), ImGuiChildFlags_Borders)) {
        if (picked && !m_historyFilesLoaded) ImGui::TextDisabled("%s", tr("Loading..."));
        int shown = 0;
        for (size_t i = 0; i < m_historyFiles.size() && shown < 200; ++i, ++shown) {
            const HistoryChange& c = m_historyFiles[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", c.status == 'A' ? tr("added") : c.status == 'D' ? tr("deleted") : tr("changed"));
            ImGui::SameLine(80.0f * dpi);
            ImGui::TextUnformatted(c.path.c_str());
            if (c.status != 'D') {
                ImGui::SameLine(ImGui::GetContentRegionMax().x - 150.0f * dpi);
                ImGui::BeginDisabled(busy);
                if (iconButton(kIconRefresh, tr("Restore file"), true)) startHistoryJob(HistoryJob::Act, {"--restore", m_historyFolder, m_history[m_historySelected].hash, c.path});
                ImGui::EndDisabled();
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();

    ImGui::BeginDisabled(busy || !picked);
    if (!m_historyConfirm) {
        if (actionButton(kIconRefresh, tr("Go back to this step"))) m_historyConfirm = true;
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::warning(), "%s", tr("Make the whole game look like this step? Close the editor first."));
        ImGui::SameLine();
        if (actionButton(kIconRefresh, tr("Go back"))) {
            m_historyMessage.clear();
            startHistoryJob(HistoryJob::Act, {"--restore", m_historyFolder, m_history[m_historySelected].hash});
        }
        ImGui::SameLine();
        if (actionButton(kIconCancel, tr("Cancel"))) m_historyConfirm = false;
    }
    ImGui::EndDisabled();
    if (!m_historyConfirm) {
        ImGui::SameLine();
        if (actionButton(kIconCancel, tr("Close")) || mkkit::cancelPressed()) ImGui::CloseCurrentPopup();
    }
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
