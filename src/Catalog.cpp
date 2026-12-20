#include "Catalog.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

namespace mkmanager {
namespace {

using mkcontract::joinPath;
using mkcontract::pathExists;

// Folders that may hold the project's engine: the engine line, or (absent) the project folder and its parents,
// since a sample inside the engine repo (samples/sandbox) has no engine line either
std::vector<std::string> engineCandidates(const Project& project) {
    if (!project.engine.empty()) return {project.engine};
    std::vector<std::string> dirs;
    for (std::filesystem::path dir = mkcontract::pathOf(project.directory); !dir.empty(); dir = dir.parent_path()) {
        dirs.push_back(mkcontract::utf8Of(dir));
        if (dir == dir.parent_path()) break;
    }
    return dirs;
}

// A language code is a file name in the user folder: letters, digits, "_" and "-", starting with a letter; "en" is the source text
bool validLanguageCode(const std::string& code) {
    if (code.empty() || code == "en" || !std::isalpha(static_cast<unsigned char>(code[0]))) return false;
    return std::all_of(code.begin(), code.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-'; });
}

} // namespace

namespace {
std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        const size_t tab = line.find('\t', start);
        out.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
        if (tab == std::string::npos) break;
        start = tab + 1;
    }
    return out;
}
std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(line);
    }
    return out;
}
} // namespace

std::vector<Release> parseReleaseList(const std::string& output) {
    std::vector<Release> out;
    for (const std::string& line : lines(output)) {
        const std::vector<std::string> f = splitTabs(line);
        if (f.size() < 5 || f[0] != "engine" || f[1].empty() || f[3].empty()) continue;
        Release r;
        r.version = f[1];
        r.size = std::strtoull(f[2].c_str(), nullptr, 10);
        r.url = f[3];
        r.sha256 = f[4];
        if (f.size() > 5 && !f[5].empty()) r.platform = f[5];
        if (r.platform != kPlatform) continue;
        out.push_back(std::move(r));
    }
    return out;
}

std::vector<ToolRelease> parseToolReleases(const std::string& output) {
    std::vector<ToolRelease> out;
    for (const std::string& line : lines(output)) {
        const std::vector<std::string> f = splitTabs(line);
        if (f.size() < 8 || f[0] != "tool" || f[1].empty() || f[2].empty() || f[4].empty()) continue;
        ToolRelease t;
        t.name = f[1];
        t.version = f[2];
        t.size = std::strtoull(f[3].c_str(), nullptr, 10);
        t.url = f[4];
        t.sha256 = f[5];
        t.protocol = static_cast<uint32_t>(std::strtoul(f[6].c_str(), nullptr, 10));
        size_t start = 0;
        while (start <= f[7].size()) {
            const size_t comma = f[7].find(',', start);
            const std::string minor = f[7].substr(start, comma == std::string::npos ? std::string::npos : comma - start);
            if (!minor.empty()) t.engines.push_back(minor);
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        if (f.size() > 8) t.summary = f[8];
        if (f.size() > 9) t.icon = f[9];
        if (f.size() > 10 && !f[10].empty()) t.platform = f[10];
        if (t.platform != kPlatform) continue;
        out.push_back(std::move(t));
    }
    return out;
}

std::vector<LanguageRelease> parseLanguageReleases(const std::string& output) {
    std::vector<LanguageRelease> out;
    for (const std::string& line : lines(output)) {
        const std::vector<std::string> f = splitTabs(line);
        if (f.size() < 7 || f[0] != "language" || f[1].empty() || f[3].empty() || f[5].empty() || f[6].empty()) continue;
        if (!validLanguageCode(f[1])) continue;
        out.push_back({f[1], f[2].empty() ? f[1] : f[2], f[3], f[5], f[6], std::strtoull(f[4].c_str(), nullptr, 10)});
    }
    return out;
}

std::string languagesRoot() { return joinPath(userDirectory(), "languages"); }

std::vector<InstalledLanguage> installedLanguages(const std::string& root) {
    std::vector<InstalledLanguage> out;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(mkcontract::pathOf(root), ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".txt") continue;
        InstalledLanguage l;
        l.code = mkcontract::utf8Of(entry.path().stem());
        if (!validLanguageCode(l.code)) continue;
        l.name = l.code;
        std::string text;
        if (mkcontract::readFile(mkcontract::utf8Of(entry.path()), text)) {
            for (const std::string& line : lines(text)) {
                const auto header = [&](const char* key, std::string& into) {
                    const std::string prefix = std::string("#") + key;
                    if (line.compare(0, prefix.size(), prefix) != 0) return;
                    size_t at = prefix.size();
                    while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) ++at;
                    if (at >= line.size() || line[at] != '=') return;
                    ++at;
                    while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) ++at;
                    if (into.empty() || into == l.code) into = line.substr(at);
                };
                header("name", l.name);
                header("version", l.version);
            }
        }
        out.push_back(std::move(l));
    }
    std::sort(out.begin(), out.end(), [](const InstalledLanguage& a, const InstalledLanguage& b) { return a.code < b.code; });
    return out;
}

