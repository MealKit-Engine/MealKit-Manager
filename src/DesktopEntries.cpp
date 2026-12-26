#include "DesktopEntries.h"
#include "ToolIcons.h"

#include <mkcontract/Files.h>
#include <mkcontract/Project.h>
#include <mkcontract/User.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>

namespace mkmanager {
namespace {

std::string envVar(const char* name) {
#if defined(_WIN32)
    (void)name;
    return {};
#else
    const char* value = std::getenv(name);
    return value ? std::string(value) : std::string();
#endif
}

#if defined(__linux__)
struct DesktopEntrySpec {
    std::string name;
    std::string comment;
    std::string exec;
    std::string path;
    std::string icon;
    std::string wmClass;
};

std::string lowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string formatDesktopEntry(const DesktopEntrySpec& spec) {
    std::string out = "[Desktop Entry]\nType=Application\nName=" + spec.name + "\n";
    if (!spec.comment.empty()) out += "Comment=" + spec.comment + "\n";
    out += "Exec=\"" + spec.exec + "\"\n";
    if (!spec.path.empty()) out += "Path=" + spec.path + "\n";
    if (!spec.icon.empty()) out += "Icon=" + spec.icon + "\n";
    out += "Terminal=false\nCategories=Development;\nStartupNotify=true\nStartupWMClass=" + spec.wmClass + "\n";
    return out;
}

bool writeDesktopFileIfChanged(const std::string& path, const std::string& text) {
    std::string existing;
    if (mkcontract::readFile(path, existing) && existing == text) return false;
    return mkcontract::writeFile(path, text);
}

std::string resolveToolIcon(const Tool& tool) {
    const std::string besideExe = mkcontract::joinPath(tool.folder, tool.name + ".png");
    if (mkcontract::pathExists(besideExe)) return besideExe;

    // Older installed tool releases may predate shipping <Tool>.png beside the exe: materialize the bundled suite icon.
    struct NamedIcon {
        const char* name;
        const unsigned char* data;
        size_t size;
    };
    static const NamedIcon kIcons[] = {
        {"MkAudio", kIconMkAudio, sizeof(kIconMkAudio)},
        {"MkUI", kIconMkUI, sizeof(kIconMkUI)},
        {"MkRender", kIconMkRender, sizeof(kIconMkRender)},
        {"MkQA", kIconMkQA, sizeof(kIconMkQA)},
        {"MkFx", kIconMkFx, sizeof(kIconMkFx)},
    };
    for (const NamedIcon& entry : kIcons) {
        if (tool.name != entry.name) continue;
        const std::string iconsDir = mkcontract::userPath("icons");
        if (iconsDir.empty()) return {};
        const std::string fallback = mkcontract::joinPath(iconsDir, tool.name + ".png");
        const std::string_view bytes(reinterpret_cast<const char*>(entry.data), entry.size);
        std::string existing;
        if (!mkcontract::readFile(fallback, existing) || existing != bytes) {
            if (!mkcontract::writeFile(fallback, bytes)) return {};
        }
        return fallback;
    }
    return {};
}

bool isEditorScriptEntryValid(const std::string& text) {
    if (text.find("editor.sh") == std::string::npos) return false;
    const size_t at = text.find("\nPath=");
    if (at == std::string::npos) return false;
    const size_t start = at + 6;
    const size_t end = text.find('\n', start);
    const std::string dir = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
    return !mkcontract::engineEditor(dir).empty();
}

// Entries from before the programs were called MkManager and MkEditor. An editor.sh launcher keeps its project actions
bool takeOverOldEntries(const std::string& appsDir) {
    bool changed = false;
    std::error_code ec;
    changed |= std::filesystem::remove(mkcontract::pathOf(mkcontract::joinPath(appsDir, "mealkit-manager.desktop")), ec);
    const std::string old = mkcontract::joinPath(appsDir, "mealkit-editor.desktop");
    const std::string now = mkcontract::joinPath(appsDir, "mealkit-mkeditor.desktop");
    std::string text;
    if (mkcontract::readFile(old, text) && isEditorScriptEntryValid(text) && !mkcontract::pathExists(now)) {
        const auto replace = [&](const std::string& from, const std::string& to) {
            for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) text.replace(at, from.size(), to);
        };
        replace("MealKit Editor", "MkEditor");
        replace("MealKitEditor", "MkEditor");
        if (!mkcontract::writeFile(now, text)) return changed;
    }
    changed |= std::filesystem::remove(mkcontract::pathOf(old), ec);
    return changed;
}
#endif

} // namespace

