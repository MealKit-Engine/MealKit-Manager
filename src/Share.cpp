#include "Share.h"

#include <cctype>
#include <ctime>
#include <sstream>

namespace mkmanager {
namespace {

std::string trimmedText(std::string text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
    size_t start = 0;
    while (start < text.size() && (text[start] == ' ' || text[start] == '\n' || text[start] == '\r')) ++start;
    return text.substr(start);
}

std::string firstLine(const std::string& text) {
    const std::string t = trimmedText(text);
    return t.substr(0, t.find('\n'));
}

} // namespace

std::string githubRepoUrl(const std::string& remote) {
    std::string r = trimmedText(remote);
    std::string path;
    for (const char* prefix : {"https://github.com/", "http://github.com/", "git@github.com:", "ssh://git@github.com/"}) {
        const std::string p = prefix;
        if (r.rfind(p, 0) == 0) {
            path = r.substr(p.size());
            break;
        }
    }
    if (path.empty()) return {};
    if (path.size() > 4 && path.compare(path.size() - 4, 4, ".git") == 0) path.resize(path.size() - 4);
    while (!path.empty() && path.back() == '/') path.pop_back();
    if (path.find('/') == std::string::npos) return {};
    return "https://github.com/" + path;
}

std::string branchSlug(const std::string& text) {
    std::string out;
    for (char c : text) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) && u < 128) out += static_cast<char>(std::tolower(u));
        else if (!out.empty() && out.back() != '-') out += '-';
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out;
}

int Share::git(const std::vector<std::string>& args, std::string& output) {
    std::vector<std::string> all = {"git", "-C", m_directory};
    all.insert(all.end(), args.begin(), args.end());
    return m_run(all, output);
}

std::string Share::mainBranch() {
    std::string out;
    if (git({"symbolic-ref", "--short", "refs/remotes/origin/HEAD"}, out) == 0) {
        const std::string name = firstLine(out); // "origin/main"
        if (name.rfind("origin/", 0) == 0 && name.size() > 7) return name.substr(7);
    }
    for (const char* name : {"main", "master"})
        if (git({"rev-parse", "--verify", "-q", std::string("refs/remotes/origin/") + name}, out) == 0) return name;
    return "main";
}

bool Share::commitPending(std::string& detail) {
    std::string out;
    if (git({"status", "--porcelain"}, out) != 0) {
        detail = trimmedText(out);
        return false;
    }
    if (trimmedText(out).empty()) return true;
    if (git({"add", "-A"}, out) != 0 || git({"commit", "-q", "-m", "Sync: changes from MealKit Manager"}, out) != 0) {
        detail = trimmedText(out);
        return false;
    }
    return true;
}

