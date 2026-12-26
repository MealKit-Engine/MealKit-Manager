// MkManager tests (without a window): creates a fake user folder/engine/projects/tools and checks what Catalog reads.
//   mkmanager_tests   PASS or FAILED at the end
#include "Catalog.h"
#include "DesktopEntries.h"
#include "Job.h"
#include "Strings.h"
#include "History.h"
#include "Share.h"
#include "Lfs.h"
#include "Sync.h"

#include <mkkit/StringsTest.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#ifndef _WIN32
#include <sys/wait.h>
#endif

namespace fs = std::filesystem;
using namespace mkmanager;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::printf("  FAIL %s (%s:%d)\n", #cond, __FILE__, __LINE__);                                             \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

void write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string str(const fs::path& p) { return p.string(); }

void setUserDirectory(const fs::path& dir) {
#if defined(_WIN32)
    _putenv_s("MEALKIT_USER_DIR", str(dir).c_str());
#else
    setenv("MEALKIT_USER_DIR", str(dir).c_str(), 1);
#endif
}

void testCatalog(const fs::path& root) {
    const fs::path user = root / "user", engine = root / "engine", game = root / "games" / "Game", old = root / "games" / "Old";
    // Engine: VERSION + new_project.ps1 + a built editor. Its sample inside the repo is a project too (no engine line)
    write(engine / "VERSION", "0.5.2\n");
    write(engine / "tools" / "new_project.ps1", "#\n");
    write(engine / "build" / mkmanager::kBuildOs / "Editor" / "bin" / (std::string("MkEditor") + mkmanager::kExeSuffix), "");
    write(engine / "samples" / "sandbox" / "mealkit.project", "# comment\n@format project 1\nname sandbox\n");
    write(game / "mealkit.project", "\xEF\xBB\xBF# MealKit project\n@format project 1\nname Game\nengine " + str(engine) +
                                        "\nengineVersion 0.5.2\ncreated 2026-10-01\n");
    write(old / "mealkit.project", "@format project 1\nname Old\nengine " + str(engine) + "\nengineVersion 0.4.1\n");
    write(user / "recent_projects.txt", str(engine / "samples" / "sandbox") + "\n" + str(game) + "\n" + str(old) + "\n" + str(root / "gone") + "\n");
    write(user / "favorite_projects.txt", str(old) + "\n");
    write(user / "editor_settings.txt", "language en\ntoolPath " + str(root / "devtool") + "\n");
    write(user / "tools" / "audio" / "mealkit-tool.txt", "# MealKit tool manifest\n@format tool 1\nname MealKit Audio\nexe MealKitAudio.exe\nversion 0.2.0\nprotocol 1\nopens .events .wav\n");
    write(root / "devtool" / "mealkit-tool.txt", "@format tool 1\nname Future Tool\nexe future.exe\nprotocol 9\n");
    write(user / "tools" / "broken" / "mealkit-tool.txt", "@format tool 1\nversion 1\n"); // no name/exe → dropped
    setUserDirectory(user);

    Catalog catalog;
    catalog.load();
    CHECK(catalog.language() == "en");
    CHECK(catalog.projects().size() == 4);
    if (catalog.projects().size() == 4) {
        const Project& first = catalog.projects()[0]; // favorites first
        CHECK(first.name == "Old" && first.favorite);
        CHECK(catalog.needsUpgrade(first));
        const Project& sample = catalog.projects()[1];
        CHECK(sample.name == "sandbox" && sample.engine.empty());
        CHECK(catalog.engineFor(sample) && !catalog.needsUpgrade(sample));
        const Project& g = catalog.projects()[2];
        CHECK(g.name == "Game" && g.engineVersion == "0.5.2" && g.created == "2026-10-01"); // read even with a BOM
        CHECK(catalog.engineFor(g) && !catalog.needsUpgrade(g));
        CHECK(!catalog.projects()[3].valid);
    }
    CHECK(catalog.engines().size() == 1); // one engine even when several projects point to it
    if (!catalog.engines().empty()) {
        CHECK(catalog.engines()[0].version == "0.5.2");
        CHECK(!catalog.engines()[0].editorExe.empty());
    }
    CHECK(catalog.tools().size() == 2);
    if (catalog.tools().size() == 2) {
        CHECK(catalog.tools()[0].name == "Future Tool" && catalog.tools()[0].protocol == 9);
        CHECK(catalog.tools()[1].name == "MealKit Audio" && catalog.tools()[1].opens == (std::vector<std::string>{".events", ".wav"}));
        CHECK(fs::path(catalog.tools()[1].exe).filename() == "MealKitAudio.exe");
    }

    // Editing the list: uses the same files as the editor
    catalog.addRecent(str(game));
    catalog.removeRecent(str(old));
    catalog.setFavorite(str(game), true);
    catalog.load();
    CHECK(catalog.projects().size() == 3);
    if (!catalog.projects().empty()) CHECK(catalog.projects()[0].name == "Game" && catalog.projects()[0].favorite);
    CHECK(readList(str(user / "favorite_projects.txt")).size() == 1); // Old was removed from favorites too

    // Moved or found again: the list points at the new folder and keeps the favorite mark
    const fs::path moved = root / "moved" / "Game";
    write(moved / "mealkit.project", "name Game\n");
    catalog.replaceProject(str(game), str(moved));
    catalog.load();
    CHECK(catalog.projects().size() == 3);
    if (!catalog.projects().empty()) CHECK(sameDirectory(catalog.projects()[0].directory, str(moved)) && catalog.projects()[0].favorite);
    CHECK(readList(str(user / "favorite_projects.txt")).size() == 1);
    catalog.replaceProject(str(moved), str(game)); // back, so the rest of the test sees the same list
    catalog.load();

    // Adding another engine (engines.txt); folders that aren't engines don't appear in the list
    const fs::path engine2 = root / "engine2";
    write(engine2 / "VERSION", "0.6.0\n");
    write(engine2 / "tools" / "new_project.ps1", "#\n");
    catalog.addEngine(str(engine2));
    catalog.addEngine(str(root / "games"));
    catalog.addEngine(str(engine2)); // adding twice gives one line
    catalog.load();
    CHECK(catalog.engines().size() == 2);
    CHECK(readList(str(user / "engines.txt")).size() == 2);
    if (catalog.engines().size() == 2) { // engines.txt comes before engines that projects point to
        CHECK(catalog.engines()[0].version == "0.6.0" && catalog.engines()[0].editorExe.empty());
        CHECK(catalog.engines()[1].version == "0.5.2");
    }
    // An engine from before build/<os>/ has its editor in build/Editor/bin
    write(engine2 / "build" / "Editor" / "bin" / (std::string("MealKitEditor") + mkmanager::kExeSuffix), "");
    catalog.load();
    if (catalog.engines().size() == 2) CHECK(!catalog.engines()[0].editorExe.empty());
}

void testKeys(const fs::path& root) {
    write(root / "keys.txt", "# head\n@format x 1\nname = Spaced Name\nnameless\nscene scenes/a.scene\n");
    CHECK(readKey(str(root / "keys.txt"), "name") == "Spaced Name");
    CHECK(readKey(str(root / "keys.txt"), "scene") == "scenes/a.scene");
    CHECK(readKey(str(root / "keys.txt"), "format").empty());
    CHECK(sameDirectory(str(root / "a" / ".." / "keys.txt"), str(root / "keys.txt")));
}

// Editor language packs: the index lines (a bad code is dropped) and the installed files' header lines
void testLanguages(const fs::path& root) {
    const auto list = parseLanguageReleases("language\tja\t\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\t1.0.0\t55\thttps://x/ja.txt\tabc\n"
                                            "language\t../x\tBad\t1.0.0\t1\thttps://x/b.txt\tabc\n"
                                            "language\ten\tEnglish\t1.0.0\t1\thttps://x/en.txt\tabc\n"
                                            "language\tde\t\t2.1.0\t9\thttps://x/de.txt\tdef\n"
                                            "language\tfr\tFran\xC3\xA7" "ais\t1.0.0\t1\t\tabc\n"
                                            "tool\ttool\t1.0.0\t1\thttps://x/t.zip\tabc\t3\t0.9\n");
    CHECK(list.size() == 2 && list[0].code == "ja" && list[0].size == 55 && list[0].url == "https://x/ja.txt" && list[0].sha256 == "abc");
    CHECK(list[1].code == "de" && list[1].name == "de" && list[1].version == "2.1.0"); // a blank name shows the code
    const fs::path folder = root / "languages";
    write(folder / "ja.txt", "#name = \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\n#version = 1.0.0\nOpen\t\xE9\x96\x8B\xE3\x81\x8F\n");
    write(folder / "de.txt", "# no headers\nOpen\tOeffnen\n");
    write(folder / "bad name.txt", "#name = x\n");
    write(folder / "notes.md", "#name = y\n");
    const auto installed = installedLanguages(str(folder));
    CHECK(installed.size() == 2 && installed[0].code == "de" && installed[0].name == "de" && installed[0].version.empty());
    CHECK(installed[1].code == "ja" && installed[1].name == "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E" && installed[1].version == "1.0.0");
    CHECK(installedLanguages(str(root / "none")).empty());
}

// Mods of a game: install a pack (and its manifest), list by order, switch off through disabled.txt, update by id, remove
void testMods(const fs::path& root) {
    const std::string folder = modsFolderOf("coop", str(root / "data"));
    CHECK(folder == str(root / "data" / "coop" / "mods"));
    CHECK(modsFolderOf("", str(root)).empty() && installedMods(folder).empty());
    const fs::path src = root / "src-mods";
    write(src / "pirate.pak", std::string("MKPAK\0\0\0", 8) + "data");
    write(src / "pirate.pak.info", "# made by --make-mod\nid = pirate\nversion = 1.0\ntitle = Pirate English\norder = 10\n");
    write(src / "plain.pak", std::string("MKPAK\0\0\0", 8) + "data2");
    write(src / "junk.pak", "not a pack");
    write(src / "notes.txt", "x");
    InstalledMod m;
    std::string error;
    CHECK(installMod(str(src / "pirate.pak"), folder, m, error) && m.id == "pirate" && m.version == "1.0" && m.title == "Pirate English" && m.order == 10 && !m.disabled);
    CHECK(installMod(str(src / "plain.pak"), folder, m, error) && m.id == "plain" && m.order == 0); // no manifest: the file name, and one is written
    CHECK(fs::exists(root / "data" / "coop" / "mods" / "plain.pak.info"));
    CHECK(!installMod(str(src / "junk.pak"), folder, m, error) && error.find("not a MealKit pack") != std::string::npos);
    CHECK(!installMod(str(src / "notes.txt"), folder, m, error) && !installMod(str(src / "missing.pak"), folder, m, error));
    auto list = installedMods(folder);
    CHECK(list.size() == 2 && list[0].id == "plain" && list[1].id == "pirate"); // by order, then id

    CHECK(setModDisabled(folder, "pirate", true, error) && setModDisabled(folder, "pirate", true, error));
    std::string text;
    write(root / "data" / "coop" / "mods" / "disabled.txt", "# my notes\npirate\nother\n");
    CHECK(setModDisabled(folder, "pirate", true, error)); // already there: written once, comments kept
    CHECK(mkcontract::readFile(folder + "/disabled.txt", text) && text == "# my notes\npirate\nother\n");
    list = installedMods(folder);
    CHECK(list[1].id == "pirate" && list[1].disabled && !list[0].disabled);
    CHECK(setModDisabled(folder, "pirate", false, error));
    CHECK(mkcontract::readFile(folder + "/disabled.txt", text) && text == "# my notes\nother\n");

    // An update: a newer pack of the same id replaces the old one
    write(src / "pirate.pak.info", "id = pirate\nversion = 1.1\n");
    CHECK(installMod(str(src / "pirate.pak"), folder, m, error) && m.version == "1.1");
    CHECK(installedMods(folder).size() == 2);
    CHECK(setModDisabled(folder, "plain", true, error) && removeMod(folder, "plain", error));
    CHECK(installedMods(folder).size() == 1 && !fs::exists(root / "data" / "coop" / "mods" / "plain.pak.info"));
    CHECK(mkcontract::readFile(folder + "/disabled.txt", text) && text.find("plain") == std::string::npos);
    CHECK(!removeMod(folder, "plain", error));
    CHECK(installMod(str(src / "plain.pak"), folder, m, error)); // back, for the needs checks below
    // needs: the manifest line is kept, and the installed mods are checked against each other (off, too old); an id not found may be a game pack
    write(src / "ui.pak", std::string("MKPAK\0\0\0", 8) + "u");
    write(src / "ui.pak.info", "id = ui\nversion = 1.0\nneeds = pirate >= 1.5, dlc-pack, plain\n");
    CHECK(installMod(str(src / "ui.pak"), folder, m, error) && m.needs == "pirate >= 1.5, dlc-pack, plain" && m.scripts.empty());
    write(src / "hud.pak", std::string("MKPAK\0\0\0", 8) + "h");
    write(src / "hud.pak.info", "id = hud\nscripts = a.wasm, b.wasm\n");
    CHECK(installMod(str(src / "hud.pak"), folder, m, error) && m.scripts == "a.wasm, b.wasm");
    CHECK(removeMod(folder, "hud", error));
    CHECK(setModDisabled(folder, "plain", true, error));
    list = installedMods(folder);
    const auto problems = modNeedProblems(list);
    CHECK(problems.size() == 2 && problems[0].mod == "ui" && problems[0].need == "pirate" && problems[0].minVersion == "1.5" && problems[0].installed == "1.1" && !problems[0].off);
    CHECK(problems[1].mod == "ui" && problems[1].need == "plain" && problems[1].off);
    CHECK(setModDisabled(folder, "ui", true, error) && modNeedProblems(installedMods(folder)).empty()); // a mod that is off has none

    // The engine's cook tool: found in a build folder, blank when none is built
    Engine engine;
    engine.directory = str(root / "eng");
    CHECK(modCookTool(engine).empty());
    write(root / "eng" / "build" / kBuildOs / "Editor" / "bin" / (std::string("mealkit_modcook") + kExeSuffix), "x");
    CHECK(modCookTool(engine).find("Editor") != std::string::npos);
}

// Every tr()/trf()/trn() text of the app has its Korean line (mkkit/StringsTest.h)
void testTranslations() {
    setLanguage("ko");
    CHECK(mkkit::checkStrings(MKMANAGER_SOURCE_DIR "/src", &hasTranslation) == 0);
}

} // namespace