std::string toolsRoot() { return joinPath(userDirectory(), "tools"); }

bool isTempFolder(const std::string& directory) {
    if (directory.empty()) return false;
    std::error_code ec;
    const std::filesystem::path temp = std::filesystem::temp_directory_path(ec);
    if (ec || temp.empty()) return false;
    // normalizeDirectory resolves the existing part, so %TEMP% in 8.3 form (C:\Users\ABCDEF~1\...) compares with long names
    const std::string dir = normalizeDirectory(directory);
    const std::string root = normalizeDirectory(mkcontract::utf8Of(temp));
    if (root.empty() || dir.size() < root.size()) return false;
    return sameDirectory(dir.substr(0, root.size()), root) && (dir.size() == root.size() || dir[root.size()] == '\\' || dir[root.size()] == '/');
}

Release parseManagerRelease(const std::string& output) {
    for (const std::string& line : lines(output)) {
        const std::vector<std::string> f = splitTabs(line);
        if (f.size() < 5 || f[0] != "manager" || f[1].empty() || f[3].empty()) continue;
        const std::string platform = f.size() > 5 && !f[5].empty() ? f[5] : std::string(kDefaultPlatform);
        if (platform != kPlatform) continue;
        return Release{f[1], f[3], f[4], std::strtoull(f[2].c_str(), nullptr, 10), platform};
    }
    return {};
}

std::string installedFolder(const std::string& output) {
    std::string folder;
    for (const std::string& line : lines(output))
        if (line.rfind("installed\t", 0) == 0) folder = line.substr(10);
    return folder;
}

namespace {
std::vector<int> versionParts(const std::string& version) {
    std::vector<int> parts;
    size_t start = 0;
    while (start <= version.size()) {
        const size_t dot = version.find('.', start);
        const std::string part = version.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        if (part.empty() || part.find_first_not_of("0123456789") != std::string::npos) return {};
        parts.push_back(std::atoi(part.c_str()));
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    return parts;
}
} // namespace

std::string minorOf(const std::string& version) {
    const std::vector<int> p = versionParts(version);
    if (p.size() < 2) return {};
    return std::to_string(p[0]) + "." + std::to_string(p[1]);
}

bool versionLess(const std::string& a, const std::string& b) { return versionParts(a) < versionParts(b); }

bool setProjectKey(const std::string& projectDirectory, const std::string& key, const std::string& value) {
    const std::string file = joinPath(projectDirectory, "mealkit.project");
    std::string text;
    if (!mkcontract::readFile(file, text)) return false;
    const bool crlf = text.find("\r\n") != std::string::npos;
    const char* eol = crlf ? "\r\n" : "\n";
    std::string out;
    bool replaced = false;
    for (const std::string& line : lines(text)) {
        const size_t start = line.find_first_not_of(" \t\xEF\xBB\xBF");
        const bool isKey = start != std::string::npos && line.compare(start, key.size(), key) == 0 && line.size() > start + key.size() &&
                           (line[start + key.size()] == ' ' || line[start + key.size()] == '\t');
        if (isKey && !replaced) {
            if (!value.empty()) out += line.substr(0, start) + key + " " + value + eol;
            replaced = true;
        } else {
            out += line + eol;
        }
    }
    if (!replaced && !value.empty()) out += key + " " + value + eol;
    return mkcontract::writeFile(file, out);
}

bool setProjectIcon(const std::string& projectDirectory, const std::string& pngFile, std::string& error) {
    namespace fs = std::filesystem;
    auto native = [](const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); };
    const fs::path target = native(joinPath(projectDirectory, "icon.png"));
    std::error_code ec;
    if (pngFile.empty()) {
        fs::remove(target, ec);
        if (!setProjectKey(projectDirectory, "icon", "")) {
            error = "mealkit.project can't be written";
            return false;
        }
        return true;
    }
    std::string head;
    if (!mkcontract::readFile(pngFile, head) || head.compare(0, 8, "\x89PNG\r\n\x1A\n") != 0) {
        error = "not a PNG file";
        return false;
    }
    if (!fs::equivalent(native(pngFile), target, ec)) {
        fs::copy_file(native(pngFile), target, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            error = ec.message();
            return false;
        }
    }
    if (!setProjectKey(projectDirectory, "icon", "icon.png")) {
        error = "mealkit.project can't be written";
        return false;
    }
    return true;
}