ShareResult Share::share(const std::string& title) {
    ShareResult r;
    std::string out;
    const auto fail = [&](const std::string& text) {
        r.detail = trimmedText(text);
        r.loginNeeded = needsLogin(text);
        return r;
    };
    if (git({"rev-parse", "--is-inside-work-tree"}, out) != 0) return fail("This folder isn't a git repository.");
    const std::string main = mainBranch();
    if (git({"rev-parse", "--abbrev-ref", "HEAD"}, out) != 0) return fail(out);
    std::string branch = firstLine(out);
    if (branch.empty() || branch == "HEAD") return fail("No branch is checked out (detached HEAD).");
    if (branch == main) { // work done on the main branch moves to a branch of its own; main itself stays where the others left it
        std::string who;
        if (git({"config", "user.name"}, out) == 0) who = branchSlug(firstLine(out));
        if (who.empty()) who = "game";
        const std::time_t now = std::time(nullptr);
        char stamp[32] = {};
        std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M", std::localtime(&now));
        std::string name = who + "/" + (branchSlug(title).empty() ? std::string(stamp) : branchSlug(title) + "-" + stamp);
        if (git({"checkout", "-q", "-b", name}, out) != 0) return fail(out);
        branch = name;
    }
    r.branch = branch;
    if (!commitPending(r.detail)) return r; // on the branch, so the main branch here doesn't get my commit
    if (git({"push", "-u", "origin", branch}, out) != 0) return fail(out);
    // The pull request: gh makes it when it is installed and signed in; otherwise the link that opens the page for it
    std::string remote;
    git({"remote", "get-url", "origin"}, remote);
    const std::string repo = githubRepoUrl(remote);
    std::string pr;
    const std::string prTitle = title.empty() ? "Changes from " + branch : title;
    std::vector<std::string> view = {"gh", "pr", "view", branch, "--json", "url", "--jq", ".url"};
    if (!repo.empty()) view.insert(view.end(), {"--repo", repo.substr(19)}); // gh looks at the folder it runs in otherwise, which isn't the game's
    const auto urlIn = [](const std::string& text) { // gh may print hints before the address
        std::istringstream lines(text);
        std::string line, url;
        while (std::getline(lines, line))
            if (trimmedText(line).rfind("http", 0) == 0) url = trimmedText(line);
        return url;
    };
    if (m_run(view, pr) == 0 && !urlIn(pr).empty()) {
        r.url = urlIn(pr); // already open: the push updated it
        r.opened = true;
    } else {
        std::string created;
        std::vector<std::string> args = {"gh", "pr", "create", "--base", main, "--head", branch, "--title", prTitle, "--body", "Shared from MealKit Manager."};
        if (!repo.empty()) args.insert(args.end(), {"--repo", repo.substr(19)});
        if (m_run(args, created) == 0) {
            r.url = urlIn(created);
            r.opened = !r.url.empty();
        }
        if (r.url.empty() && !repo.empty()) r.url = repo + "/compare/" + main + "..." + branch + "?expand=1";
    }
    r.ok = true;
    return r;
}

ShareResult Share::backToMain() {
    ShareResult r;
    std::string out;
    if (git({"rev-parse", "--is-inside-work-tree"}, out) != 0) {
        r.detail = "This folder isn't a git repository.";
        return r;
    }
    if (!commitPending(r.detail)) return r;
    const std::string main = mainBranch();
    r.branch = main;
    if (git({"rev-parse", "--abbrev-ref", "HEAD"}, out) == 0 && firstLine(out) == main) {
        r.ok = true;
        r.detail = "Already on " + main + ".";
        return r;
    }
    if (git({"checkout", "-q", main}, out) != 0) {
        std::string made;
        if (git({"checkout", "-q", "-b", main, "origin/" + main}, made) != 0) { // never had it here
            r.detail = trimmedText(out);
            return r;
        }
    }
    r.ok = true;
    return r;
}

std::string formatShare(const ShareResult& r) {
    std::string out = std::string("SHARE ") + (r.ok ? "ok" : r.loginNeeded ? "login-needed" : "failed") + " branch=" + r.branch + "\n";
    if (!r.url.empty()) out += std::string(r.opened ? "PR " : "LINK ") + r.url + "\n";
    if (!r.detail.empty()) out += "DETAIL " + r.detail + "\n";
    return out;
}

ShareResult parseShare(const std::string& output) {
    ShareResult r;
    std::istringstream lines(output);
    std::string line;
    while (std::getline(lines, line)) {
        line = trimmedText(line);
        if (line.rfind("SHARE ", 0) == 0) {
            r.ok = line.rfind("SHARE ok", 0) == 0;
            r.loginNeeded = line.rfind("SHARE login-needed", 0) == 0;
            const size_t at = line.find("branch=");
            if (at != std::string::npos) r.branch = line.substr(at + 7);
        } else if (line.rfind("PR ", 0) == 0) {
            r.url = line.substr(3);
            r.opened = true;
        } else if (line.rfind("LINK ", 0) == 0) {
            r.url = line.substr(5);
        } else if (line.rfind("DETAIL ", 0) == 0) {
            r.detail = line.substr(7);
        }
    }
    return r;
}

} // namespace mkmanager
