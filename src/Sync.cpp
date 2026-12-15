#include "Sync.h"

#include "Catalog.h"
#include "Lfs.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace mkmanager {
namespace {

std::string trimmed(std::string text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
    size_t start = 0;
    while (start < text.size() && (text[start] == '\n' || text[start] == '\r' || text[start] == ' ')) ++start;
    return text.substr(start);
}

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        line = trimmed(line);
        if (!line.empty()) out.push_back(line);
    }
    return out;
}

bool mentions(const std::string& text, std::initializer_list<const char*> words) {
    for (const char* word : words)
        if (text.find(word) != std::string::npos) return true;
    return false;
}

} // namespace

bool needsLogin(const std::string& output) {
    return mentions(output, {"Authentication failed", "could not read Username", "could not read Password", "terminal prompts disabled",
                             "Invalid username or password", "Repository not found", "Permission denied (publickey)", "The requested URL returned error: 403",
                             "Support for password authentication was removed", "Authorization error", "Bad credentials"});
}

bool gitAvailable(const Runner& run) {
    std::string output;
    return run({"git", "--version"}, output) == 0;
}

Sync::Sync(std::string directory, Runner run, SyncHooks hooks) : m_directory(std::move(directory)), m_run(std::move(run)), m_hooks(std::move(hooks)) {}

int Sync::git(const std::vector<std::string>& args, std::string& output) {
    std::vector<std::string> command = {"git", "-C", m_directory};
    command.insert(command.end(), m_identity.begin(), m_identity.end());
    command.insert(command.end(), args.begin(), args.end());
    output.clear();
    const int code = m_run(command, output);
    m_log += "$ git";
    for (const std::string& a : args) m_log += " " + a;
    m_log += "\n" + output;
    if (!output.empty() && output.back() != '\n') m_log += "\n";
    if (code != 0) m_log += "(exit code " + std::to_string(code) + ")\n";
    return code;
}

std::string Sync::gitLine(const std::vector<std::string>& args) {
    std::string output;
    if (git(args, output) != 0) return {};
    const std::vector<std::string> all = lines(output);
    return all.empty() ? std::string() : all[0];
}

std::vector<std::string> Sync::unmerged() {
    std::string output;
    if (git({"diff", "--name-only", "--diff-filter=U"}, output) != 0) return {};
    return lines(output);
}

SyncResult Sync::fail(SyncState state, const std::string& detail) {
    SyncResult r;
    r.state = state;
    r.detail = detail;
    r.log = m_log;
    r.received = m_received;
    return r;
}

SyncResult Sync::conflictResult(const std::vector<std::string>& files) {
    SyncResult r = fail(SyncState::Conflicts, "files changed on both sides");
    r.conflicts = files;
    return r;
}

bool Sync::mergeOpen() {
    std::string output;
    return git({"rev-parse", "-q", "--verify", "MERGE_HEAD"}, output) == 0;
}

void Sync::adoptOpenMerge() {
    m_premerge = gitLine({"rev-parse", "HEAD"});
    m_received = std::atoi(gitLine({"rev-list", "--count", "HEAD..MERGE_HEAD"}).c_str());
}

bool Sync::prepare(SyncResult& error) {
    std::string output;
    if (git({"rev-parse", "--is-inside-work-tree"}, output) != 0) {
        error = fail(SyncState::Failed, "this folder isn't a git repository: " + trimmed(output));
        return false;
    }
    m_branch = gitLine({"rev-parse", "--abbrev-ref", "HEAD"});
    if (m_branch.empty() || m_branch == "HEAD") {
        error = fail(SyncState::Failed, "the repository has no branch checked out (detached HEAD, or no commit yet)");
        return false;
    }
    // A PC without a git identity can still commit (the sync is not the place to ask for one)
    m_identity.clear();
    if (gitLine({"config", "user.name"}).empty() || gitLine({"config", "user.email"}).empty()) {
        const char* user = std::getenv("USERNAME");
        if (!user || !*user) user = std::getenv("USER");
        m_identity = {"-c", std::string("user.name=") + (user && *user ? user : "MealKit user"), "-c", "user.email=mealkit-manager@localhost"};
    }
    // LFS files (art sources, big assets): this PC needs git-lfs set up for the repository, or they'd be committed as plain files and received as pointers
    if (repoUsesLfs(m_directory)) {
        if (!lfsAvailable(m_run)) {
            error = fail(SyncState::Failed, "this game keeps big files with Git LFS and git-lfs isn't installed on this PC (Git for Windows includes it; Linux: install the git-lfs package)");
            return false;
        }
        std::string lfsOut;
        if (!lfsInstall(m_directory, m_run, lfsOut)) {
            error = fail(SyncState::Failed, "git lfs install failed: " + trimmed(lfsOut));
            return false;
        }
    }
    return true;
}