EngineTemplates engineTemplates(const std::string& engineDirectory) {
    EngineTemplates out;
    struct Locked { std::string tag, commit; };
    std::map<std::string, Locked> locked;
    std::ifstream lock(mkcontract::pathOf(joinPath(engineDirectory, "samples.lock")));
    out.sampleRepos = lock.is_open();
    {
        std::ifstream script(mkcontract::pathOf(joinPath(engineDirectory, "tools/new_project.ps1")));
        const std::string text((std::istreambuf_iterator<char>(script)), std::istreambuf_iterator<char>());
        out.modules = text.find("$Modules") != std::string::npos;
    }
    for (std::string line; std::getline(lock, line);) {
        std::istringstream words(line);
        std::string kind, name, url, tag, commit;
        if ((words >> kind >> name >> url >> tag >> commit) && kind == "sample") locked[name] = {tag, commit};
    }
    const auto add = [&](const std::string& id, const std::string& sample) {
        TemplateCard card;
        card.id = id;
        card.sample = sample;
        const std::string preview = joinPath(engineDirectory, "templates/previews/" + id + ".png");
        if (pathExists(preview)) card.preview = preview;
        const auto it = locked.find(sample);
        if (it != locked.end()) { card.tag = it->second.tag; card.commit = it->second.commit; }
        out.cards.push_back(card);
    };
    add("arena", "sandbox");
    if (pathExists(joinPath(engineDirectory, "templates/empty/source/app/GameSession.cpp"))) add("empty", "");
    if (pathExists(joinPath(engineDirectory, "templates/empty2d/source"))) add("empty2d", "");
    if (locked.count("coop")) add("coop", "coop");
    return out;
}

Toolchain parseToolchain(const std::string& output) {
    Toolchain t;
    for (const std::string& line : lines(output)) {
        const std::vector<std::string> f = splitTabs(line);
        if (f.size() < 2) continue;
        const bool ok = f[1] == "ok";
        const std::string path = f.size() > 2 ? f[2] : std::string();
        if (f[0] == "compiler") {
            t.checked = true;
            t.compiler = ok;
            t.visualStudio = path;
        } else if (f[0] == "github") {
            t.githubAccount = ok ? path : std::string();
        } else if (f[0] == "lfs") {
            t.lfs = ok;
        } else if (f[0] == "git") {
            t.git = ok;
        } else if (f[0] == "dxc") {
            t.dxc = ok;
            t.dxcPath = path;
        }
    }
    return t;
}

std::string releaseIndex() {
    const char* env = std::getenv("MEALKIT_RELEASE_INDEX");
    if (env) return env; // set but blank: no index (offline, tests)
    return "https://raw.githubusercontent.com/MealKit-Engine/MealKit-Releases/main/index.json";
}

std::string repoFolderName(const std::string& address) {
    std::string name = address;
    while (!name.empty() && (name.back() == '/' || name.back() == '\\' || name.back() == ' ')) name.pop_back();
    const size_t slash = name.find_last_of("/\\:");
    if (slash != std::string::npos) name = name.substr(slash + 1);
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".git") == 0) name.resize(name.size() - 4);
    for (char& c : name)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.')) c = '_';
    return name == "." || name == ".." ? std::string() : name;
}

std::string enginesRoot() { return joinPath(userDirectory(), "engines"); }