// A project from another PC (its engine line points nowhere here) gets an installed engine of the same MINOR (engine ROADMAP R2)
void testEngineMatching(const fs::path& root) {
    const fs::path user = root / "user2", e92 = root / "engines" / "0.9.2", e95 = root / "engines" / "0.9.5";
    for (const auto& [dir, v] : {std::pair{e92, "0.9.2"}, std::pair{e95, "0.9.5"}}) {
        write(dir / "VERSION", std::string(v) + "\n");
        write(dir / "tools" / "new_project.ps1", "#\n");
    }
    auto project = [&](const char* name, const char* version) {
        const fs::path dir = root / "shared" / name;
        write(dir / "mealkit.project", std::string("@format project 1\r\nname ") + name + "\r\nengine D:\\Other\\PC\\MealKit\r\nengineVersion " +
                                           version + "\r\n");
        return dir;
    };
    const fs::path exact = project("Exact", "0.9.2"), newer = project("Newer", "0.9.1"), none = project("None", "0.8.3");
    write(user / "recent_projects.txt", str(exact) + "\n" + str(newer) + "\n" + str(none) + "\n");
    write(user / "engines.txt", str(e92) + "\n" + str(e95) + "\n");
    setUserDirectory(user);
    Catalog catalog;
    catalog.load();
    CHECK(catalog.engines().size() == 2 && catalog.projects().size() == 3);
    if (catalog.projects().size() != 3) return;
    bool byVersion = false;
    const Engine* a = catalog.engineFor(catalog.projects()[0], &byVersion);
    CHECK(a && a->version == "0.9.2" && byVersion); // exact version wins over the newer patch
    const Engine* b = catalog.engineFor(catalog.projects()[1], &byVersion);
    CHECK(b && b->version == "0.9.5" && byVersion); // else the newest patch
    CHECK(!catalog.engineFor(catalog.projects()[2], &byVersion) && !byVersion);
    const std::vector<Release> releases = {{"0.9.6", "u", "s", 1}, {"0.8.4", "u", "s", 1}};
    const Release* r = Catalog::releaseFor(catalog.projects()[2], releases);
    CHECK(r && r->version == "0.8.4");
    const std::vector<Release> patches = {{"0.9.7", "u", "s", 1}, {"0.10.1", "u", "s", 1}, {"0.9.5", "u", "s", 1}};
    const Release* up = newerEngineRelease("0.9.2", patches);
    CHECK(up && up->version == "0.9.7"); // newest patch of the same MINOR, not the 0.10 one
    CHECK(!newerEngineRelease("0.9.7", patches) && !newerEngineRelease("0.8.1", patches) && !newerEngineRelease("", patches));

    const std::string here = std::string("\t\t\t") + kPlatform; // empty summary and icon, then the platform column
    const std::vector<ToolRelease> tools = parseToolReleases(
        "tool\tMkUI\t0.4.0\t900\thttps://x/t.zip\tab\t1\t0.9,0.10" + here + "\r\ntool\tOld\t0.1.0\t1\tu\ts\t1\t0.7" + here +
        "\ntool\tFuture\t2.0.0\t1\tu\ts\t9\t0.9" + here + "\n");
    CHECK(tools.size() == 3);
    if (tools.size() == 3) {
        CHECK(tools[0].name == "MkUI" && tools[0].version == "0.4.0" && tools[0].size == 900ull && tools[0].protocol == 1u);
        CHECK(tools[0].engines.size() == 2 && tools[0].engines[1] == "0.10");
        CHECK(catalog.toolMatches(tools[0]));  // engine 0.9.x is installed
        CHECK(!catalog.toolMatches(tools[1])); // only for 0.7
        CHECK(!catalog.toolMatches(tools[2])); // another live protocol
    }
    const std::vector<ToolRelease> described = parseToolReleases(std::string("tool\tMkAudio\t0.3.1\t9\tu\ts\t1\t0.9\tGame sound events\taudio\t") + kPlatform + "\n");
    CHECK(described.size() == 1 && described[0].summary == "Game sound events" && described[0].icon == "audio");

    CHECK(minorOf("0.9.12") == "0.9" && minorOf("x").empty() && versionLess("0.9.9", "0.9.10") && !versionLess("0.9.10", "0.9.9"));
    CHECK(setProjectEngine(str(none), str(e95)));
    Project p;
    readProject(str(none), p);
    CHECK(p.engine == str(e95) && p.engineVersion == "0.8.3" && p.name == "None");
    std::string text;
    mkcontract::readFile(str(none / "mealkit.project"), text);
    CHECK(text.find("\r\nengineVersion") != std::string::npos); // line endings kept

    // Icon: copied in as icon.png with an icon line, then back to the default (line and file gone)
    const fs::path png = root / "pick.png";
    mkcontract::writeFile(str(png), std::string("\x89PNG\r\n\x1A\n0000", 12));
    std::string iconError;
    CHECK(setProjectIcon(str(none), str(png), iconError));
    readProject(str(none), p);
    CHECK(p.icon == "icon.png" && fs::exists(none / "icon.png") && p.engine == str(e95));
    CHECK(setProjectIcon(str(none), "", iconError));
    readProject(str(none), p);
    CHECK(p.icon.empty() && !fs::exists(none / "icon.png"));
    mkcontract::writeFile(str(root / "fake.png"), "GIF89a");
    CHECK(!setProjectIcon(str(none), str(root / "fake.png"), iconError) && iconError == "not a PNG file");}

