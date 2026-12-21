// Manager window: the Tools page (suite tools, install, launch).
#include "AppShared.h"
#include "ToolIcons.h"

namespace mkmanager {
// The MealKit tool family: always on the Tools page, so people see what the suite has before anything is installed or published.
// Names are the manifests' names (each tool repo's tool/mealkit-tool.txt); the icons are their app icons (ToolIcons.h)
struct SuiteTool {
    const char* name;
    const char* summary; // English source, Korean in Strings.cpp
    const char* opens;   // the manifest's opens line, shown before the tool is installed
    const unsigned char* png;
    size_t pngSize;
};
namespace {
const SuiteTool kSuiteTools[] = {
    {"MkAudio", "Sound events and mixing: how each game sound plays", ".events .wav .ogg", kIconMkAudio, sizeof(kIconMkAudio)},
    {"MkUI", "Game screens and menus: layout, styles and widgets", ".ui", kIconMkUI, sizeof(kIconMkUI)},
    {"MkRender", "Scenes, materials, lighting and terrain", ".scene .gltf .glb", kIconMkRender, sizeof(kIconMkRender)},
    {"MkQA", "Bug reports, crashes and replays in one list; runs scenario tests", ".rec", kIconMkQA, sizeof(kIconMkQA)},
    {"MkFx", "Particle effects, with a preview that runs the game's own particles", ".fx", kIconMkFx, sizeof(kIconMkFx)},
};

// Glyph for a tool's tile, by the words in its name (Fluent UI System Icons)
const char* toolGlyph(const std::string& name) {
    std::string lower = name;
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (lower.find("audio") != std::string::npos) return "\xEE\xAD\x82";  // speaker_2 Volume
    if (lower.find("ui") != std::string::npos) return "\xEF\x8D\x99";     // desktop TVMonitor
    if (lower.find("render") != std::string::npos) return "\xEF\x8B\xB5"; // color Color
    if (lower.find("qa") != std::string::npos) return "\xEF\x9C\xA4";     // stethoscope Diagnostic
    if (lower.find("fx") != std::string::npos) return "\xEE\xAC\xB3";     // sparkle (editor icon::kEffect)
    return "\xEE\xBA\x87";                                               // wrench_screwdriver DeveloperTools
}
// A manifest icon keyword ("audio", "ui", "render", ...) as a glyph; unknown words fall back to the name
const char* withKeyword(const std::string& keyword, const std::string& name) {
    static const std::pair<const char*, const char*> glyphs[] = {{"audio", "\xEE\xAD\x82"}, {"ui", "\xEF\x8D\x99"}, {"render", "\xEF\x8B\xB5"},
                                                                  {"qa", "\xEF\x9C\xA4"},    {"test", "\xEF\x9C\xA4"}, {"data", "\xEF\x9D\x9D"},
                                                                  {"map", "\xEF\x93\xB8"},   {"scene", "\xEF\x9E\xAE"}, {"effects", "\xEE\xAC\xB3"}};
    for (const auto& [k, g] : glyphs)
        if (keyword == k) return g;
    return toolGlyph(name);
}
} // namespace

SDL_Texture* App::suiteIcon(const SuiteTool& tool) {
    auto found = m_toolIcons.find(tool.name);
    if (found != m_toolIcons.end()) return found->second;
    SDL_Texture* texture = nullptr;
    if (renderer)
        if (SDL_Surface* surface = SDL_LoadPNG_IO(SDL_IOFromConstMem(tool.png, tool.pngSize), true)) {
            texture = SDL_CreateTextureFromSurface(renderer, surface);
            if (texture) SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
            SDL_DestroySurface(surface);
        }
    m_toolIcons[tool.name] = texture;
    return texture;
}

std::vector<App::ToolRowView> App::toolRows() const {
    std::vector<ToolRowView> rows;
    for (const SuiteTool& s : kSuiteTools) {
        rows.push_back({});
        rows.back().name = s.name;
        rows.back().suite = &s;
    }
    auto find = [&](const std::string& name) -> ToolRowView& {
        for (ToolRowView& r : rows)
            if (r.name == name) return r;
        rows.push_back({});
        rows.back().name = name;
        return rows.back();
    };
    for (const Tool& t : m_catalog.tools()) find(t.name).installed = &t;
    if (!releaseIndex().empty())
        for (const ToolRelease& r : m_toolReleases) {
            ToolRowView& row = find(r.name);
            const bool matches = m_catalog.toolMatches(r);
            if (!row.release || (matches && !row.matches) || (matches == row.matches && versionLess(row.release->version, r.version))) {
                row.release = &r;
                row.matches = matches;
            }
        }
    // The suite first in its own order, then other tools by name
    std::stable_sort(rows.begin() + static_cast<std::ptrdiff_t>(std::size(kSuiteTools)), rows.end(),
                     [](const ToolRowView& a, const ToolRowView& b) { return a.name < b.name; });
    return rows;
}

// What this PC can install, for the editor's [Tools] menu (mkcontract available_tools.txt): the newest matching release per tool
void App::writeAvailableToolsFile() {
    std::vector<mkcontract::AvailableTool> list;
    for (const ToolRowView& row : toolRows())
        if (row.release && row.matches) list.push_back({row.name, row.release->version, row.release->summary, row.release->icon});
    mkcontract::writeAvailableTools(list);
}

bool App::toolUpdatable(const ToolRowView& row) const {
    return row.installed && row.release && row.matches && versionLess(row.installed->version, row.release->version);
}

// Installs one tool from the release index, or queues it behind the running job (one job at a time)
void App::installTool(const std::string& name) {
    if (m_job.running()) {
        if (std::find(m_toolQueue.begin(), m_toolQueue.end(), name) == m_toolQueue.end()) m_toolQueue.push_back(name);
        return;
    }
    std::string version;
    for (const ToolRowView& row : toolRows())
        if (row.name == name && row.release) version = row.release->version;
    if (m_job.start(trf("Install %s %s", name.c_str(), version.c_str()),
                    powershellArgs(installerScript(), {"tool", "-Index", releaseIndex(), "-Name", name, "-Root", toolsRoot()}))) {
        m_jobInstallsTool = name;
        m_status.clear();
        m_jobOutput.clear();
    }
}

void App::launchTool(const Tool& tool, const std::string& project) {
    std::vector<std::string> args = {tool.exe};
    if (!project.empty()) args.insert(args.end(), {"--project", project});
    std::string error;
    if (!launchDetached(args, error)) setStatus(trf("Cannot start %s: %s", tool.name.c_str(), error.c_str()), true);
}

// The project a tool opens with: the selected one, else the first project in the list that exists
std::string App::toolProject() const {
    if (const Project* p = selectedProject(); p && p->valid) return p->directory;
    for (const Project& p : m_catalog.projects())
        if (p.valid) return p.directory;
    return {};
}

// Tools page (docs/UX_REVIEW.md 3.6): a grid of cards, the suite's tools first (always listed), then any other installed or published tool.
// Each card: app icon, name, state, one-line summary, the file types it opens, and one state button
void App::toolsTab() {
    const std::vector<ToolRowView> rows = toolRows();
    const bool busy = m_job.running();
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    const std::string project = toolProject();
    const Project* projectInfo = nullptr;
    for (const Project& p : m_catalog.projects())
        if (sameDirectory(p.directory, project)) projectInfo = &p;

    // Heading: what these are, which project [Open] uses, and [Update All] when updates wait
    {
        theme::FontScope font(theme::kSubtitle, true);
        ImGui::TextUnformatted(tr("MealKit Tools"));
    }
    int updates = 0;
    for (const ToolRowView& row : rows) updates += toolUpdatable(row) ? 1 : 0;
    if (updates > 0) {
        const std::string count = trf("%d update(s)", updates);
        const float w = actionWidth(kIconSync, tr("Update All"));
        const float countW = ImGui::CalcTextSize(count.c_str()).x;
        ImGui::SameLine(ImGui::GetContentRegionMax().x - w - countW - 12.0f * dpi);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::accent(), "%s", count.c_str());
        ImGui::SameLine();
        ImGui::BeginDisabled(busy);
        if (actionButton(kIconSync, tr("Update All"))) {
            for (const ToolRowView& row : rows)
                if (toolUpdatable(row)) installTool(row.name);
        }
        ImGui::EndDisabled();
    }
    toolProjectPicker(projectInfo);
    ImGui::Dummy(ImVec2(0, 4.0f * dpi));