std::string desktopApplicationsFolder() {
#if !defined(__linux__)
    return {};
#else
    if (const std::string overrideDir = envVar("MEALKIT_SHORTCUT_DIR"); !overrideDir.empty()) return overrideDir;
    if (const std::string dataHome = envVar("XDG_DATA_HOME"); !dataHome.empty()) return mkcontract::joinPath(dataHome, "applications");
    const std::string home = envVar("HOME");
    return home.empty() ? std::string() : mkcontract::joinPath(home, ".local/share/applications");
#endif
}

std::string currentExecutablePath() {
#if !defined(__linux__)
    return {};
#else
    std::error_code ec;
    const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : mkcontract::utf8Of(exe);
#endif
}

bool syncLinuxDesktopEntries(const Catalog& catalog, const std::string& selfExePath, const std::string& applicationsDir) {
#if !defined(__linux__)
    (void)catalog, (void)selfExePath, (void)applicationsDir;
    return false;
#else
    const std::string appsDir = applicationsDir.empty() ? desktopApplicationsFolder() : applicationsDir;
    if (appsDir.empty()) return false;

    bool changed = takeOverOldEntries(appsDir);

    // 1. MkManager (skip when running from a system package that already installs /usr/share/applications/mealkit-manager.desktop)
    if (!selfExePath.empty() && mkcontract::pathExists(selfExePath)) {
        const std::filesystem::path exePath = mkcontract::pathOf(selfExePath);
        const std::string exeDir = mkcontract::utf8Of(exePath.parent_path());
        const std::string icon = mkcontract::joinPath(exeDir, "MkManager.png");
        const bool systemPackage =
            (selfExePath.rfind("/opt/", 0) == 0 || selfExePath.rfind("/usr/", 0) == 0) &&
            mkcontract::pathExists("/usr/share/applications/mealkit-manager.desktop");
        if (!systemPackage && mkcontract::pathExists(icon)) {
            const std::string text = formatDesktopEntry({
                .name = "MkManager",
                .comment = "Install MealKit engines and tools, open projects",
                .exec = selfExePath,
                .path = exeDir,
                .icon = icon,
                .wmClass = "MkManager",
            });
            if (writeDesktopFileIfChanged(mkcontract::joinPath(appsDir, "mealkit-mkmanager.desktop"), text)) changed = true;
        }
    }

    // 2. MkEditor (preserve a valid editor.sh launcher if the user installed one with project actions)
    for (const Engine& e : catalog.engines()) {
        if (e.editorExe.empty() || !mkcontract::pathExists(e.editorExe)) continue;
        std::string icon = mkcontract::joinPath(e.directory, "engine/res/MkEditor.png");
        if (!mkcontract::pathExists(icon)) icon = mkcontract::joinPath(e.directory, "engine/res/MealKitEditor.png"); // an older engine
        if (!mkcontract::pathExists(icon)) continue;
        const std::string entryPath = mkcontract::joinPath(appsDir, "mealkit-mkeditor.desktop");
        std::string existing;
        if (mkcontract::readFile(entryPath, existing) && isEditorScriptEntryValid(existing)) break;
        const std::string exeDir = mkcontract::utf8Of(mkcontract::pathOf(e.editorExe).parent_path());
        const std::string text = formatDesktopEntry({
            .name = "MkEditor",
            .comment = "Edit and run MealKit projects",
            .exec = e.editorExe,
            .path = exeDir,
            .icon = icon,
            .wmClass = mkcontract::utf8Of(mkcontract::pathOf(e.editorExe).filename()),
        });
        if (writeDesktopFileIfChanged(entryPath, text)) changed = true;
        break;
    }

    // 3. Discovered suite/user tools (MkAudio, MkUI, MkRender, MkQA, MkFx, ...)
    for (const Tool& t : catalog.tools()) {
        if (t.exe.empty() || !mkcontract::pathExists(t.exe)) continue;
        const std::string exeName = mkcontract::utf8Of(mkcontract::pathOf(t.exe).filename());
        if (exeName.empty()) continue;
        const std::string text = formatDesktopEntry({
            .name = t.name,
            .comment = t.summary,
            .exec = t.exe,
            .path = t.folder,
            .icon = resolveToolIcon(t),
            .wmClass = exeName,
        });
        const std::string entryPath = mkcontract::joinPath(appsDir, "mealkit-" + lowerAscii(t.name) + ".desktop");
        if (writeDesktopFileIfChanged(entryPath, text)) changed = true;
    }

    return changed;
#endif
}

} // namespace mkmanager