// Projects under %TEMP% are kept out of the way in the list
void testTempFolder(const fs::path& root) {
    fs::path temp = fs::temp_directory_path();
    if (!temp.has_filename()) temp = temp.parent_path(); // "...\Temp\" → "...\Temp", so parent_path() below is its parent
    CHECK(isTempFolder(str(temp / "x" / "Probe")));      // need not exist
    CHECK(isTempFolder(str(root)));                       // the tests' own folder is under %TEMP%
    CHECK(!isTempFolder(str(temp.parent_path() / "TempNot" / "game")));
    CHECK(!isTempFolder("D:\\Games\\FuseTag"));
    CHECK(!isTempFolder(""));
}

// install.ps1 list / engine output (engine ROADMAP R2)
void testReleases() {
    const std::string P = std::string("\t") + kPlatform;
    const std::vector<Release> list = parseReleaseList(
        "[MealKit] noise\r\nengine\t0.9.4\t39366595\thttps://x/mealkit-engine-0.9.4-windows-x64.zip\tabc" + P + "\r\n"
        "engine\t0.8.2\t100\tfile:///C:/e.zip\tdef" + P + "\nengine\t\t1\turl\tsha\ntool\tMkAudio\t1\tu\ts\n");
    CHECK(list.size() == 2);
    CHECK(list[0].version == "0.9.4" && list[0].size == 39366595ull && list[0].sha256 == "abc");
    CHECK(list[0].url == "https://x/mealkit-engine-0.9.4-windows-x64.zip");
    CHECK(list[1].version == "0.8.2" && list[1].url == "file:///C:/e.zip");
    CHECK(installedFolder("[MealKit] Downloading\r\ninstalled\tC:\\Users\\a\\engines\\0.9.4\r\n") == "C:\\Users\\a\\engines\\0.9.4");
    CHECK(installedFolder("[MealKit] failed\n").empty());
    const Release mgr = parseManagerRelease("manager\t0.2.0\t1484438\thttps://x/m.zip\tff" + P + "\r\nengine\t0.9.4\t1\tu\ts\n");
    CHECK(mgr.version == "0.2.0" && mgr.size == 1484438ull && mgr.url == "https://x/m.zip" && mgr.sha256 == "ff");
    CHECK(parseManagerRelease("engine\t0.9.4\t1\tu\ts\n").version.empty());
    CHECK(parseReleaseList("manager\t0.2.0\t1\tu\ts\n").empty());

    // The platform column: a line without one is windows-x64, and only this OS's entries are kept
    const std::string other = std::string(kPlatform) == "linux-x64" ? "windows-x64" : "linux-x64";
    const std::vector<Release> mixed = parseReleaseList("engine\t0.9.4\t1\tu1\ts\twindows-x64\nengine\t0.9.4\t2\tu2\ts\tlinux-x64\nengine\t0.8.2\t3\tu3\ts\n");
    const bool onLinux = std::string(kPlatform) == "linux-x64";
    CHECK(mixed.size() == (onLinux ? 1u : 2u));
    CHECK(!mixed.empty() && mixed[0].platform == kPlatform && mixed[0].url == (onLinux ? "u2" : "u1"));
    CHECK(onLinux || (mixed.size() == 2 && mixed[1].version == "0.8.2")); // no column = windows-x64
    CHECK(parseReleaseList("engine\t0.9.4\t1\tu\ts\t" + other + "\n").empty());
    CHECK(parseToolReleases("tool\tMkUI\t0.4.0\t9\tu\ts\t1\t0.9\t\t\t" + other + "\n").empty());
    CHECK(parseManagerRelease("manager\t0.2.0\t1\tu\ts\t" + other + "\n").version.empty());

    const Toolchain have = parseToolchain("compiler\tok\tC:\\VS\r\ndxc\tok\tC:\\dxc.exe\r\n");
    CHECK(have.checked && have.compiler && have.visualStudio == "C:\\VS" && have.dxc && have.dxcPath == "C:\\dxc.exe");
    const Toolchain none = parseToolchain("compiler\tmissing\t\ndxc\tmissing\t\n");
    CHECK(none.checked && !none.compiler && none.visualStudio.empty() && !none.dxc);
    CHECK(!parseToolchain("[MealKit] error\n").checked);
    CHECK(parseToolchain("compiler\tok\tx\ngit\tmissing\t\n").git == false);
    CHECK(parseToolchain("compiler\tok\tx\ngit\tok\t/usr/bin/git\n").git);
    CHECK(parseToolchain("compiler\tok\tx\ngithub\tok\tKingProtea99\n").githubAccount == "KingProtea99");
    CHECK(parseToolchain("compiler\tok\tx\ngithub\tnone\t\n").githubAccount.empty());
    CHECK(parseToolchain("compiler\tok\tx\n").git); // an older script has no git line: don't nag
    CHECK(needsLogin("fatal: Authentication failed for 'https://github.com/a/b.git/'"));
    CHECK(needsLogin("fatal: could not read Username for 'https://github.com': terminal prompts disabled"));
    CHECK(!needsLogin("fatal: unable to access 'https://github.com/a/b.git/': Could not resolve host: github.com"));
    {
        SyncResult r;
        r.state = SyncState::LoginNeeded;
        CHECK(parseSyncResult(formatSyncResult(r)).state == SyncState::LoginNeeded);
        CHECK(syncExitCode(SyncState::LoginNeeded) == 6);
    }
}

