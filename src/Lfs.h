#pragma once

// Git LFS for a game repository (engine notes/archive/COLLABORATION_PROPOSAL, asset locks): big binary assets go through LFS, and a file two people
// can't merge is locked while one of them edits it. No window, no SDL: git runs through the same Runner the sync uses.
#include "Sync.h"

#include <string>
#include <vector>

namespace mkmanager {

// The repository's .gitattributes sends files through LFS (a line with filter=lfs), so this PC needs git-lfs to commit and receive them
bool repoUsesLfs(const std::string& directory);
bool lfsAvailable(const Runner& run); // `git lfs version` runs
// Sets git-lfs up for this repository (its filters and the pre-push hook that uploads the files); false with git's words in output
bool lfsInstall(const std::string& directory, const Runner& run, std::string& output);
// The server refused or limited LFS: its storage/bandwidth is used up (GitHub: "over its data quota")
bool lfsQuota(const std::string& gitOutput);

struct LfsLock {
    std::string path;  // relative to the repository
    std::string owner; // the account that holds it
    bool mine = false;
};

// Locks of a repository (the server keeps them; needs the same sign-in as pushing). Files marked `lockable` in .gitattributes are read-only
// here until their lock is taken, which is what stops two people editing one binary file
class LfsLocks {
public:
    LfsLocks(std::string directory, Runner run) : m_directory(std::move(directory)), m_run(std::move(run)) {}
    bool list(std::vector<LfsLock>& locks, std::string& error);
    bool lock(const std::string& path, std::string& error);
    bool unlock(const std::string& path, bool force, std::string& error);
    // Files that can be locked: the ones LFS keeps (`git lfs ls-files`)
    std::vector<std::string> lockable();

private:
    int git(const std::vector<std::string>& args, std::string& output);
    std::string m_directory;
    Runner m_run;
};

// `git lfs locks --verify` text: "O path<TAB>owner<TAB>ID:n" for the locks I hold and "  path<TAB>owner<TAB>ID:n" for the others'
std::vector<LfsLock> parseLfsLocks(const std::string& output);

// What the locks command prints for a caller in another process (MealKitManager --locks): a LOCK line per lock
//   LOCK<TAB>mine|other<TAB>path<TAB>owner
std::string formatLocks(const std::vector<LfsLock>& locks);
std::vector<LfsLock> parseLockLines(const std::string& output);

} // namespace mkmanager