SyncResult Sync::start() {
    m_log.clear();
    m_received = 0;
    std::string output;
    SyncResult error;
    if (!prepare(error)) return error;

    // A merge left open (a closed window, a crash): back to its conflicts instead of committing their markers as if they were my changes
    if (mergeOpen()) {
        adoptOpenMerge();
        const std::vector<std::string> files = unmerged();
        if (!files.empty()) return conflictResult(files);
        if (git({"commit", "--no-edit"}, output) != 0) return fail(SyncState::Failed, "git commit failed: " + trimmed(output));
        return finish(0);
    }

    // 1. My changes become a commit first: everything after this can be undone without losing them
    if (git({"status", "--porcelain"}, output) != 0) return fail(SyncState::Failed, "git status failed: " + trimmed(output));
    if (!trimmed(output).empty()) {
        if (git({"add", "-A"}, output) != 0) return fail(SyncState::Failed, "git add failed: " + trimmed(output));
        if (git({"commit", "-m", "Sync: changes from MealKit Manager"}, output) != 0) return fail(SyncState::Failed, "git commit failed: " + trimmed(output));
    }
    m_premerge = gitLine({"rev-parse", "HEAD"});

    // 2. What others pushed
    if (git({"fetch", "origin"}, output) != 0) return fail(needsLogin(output) ? SyncState::LoginNeeded : SyncState::Offline, trimmed(output));
    const std::string remote = "origin/" + m_branch;
    if (git({"rev-parse", "--verify", "-q", remote}, output) == 0) {
        m_received = std::atoi(gitLine({"rev-list", "--count", "HEAD.." + remote}).c_str());
        if (m_received > 0 && git({"merge", "--no-edit", remote}, output) != 0) {
            const std::vector<std::string> files = unmerged();
            if (!files.empty()) return conflictResult(files);
            const std::string reason = trimmed(output);
            std::string ignored;
            git({"merge", "--abort"}, ignored);
            return fail(SyncState::Failed, "git merge failed: " + reason);
        }
    }
    return finish(0);
}

SyncResult Sync::resolve(const std::map<std::string, bool>& takeMine) {
    std::string output;
    if (m_branch.empty()) { // a new process: what start() knew comes from the repository
        SyncResult error;
        if (!prepare(error)) return error;
        if (!mergeOpen()) return fail(SyncState::Failed, "no sync is waiting for a choice in this folder");
        adoptOpenMerge();
    }
    for (const std::string& file : unmerged()) {
        const auto choice = takeMine.find(file);
        if (choice == takeMine.end()) continue;
        // During a merge "ours" is this PC's side. A file one side deleted has no such copy: following the choice means deleting it
        if (git({"checkout", choice->second ? "--ours" : "--theirs", "--", file}, output) != 0) {
            if (git({"rm", "-f", "--", file}, output) != 0) return fail(SyncState::Failed, "cannot resolve " + file + ": " + trimmed(output));
        } else if (git({"add", "--", file}, output) != 0) {
            return fail(SyncState::Failed, "cannot stage " + file + ": " + trimmed(output));
        }
    }
    const std::vector<std::string> left = unmerged();
    if (!left.empty()) return conflictResult(left);
    if (git({"commit", "--no-edit"}, output) != 0) return fail(SyncState::Failed, "git commit failed: " + trimmed(output));
    return finish(0);
}

SyncResult Sync::abort() {
    std::string output;
    SyncResult error;
    if (m_branch.empty() && !prepare(error)) return error;
    if (git({"merge", "--abort"}, output) != 0) return fail(SyncState::Failed, "git merge --abort failed: " + trimmed(output));
    return fail(SyncState::Failed, "stopped before the merge: nothing was received, your changes are saved here");
}

