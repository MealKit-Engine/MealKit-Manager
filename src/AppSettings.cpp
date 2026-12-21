// Manager window: status bar, settings, engine install, opening projects, scripts, folder picks.
#include "AppShared.h"

namespace mkmanager {
void App::statusBar() {
    ImGui::AlignTextToFramePadding(); // on the gutter like the editor status bar, no line above
    if (m_job.running()) {
        mkkit::jobLine((m_job.label() + "...").c_str(), m_job.seconds());
        return;
    }
    if (m_statusError) ImGui::TextColored(theme::danger(), "%s", m_status.c_str());
    else ImGui::TextUnformatted(m_status.c_str());
    if (!m_jobOutput.empty()) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, theme::danger()); // the failure's output, in the error color
        const bool show = iconButton(kIconOutput, tr("Output"), true);
        ImGui::PopStyleColor();
        if (show) ImGui::OpenPopup("##output");
        if (ImGui::BeginPopup("##output")) {
            if (iconButton(kIconCopy, tr("Copy"), true)) SDL_SetClipboardText(m_jobOutput.c_str());
            ImGui::InputTextMultiline("##text", m_jobOutput.data(), m_jobOutput.size() + 1,
                                      ImVec2(ImGui::GetMainViewport()->WorkSize.x * 0.8f, ImGui::GetTextLineHeight() * 20),
                                      ImGuiInputTextFlags_ReadOnly);
            ImGui::EndPopup();
        }
    }
    if (m_statusError) { // a failure stays until closed
        ImGui::SameLine();
        if (iconButton(kIconCancel, tr("Close"), true)) m_status.clear();
    }
}

