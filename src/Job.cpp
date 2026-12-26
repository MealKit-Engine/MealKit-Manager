#include "Job.h"

#include <SDL3/SDL.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <signal.h>
#endif

namespace mkmanager {
namespace {

std::vector<const char*> argv(const std::vector<std::string>& args) {
    std::vector<const char*> out;
    for (const std::string& a : args) out.push_back(a.c_str());
    out.push_back(nullptr);
    return out;
}

} // namespace

double Job::seconds() const { return static_cast<double>(SDL_GetTicks() - m_startTicks) / 1000.0; }

Job::~Job() {
    if (m_thread.joinable()) m_thread.join();
}

bool Job::start(const std::string& label, std::vector<std::string> args) {
    if (m_running.load()) return false;
    if (m_thread.joinable()) m_thread.join();
    m_label = label;
    m_startTicks = SDL_GetTicks();
    m_output.clear();
    m_exitCode = 0;
    m_finished = false;
    m_running = true;
    m_thread = std::thread([this, args = std::move(args)] {
        m_exitCode = runProcess(args, m_output);
        m_finished = true;
        m_running = false;
        SDL_Event wake{};
        wake.type = SDL_EVENT_USER; // an idle window redraws and sees the result without a mouse move
        SDL_PushEvent(&wake);
    });
    return true;
}

int runProcess(const std::vector<std::string>& args, std::string& output) {
    output.clear();
    const std::vector<const char*> list = argv(args);
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(list.data()));
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
#ifdef _WIN32
    // Without a console window. Windows only: elsewhere SDL can't read a background process's exit code
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
#endif
    SDL_Process* process = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!process) {
        output = std::string("Cannot start ") + args[0] + ": " + SDL_GetError();
        return -1;
    }
    size_t size = 0;
    int code = 0;
    if (char* text = static_cast<char*>(SDL_ReadProcess(process, &size, nullptr))) {
        output.assign(text, size);
        SDL_free(text);
    }
    SDL_WaitProcess(process, true, &code); // after the read: for a background process SDL gives 0 to the wait that sees the end, and the real code to the next one
    SDL_DestroyProcess(process);
    return code;
}

bool Job::takeFinished() {
    if (!m_finished.load() || m_running.load()) return false;
    m_finished = false;
    if (m_thread.joinable()) m_thread.join();
    return true;
}

bool launchDetached(const std::vector<std::string>& args, std::string& error) {
    const std::vector<const char*> list = argv(args);
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(list.data()));
    // Background: on Linux the program is adopted by init, so it leaves no zombie when it exits while this one still runs
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process* process = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!process) {
        error = SDL_GetError();
        return false;
    }
    SDL_DestroyProcess(process); // the process keeps running
    return true;
}

bool processAlive(unsigned pid) {
    if (pid == 0) return false;
#ifdef _WIN32
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(process, &code) && code == STILL_ACTIVE;
    CloseHandle(process);
    return alive;
#else
    return kill(static_cast<pid_t>(pid), 0) == 0;
#endif
}

std::vector<std::string> powershellArgs(const std::string& script, const std::vector<std::string>& args) {
    #ifdef _WIN32
    std::vector<std::string> out = {"powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script};
#else
    std::vector<std::string> out = {"pwsh", "-NoProfile", "-File", script};
#endif
    out.insert(out.end(), args.begin(), args.end());
    return out;
}

} // namespace mkmanager
