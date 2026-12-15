#include "History.h"

#include <sstream>

namespace mkmanager {
namespace {

std::string trimmedText(std::string text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
    return text;
}

std::vector<std::string> splitOn(const std::string& text, char separator) {
    std::vector<std::string> out;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, separator)) out.push_back(part);
    return out;
}

bool validHash(const std::string& hash) {
    if (hash.size() < 4 || hash.size() > 64) return false;
    for (char c : hash)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

} // namespace

int History::git(const std::vector<std::string>& args, std::string& output) {
    std::vector<std::string> all = {"git", "-C", m_directory};
    all.insert(all.end(), args.begin(), args.end());
    return m_run(all, output);
}

bool History::list(int limit, const std::string& path, std::vector<HistoryEntry>& entries, std::string& error) {
    std::string output;
    std::vector<std::string> args = {"log", "-n", std::to_string(limit < 1 ? 1 : limit), "--date=format:%Y-%m-%d %H:%M", "--pretty=format:%h%x09%ad%x09%an%x09%s"};
    if (!path.empty()) args.insert(args.end(), {"--", path});
    if (git(args, output) != 0) {
        error = trimmedText(output);
        return false;
    }
    entries.clear();
    for (const std::string& line : splitOn(output, '\n')) {
        const std::vector<std::string> f = splitOn(trimmedText(line), '\t');
        if (f.size() < 4 || !validHash(f[0])) continue;
        std::string subject = f[3];
        for (size_t i = 4; i < f.size(); ++i) subject += "\t" + f[i];
        entries.push_back({f[0], f[1], f[2], subject});
    }
    return true;
}

bool History::changes(const std::string& hash, std::vector<HistoryChange>& files, std::string& error) {
    files.clear();
    if (!validHash(hash)) {
        error = "Not a commit: " + hash;
        return false;
    }
    std::string output;
    if (git({"diff-tree", "--no-commit-id", "--name-status", "-r", "--root", "-m", "--first-parent", hash}, output) != 0) {
        error = trimmedText(output);
        return false;
    }
    for (const std::string& line : splitOn(output, '\n')) {
        const std::vector<std::string> f = splitOn(trimmedText(line), '\t');
        if (f.size() < 2 || f[0].empty()) continue;
        const char s = f[0][0];
        files.push_back({s == 'A' || s == 'D' ? s : 'M', f.back()});
    }
    return true;
}

bool History::restore(const std::string& hash, const std::string& path, std::string& error) {
    if (!validHash(hash)) {
        error = "Not a commit: " + hash;
        return false;
    }
    std::string output;
    const auto fail = [&] {
        error = trimmedText(output);
        return false;
    };
    if (git({"cat-file", "-e", hash + "^{commit}"}, output) != 0) return fail();
    // Keep what the user has done since the last commit, so going back never loses it
    if (git({"status", "--porcelain"}, output) != 0) return fail();
    if (!trimmedText(output).empty()) {
        if (git({"add", "-A"}, output) != 0) return fail();
        if (git({"commit", "-q", "-m", "Before going back to " + hash}, output) != 0) return fail();
    }
    std::string subject;
    if (git({"log", "-n", "1", "--pretty=format:%s", hash}, subject) != 0) subject.clear();
    subject = trimmedText(subject);

    if (!path.empty()) {
        if (git({"cat-file", "-e", hash + ":" + path}, output) == 0) {
            if (git({"checkout", hash, "--", path}, output) != 0) return fail();
        } else if (git({"rm", "-q", "-r", "-f", "--ignore-unmatch", "--", path}, output) != 0) { // it didn't exist back then
            return fail();
        }
    } else {
        if (git({"checkout", hash, "--", "."}, output) != 0) return fail();
        if (git({"diff", "--name-only", "-z", "--diff-filter=A", hash, "HEAD"}, output) != 0) return fail();
        std::vector<std::string> added;
        for (const std::string& name : splitOn(output, '\0'))
            if (!name.empty()) added.push_back(name); // files made after that commit
        for (size_t at = 0; at < added.size(); at += 50) {
            std::vector<std::string> args = {"rm", "-q", "-f", "--ignore-unmatch", "--"};
            for (size_t i = at; i < added.size() && i < at + 50; ++i) args.push_back(added[i]);
            if (git(args, output) != 0) return fail();
        }
    }
    if (git({"diff", "--cached", "--quiet"}, output) == 0) { // already identical
        error = "Nothing changed: it already looks like that.";
        return false;
    }
    const std::string what = path.empty() ? "Went back to " + hash : "Restored " + path + " from " + hash;
    if (git({"commit", "-q", "-m", what + (subject.empty() ? "" : " (" + subject + ")")}, output) != 0) return fail();
    return true;
}

std::string formatHistory(const std::vector<HistoryEntry>& entries) {
    std::string out;
    for (const HistoryEntry& e : entries) out += "COMMIT\t" + e.hash + "\t" + e.date + "\t" + e.author + "\t" + e.subject + "\n";
    return out;
}

std::vector<HistoryEntry> parseHistoryLines(const std::string& output) {
    std::vector<HistoryEntry> out;
    for (const std::string& raw : splitOn(output, '\n')) {
        const std::string line = trimmedText(raw);
        if (line.rfind("COMMIT\t", 0) != 0) continue;
        const std::vector<std::string> f = splitOn(line, '\t');
        if (f.size() < 5) continue;
        std::string subject = f[4];
        for (size_t i = 5; i < f.size(); ++i) subject += "\t" + f[i];
        out.push_back({f[1], f[2], f[3], subject});
    }
    return out;
}

std::string formatChanges(const std::vector<HistoryChange>& files) {
    std::string out;
    for (const HistoryChange& c : files) out += std::string("FILE\t") + c.status + "\t" + c.path + "\n";
    return out;
}

std::vector<HistoryChange> parseChangeLines(const std::string& output) {
    std::vector<HistoryChange> out;
    for (const std::string& raw : splitOn(output, '\n')) {
        const std::string line = trimmedText(raw);
        if (line.rfind("FILE\t", 0) != 0) continue;
        const std::vector<std::string> f = splitOn(line, '\t');
        if (f.size() < 3 || f[1].empty()) continue;
        out.push_back({f[1][0], f[2]});
    }
    return out;
}

} // namespace mkmanager