// Settings: a modal with General and Engines on its left (the things people change now and then; docs/UX_REVIEW.md 3.4)
void App::settingsPopup() {
    if (m_openSettings) {
        ImGui::OpenPopup("##settings");
        m_openSettings = false;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x * 0.8f, viewport->WorkSize.y * 0.8f));
    if (!ImGui::BeginPopupModal("##settings", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) return;
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    {
        theme::FontScope font(theme::kSubtitle, true);
        ImGui::TextUnformatted(tr("Settings"));
    }
    ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
    if (iconButton(kIconCancel, tr("Close"), false, "Esc") || (mkkit::cancelPressed() && !ImGui::GetIO().WantTextInput))
        ImGui::CloseCurrentPopup();
    ImGui::Spacing();

    struct Item {
        SettingsPage page;
        const char* glyph;
        const char* label;
    };
    const Item items[] = {{SettingsPage::General, kIconSettings, tr("General")}, {SettingsPage::Engines, kIconEngines, tr("Engines")}};
    // Nav items: padded off the panel's edges, each label vertically centered with a gap from the left wall
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * dpi, 8.0f * dpi));
    ImGui::BeginChild("##settingsnav", ImVec2(190.0f * dpi, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    const float itemHeight = 40.0f * dpi;
    for (const Item& item : items) {
        const bool current = m_settingsPage == item.page;
        ImGui::PushID(item.label);
        ImGui::PushStyleColor(ImGuiCol_Header, theme::gray(5));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (ImGui::Selectable("##nav", current, 0, ImVec2(0, itemHeight))) m_settingsPage = item.page;
        ImGui::PopStyleColor();
        theme::FontScope font(theme::kBody, current);
        const std::string label = iconLabel(item.glyph, item.label);
        const float textY = at.y + (itemHeight - ImGui::GetTextLineHeight()) * 0.5f;
        ImGui::GetWindowDrawList()->AddText(ImVec2(at.x + 12.0f * dpi, textY), ImGui::GetColorU32(current ? theme::gray(12) : theme::gray(11)),
                                            label.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##settingspage", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    if (m_settingsPage == SettingsPage::General) generalSettings();
    else enginesTab();
    ImGui::EndChild();
    ImGui::EndPopup();
}

void App::generalSettings() {
    pageTitle(tr("General"));
    ImGui::Spacing();

    // Language: the editor settings' language line, shared with the editor and the tools (docs/UX_REVIEW.md 3.4)
    {
        struct Option {
            const char* code;
            const char* label; // each language's own name, never translated
        };
        static const Option options[] = {{"ko", "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4"}, {"en", "English"}}; // 한국어
        const char* current = language();
        const char* preview = options[0].label;
        for (const Option& o : options)
            if (std::strcmp(o.code, current) == 0) preview = o.label;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("Language"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(200.0f * ImGui::GetStyle().FontScaleDpi);
        if (ImGui::BeginCombo("##language", preview)) {
            for (const Option& o : options)
                if (ImGui::Selectable(o.label, std::strcmp(o.code, current) == 0) && std::strcmp(o.code, current) != 0) {
                    if (mkcontract::setEditorSetting("language", o.code)) setLanguage(o.code);
                    else setStatus(trf("Cannot save the language: %s", userDirectory().c_str()), true);
                }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", tr("The editor and the tools use the same language."));
    }
    languagePacks();
    ImGui::Spacing();
    ImGui::SeparatorText(tr("New projects"));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Default location"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
    if (ImGui::InputText("##location", m_newLocation, sizeof(m_newLocation), ImGuiInputTextFlags_EnterReturnsTrue) || ImGui::IsItemDeactivatedAfterEdit())
        saveProjectLocation(m_newLocation);
    ImGui::SameLine();
    if (iconButton(kIconFolder, tr("Location"))) pickFolder(3);

    ImGui::Spacing();
    ImGui::SeparatorText(tr("Shared build cache"));
    ImGui::TextDisabled("%s", tr("Optional: a ccache storage address your team shares (http://host:8080|layout=bazel, file:/mnt/team/ccache). Builds on Linux and macOS fetch what a team mate already compiled; changes apply after a restart."));
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##buildcache", tr("Empty: every PC compiles for itself"), m_buildCache, sizeof(m_buildCache), ImGuiInputTextFlags_EnterReturnsTrue) || ImGui::IsItemDeactivatedAfterEdit())
        saveBuildCache(m_buildCache);

    ImGui::Spacing();
    ImGui::SeparatorText("MealKit Manager");
    ImGui::TextUnformatted(trf("Version %s", MKMANAGER_VERSION).c_str());
    // A newer Manager in the release index: applied only to the installed copy (a dev build in buildin is left alone)
    if (managerUpdateAvailable()) {
        ImGui::TextColored(theme::accent(), "%s", trf("MealKit Manager %s is available.", m_managerRelease.version.c_str()).c_str());
        const char* base = SDL_GetBasePath();
        const std::string installed = mkcontract::joinPath(userDirectory(), "manager");
        if (base && sameDirectory(base, installed)) {
            ImGui::BeginDisabled(m_job.running());
            if (actionButton(kIconSync, tr("Update and Restart"), true) &&
                m_job.start(tr("Manager update"), powershellArgs(installerScript(), {"update", "-Index", releaseIndex(), "-To", installed})))
                m_jobUpdatesManager = true;
            ImGui::EndDisabled();
        }
    }
    ImGui::TextDisabled("%s", userDirectory().c_str());
    ImGui::SameLine();
    if (iconButton(kIconFolderOpen, tr("Show Folder"), true)) SDL_OpenURL(("file:///" + userDirectory()).c_str());
    // No glyph of its own: words (engine docs/TOOL_DESIGN.md section 1)
    if (ImGui::Button(tr("Keyboard Shortcuts"))) {
        m_shell.showShortcuts();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SetItemTooltip("%s", m_shell.commands.shortcutOf("Keyboard Shortcuts").c_str());
}

// Editor language packs (docs: engine DECISIONS 2026-12-16 "Language packs"): one row per pack in the release index, then the installed ones the
// index doesn't list. A pack is one file in <user folder>/languages; the editor scans it at start next to its own languages
void App::languagePacks() {
    if (m_languageReleases.empty() && m_installedLanguages.empty()) return;
    ImGui::Spacing();
    ImGui::SeparatorText(tr("Editor languages"));
    const bool busy = m_job.running();
    const auto row = [&](const std::string& code, const std::string& name, const std::string& installed, const LanguageRelease* release) {
        ImGui::PushID(code.c_str());
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s (%s)", name.c_str(), code.c_str());
        if (!installed.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", installed.c_str());
        }
        ImGui::BeginDisabled(busy);
        const bool have = std::any_of(m_installedLanguages.begin(), m_installedLanguages.end(), [&](const InstalledLanguage& l) { return l.code == code; });
        const bool newer = release && have && versionLess(installed, release->version);
        if (release && (!have || newer)) {
            ImGui::SameLine();
            if (actionButton(have ? kIconSync : kIconDownload, have ? tr("Update") : tr("Install")) &&
                m_job.start(trf("Install language %s", code.c_str()),
                            powershellArgs(installerScript(), {"language", "-Index", releaseIndex(), "-Name", code, "-Root", languagesRoot()}))) {
                m_jobChangesLanguage = true;
                m_status.clear();
                m_jobOutput.clear();
            }
        }
        if (have) {
            ImGui::SameLine();
            if (actionButton(kIconRemove, tr("Remove")) &&
                m_job.start(trf("Remove language %s", code.c_str()),
                            powershellArgs(installerScript(), {"removelanguage", "-Name", code, "-Root", languagesRoot()}))) {
                m_jobChangesLanguage = true;
                m_status.clear();
                m_jobOutput.clear();
            }
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    };
    for (const LanguageRelease& r : m_languageReleases) {
        std::string installed;
        for (const InstalledLanguage& l : m_installedLanguages)
            if (l.code == r.code) installed = l.version;
        row(r.code, r.name, installed, &r);
    }
    for (const InstalledLanguage& l : m_installedLanguages)
        if (std::none_of(m_languageReleases.begin(), m_languageReleases.end(), [&](const LanguageRelease& r) { return r.code == l.code; })) row(l.code, l.name, l.version, nullptr);
}

// Tools of the release index made for this engine's MINOR and this Manager's protocol, not installed at that version yet (newest per name)
std::vector<const ToolRelease*> App::toolsForEngine(const std::string& version) const {
    std::vector<const ToolRelease*> out;
    const std::string minor = minorOf(version);
    for (const ToolRelease& r : m_toolReleases) {
        if (r.protocol != kLiveProtocol || std::find(r.engines.begin(), r.engines.end(), minor) == r.engines.end()) continue;
        const Tool* installed = m_catalog.installedTool(r.name);
        if (installed && !versionLess(installed->version, r.version)) continue;
        auto same = std::find_if(out.begin(), out.end(), [&](const ToolRelease* t) { return t->name == r.name; });
        if (same == out.end()) out.push_back(&r);
        else if (versionLess((*same)->version, r.version)) *same = &r;
    }
    return out;
}

void App::requestEngineInstall(const Release& release) {
    const std::vector<const ToolRelease*> tools = toolsForEngine(release.version);
    if (tools.empty()) {
        installEngine(release);
        return;
    }
    m_engineToInstall = release;
    m_engineTools.clear();
    for (const ToolRelease* t : tools) m_engineTools.push_back({t->name, true});
}

void App::engineInstallPopup() {
    if (!m_engineTools.empty() && !ImGui::IsPopupOpen("##engineinstall")) ImGui::OpenPopup("##engineinstall");
    if (!beginDialog("##engineinstall", ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) return;
    const std::vector<const ToolRelease*> tools = toolsForEngine(m_engineToInstall.version);
    {
        theme::FontScope font(theme::kBody, true);
        ImGui::TextUnformatted(trf("Install engine %s", m_engineToInstall.version.c_str()).c_str());
    }
    ImGui::TextDisabled("%s", tr("Tools for this engine can come along:"));
    ImGui::Spacing();
    double total = static_cast<double>(m_engineToInstall.size);
    ImGui::TextUnformatted(trf("Engine %s", m_engineToInstall.version.c_str()).c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%.0f MB", static_cast<double>(m_engineToInstall.size) / (1024.0 * 1024.0));
    for (auto& [name, on] : m_engineTools) {
        const ToolRelease* release = nullptr;
        for (const ToolRelease* t : tools)
            if (t->name == name) release = t;
        if (!release) continue;
        checkbox((name + " " + release->version + "##" + name).c_str(), &on);
        ImGui::SameLine();
        ImGui::TextDisabled("%.0f MB", static_cast<double>(release->size) / (1024.0 * 1024.0));
        if (on) total += static_cast<double>(release->size);
    }
    ImGui::Separator();
    ImGui::TextUnformatted(trf("Total %.0f MB", total / (1024.0 * 1024.0)).c_str());
    ImGui::Spacing();
    bool close = false;
    ImGui::BeginDisabled(m_job.running());
    if (actionButton(kIconDownload, tr("Install"), true)) {
        installEngine(m_engineToInstall);
        for (const auto& [name, on] : m_engineTools)
            if (on) m_toolQueue.push_back(name); // after the engine: tools are matched to installed engines
        close = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (actionButton(kIconCancel, tr("Cancel")) || mkkit::cancelPressed()) close = true;
    if (close) {
        m_engineTools.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void App::installEngine(const Release& release) {
    if (!m_job.start(trf("Install engine %s", release.version.c_str()),
                     powershellArgs(installerScript(), {"engine", "-Index", releaseIndex(), "-Version", release.version, "-Root", enginesRoot()})))
        return;
    m_jobInstallsEngine = true;
    setStatus(trf("Installing engine %s...", release.version.c_str()), false);
    m_jobOutput.clear();
}

void App::openProject(const Project& project) {
    bool byVersion = false;
    const Engine* engine = m_catalog.engineFor(project, &byVersion);
    if (!engine) {
        setStatus(trf("The engine of %s was not found: %s", project.name.c_str(), project.engine.c_str()), true);
        return;
    }
    if (engine->editorExe.empty()) {
        setStatus(trf("The editor of engine %s is not built yet - build it on the Engines tab.", engine->version.c_str()), true);
        return;
    }
    // Found by version: point the engine line at this PC's engine, since the project's build.bat builds with that folder
    std::string repointed;
    if (byVersion) {
        if (!setProjectEngine(project.directory, engine->directory)) {
            setStatus(trf("Cannot update the engine line of %s", project.name.c_str()), true);
            return;
        }
        repointed = trf(" (engine line now %s)", engine->directory.c_str());
    }
    std::string error;
    if (!launchDetached({engine->editorExe, "--project", project.directory}, error)) {
        setStatus(trf("Cannot start the editor: %s", error.c_str()), true);
        return;
    }
    m_catalog.addRecent(project.directory); // the editor adds it too when opening, but this fixes the list order right away
    setStatus(trf("Opened %s", project.name.c_str()) + repointed, false);
    // The editor takes over from here: the Manager closes, unless a job of its own still runs
    if (!m_job.running() || m_jobChecksToolchain || m_jobListsReleases) quitRequested = true;
    else reload();
}

void App::runScript(const std::string& label, const std::string& script, const std::vector<std::string>& args,
                    const std::string& addOnSuccess) {
    if (!m_job.start(label, powershellArgs(script, args))) return;
    m_jobAdd = addOnSuccess;
    m_status.clear();
    m_jobOutput.clear();
}

void App::pickFolder(int purpose, const std::string& project) {
    {
        std::lock_guard<std::mutex> lock(m_pickMutex);
        m_pickPurpose = purpose;
        m_pickProject = project;
        m_picked = "\x01"; // waiting
    }
    g_pickTarget = {&m_pickMutex, &m_picked};
    const char* start = purpose == 2 || purpose == 3 ? m_newLocation : purpose == 6 ? m_getLocation : nullptr;
    std::string parent;
    if (purpose == 5) {
        parent = project.substr(0, project.find_last_of("\\/"));
        start = parent.c_str();
    }
    SDL_ShowOpenFolderDialog(onFolderPicked, &g_pickTarget, window, start, false);
}

void App::takePickedFolder() {
    std::string picked;
    int purpose;
    {
        std::lock_guard<std::mutex> lock(m_pickMutex);
        if (m_pickPurpose < 0 || m_picked == "\x01") return;
        picked = m_picked;
        purpose = m_pickPurpose;
        m_pickPurpose = -1;
    }
    if (picked.empty()) return;
    if (purpose == 0) {
        Project p;
        if (!readProject(picked, p)) {
            setStatus(trf("%s has no mealkit.project", picked.c_str()), true);
            return;
        }
        m_catalog.addRecent(p.directory);
        m_selected = p.directory;
        setStatus(trf("Imported %s", p.name.c_str()), false);
    } else if (purpose == 1) {
        Engine e;
        if (!readEngine(picked, e)) {
            setStatus(trf("%s is not a MealKit engine folder (VERSION, tools\\new_project.ps1)", picked.c_str()), true);
            return;
        }
        m_catalog.addEngine(e.directory);
        setStatus(trf("Added engine %s", e.version.c_str()), false);
    } else if (purpose == 8) { // [Find Engine...] of a project whose engine isn't in the list
        Engine e;
        if (!readEngine(picked, e)) {
            setStatus(trf("%s is not a MealKit engine folder (VERSION, tools\\new_project.ps1)", picked.c_str()), true);
            return;
        }
        m_catalog.addEngine(e.directory);
        reload();
        // An engine of the version the project names is used by itself; otherwise the project has to point at it
        for (const Project& p : m_catalog.projects()) {
            if (!sameDirectory(p.directory, m_pickProject) || m_catalog.engineFor(p)) continue;
            if (!setProjectEngine(p.directory, e.directory)) {
                setStatus(trf("Cannot write %s", pathJoin(p.directory, mkcontract::kProjectFile).c_str()), true);
                return;
            }
        }
        setStatus(trf("Added engine %s", e.version.c_str()), false);
    } else if (purpose == 4) { // the missing project is here now
        Project p;
        if (!readProject(picked, p)) {
            setStatus(trf("%s has no mealkit.project", picked.c_str()), true);
            return;
        }
        m_catalog.replaceProject(m_pickProject, p.directory);
        m_selected = p.directory;
        setStatus(trf("Found %s: %s", p.name.c_str(), p.directory.c_str()), false);
    } else if (purpose == 5) { // move into the picked folder, keeping the folder's own name
        const std::string leaf = m_pickProject.substr(m_pickProject.find_last_of("\\/") + 1);
        const std::string to = pathJoin(picked, leaf);
        if (sameDirectory(to, m_pickProject)) return;
        m_confirmMoveFor = m_pickProject;
        m_confirmMoveTo = to;
    } else if (purpose == 7) { // [Mods...] > [Prepare Models...]: the mod folder to cook
        if (m_modCookTool.empty() || !m_job.start(trf("Prepare models in %s", picked.c_str()), {m_modCookTool, picked})) return;
        m_jobOutput.clear();
        setStatus(trf("Preparing models in %s...", picked.c_str()), false);
        return;
    } else if (purpose == 6) { // where [Get Game] puts the game
        std::snprintf(m_getLocation, sizeof(m_getLocation), "%s", picked.c_str());
    } else {
        std::snprintf(m_newLocation, sizeof(m_newLocation), "%s", picked.c_str());
        if (purpose == 3) saveProjectLocation(m_newLocation);
    }
    reload();
}

} // namespace mkmanager