void testTemplates(const fs::path& root) {
    const fs::path engine = root / "tpl_engine";
    fs::create_directories(engine / "templates/empty/source/app");
    fs::create_directories(engine / "templates/empty2d/source");
    fs::create_directories(engine / "templates/previews");
    std::ofstream(engine / "templates/empty/source/app/GameSession.cpp") << "x";
    std::ofstream(engine / "templates/previews/arena.png") << "x";
    std::ofstream(engine / "templates/previews/coop.png") << "x";
    // Before samples.lock: arena and empty (no coop, no sample repos), and empty2d where its folder is
    EngineTemplates old = engineTemplates(engine.string());
    CHECK(!old.sampleRepos && old.cards.size() == 3 && old.cards[0].id == "arena" && old.cards[1].id == "empty" && old.cards[2].id == "empty2d");
    CHECK(old.cards[0].tag.empty() && !old.cards[0].preview.empty() && old.cards[1].preview.empty());
    CHECK(!old.modules);
    fs::create_directories(engine / "tools");
    std::ofstream(engine / "tools/new_project.ps1") << "param([string[]]$Modules = @())";
    CHECK(engineTemplates(engine.string()).modules);
    std::ofstream(engine / "samples.lock") << "# c\r\n@format sample-lock 1\r\nsample sandbox https://x/sample-sandbox v0.1.0 abc\r\nsample coop https://x/sample-coop v0.2.0 def\r\n";
    const EngineTemplates now = engineTemplates(engine.string());
    CHECK(now.sampleRepos && now.cards.size() == 4 && now.cards[3].id == "coop" && now.cards[3].sample == "coop");
    CHECK(now.cards[0].sample == "sandbox" && now.cards[0].tag == "v0.1.0" && now.cards[0].commit == "abc" && now.cards[3].tag == "v0.2.0");
    CHECK(now.cards[3].preview.find("coop.png") != std::string::npos && now.cards[1].tag.empty());
}