long long projectModified(const std::string& directory) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root(std::u8string(directory.begin(), directory.end()));
    fs::file_time_type newest = fs::file_time_type::min();
    auto consider = [&](const fs::path& path) {
        const fs::file_time_type t = fs::last_write_time(path, ec);
        if (!ec && t > newest) newest = t;
    };
    auto skipped = [](const fs::path& path) {
        const std::string name = path.filename().string();
        return name.empty() || name[0] == '.' || name == "build" || name == "export" || name == "out";
    };
    consider(root / "mealkit.project");
    int budget = 4000; // a huge folder doesn't stall the list
    for (fs::directory_iterator it(root, ec), end; !ec && it != end && budget > 0; it.increment(ec), --budget) {
        if (skipped(it->path())) continue;
        consider(it->path());
        if (!it->is_directory(ec)) continue;
        for (fs::directory_iterator sub(it->path(), ec); !ec && sub != end && budget > 0; sub.increment(ec), --budget) consider(sub->path());
        ec.clear();
    }
    if (newest == fs::file_time_type::min()) return 0;
    const auto system = std::chrono::time_point_cast<std::chrono::seconds>(newest - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return static_cast<long long>(system.time_since_epoch().count());
}

bool readProject(const std::string& directory, Project& out) {
    out = Project{};
    out.directory = normalizeDirectory(directory);
    const std::string file = joinPath(out.directory, "mealkit.project");
    if (!pathExists(file)) return false;
    out.name = readKey(file, "name");
    out.engine = readKey(file, "engine");
    // A relative engine line is relative to the project folder (same as build.ps1, CMakeLists.txt and editor.bat), not to the Manager's working folder
    if (!out.engine.empty()) {
        const std::filesystem::path engine = mkcontract::pathOf(out.engine);
        const bool windowsDrive = out.engine.size() > 1 && out.engine[1] == ':';
        if (!engine.is_absolute() && !windowsDrive && out.engine.front() != '/' && out.engine.front() != '\\')
            out.engine = normalizeDirectory(mkcontract::utf8Of(mkcontract::pathOf(out.directory) / engine));
    }
    out.engineVersion = readKey(file, "engineVersion");
    out.created = readKey(file, "created");
    out.icon = readKey(file, "icon"); // blank: icon.png
    out.valid = !out.name.empty();
    if (out.valid) out.modified = projectModified(out.directory);
    return out.valid;
}

bool readEngine(const std::string& directory, Engine& out) {
    out = Engine{};
    out.directory = normalizeDirectory(directory);
    const std::vector<std::string> version = readList(joinPath(out.directory, "VERSION"));
    if (!version.empty()) out.version = version[0];
    // build/<os>/Editor since engine 0.9.13; an older engine (or one installed from an older package) has build/Editor
    for (const std::string tree : {std::string("build/") + kBuildOs + "/Editor", std::string("build/Editor")}) {
        const std::string editor = joinPath(out.directory, tree + "/bin/MealKitEditor" + kExeSuffix);
        if (pathExists(editor)) {
            out.editorExe = normalizeDirectory(editor);
            break;
        }
    }
    out.valid = !out.version.empty() && pathExists(joinPath(out.directory, "tools/new_project.ps1"));
    return out.valid;
}

void Catalog::load(const std::string& extraEngine) {
    const std::vector<std::string> favorites = mkcontract::favoriteProjects();

    m_projects.clear();
    for (const std::string& dir : mkcontract::recentProjects()) {
        Project p;
        readProject(dir, p);
        if (p.directory.empty()) p.directory = dir;
        p.favorite = mkcontract::containsDirectory(favorites, p.directory);
        p.temp = isTempFolder(p.directory);
        m_projects.push_back(std::move(p));
    }
    // Favorites first, and within them by recency (list order) as is
    std::stable_sort(m_projects.begin(), m_projects.end(),
                     [](const Project& a, const Project& b) { return a.favorite && !b.favorite; });

    // Engines: --engine, engines.txt, engines projects point to, the engine repo itself (projects without an engine line)
    std::vector<std::string> candidates;
    if (!extraEngine.empty()) candidates.push_back(extraEngine);
    for (const std::string& dir : mkcontract::addedEngines()) candidates.push_back(dir);
    for (const Project& p : m_projects) {
        if (!p.valid) continue;
        for (const std::string& dir : engineCandidates(p)) {
            Engine e;
            if (readEngine(dir, e)) { candidates.push_back(dir); break; }
        }
    }
    m_engines.clear();
    for (const std::string& dir : candidates) {
        const bool known = std::any_of(m_engines.begin(), m_engines.end(),
                                       [&](const Engine& e) { return sameDirectory(e.directory, dir); });
        Engine e;
        if (!known && readEngine(dir, e)) m_engines.push_back(std::move(e));
    }

    // Tools: the same search as the editor's [Tools] menu (unreadable manifests are left out)
    m_tools = mkcontract::findTools(mkcontract::toolSearchRoots());
    const std::string language = mkcontract::editorSetting("language");
    if (!language.empty()) m_language = language;
}

