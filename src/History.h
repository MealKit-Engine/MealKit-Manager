#pragma once

// A game repository's change history and going back to an earlier state (the project menu's [History...]), for people who don't use git.
// Going back never deletes history: it makes a new commit with the old state, so it can be undone the same way. No window, no SDL.
#include "Sync.h"

#include <string>
#include <vector>

namespace mkmanager {

struct HistoryEntry {
    std::string hash;    // short
    std::string date;    // "2026-12-15 14:03"
    std::string author;
    std::string subject;
};

struct HistoryChange {
    char status = 'M'; // A added, M changed, D deleted
    std::string path;
};

class History {
public:
    History(std::string directory, Runner run) : m_directory(std::move(directory)), m_run(std::move(run)) {}
    // Newest first; with a path, only the commits that touched it
    bool list(int limit, const std::string& path, std::vector<HistoryEntry>& entries, std::string& error);
    // Files a commit changed
    bool changes(const std::string& hash, std::vector<HistoryChange>& files, std::string& error);
    // The project (path empty) or one file as it was at `hash`, as a new commit. My uncommitted changes are committed first so nothing is lost
    bool restore(const std::string& hash, const std::string& path, std::string& error);

private:
    int git(const std::vector<std::string>& args, std::string& output);
    std::string m_directory;
    Runner m_run;
};

// What the history command prints for a caller in another process (MealKitManager --history / --history-files)
//   COMMIT<TAB>hash<TAB>date<TAB>author<TAB>subject        FILE<TAB>A|M|D<TAB>path
std::string formatHistory(const std::vector<HistoryEntry>& entries);
std::vector<HistoryEntry> parseHistoryLines(const std::string& output);
std::string formatChanges(const std::vector<HistoryChange>& files);
std::vector<HistoryChange> parseChangeLines(const std::string& output);

} // namespace mkmanager
