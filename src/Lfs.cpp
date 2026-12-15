#include "Lfs.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace mkmanager {
namespace {

std::string trimmedText(std::string text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
    return text;
}

bool containsAny(const std::string& text, std::initializer_list<const char*> words) {
    for (const char* word : words)
        if (text.find(word) != std::string::npos) return true;
    return false;
}

std::vector<std::string> splitOn(const std::string& text, char separator) {
    std::vector<std::string> out;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, separator)) out.push_back(part);
    return out;
}

} // namespace

bool repoUsesLfs(const std::string& directory) {
    std::ifstream in(std::filesystem::path(std::u8string(directory.begin(), directory.end())) / ".gitattributes");
    std::string line;
    while (std::getline(in, line)) {
        const size_t hash = line.find_first_not_of(" \t");
        if (hash == std::string::npos || line[hash] == '#') continue;
        if (line.find("filter=lfs") != std::string::npos) return true;
    }
    return false;
}

bool lfsAvailable(const Runner& run) {
    std::string output;
    return run({"git", "lfs", "version"}, output) == 0;
}

bool lfsInstall(const std::string& directory, const Runner& run, std::string& output) {
    return run({"git", "-C", directory, "lfs", "install", "--local"}, output) == 0;
}

bool lfsQuota(const std::string& output) {
    return containsAny(output, {"over its data quota", "exceeded its data quota", "bandwidth limit", "storage quota", "LFS storage"});
}

int LfsLocks::git(const std::vector<std::string>& args, std::string& output) {
    std::vector<std::string> all = {"git", "-C", m_directory};
    all.insert(all.end(), args.begin(), args.end());
    return m_run(all, output);
}

std::vector<LfsLock> parseLfsLocks(const std::string& output) {
    std::vector<LfsLock> out;
    for (const std::string& raw : splitOn(output, '\n')) {
        std::string line = trimmedText(raw);
        if (line.empty()) continue;
        const std::vector<std::string> fields = splitOn(line, '\t');
        if (fields.size() < 3 || fields.back().rfind("ID:", 0) != 0) continue; // not a lock line (a warning, a summary)
        LfsLock lock;
        std::string first = fields[0];
        if (first.size() > 2 && first[0] == 'O' && first[1] == ' ') {
            lock.mine = true;
            first = first.substr(2);
        } else if (first.rfind("  ", 0) == 0) {
            first = first.substr(2);
        }
        lock.path = first;
        lock.owner = fields[1];
        out.push_back(lock);
    }
    return out;
}

bool LfsLocks::list(std::vector<LfsLock>& locks, std::string& error) {
    std::string output;
    if (git({"lfs", "locks", "--verify"}, output) != 0) {
        error = trimmedText(output);
        return false;
    }
    locks = parseLfsLocks(output);
    std::sort(locks.begin(), locks.end(), [](const LfsLock& a, const LfsLock& b) { return a.mine != b.mine ? a.mine : a.path < b.path; });
    return true;
}

bool LfsLocks::lock(const std::string& path, std::string& error) {
    std::string output;
    if (git({"lfs", "lock", "--", path}, output) != 0) {
        error = trimmedText(output);
        return false;
    }
    return true;
}

bool LfsLocks::unlock(const std::string& path, bool force, std::string& error) {
    std::string output;
    std::vector<std::string> args = {"lfs", "unlock"};
    if (force) args.push_back("--force");
    args.insert(args.end(), {"--", path});
    if (git(args, output) != 0) {
        error = trimmedText(output);
        return false;
    }
    return true;
}

std::vector<std::string> LfsLocks::lockable() {
    // Every file that goes through LFS (`git lfs lock` takes any path; `lockable` in .gitattributes only makes a file read-only until it is locked)
    std::vector<std::string> out;
    std::string files;
    if (git({"lfs", "ls-files", "--name-only"}, files) != 0) return out;
    for (const std::string& line : splitOn(files, '\n')) {
        const std::string name = trimmedText(line);
        if (!name.empty()) out.push_back(name);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::string formatLocks(const std::vector<LfsLock>& locks) {
    std::string out;
    for (const LfsLock& lock : locks) out += std::string("LOCK\t") + (lock.mine ? "mine" : "other") + "\t" + lock.path + "\t" + lock.owner + "\n";
    return out;
}

std::vector<LfsLock> parseLockLines(const std::string& output) {
    std::vector<LfsLock> out;
    for (const std::string& raw : splitOn(output, '\n')) {
        const std::string line = trimmedText(raw);
        if (line.rfind("LOCK\t", 0) != 0) continue;
        const std::vector<std::string> f = splitOn(line, '\t');
        if (f.size() < 4) continue;
        out.push_back({f[2], f[3], f[1] == "mine"});
    }
    return out;
}

} // namespace mkmanager
