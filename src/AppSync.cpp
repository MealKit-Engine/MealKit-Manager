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

std::string folderName(const std::string& directory) {
    std::string name = directory;
    while (!name.empty() && (name.back() == '/' || name.back() == '\\')) name.pop_back();
    const size_t slash = name.find_last_of("/\\");
    return slash == std::string::npos ? name : name.substr(slash + 1);
}

} // namespace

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