SyncResult Sync::finish(int attempt) {
    std::string output;
    // The merge is done. If anything below fails for the new code's sake, this PC goes back to m_premerge (everything of mine is in it)
    auto goBack = [&](const std::string& why, const std::string& details) {
        m_log += details;
        if (m_received > 0) {
            git({"reset", "--hard", m_premerge}, output);
            std::string again;
            if (m_hooks.build) m_hooks.build(again); // best effort: the binaries match the commit this PC is on again
            m_log += again;
        }
        return fail(SyncState::BuildFailed, why);
    };

    // 3. The engine the game asks for (exactly that version)
    Project project;
    if (readProject(m_directory, project) && !project.engineVersion.empty() && m_hooks.ensureEngine) {
        std::string log;
        const bool ok = m_hooks.ensureEngine(project.engineVersion, log);
        if (!ok) return goBack("engine " + project.engineVersion + " can't be installed", log);
        m_log += log;
    }
    // 4. The game code
    if (m_hooks.build) {
        std::string log;
        if (!m_hooks.build(log)) return goBack("the game code doesn't build", log);
        m_log += log;
    }
    // 5. Out. Someone may have pushed while this ran: one more round
    const std::string remote = "origin/" + m_branch;
    const bool remoteHas = git({"rev-parse", "--verify", "-q", remote}, output) == 0;
    const int sent = remoteHas ? std::atoi(gitLine({"rev-list", "--count", remote + "..HEAD"}).c_str()) : 1;
    if (sent > 0) {
        if (git({"push", "-u", "origin", "HEAD"}, output) != 0) {
            const std::string reason = trimmed(output);
            if (attempt < 2 && mentions(reason, {"rejected", "fetch first", "non-fast-forward"})) {
                if (git({"fetch", "origin"}, output) != 0) return fail(SyncState::Offline, trimmed(output));
                const int more = std::atoi(gitLine({"rev-list", "--count", "HEAD.." + remote}).c_str());
                if (more > 0) {
                    m_received += more;
                    m_premerge = gitLine({"rev-parse", "HEAD"});
                    if (git({"merge", "--no-edit", remote}, output) != 0) {
                        const std::vector<std::string> files = unmerged();
                        if (!files.empty()) return conflictResult(files);
                        std::string ignored;
                        git({"merge", "--abort"}, ignored);
                        return fail(SyncState::Failed, "git merge failed: " + trimmed(output));
                    }
                }
                return finish(attempt + 1);
            }
            return fail(needsLogin(reason) ? SyncState::LoginNeeded : SyncState::PushFailed, reason);
        }
    }
    // The commit that was built: a later look at what this PC last built
    const std::filesystem::path marker = std::filesystem::path(std::u8string(m_directory.begin(), m_directory.end())) / ".git" / "mealkit-built";
    std::ofstream(marker, std::ios::trunc) << gitLine({"rev-parse", "HEAD"}) << "\n";

    SyncResult r = fail(SyncState::Done, std::string());
    r.sent = sent;
    if (repoUsesLfs(m_directory)) { // locks I still hold: the sync's last word reminds of them (a failed ask is no reason to fail the sync)
        std::vector<LfsLock> locks;
        std::string ignored;
        if (LfsLocks(m_directory, m_run).list(locks, ignored)) r.heldLocks = static_cast<int>(std::count_if(locks.begin(), locks.end(), [](const LfsLock& l) { return l.mine; }));
    }
    return r;
}

namespace {
const char* stateName(SyncState state) {
    switch (state) {
    case SyncState::Done: return "done";
    case SyncState::Conflicts: return "conflicts";
    case SyncState::BuildFailed: return "build-failed";
    case SyncState::Offline: return "offline";
    case SyncState::LoginNeeded: return "login-needed";
    case SyncState::PushFailed: return "push-failed";
    default: return "failed";
    }
}
} // namespace

int syncExitCode(SyncState state) {
    switch (state) {
    case SyncState::Done: return 0;
    case SyncState::Conflicts: return 2;
    case SyncState::BuildFailed: return 3;
    case SyncState::Offline: return 4;
    case SyncState::PushFailed: return 5;
    case SyncState::LoginNeeded: return 6;
    default: return 1;
    }
}

std::string formatSyncResult(const SyncResult& result) {
    std::string out = std::string("SYNC ") + stateName(result.state) + " received=" + std::to_string(result.received) + " sent=" + std::to_string(result.sent) + "\n";
    if (result.heldLocks >= 0) out += "LOCKS " + std::to_string(result.heldLocks) + "\n";
    for (const std::string& file : result.conflicts) out += "CONFLICT " + file + "\n";
    if (!result.detail.empty()) out += "DETAIL " + result.detail.substr(0, result.detail.find('\n')) + "\n";
    return out + "\n" + result.log;
}

SyncResult parseSyncResult(const std::string& output) {
    SyncResult r;
    r.log = output;
    bool found = false;
    for (const std::string& line : lines(output)) {
        if (line.rfind("SYNC ", 0) == 0 && !found) {
            found = true;
            std::istringstream in(line.substr(5));
            std::string state, received, sent;
            in >> state >> received >> sent;
            for (SyncState s : {SyncState::Done, SyncState::Conflicts, SyncState::BuildFailed, SyncState::Offline, SyncState::PushFailed, SyncState::LoginNeeded})
                if (state == stateName(s)) r.state = s;
            if (received.rfind("received=", 0) == 0) r.received = std::atoi(received.c_str() + 9);
            if (sent.rfind("sent=", 0) == 0) r.sent = std::atoi(sent.c_str() + 5);
        } else if (found && line.rfind("CONFLICT ", 0) == 0) {
            r.conflicts.push_back(line.substr(9));
        } else if (found && line.rfind("LOCKS ", 0) == 0) {
            r.heldLocks = std::atoi(line.c_str() + 6);
        } else if (found && line.rfind("DETAIL ", 0) == 0) {
            r.detail = line.substr(7);
        }
    }
    return r;
}

} // namespace mkmanager