static void testRepoFolderName() {
    CHECK(repoFolderName("https://github.com/MealKit-Engine/FuseTag.git") == "FuseTag");
    CHECK(repoFolderName("https://github.com/MealKit-Engine/FuseTag/") == "FuseTag");
    CHECK(repoFolderName("git@github.com:MealKit-Engine/Fuse Tag.git") == "Fuse_Tag");
    CHECK(repoFolderName("C:\\Games\\Party") == "Party" && repoFolderName("..").empty() && repoFolderName("").empty());
}

// ---- Sync: real git repositories in the temp folder (skipped when git isn't installed) ----
int runGit(const std::vector<std::string>& args, std::string& output) {
    std::string command;
    for (const std::string& a : args) command += (command.empty() ? "" : " ") + std::string("\"") + a + "\"";
#ifdef _WIN32
    command = "\"" + command + " 2>&1\"";
    FILE* pipe = _popen(command.c_str(), "r");
#else
    command += " 2>&1";
    FILE* pipe = popen(command.c_str(), "r");
#endif
    if (!pipe) return -1;
    output.clear();
    char buffer[512];
    while (size_t n = std::fread(buffer, 1, sizeof(buffer), pipe)) output.append(buffer, n);
#ifdef _WIN32
    return _pclose(pipe);
#else
    const int status = pclose(pipe);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

std::string gitOut(const fs::path& dir, const std::vector<std::string>& args) {
    std::vector<std::string> command = {"git", "-C", str(dir)};
    command.insert(command.end(), args.begin(), args.end());
    std::string out;
    runGit(command, out);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

std::string readText(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::string text(std::istreambuf_iterator<char>(in), {});
    std::erase(text, '\r'); // Git for Windows checks text files out with CRLF (core.autocrlf)
    return text;
}

void testShare(const fs::path& root) {
    CHECK(githubRepoUrl("https://github.com/KingProtea99/FuseTag.git") == "https://github.com/KingProtea99/FuseTag");
    CHECK(githubRepoUrl("git@github.com:a/b.git\n") == "https://github.com/a/b");
    CHECK(githubRepoUrl("/tmp/some/origin.git").empty() && githubRepoUrl("https://gitlab.com/a/b").empty());
    CHECK(branchSlug("Fix the Swamp map!") == "fix-the-swamp-map" && branchSlug("  ").empty());
    ShareResult sample;
    sample.ok = true, sample.branch = "kim/x", sample.url = "https://github.com/a/b/pull/3", sample.opened = true;
    const ShareResult back = parseShare(formatShare(sample));
    CHECK(back.ok && back.branch == "kim/x" && back.opened && back.url == sample.url);
    sample.ok = false, sample.url.clear(), sample.detail = "denied";
    CHECK(!parseShare(formatShare(sample)).ok && parseShare(formatShare(sample)).detail == "denied");
    if (!gitAvailable(runGit)) return;
    const fs::path origin = root / "origin.git", a = root / "A";
    std::string out;
    runGit({"git", "init", "--bare", "--initial-branch=main", str(origin)}, out);
    runGit({"git", "clone", str(origin), str(a)}, out);
    gitOut(a, {"config", "user.name", "Kim Lee"});
    gitOut(a, {"config", "user.email", "k@example.com"});
    gitOut(a, {"checkout", "-b", "main"});
    write(a / "x.txt", "one\n");
    gitOut(a, {"add", "-A"});
    gitOut(a, {"commit", "-m", "seed"});
    gitOut(a, {"push", "-u", "origin", "main"});
    const Runner noGh = [](const std::vector<std::string>& args, std::string& output) {
        if (args[0] == "gh") { // no GitHub here: the link fallback is what runs
            output = "gh: not available in tests";
            return 127;
        }
        return runGit(args, output);
    };
    Share share(str(a), noGh);
    write(a / "x.txt", "two\n");
    const ShareResult r = share.share("Swamp fix");
    CHECK(r.ok && r.branch.rfind("kim-lee/swamp-fix-", 0) == 0);
    CHECK(!r.opened && r.url.empty()); // a local remote isn't GitHub
    CHECK(gitOut(a, {"rev-parse", "--abbrev-ref", "HEAD"}).find(r.branch) != std::string::npos);
    CHECK(gitOut(origin, {"rev-parse", "--verify", "refs/heads/" + r.branch}).size() > 10);   // the branch is on the host
    CHECK(gitOut(origin, {"show", "main:x.txt"}) == "one"); // main there is untouched
    CHECK(gitOut(a, {"status", "--porcelain"}).empty());
    // A second share from the branch pushes to the same branch
    write(a / "x.txt", "three\n");
    const ShareResult again = share.share("");
    CHECK(again.ok && again.branch == r.branch);
    CHECK(gitOut(origin, {"show", r.branch + ":x.txt"}) == "three");
    // Back to main: unsaved work is committed on the branch first
    write(a / "x.txt", "four\n");
    const ShareResult home = share.backToMain();
    CHECK(home.ok && home.branch == "main");
    CHECK(readText(a / "x.txt") == "one\n");
    CHECK(gitOut(a, {"show", r.branch + ":x.txt"}) == "four");
    CHECK(share.backToMain().ok); // already there
}

void testHistory(const fs::path& root) {
    if (!gitAvailable(runGit)) return;
    const fs::path repo = root / "history";
    fs::create_directories(repo);
    gitOut(repo, {"init", "--initial-branch=main"});
    gitOut(repo, {"config", "user.name", "Tester"});
    gitOut(repo, {"config", "user.email", "t@example.com"});
    write(repo / "a.txt", "one\n");
    write(repo / "dir/b.txt", "bee\n");
    gitOut(repo, {"add", "-A"});
    gitOut(repo, {"commit", "-m", "first\tstep"});
    write(repo / "a.txt", "two\n");
    write(repo / "c.txt", "new file\n");
    fs::remove(repo / "dir/b.txt");
    gitOut(repo, {"add", "-A"});
    gitOut(repo, {"commit", "-m", "second"});
    History history(str(repo), runGit);
    std::vector<HistoryEntry> entries;
    std::string error;
    CHECK(history.list(10, "", entries, error));
    CHECK(entries.size() == 2 && entries[0].subject == "second" && entries[1].subject == "first\tstep");
    CHECK(entries[1].author == "Tester" && entries[1].date.size() == 16);
    CHECK(parseHistoryLines(formatHistory(entries)).size() == 2 && parseHistoryLines(formatHistory(entries))[1].subject == "first\tstep");
    CHECK(history.list(10, "c.txt", entries, error) && entries.size() == 1);
    history.list(10, "", entries, error);
    std::vector<HistoryChange> files;
    CHECK(history.changes(entries[0].hash, files, error));
    CHECK(files.size() == 3);
    const std::vector<HistoryChange> again = parseChangeLines(formatChanges(files));
    CHECK(again.size() == 3 && again[0].path == files[0].path);
    CHECK(!history.changes("zzzz;rm", files, error)); // not a hash: never reaches git
    // An unsaved change is kept, then the whole project goes back to the first step
    write(repo / "a.txt", "unsaved\n");
    CHECK(history.restore(entries[1].hash, "", error));
    CHECK(readText(repo / "a.txt") == "one\n");
    CHECK(readText(repo / "dir/b.txt") == "bee\n");
    CHECK(!fs::exists(repo / "c.txt")); // made after that step
    CHECK(gitOut(repo, {"status", "--porcelain"}).empty());
    history.list(10, "", entries, error);
    CHECK(entries.size() == 4 && entries[1].subject == "Before going back to " + entries[3].hash);
    // Going back again to the "unsaved" entry brings the unsaved text back: nothing was lost
    CHECK(history.restore(entries[1].hash, "", error));
    CHECK(readText(repo / "a.txt") == "unsaved\n");
    // One file only
    history.list(10, "", entries, error);
    CHECK(history.restore(entries[entries.size() - 1].hash, "a.txt", error));
    CHECK(readText(repo / "a.txt") == "one\n" && fs::exists(repo / "c.txt") == true);
    CHECK(!history.restore(entries[entries.size() - 1].hash, "a.txt", error) && !error.empty()); // already like that
}

void testSync(const fs::path& root) {
    if (!gitAvailable(runGit)) {
        std::printf("  (git isn't installed: Sync tests skipped)\n");
        return;
    }
    const fs::path origin = root / "origin.git", a = root / "A", b = root / "B";
    std::string out;
    runGit({"git", "init", "--bare", "--initial-branch=main", str(origin)}, out);
    runGit({"git", "clone", str(origin), str(a)}, out);
    for (const fs::path& dir : {a}) {
        gitOut(dir, {"config", "user.name", "Tester"});
        gitOut(dir, {"config", "user.email", "t@example.com"});
        gitOut(dir, {"checkout", "-b", "main"});
    }
    write(a / "mealkit.project", "@format project 1\nname G\nengineVersion 0.9.48\n");
    write(a / "data/a.txt", "one\n");
    write(a / "code.txt", "good\n");
    gitOut(a, {"add", "-A"});
    gitOut(a, {"commit", "-m", "seed"});
    gitOut(a, {"push", "-u", "origin", "main"});
    runGit({"git", "clone", str(origin), str(b)}, out);
    gitOut(b, {"config", "user.name", "Tester B"});
    gitOut(b, {"config", "user.email", "b@example.com"});

    int builds = 0;
    std::vector<std::string> engines;
    // The "game code" is code.txt: a build fails while it says bad
    auto hooksFor = [&](const fs::path& dir) {
        SyncHooks hooks;
        hooks.ensureEngine = [&](const std::string& version, std::string&) {
            engines.push_back(version);
            return true;
        };
        hooks.build = [&builds, dir](std::string& log) {
            ++builds;
            if (readText(dir / "code.txt").find("bad") != std::string::npos) {
                log = "error: code.txt is bad\n";
                return false;
            }
            return true;
        };
        return hooks;
    };
    auto sync = [&](const fs::path& dir) { return Sync(str(dir), runGit, hooksFor(dir)); };

    // 1. A changes data and syncs: committed, built, pushed
    write(a / "data/a.txt", "A1\n");
    SyncResult r = sync(a).start();
    CHECK(r.state == SyncState::Done && r.sent == 1 && r.received == 0);
    CHECK(builds == 1 && engines.size() == 1 && engines[0] == "0.9.48");
    CHECK(gitOut(origin, {"rev-parse", "main"}) == gitOut(a, {"rev-parse", "HEAD"}));

    // 2. B has nothing of its own and receives it
    r = sync(b).start();
    CHECK(r.state == SyncState::Done && r.received == 1 && r.sent == 0);
    CHECK(readText(b / "data/a.txt") == "A1\n");

    // 3. Both change a.txt: A goes first, B gets the file list and keeps its own
    write(a / "data/a.txt", "from A\n");
    CHECK(sync(a).start().state == SyncState::Done);
    write(b / "data/a.txt", "from B\n");
    write(b / "data/only_b.txt", "b\n");
    Sync syncB = sync(b);
    r = syncB.start();
    CHECK(r.state == SyncState::Conflicts && r.conflicts.size() == 1 && r.conflicts[0] == "data/a.txt");
    r = syncB.resolve({});
    CHECK(r.state == SyncState::Conflicts); // no choice yet: the merge stays open
    // The window was closed on the conflicts and the sync is started again: the same conflicts, not their markers committed as my work
    r = sync(b).start();
    CHECK(r.state == SyncState::Conflicts && r.conflicts.size() == 1 && r.conflicts[0] == "data/a.txt");
    CHECK(readText(b / "data/a.txt").find("<<<<<<<") != std::string::npos);
    r = syncB.resolve({{"data/a.txt", true}});
    CHECK(r.state == SyncState::Done && r.sent >= 1);
    CHECK(readText(b / "data/a.txt") == "from B\n" && readText(b / "data/only_b.txt") == "b\n");
    CHECK(gitOut(origin, {"rev-parse", "main"}) == gitOut(b, {"rev-parse", "HEAD"}));

    // 4. The same again, taking the received file
    CHECK(sync(a).start().state == SyncState::Done);
    write(a / "data/a.txt", "A again\n");
    CHECK(sync(a).start().state == SyncState::Done);
    write(b / "data/a.txt", "B again\n");
    Sync syncB2 = sync(b);
    CHECK(syncB2.start().state == SyncState::Conflicts);
    r = sync(b).resolve({{"data/a.txt", false}}); // a new object: what another process does
    CHECK(r.state == SyncState::Done && readText(b / "data/a.txt") == "A again\n");

    // 5. Received code that doesn't build: back to my last commit, my data stays, nothing is pushed
    CHECK(sync(a).start().state == SyncState::Done);
    write(a / "code.txt", "bad\n");
    CHECK(sync(a).start().state == SyncState::BuildFailed); // A's own new code doesn't build either: nothing pushed
    const std::string remoteBefore = gitOut(origin, {"rev-parse", "main"});
    gitOut(a, {"reset", "--hard", "origin/main"});
    write(a / "code.txt", "good2\n");
    CHECK(sync(a).start().state == SyncState::Done);
    write(a / "code.txt", "bad\n");
    gitOut(a, {"add", "-A"});
    gitOut(a, {"commit", "-m", "code that breaks"});
    gitOut(a, {"push", "origin", "main"}); // pushed by a programmer who didn't build
    write(b / "data/mine.txt", "mine\n");
    const int buildsBefore = builds;
    r = sync(b).start();
    CHECK(r.state == SyncState::BuildFailed && r.received >= 1);
    CHECK(r.log.find("code.txt is bad") != std::string::npos);
    CHECK(readText(b / "data/mine.txt") == "mine\n");          // my change survived the way back
    CHECK(readText(b / "code.txt").find("bad") == std::string::npos);
    CHECK(builds == buildsBefore + 2);                         // the failed build and the one that restores the binaries
    CHECK(gitOut(origin, {"rev-parse", "main"}) != gitOut(b, {"rev-parse", "HEAD"})); // not pushed
    (void)remoteBefore;

    // 6. No connection: my changes are committed here and the sync says so
    gitOut(b, {"remote", "set-url", "origin", str(root / "missing.git")});
    write(b / "data/offline.txt", "o\n");
    r = sync(b).start();
    CHECK(r.state == SyncState::Offline);
    CHECK(gitOut(b, {"status", "--porcelain"}).empty() && gitOut(b, {"log", "-1", "--format=%s"}).find("Sync") == 0);
}

void testLfs() {
    const std::vector<LfsLock> parsed = parseLfsLocks("O art/a.blend\talice\tID:1\n  assets/b.glb\tbob\tID:2\nwarning: something\n");
    CHECK(parsed.size() == 2);
    CHECK(parsed[0].mine && parsed[0].path == "art/a.blend" && parsed[0].owner == "alice");
    CHECK(!parsed[1].mine && parsed[1].path == "assets/b.glb" && parsed[1].owner == "bob");
    CHECK(parsed[0].path == parseLockLines(formatLocks(parsed))[0].path && parseLockLines(formatLocks(parsed))[1].owner == "bob");
    CHECK(lfsQuota("batch response: This repository is over its data quota. Account responsible for LFS bandwidth should purchase more data packs"));
    CHECK(!lfsQuota("fatal: unable to access: Could not resolve host"));
    CHECK(needsLogin("batch response: Authorization error: https://github.com/a/b.git/info/lfs/objects/batch"));
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "mkmanager_lfs_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    CHECK(!repoUsesLfs(dir.string()));
    std::ofstream(dir / ".gitattributes") << "# *.png filter=lfs diff=lfs merge=lfs -text\n*.txt text\n";
    CHECK(!repoUsesLfs(dir.string())); // a commented-out rule is not a rule
    std::ofstream(dir / ".gitattributes", std::ios::app) << "*.blend filter=lfs diff=lfs merge=lfs -text\n";
    CHECK(repoUsesLfs(dir.string()));
    std::filesystem::remove_all(dir);
}

void testDesktopEntries(const fs::path& root) {
#if defined(__linux__)
    const fs::path userDir = root / "user";
    const fs::path mgrDir = root / "manager";
    const fs::path mgrExe = mgrDir / "MkManager";
    const fs::path engDir = root / "engine";
    const fs::path editorExe = engDir / "build/linux/Editor/bin/MkEditor";
    const fs::path toolDir = userDir / "tools/MkAudio";
    const fs::path appsDir = root / "applications";
    write(mgrExe, "");
    write(mgrDir / "MkManager.png", "png");
    write(engDir / "VERSION", "0.9.0\n");
    write(engDir / "tools/new_project.ps1", "");
    write(engDir / "engine/res/MkEditor.png", "png");
    write(editorExe, "");
    write(toolDir / "mealkit-tool.txt", "@format tool 1\nname MkAudio\nversion 0.1.0\nexe MkAudio\nprotocol 1\nsummary Audio tool\n");
    write(toolDir / "MkAudio", "");
    write(toolDir / "MkAudio.png", "png");
    const fs::path oldToolDir = userDir / "tools/MkUI";
    write(oldToolDir / "mealkit-tool.txt", "@format tool 1\nname MkUI\nversion 0.1.0\nexe MkUI\nprotocol 1\n");
    write(oldToolDir / "MkUI", ""); // older tool release without MkUI.png beside the exe

    setenv("MEALKIT_USER_DIR", str(userDir).c_str(), 1);
    Catalog c;
    c.load(str(engDir));
    // Entries under the names before MkManager and MkEditor are taken over; an editor.sh launcher keeps its actions
    write(appsDir / "mealkit-manager.desktop", "[Desktop Entry]\nName=MealKit Manager\n");
    write(appsDir / "mealkit-editor.desktop", "[Desktop Entry]\nName=MealKit Editor\nExec=\"" + str(engDir / "editor.sh") + "\"\nPath=" + str(engDir) +
                                                  "\nStartupWMClass=MealKitEditor\nActions=sample;\n");
    CHECK(syncLinuxDesktopEntries(c, str(mgrExe), str(appsDir)));
    CHECK(!fs::exists(appsDir / "mealkit-manager.desktop") && !fs::exists(appsDir / "mealkit-editor.desktop"));
    const std::string taken = readText(appsDir / "mealkit-mkeditor.desktop");
    CHECK(taken.find("Name=MkEditor\n") != std::string::npos && taken.find("StartupWMClass=MkEditor\n") != std::string::npos && taken.find("Actions=sample;") != std::string::npos);
    fs::remove_all(appsDir);
    CHECK(syncLinuxDesktopEntries(c, str(mgrExe), str(appsDir)));
    CHECK(!syncLinuxDesktopEntries(c, str(mgrExe), str(appsDir))); // second call is a no-op when unchanged

    const std::string mgrDesktop = readText(appsDir / "mealkit-mkmanager.desktop");
    CHECK(mgrDesktop.find("StartupWMClass=MkManager") != std::string::npos);
    CHECK(mgrDesktop.find("Icon=" + str(mgrDir / "MkManager.png")) != std::string::npos);

    const std::string edDesktop = readText(appsDir / "mealkit-mkeditor.desktop");
    CHECK(edDesktop.find("StartupWMClass=MkEditor") != std::string::npos);
    CHECK(edDesktop.find("Icon=" + str(engDir / "engine/res/MkEditor.png")) != std::string::npos);

    const std::string toolDesktop = readText(appsDir / "mealkit-mkaudio.desktop");
    CHECK(toolDesktop.find("StartupWMClass=MkAudio") != std::string::npos);
    CHECK(toolDesktop.find("NoDisplay=true") == std::string::npos);
    CHECK(toolDesktop.find("Icon=" + str(toolDir / "MkAudio.png")) != std::string::npos);

    const std::string fallbackDesktop = readText(appsDir / "mealkit-mkui.desktop");
    CHECK(fallbackDesktop.find("StartupWMClass=MkUI") != std::string::npos);
    CHECK(fallbackDesktop.find("Icon=" + str(userDir / "icons/MkUI.png")) != std::string::npos);
    CHECK(fs::exists(userDir / "icons/MkUI.png"));

    // Preserves an existing valid editor.sh entry
    const std::string customEditor = "[Desktop Entry]\nExec=\"" + str(engDir / "editor.sh") + "\"\nPath=" + str(engDir) + "\n";
    write(appsDir / "mealkit-mkeditor.desktop", customEditor);
    CHECK(!syncLinuxDesktopEntries(c, str(mgrExe), str(appsDir)));
    CHECK(readText(appsDir / "mealkit-mkeditor.desktop") == customEditor);
#else
    (void)root;
#endif
}

// A failed script has to be seen as failed
void testRunProcess() {
#ifdef _WIN32
    const std::vector<std::string> shell = {"cmd.exe", "/c"};
#else
    const std::vector<std::string> shell = {"sh", "-c"};
#endif
    const auto run = [&](const char* command, std::string& output) { return runProcess({shell[0], shell[1], command}, output); };
    std::string output;
    CHECK(run("echo hello", output) == 0 && output.find("hello") != std::string::npos);
    CHECK(run("exit 3", output) == 3);
    CHECK(runProcess({"no-such-program-here"}, output) != 0 && output.find("Cannot start") != std::string::npos);
}

int main() {
    const fs::path root = fs::temp_directory_path() / "mkmanager_tests";
    std::error_code ec;
    fs::remove_all(root, ec);
    testCatalog(root);
    testKeys(root);
    testLanguages(root);
    testMods(root / "mods");
    testTranslations();
    testReleases();
    testTempFolder(root);
    testEngineMatching(root);
    testTemplates(root);
    testRepoFolderName();
    testSync(root / "sync");
    testHistory(root / "history");
    testShare(root / "share");
    testLfs();
    testDesktopEntries(root / "desktop");
    testRunProcess();
    fs::remove_all(root, ec);
    std::printf(g_failures ? "FAILED (%d)\n" : "PASS\n", g_failures);
    return g_failures ? 1 : 0;
}