const Engine* Catalog::engineFor(const Project& project, bool* byVersion) const {
    if (byVersion) *byVersion = false;
    for (const std::string& dir : engineCandidates(project))
        for (const Engine& e : m_engines)
            if (sameDirectory(e.directory, dir)) return &e;
    // Only for a project with an engine line (not the engine repo's samples) whose folder isn't an engine on this PC
    if (project.engine.empty() || minorOf(project.engineVersion).empty()) return nullptr;
    Engine there;
    if (readEngine(project.engine, there)) return nullptr; // an engine is there, just not in the list yet
    const Engine* best = nullptr;
    for (const Engine& e : m_engines) {
        if (minorOf(e.version) != minorOf(project.engineVersion)) continue;
        if (e.version == project.engineVersion) { best = &e; break; }
        if (!best || versionLess(best->version, e.version)) best = &e;
    }
    if (best && byVersion) *byVersion = true;
    return best;
}

const Release* newerEngineRelease(const std::string& installedVersion, const std::vector<Release>& releases) {
    const std::string minor = minorOf(installedVersion);
    if (minor.empty()) return nullptr;
    const Release* best = nullptr;
    for (const Release& r : releases)
        if (minorOf(r.version) == minor && versionLess(installedVersion, r.version) && (!best || versionLess(best->version, r.version))) best = &r;
    return best;
}

const Release* Catalog::releaseFor(const Project& project, const std::vector<Release>& releases) {
    const std::string minor = minorOf(project.engineVersion);
    if (minor.empty()) return nullptr;
    // The index lists every patch, newest first: the exact version a game pins, else the newest of its MINOR
    for (const Release& r : releases)
        if (r.version == project.engineVersion) return &r;
    for (const Release& r : releases)
        if (minorOf(r.version) == minor) return &r;
    return nullptr;
}

bool Catalog::needsUpgrade(const Project& project) const {
    const Engine* engine = engineFor(project);
    // The engine repo itself (no engine line) and old projects without engineVersion aren't asked about (same as the editor)
    return engine && !project.engine.empty() && !project.engineVersion.empty() && project.engineVersion != engine->version;
}

bool Catalog::hasEngineVersion(const std::string& version) const {
    return std::any_of(m_engines.begin(), m_engines.end(), [&](const Engine& e) { return e.version == version; });
}

bool Catalog::toolMatches(const ToolRelease& tool) const {
    if (tool.protocol != kLiveProtocol) return false;
    for (const Engine& e : m_engines)
        if (std::find(tool.engines.begin(), tool.engines.end(), minorOf(e.version)) != tool.engines.end()) return true;
    return false;
}

const Tool* Catalog::installedTool(const std::string& name) const {
    for (const Tool& t : m_tools)
        if (t.name == name) return &t;
    return nullptr;
}

void Catalog::addRecent(const std::string& directory) { mkcontract::addRecentProject(directory); }
void Catalog::removeRecent(const std::string& directory) { mkcontract::removeRecentProject(directory); }
void Catalog::setFavorite(const std::string& directory, bool favorite) { mkcontract::setFavoriteProject(directory, favorite); }
void Catalog::addEngine(const std::string& directory) { mkcontract::addEngine(directory); }
void Catalog::replaceProject(const std::string& from, const std::string& to) {
    bool favorite = false;
    for (const Project& p : m_projects)
        if (sameDirectory(p.directory, from)) favorite = p.favorite;
    mkcontract::removeRecentProject(from); // also takes it off the favorites
    mkcontract::addRecentProject(to);
    if (favorite) mkcontract::setFavoriteProject(to, true);
}

// ---- Mods

namespace {
bool validModId(const std::string& id) {
    if (id.empty() || id.size() > 48) return false;
    return std::all_of(id.begin(), id.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '-'; });
}

std::string trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// "key = value" lines of a mod manifest ('#' starts a comment)
std::map<std::string, std::string> readModManifest(const std::string& file) {
    std::map<std::string, std::string> out;
    std::string text;
    if (!mkcontract::readFile(file, text)) return out;
    for (std::string line : lines(text)) {
        if (const size_t hash = line.find('#'); hash != std::string::npos) line.erase(hash);
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        out[trimmed(line.substr(0, eq))] = trimmed(line.substr(eq + 1));
    }
    return out;
}

