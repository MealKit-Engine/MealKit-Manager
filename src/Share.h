#pragma once

// Review before it reaches everyone (project menu: [Share for review...] / [Back to main]): my work goes to its own branch on the git host
// with a pull request (or a link that opens one), and the others look at it there before it is merged into the main branch.
// No window, no SDL: git (and gh when it is installed) run through the same Runner the sync uses.
#include "Sync.h"

#include <string>

namespace mkmanager {

struct ShareResult {
    bool ok = false;
    std::string branch;  // where my work went
    std::string url;     // the pull request, or the page that opens one (blank when the host isn't GitHub)
    bool opened = false; // the pull request exists (gh made it); false: the url only opens the page to make it
    std::string detail;  // the reason when !ok (git's words), else a short note
    bool loginNeeded = false;
};

class Share {
public:
    Share(std::string directory, Runner run) : m_directory(std::move(directory)), m_run(std::move(run)) {}
    // Commits my changes, puts them on a branch (a new one named after the account and the time when on the main branch, else the current one),
    // pushes it and opens the pull request. Running it again on the same branch pushes the new work to the same pull request
    ShareResult share(const std::string& title);
    // Commits my changes and goes back to the main branch (then [Sync] brings in whatever was merged there). false with detail when it can't
    ShareResult backToMain();
    std::string mainBranch(); // origin's default branch (main when it can't tell)

private:
    int git(const std::vector<std::string>& args, std::string& output);
    bool commitPending(std::string& detail);
    std::string m_directory;
    Runner m_run;
};

// "https://github.com/o/r.git" / "git@github.com:o/r.git" -> "https://github.com/o/r"; blank for another host
std::string githubRepoUrl(const std::string& remote);
// "Some name!" -> "some-name": a branch name part
std::string branchSlug(const std::string& text);

// What the share command prints for a caller in another process (MealKitManager --share / --back-to-main):
//   SHARE <ok|failed|login-needed> branch=<b>   then PR <url> (opened) or LINK <url>, and DETAIL <text>
std::string formatShare(const ShareResult& result);
ShareResult parseShare(const std::string& output);

} // namespace mkmanager
