// Manager window: the mods of a project's game (Catalog.h "Mods of a game"; engine docs/MODDING.md, docs/DECISIONS.md 2026-12-16 "Mod tools").
#include "AppShared.h"

#include <mutex>

namespace mkmanager {
namespace {
std::mutex g_modMutex;

void SDLCALL onModPicked(void* userdata, const char* const* filelist, int) {
    std::lock_guard<std::mutex> lock(g_modMutex);
    *static_cast<std::string*>(userdata) = (filelist && filelist[0]) ? filelist[0] : "";
}
} // namespace

// [Mods...] in a project's menu: the folder is <game data>/<the project's name>/mods, where the game looks (the name is the game's name in its project settings)
void App::openMods(const Project& project) {
    m_modsProject = project.directory;
    m_modsGame = project.name;
    m_modsFolder = modsFolderOf(project.name);
    m_mods = installedMods(m_modsFolder);
    m_modConfirmRemove.clear();
}

// Asks for a .pak; the answer comes back on another thread and modsDialog takes it
void App::pickMod() {
    {
        std::lock_guard<std::mutex> lock(g_modMutex);
        m_pickedMod = "\x01";
    }
    static const SDL_DialogFileFilter filter = {"Mod pack", "pak"};
    SDL_ShowOpenFileDialog(onModPicked, &m_pickedMod, window, &filter, 1, nullptr, false);
}

void App::modsDialog() {
    if (m_modsProject.empty()) return;
    if (!ImGui::IsPopupOpen("##mods")) ImGui::OpenPopup("##mods");
    std::string picked;
    {
        std::lock_guard<std::mutex> lock(g_modMutex);
        if (!m_pickedMod.empty() && m_pickedMod != "\x01") picked.swap(m_pickedMod);
    }
    if (!picked.empty()) {
        InstalledMod installed;
        std::string error;
        if (installMod(picked, m_modsFolder, installed, error)) setStatus(trf("Installed %s", installed.id.c_str()), false);
        else setStatus(trf("Cannot install the mod: %s", error.c_str()), true);
        m_mods = installedMods(m_modsFolder);
    }
    if (!beginDialog("##mods", ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) return;
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(trf("Mods of %s", m_modsGame.c_str()).c_str());
    }
    ImGui::TextDisabled("%s", m_modsFolder.empty() ? "-" : m_modsFolder.c_str());
    ImGui::TextDisabled("%s", tr("Mods go into this folder. A game reads it when it starts, so a change counts from the next start."));
    ImGui::Spacing();
    if (m_mods.empty()) ImGui::TextUnformatted(tr("No mods installed."));
    std::string toggled, removed;
    bool toggledOff = false;
    for (InstalledMod& m : m_mods) {
        ImGui::PushID(m.id.c_str());
        bool on = !m.disabled;
        if (checkbox("##on", &on)) {
            toggled = m.id;
            toggledOff = !on;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Turn the mod on or off"));
        ImGui::SameLine();
        ImGui::TextUnformatted((m.title.empty() ? m.id : m.title).c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%s%s%s  %s", m.id.c_str(), m.version.empty() ? "" : " ", m.version.c_str(), trf("Order %d", m.order).c_str());
        ImGui::SameLine(0.0f, 16.0f * dpi);
        if (m_modConfirmRemove == m.id) {
            if (actionButton(kIconRemove, tr("Delete? Press again"))) removed = m.id;
        } else if (iconButton(kIconRemove, tr("Delete"), true)) {
            m_modConfirmRemove = m.id;
        }
        ImGui::PopID();
    }
    std::string error;
    if (!toggled.empty()) {
        if (!setModDisabled(m_modsFolder, toggled, toggledOff, error)) setStatus(trf("Cannot change the mod: %s", error.c_str()), true);
        m_mods = installedMods(m_modsFolder);
    }
    if (!removed.empty()) {
        if (removeMod(m_modsFolder, removed, error)) setStatus(trf("Deleted %s", removed.c_str()), false);
        else setStatus(trf("Cannot change the mod: %s", error.c_str()), true);
        m_modConfirmRemove.clear();
        m_mods = installedMods(m_modsFolder);
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (actionButton(kIconAdd, tr("Install Mod..."), true)) pickMod();
    ImGui::SameLine();
    if (!m_modsFolder.empty() && actionButton(kIconFolderOpen, tr("Show Folder"))) {
        std::error_code ec;
        std::filesystem::create_directories(mkcontract::pathOf(m_modsFolder), ec);
        SDL_OpenURL(("file:///" + m_modsFolder).c_str());
    }
    ImGui::SameLine();
    if (actionButton(kIconCancel, tr("Close")) || mkkit::cancelPressed()) {
        m_modsProject.clear();
        m_modConfirmRemove.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace mkmanager