// The ids of disabled.txt without comments, blank lines and surrounding spaces
std::vector<std::string> disabledIds(const std::string& modsFolder) {
    std::vector<std::string> out;
    std::string text;
    if (!mkcontract::readFile(joinPath(modsFolder, "disabled.txt"), text)) return out;
    for (std::string line : lines(text)) {
        if (const size_t hash = line.find('#'); hash != std::string::npos) line.erase(hash);
        line = trimmed(line);
        if (!line.empty()) out.push_back(line);
    }
    return out;
}

bool looksLikePack(const std::string& file) {
    std::string head;
    std::ifstream in(mkcontract::pathOf(file), std::ios::binary);
    head.resize(5);
    return in.read(head.data(), 5) && head == "MKPAK";
}

InstalledMod readInstalledMod(const std::string& pak, const std::vector<std::string>& disabled) {
    InstalledMod m;
    m.file = pak;
    const std::map<std::string, std::string> info = readModManifest(pak + ".info");
    const auto get = [&](const char* key) { const auto it = info.find(key); return it == info.end() ? std::string() : it->second; };
    m.id = get("id");
    if (m.id.empty()) m.id = mkcontract::utf8Of(mkcontract::pathOf(pak).stem());
    m.version = get("version");
    m.title = get("title");
    m.needs = get("needs");
    m.scripts = get("scripts");
    m.order = std::atoi(get("order").c_str());
    m.disabled = std::find(disabled.begin(), disabled.end(), m.id) != disabled.end();
    return m;
}
} // namespace

std::string gameDataRoot() {
#if defined(_WIN32)
    if (const char* v = std::getenv("LOCALAPPDATA"); v && *v) return v;
#elif defined(__APPLE__)
    if (const char* v = std::getenv("HOME"); v && *v) return std::string(v) + "/Library/Application Support";
#else
    if (const char* v = std::getenv("XDG_DATA_HOME"); v && *v) return v;
    if (const char* v = std::getenv("HOME"); v && *v) return std::string(v) + "/.local/share";
#endif
    return {};
}

std::string modsFolderOf(const std::string& gameName, const std::string& root) {
    if (root.empty() || gameName.empty()) return {};
    return joinPath(joinPath(root, gameName), "mods");
}

std::vector<InstalledMod> installedMods(const std::string& modsFolder) {
    std::vector<InstalledMod> out;
    if (modsFolder.empty()) return out;
    const std::vector<std::string> disabled = disabledIds(modsFolder);
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(mkcontract::pathOf(modsFolder), ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".pak") continue;
        out.push_back(readInstalledMod(mkcontract::utf8Of(entry.path()), disabled));
    }
    std::sort(out.begin(), out.end(), [](const InstalledMod& a, const InstalledMod& b) { return a.order != b.order ? a.order < b.order : a.id < b.id; });
    return out;
}

bool installMod(const std::string& pakFile, const std::string& modsFolder, InstalledMod& installed, std::string& error) {
    if (modsFolder.empty()) return error = "this game has no user folder on this PC", false;
    const std::filesystem::path src = mkcontract::pathOf(pakFile);
    if (src.extension() != ".pak") return error = "a mod is a .pak file", false;
    if (!mkcontract::pathExists(pakFile)) return error = "the file is missing", false;
    if (!looksLikePack(pakFile)) return error = "not a MealKit pack", false;
    InstalledMod m = readInstalledMod(pakFile, {});
    if (!validModId(m.id)) return error = "the mod id \"" + m.id + "\" is not valid (1-48 letters, digits, _ . -)", false;
    std::error_code ec;
    std::filesystem::create_directories(mkcontract::pathOf(modsFolder), ec);
    // A mod of this id already installed (maybe under another file name) is the one being updated
    for (const InstalledMod& old : installedMods(modsFolder)) {
        if (old.id != m.id) continue;
        std::filesystem::remove(mkcontract::pathOf(old.file), ec);
        std::filesystem::remove(mkcontract::pathOf(old.file + ".info"), ec);
    }
    const std::string dst = joinPath(modsFolder, m.id + ".pak");
    std::filesystem::copy_file(src, mkcontract::pathOf(dst), std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) return error = "cannot copy the pack: " + ec.message(), false;
    const std::string infoSrc = pakFile + ".info";
    if (mkcontract::pathExists(infoSrc)) {
        std::filesystem::copy_file(mkcontract::pathOf(infoSrc), mkcontract::pathOf(dst + ".info"), std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) return error = "cannot copy the manifest: " + ec.message(), false;
    } else if (!mkcontract::writeFile(dst + ".info", "id = " + m.id + "\n")) {
        return error = "cannot write the manifest", false;
    }
    installed = readInstalledMod(dst, disabledIds(modsFolder));
    return true;
}

