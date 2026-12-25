#pragma once

// Game sync: one action that brings a designer's PC and the shared git repository level (engine notes/archive/COLLABORATION_PROPOSAL "Sync").
//   1. commit my changes   2. fetch and merge what others pushed   3. install the engine version the game asks for
//   4. build the game code   5. push
// A text or binary file both sides changed stops the sync with the list of files ("mine" or "received" per file, resolve()).
// New code that doesn't build is not kept: the PC goes back to the commit it had before the merge (my changes stay) and the log is returned.
// No window, no SDL: git runs through a Runner (tests/CatalogTests.cpp drives it with real repositories).
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace mkmanager {

// Runs a program (args[0]) and waits; returns its exit code and the output of stdout and stderr together
using Runner = std::function<int(const std::vector<std::string>& args, std::string& output)>;

enum class SyncState {
    Done,        // level with the repository, the game code is built
    Conflicts,   // files both sides changed: resolve() with a choice per file
    BuildFailed, // the received code doesn't build (or its engine can't be installed); back to my last commit, nothing was pushed
    Offline,     // the repository couldn't be reached; my changes are committed here and the last build stays usable
    LoginNeeded, // the repository asked for a login (a private repository, or no permission to push): sign in to GitHub, then sync again
    PushFailed,  // received and built, but the push didn't go through (permissions, network); the next sync pushes it
    Failed,      // anything else (not a git folder, a merge that can't be undone by choosing files ...): detail says what
};

struct SyncResult {
    SyncState state = SyncState::Failed;
    std::string detail;                  // the reason of the last failure in git's or the compiler's words
    std::string log;                     // every command and its output, for the programmer
    std::vector<std::string> conflicts;  // Conflicts: files, relative to the project folder
    int received = 0;                    // commits that came in
    int sent = 0;                        // commits that went out
    int heldLocks = -1;                  // LFS locks this account still holds after a Done sync (-1: not asked / no LFS)
};

struct SyncHooks {
    // Makes sure this exact engine version is installed (blank hook: nothing to do). false with a reason in log when it can't be
    std::function<bool(const std::string& version, std::string& log)> ensureEngine;
    // Builds the game code of the project at its current commit with that engine; false with the compiler output in log when it fails
    std::function<bool(std::string& log)> build;
};

class Sync {
public:
    Sync(std::string directory, Runner run, SyncHooks hooks);
    // Runs the steps until done or until it needs a choice
    SyncResult start();
    // After Conflicts: a choice per conflicted file (true = mine, false = received), then goes on with the engine, build and push.
    // A file without a choice (or a Conflicts result again) leaves the merge open
    // (Works in a new Sync object too: the run that found the conflicts may have been another process.)
    SyncResult resolve(const std::map<std::string, bool>& takeMine);
    // Gives up on an open merge: the repository goes back to where this PC was before it (my changes stay, committed)
    SyncResult abort();

private:
    bool prepare(SyncResult& error);
    bool mergeOpen();      // MERGE_HEAD exists: an earlier run stopped on conflicts (or the window was closed on them)
    void adoptOpenMerge(); // m_premerge = HEAD (still the commit before the merge) and the count of commits coming in
    int git(const std::vector<std::string>& args, std::string& output);
    std::string gitLine(const std::vector<std::string>& args); // first line of the output, blank on failure
    std::vector<std::string> unmerged();
    SyncResult finish(int attempt);
    SyncResult fail(SyncState state, const std::string& detail);
    SyncResult conflictResult(const std::vector<std::string>& files);

    std::string m_directory, m_branch, m_premerge;
    Runner m_run;
    SyncHooks m_hooks;
    std::vector<std::string> m_identity; // -c user.name=... -c user.email=... when git has none configured
    std::string m_log;
    int m_received = 0;
};

// What a sync prints for a caller in another process (MealKitManager --sync, the screen's Sync): a first line
//   SYNC <done|conflicts|build-failed|offline|push-failed|failed> received=<n> sent=<n>
// then CONFLICT <file> lines and a DETAIL <reason> line, then the log
std::string formatSyncResult(const SyncResult& result);
bool needsLogin(const std::string& gitOutput); // git's own words for "who are you": the sync and get commands report LoginNeeded for them
SyncResult parseSyncResult(const std::string& output); // the state, counts, conflicts and detail; log = the whole output. state Failed when the output has no SYNC line
int syncExitCode(SyncState state); // 0 done, 2 conflicts, 3 build failed, 4 offline, 5 push failed, 1 failed

// Whether git runs on this PC (the Runner can start it)
bool gitAvailable(const Runner& run);

} // namespace mkmanager