    // No release index yet and something isn't installed: say where a tool goes instead of leaving cards with no button
    int notInstalled = 0;
    for (const ToolRowView& row : rows) notInstalled += row.installed ? 0 : 1;
    if (notInstalled > 0 && releaseIndex().empty()) {
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float pad = 14.0f * dpi;
        const float width = ImGui::GetContentRegionAvail().x;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->ChannelsSplit(2);
        draw->ChannelsSetCurrent(1);
        ImGui::SetCursorScreenPos(ImVec2(pos.x + pad, pos.y + pad));
        ImGui::BeginGroup();
        {
            theme::FontScope font(theme::kBody, true);
            ImGui::TextUnformatted(tr("Tool downloads aren't published yet"));
        }
        ImGui::PushTextWrapPos(pos.x + width - pad - ImGui::GetWindowPos().x);
        ImGui::TextColored(theme::gray(11), "%s",
                           tr("To use a tool now, build it from its source ([Source] on its card) and put its folder in the tools folder. It shows up here after [Refresh]."));
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, 2.0f * dpi));
        if (actionButton(kIconFolderOpen, tr("Open Tools Folder"))) {
            std::error_code ec;
            std::filesystem::create_directories(mkcontract::pathOf(toolsRoot()), ec);
            SDL_OpenURL(("file:///" + toolsRoot()).c_str());
        }
        ImGui::SameLine();
        if (actionButton(kIconSync, tr("Refresh"))) reload();
        ImGui::EndGroup();
        const float bottom = ImGui::GetItemRectMax().y + pad;
        draw->ChannelsSetCurrent(0);
        draw->AddRectFilled(pos, ImVec2(pos.x + width, bottom), ImGui::GetColorU32(theme::gray(3)), theme::kCardRounding * dpi);
        draw->ChannelsMerge();
        ImGui::SetCursorScreenPos(ImVec2(pos.x, bottom));
        ImGui::Dummy(ImVec2(0, 12.0f * dpi));
    }

    // Cards in a grid that fills the width (two columns at the default window size)
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    const bool open = ImGui::BeginChild("##tools", ImVec2(0, 0));
    ImGui::PopStyleColor();
    if (open) {
        const float gap = 12.0f * dpi;
        const float avail = ImGui::GetContentRegionAvail().x;
        const int columns = std::clamp(static_cast<int>((avail + gap) / (400.0f * dpi + gap)), 1, 3);
        const ImVec2 cardSize((avail - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns), 160.0f * dpi); // the suite's five tools fit the default window
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        int i = 0;
        for (const ToolRowView& row : rows) {
            const int col = i % columns, line = i / columns;
            const ImVec2 pos(origin.x + static_cast<float>(col) * (cardSize.x + gap), origin.y + static_cast<float>(line) * (cardSize.y + gap));
            ImGui::PushID(row.name.c_str());
            toolCard(row, pos, cardSize, project, projectInfo);
            ImGui::PopID();
            ++i;
        }
        const int lines = (i + columns - 1) / columns;
        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy(ImVec2(avail, static_cast<float>(lines) * (cardSize.y + gap)));
    }
    ImGui::EndChild();

    // Uninstall asks first: project files are not touched
    if (!m_confirmUninstall.empty() && !ImGui::IsPopupOpen("##uninstall")) ImGui::OpenPopup("##uninstall");
    if (beginDialog("##uninstall", ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        {
            theme::FontScope font(theme::kBody, true);
            ImGui::TextUnformatted(trf("Uninstall %s?", m_confirmUninstall.c_str()).c_str());
        }
        ImGui::TextDisabled("%s", tr("Your projects and their files stay as they are."));
        ImGui::Spacing();
        bool close = false;
        if (actionButton(kIconRemove, tr("Uninstall"), true)) {
            if (m_job.start(trf("Uninstall %s", m_confirmUninstall.c_str()),
                            powershellArgs(installerScript(), {"removetool", "-Name", m_confirmUninstall, "-Root", toolsRoot()}))) {
                m_status.clear();
                m_jobOutput.clear();
            }
            close = true;
        }
        ImGui::SameLine();
        if (actionButton(kIconCancel, tr("Cancel")) || mkkit::cancelPressed()) close = true;
        if (close) {
            m_confirmUninstall.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

// One tool card: icon and name with its state, the summary, then the file types it opens and the one state button along the bottom
void App::toolCard(const ToolRowView& row, ImVec2 pos, ImVec2 size, const std::string& project, const Project* projectInfo) {
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    const bool busy = m_job.running();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 end(pos.x + size.x, pos.y + size.y);
    const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(pos, end);
    draw->AddRectFilled(pos, end, ImGui::GetColorU32(hovered ? theme::gray(4) : theme::gray(3)), theme::kCardRounding * dpi);
    const float pad = 16.0f * dpi;
    const float icon = 48.0f * dpi;
    const ImVec2 i0(pos.x + pad, pos.y + pad);

    // App icon (the suite's own), else a glyph tile from the manifest's icon keyword
    if (SDL_Texture* texture = row.suite ? suiteIcon(*row.suite) : nullptr) {
        draw->AddImage(ImTextureRef(reinterpret_cast<ImTextureID>(texture)), i0, ImVec2(i0.x + icon, i0.y + icon));
    } else {
        draw->AddRectFilled(i0, ImVec2(i0.x + icon, i0.y + icon), ImGui::GetColorU32(theme::gray(6)), icon * 0.22f);
        if (iconFont) {
            theme::FontScope font(theme::kTitle);
            const std::string keyword = row.installed && !row.installed->icon.empty() ? row.installed->icon : row.release ? row.release->icon : std::string();
            const char* glyph = keyword.empty() ? toolGlyph(row.name) : withKeyword(keyword, row.name);
            const ImVec2 g = ImGui::CalcTextSize(glyph);
            draw->AddText(ImVec2(i0.x + (icon - g.x) * 0.5f, i0.y + (icon - g.y) * 0.5f), ImGui::GetColorU32(theme::gray(12)), glyph);
        }
    }
    if (row.installed && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(i0, ImVec2(i0.x + icon, i0.y + icon)))
        ImGui::SetTooltip("%s", row.installed->folder.c_str());

    // What the button does, and the line under the name
    enum class Kind { None, Open, Install, Update, InstallEngine, Settings, Source } kind = Kind::None;
    std::string label, state;
    ImVec4 stateColor = theme::gray(11);
    const Release* engineRelease = nullptr;
    if (row.installed && row.installed->protocol != kLiveProtocol) {
        state = tr("Made for another MealKit Manager");
        stateColor = theme::warning();
        if (row.release && row.matches) kind = Kind::Update, label = trf("Update to %s", row.release->version.c_str());
    } else if (toolUpdatable(row)) {
        kind = Kind::Update;
        label = trf("Update to %s", row.release->version.c_str());
        state = row.installed->version + "  ->  " + row.release->version;
        stateColor = theme::accent();
    } else if (row.installed) {
        kind = Kind::Open;
        label = tr("Open");
        state = row.installed->version.empty() ? std::string(tr("Installed")) : trf("%s installed", row.installed->version.c_str());
        stateColor = theme::good();
    } else if (row.release && row.matches) {
        kind = Kind::Install;
        label = trf("Install  %.0f MB", static_cast<double>(row.release->size) / (1024.0 * 1024.0));
        state = trf("%s, not installed", row.release->version.c_str());
    } else if (row.release && row.release->protocol != kLiveProtocol) {
        kind = Kind::Settings;
        label = tr("Update MealKit Manager");
        state = tr("Needs a newer MealKit Manager");
        stateColor = theme::warning();
    } else if (row.release) {
        // No installed engine fits: offer the newest engine of a MINOR the tool lists
        for (const Release& r : m_releases)
            if (std::find(row.release->engines.begin(), row.release->engines.end(), minorOf(r.version)) != row.release->engines.end() &&
                (!engineRelease || versionLess(engineRelease->version, r.version)))
                engineRelease = &r;
        std::string list;
        for (const std::string& e : row.release->engines) list += (list.empty() ? "" : ", ") + e;
        state = trf("Needs engine %s", list.c_str());
        stateColor = theme::warning();
        if (engineRelease) kind = Kind::InstallEngine, label = trf("Install Engine %s", engineRelease->version.c_str());
    } else if (releaseIndex().empty()) {
        state = tr("Not installed");
        if (row.suite) kind = Kind::Source, label = tr("Source");
    } else if (m_jobListsReleases || !m_releasesFetched) {
        state = tr("Reading...");
    } else {
        state = tr("Not installed - not in the release index");
    }

    // Name and state, right of the icon
    const float textX = i0.x + icon + 16.0f * dpi;
    draw->PushClipRect(ImVec2(textX, pos.y), ImVec2(end.x - pad, end.y), true);
    float y = i0.y;
    {
        theme::FontScope font(theme::kSubtitle, true);
        draw->AddText(ImVec2(textX, y), ImGui::GetColorU32(theme::gray(12)), row.name.c_str());
        y += ImGui::GetTextLineHeight() + 4.0f * dpi;
    }
    {
        theme::FontScope font(theme::kCaption);
        float x = textX;
        if (kind == Kind::Open) {
            const float r = 3.5f * dpi;
            draw->AddCircleFilled(ImVec2(x + r, y + ImGui::GetTextLineHeight() * 0.5f), r, ImGui::GetColorU32(theme::good()));
            x += r * 2 + 6.0f * dpi;
        }
        draw->AddText(ImVec2(x, y), ImGui::GetColorU32(stateColor), state.c_str());
    }
    draw->PopClipRect();

    // Summary under the icon, wrapped to the card
    const std::string summary = row.suite ? std::string(tr(row.suite->summary))
                                : row.installed && !row.installed->summary.empty() ? row.installed->summary
                                : row.release ? row.release->summary
                                              : std::string();
    const float button = ImGui::GetFrameHeight();
    const float bottomY = end.y - pad - button;
    if (!summary.empty()) {
        theme::FontScope font(theme::kBody);
        draw->PushClipRect(pos, ImVec2(end.x, bottomY - 4.0f * dpi), true);
        draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(i0.x, i0.y + icon + 10.0f * dpi), ImGui::GetColorU32(theme::gray(11)),
                      summary.c_str(), nullptr, size.x - pad * 2);
        draw->PopClipRect();
    }

    // Bottom right: More (installed only), then the state button (which project it opens: the picker above the cards)
    float right = end.x - pad;
    if (row.installed) {
        right -= button;
        ImGui::SetCursorScreenPos(ImVec2(right, bottomY));
        if (iconButton(kIconMore, tr("More"))) ImGui::OpenPopup("##more");
        if (ImGui::BeginPopup("##more")) {
            if (kind == Kind::Open && ImGui::MenuItem(iconLabel(kIconLaunch, tr("Open without a project")).c_str())) launchTool(*row.installed, {});
            if (ImGui::MenuItem(iconLabel(kIconFolderOpen, tr("Show Folder")).c_str())) SDL_OpenURL(("file:///" + row.installed->folder).c_str());
            const bool ours = sameDirectory(row.installed->folder, pathJoin(toolsRoot(), row.name));
            ImGui::BeginDisabled(busy || !ours);
            if (ImGui::MenuItem(iconLabel(kIconRemove, tr("Uninstall...")).c_str())) m_confirmUninstall = row.name;
            ImGui::EndDisabled();
            if (!ours) ImGui::SetItemTooltip("%s", tr("Found through a toolPath line: remove it from that folder."));
            ImGui::EndPopup();
        }
        right -= 6.0f * dpi;
    }
    if (kind != Kind::None) {
        const char* glyph = kind == Kind::Open       ? kIconLaunch
                            : kind == Kind::Update   ? kIconSync
                            : kind == Kind::Settings ? kIconSettings
                            : kind == Kind::Source   ? kIconLaunch
                                                     : kIconDownload;
        const float w = actionWidth(glyph, label);
        right -= w;
        ImGui::SetCursorScreenPos(ImVec2(right, bottomY));
        ImGui::BeginDisabled(busy && kind != Kind::Open && kind != Kind::Settings && kind != Kind::Source);
        const std::string openTip = kind == Kind::Source ? std::string(tr("Opens the tool's source repository (how to build it is in its README)"))
                                    : kind == Kind::Open && projectInfo ? trf("Opens with %s", projectInfo->name.c_str())
                                                         : std::string();
        // The card's one primary action: Install and Update are accent-filled, Open stays quiet (it's the usual state)
        const bool primary = kind == Kind::Install || kind == Kind::Update;
        if (actionButton(glyph, label, primary, openTip.empty() ? nullptr : openTip.c_str())) {
            if (kind == Kind::Open) launchTool(*row.installed, project);
            else if (kind == Kind::Source) SDL_OpenURL(("https://github.com/MealKit-Engine/" + row.name).c_str());
            else if (kind == Kind::Install || kind == Kind::Update) installTool(row.name);
            else if (kind == Kind::InstallEngine) requestEngineInstall(*engineRelease);
            else if (kind == Kind::Settings) m_openSettings = true;
        }
        ImGui::EndDisabled();
    }

    // Bottom left: the file types it opens, as small tags (clipped before the buttons)
    std::vector<std::string> opens;
    if (row.installed) opens = row.installed->opens;
    else if (row.suite) {
        std::string word;
        for (const char* c = row.suite->opens;; ++c) {
            if (*c == ' ' || *c == '\0') {
                if (!word.empty()) opens.push_back(word);
                word.clear();
                if (*c == '\0') break;
            } else {
                word += *c;
            }
        }
    }
    if (!opens.empty()) {
        theme::FontScope font(theme::kCaption);
        const float tagPad = 6.0f * dpi;
        const float tagH = ImGui::GetTextLineHeight() + 4.0f * dpi;
        const float tagY = bottomY + (button - tagH) * 0.5f;
        float x = i0.x;
        draw->PushClipRect(ImVec2(x, pos.y), ImVec2(std::max(x, right - 12.0f * dpi), end.y), true);
        for (const std::string& ext : opens) {
            const float w = ImGui::CalcTextSize(ext.c_str()).x + tagPad * 2;
            draw->AddRectFilled(ImVec2(x, tagY), ImVec2(x + w, tagY + tagH), ImGui::GetColorU32(theme::gray(6)), 4.0f * dpi);
            draw->AddText(ImVec2(x + tagPad, tagY + 2.0f * dpi), ImGui::GetColorU32(theme::gray(11)), ext.c_str());
            x += w + 6.0f * dpi;
        }
        draw->PopClipRect();
        if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(ImVec2(i0.x, tagY), ImVec2(std::min(x, right), tagY + tagH)))
            ImGui::SetTooltip("%s", tr("File types it opens"));
    }
}

bool App::canOpenWith() const {
    const std::vector<ToolRowView> rows = toolRows();
    return std::any_of(rows.begin(), rows.end(), [](const ToolRowView& r) { return r.installed || (r.release && r.matches); });
}

// Open with a tool. Tools that aren't installed yet are installed first, then opened
void App::openWithItems(const Project& p, bool busy) {
    for (const ToolRowView& row : toolRows()) {
        if (row.installed && row.installed->protocol == kLiveProtocol) {
            if (ImGui::MenuItem(row.name.c_str())) launchTool(*row.installed, p.directory);
        } else if (!row.installed && row.release && row.matches) {
            ImGui::BeginDisabled(busy);
            if (ImGui::MenuItem(trf("Install %s, then open", row.name.c_str()).c_str())) {
                m_openAfterInstall = row.name;
                m_openAfterInstallProject = p.directory;
                installTool(row.name);
            }
            ImGui::EndDisabled();
        }
    }
}

void App::openWithMenu(const Project& p, bool busy) {
    if (!canOpenWith()) return; // the suite's tools are always in the rows, installed or not
    ImGui::BeginDisabled(!p.valid);
    if (ImGui::BeginMenu(tr("Open with Tool"))) {
        openWithItems(p, busy);
        ImGui::EndMenu();
    }
    ImGui::EndDisabled();
}

// "Tools open  [FuseTag v]": the project selected on the Projects page, changed here without going back
void App::toolProjectPicker(const Project* project) {
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    ImGui::AlignTextToFramePadding();
    if (!project) {
        ImGui::TextDisabled("%s", tr("Tools work on the same project as the editor."));
        return;
    }
    ImGui::TextDisabled("%s", tr("Tools open"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(240.0f * dpi);
    ImGui::SetNextWindowSizeConstraints(ImVec2(400.0f * dpi, 0.0f), ImVec2(400.0f * dpi, 360.0f * dpi));
    if (!ImGui::BeginCombo("##toolproject", project->name.c_str())) {
        ImGui::SetItemTooltip("%s", project->directory.c_str());
        return;
    }
    m_projectIcons.setRenderer(renderer);
    for (const Project& p : m_catalog.projects()) {
        if (!p.valid || p.temp) continue;
        const ImTextureID icon = m_projectIcons.get(p);
        if (mkkit::listRow({.id = p.directory.c_str(), .name = p.name, .detail = p.directory, .state = {},
                            .picture = [&](ImDrawList& draw, ImVec2 min, float size) { mkkit::projectPicture(draw, min, size, icon, p.name); },
                            .selected = &p == project}))
            m_selected = p.directory;
    }
    ImGui::EndCombo();
}

} // namespace mkmanager