bool removeMod(const std::string& modsFolder, const std::string& id, std::string& error) {
    for (const InstalledMod& m : installedMods(modsFolder)) {
        if (m.id != id) continue;
        std::error_code ec;
        std::filesystem::remove(mkcontract::pathOf(m.file), ec);
        if (ec) return error = "cannot delete " + m.file + ": " + ec.message(), false;
        std::filesystem::remove(mkcontract::pathOf(m.file + ".info"), ec);
        return setModDisabled(modsFolder, id, false, error);
    }
    return error = "no mod with the id " + id, false;
}

bool setModDisabled(const std::string& modsFolder, const std::string& id, bool disabled, std::string& error) {
    const std::string file = joinPath(modsFolder, "disabled.txt");
    std::string text;
    mkcontract::readFile(file, text);
    std::string out;
    bool present = false;
    for (const std::string& line : lines(text)) {
        std::string body = line;
        if (const size_t hash = body.find('#'); hash != std::string::npos) body.erase(hash);
        if (trimmed(body) == id) {
            present = true;
            if (!disabled) continue; // dropped
        }
        out += line + "\n";
    }
    if (disabled && !present) out += id + "\n";
    if (!disabled && !present) return true;
    if (!mkcontract::writeFile(file, out)) return error = "cannot write " + file, false;
    return true;
}

namespace {
// Dotted numbers ("1.10.2") compared part by part; false when either isn't dotted numbers (then the Manager doesn't judge)
bool dotted(const std::string& v, std::vector<long>& out) {
    out.clear();
    size_t at = 0;
    while (at <= v.size()) {
        size_t dot = v.find('.', at);
        if (dot == std::string::npos) dot = v.size();
        const std::string part = v.substr(at, dot - at);
        if (part.empty() || !std::all_of(part.begin(), part.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) return false;
        out.push_back(std::atol(part.c_str()));
        at = dot + 1;
    }
    return !out.empty();
}
// have < need
bool olderThan(const std::string& have, const std::string& need) {
    std::vector<long> a, b;
    if (!dotted(have, a) || !dotted(need, b)) return false;
    for (size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
        const long x = i < a.size() ? a[i] : 0, y = i < b.size() ? b[i] : 0;
        if (x != y) return x < y;
    }
    return false;
}
} // namespace

std::vector<ModNeedProblem> modNeedProblems(const std::vector<InstalledMod>& mods) {
    std::vector<ModNeedProblem> out;
    for (const InstalledMod& m : mods) {
        if (m.disabled || m.needs.empty()) continue;
        for (size_t at = 0; at <= m.needs.size();) {
            size_t comma = m.needs.find(',', at);
            if (comma == std::string::npos) comma = m.needs.size();
            const std::string item = trimmed(m.needs.substr(at, comma - at));
            at = comma + 1;
            if (item.empty()) continue;
            const size_t ge = item.find(">=");
            const std::string id = trimmed(item.substr(0, ge)), minVersion = ge == std::string::npos ? std::string() : trimmed(item.substr(ge + 2));
            for (const InstalledMod& other : mods) {
                if (other.id != id) continue;
                if (other.disabled) out.push_back({m.id, id, {}, {}, true});
                else if (!minVersion.empty() && olderThan(other.version, minVersion)) out.push_back({m.id, id, minVersion, other.version, false});
                break;
            }
        }
    }
    return out;
}

std::string modCookTool(const Engine& engine) {
    for (const char* config : {"Release", "Editor", "Profile", "Debug"}) {
        const std::string exe = joinPath(joinPath(joinPath(joinPath(joinPath(engine.directory, "build"), kBuildOs), config), "bin"), std::string("mealkit_modcook") + kExeSuffix);
        if (mkcontract::pathExists(exe)) return exe;
    }
    return {};
}

} // namespace mkmanager
