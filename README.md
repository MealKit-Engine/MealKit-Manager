# MealKit Manager

Hub app for the [MealKit](https://github.com/MealKit-Engine/MealKit) tool family: your projects, the engine versions they use, and the MealKit tools, in one window. Free, MIT.

> **Beta (v0.x).** MealKit is under active development: APIs and file formats may change between versions, and projects are moved forward with the upgrade tool. Feedback and bug reports are welcome.

- **Editor languages** (Settings > General): installs, updates and removes editor language packs from the release index into `<user folder>/languages`.
- **Projects**: recent and favorite projects (the same list the editor keeps), search, create a new project, import a folder, open it in its engine's editor, upgrade it when the engine is newer, show the folder. New Project lists the registry's source modules to add (`new_project.ps1 -Modules`; `--modules a,b` on the command line). A project's modules are managed afterwards in the editor's [Modules] window.
- **Mods**: a project's menu has [Mods...] for the mods of the game itself (`<game data>/<project name>/mods`, `src/AppMods.cpp`; `--mods-dialog <folder>` for screen checks). Not the same as a project's source modules.
- **Settings > Engines**: the engines your projects point to, plus folders you add. Builds an engine's editor when it is missing. Installs engines from the release index (`scripts/install.ps1`: download, SHA-256 check, extract) without building them.
- **Tools**: every MealKit tool of the release index (MkAudio, MkUI, MkRender, ...) and every installed one in one list, each with one button: install (matched to an installed engine), update, or open with the project picked above the cards. Update All, uninstall, and Open with Tool on the selected project (installs first when needed).

The Manager does not link the engine. It talks to it only through files and command lines, so one Manager works with every engine version:

| What | Where |
|---|---|
| recent and favorite projects (shared with the editor) | `%LOCALAPPDATA%\MealKit\recent_projects.txt`, `favorite_projects.txt` |
| engines added in the Manager | `%LOCALAPPDATA%\MealKit\engines.txt` |
| language (`ko`, `en`) and extra tool folders | `%LOCALAPPDATA%\MealKit\editor_settings.txt` (`language`, `toolPath` lines) |
| a project's engine | `mealkit.project`: `engine <folder>`, `engineVersion <version>` |
| an engine | `VERSION`, `build\Editor\bin\MealKitEditor.exe`, `tools\new_project.ps1`, `tools\upgrade_project.ps1` |
| tools | `%LOCALAPPDATA%\MealKit\tools\<tool>\mealkit-tool.txt` |

When the MealKit editor is started without `--project`, it starts an installed Manager (`%LOCALAPPDATA%\MealKit\manager\MealKitManager.exe --engine <that engine>`) instead of its own project manager.

## Build

Windows, Visual Studio 2022 (C++ workload), CMake 3.25+, Ninja:

```bat
build.bat            :: build\windows\bin\MealKitManager.exe + tests
build.bat install    :: also install to %LOCALAPPDATA%\MealKit\manager
```

Linux (Ubuntu): a C++20 compiler, CMake 3.25+, Ninja and PowerShell 7 (`pwsh`); from the MealKit workspace, `.claude/scripts/mk-build.ps1 -Repo MealKit-Manager` builds into `build/linux`. It reads the release index's `linux-x64` entries (`platform` field; an entry without one is `windows-x64`). `pwsh -File scripts/package.ps1` writes `mealkit-manager-<version>-linux-x64.zip`; run from the unzipped folder, the Manager installs itself into `~/.local/share/MealKit/manager` with an application menu entry (`install.ps1 self`; update and `--uninstall` work like on Windows).

Linux packaging: `packaging/aur/mealkit-manager-bin` holds the AUR PKGBUILD for the Linux release zip.

Other platforms: `cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/linux && ctest --test-dir build/linux` (`build/<os>`: `linux`, `macos`).

## Command line

```
MealKitManager [--engine <engine folder>] [--lang ko|en]
MealKitManager --list                                   print engines, projects and tools
MealKitManager [--engine <folder>] --new <Name> --path <folder> [--template arena|empty|empty2d|coop|<sample repo address or folder>]   create a project without a window (empty: engine 0.7.21+; coop, sample repos: engines with samples.lock)
MealKitManager --open <project folder>                  open a project in its engine's editor
MealKitManager (from an unzipped package, SETUP beside it)   install into %LOCALAPPDATA%\MealKit\manager with Start menu + desktop shortcuts, start it
MealKitManager --releases                               engines in the release index (the published one, or MEALKIT_RELEASE_INDEX: url or path)
MealKitManager --get <git address> [--path <location>]  clone a game, add it to the list and install the engine version it needs
MealKitManager --sync <project folder> [--mine <file>]... [--received <file>]...   commit my changes, receive, build the game code, push (the project menu's [Sync]); after "conflicts" run again with a choice per file
MealKitManager --sync-abort <project folder>            give up an open merge
MealKitManager --install-tool <name>                    install or update a tool from the index into %LOCALAPPDATA%\MealKit\tools\<name> (refused while it or the editor runs)
MealKitManager --install-engine <version>               download, check and install one into %LOCALAPPDATA%\MealKit\engines\<version>
MealKitManager --uninstall [--yes]                      remove the installed Manager, its shortcuts and Installed apps entry (engines stay)
MealKitManager --frames N --capture shot.png            draw N frames, save the last one, quit
```

Every action is in one command table: Ctrl+P opens the command palette, F1 lists the shortcuts (click one to change it; kept in `shortcuts.txt` in the app's folder), and `--command <name>` / `--palette <text>` drive them from the command line.

## Working on it

- It doesn't link the engine: it talks to the engine, the editor and the tools only through files and command lines, and calls the engine's own scripts (`tools\new_project.ps1`, `upgrade_project.ps1`, `build.bat`) as they are. A feature those scripts lack is built in the engine first.
- The user folder, tool manifests, module list lines and the live protocol version come from [MealKit-Contract](https://github.com/MealKit-Engine/MealKit-Contract) (`third_party/mkcontract`); change them there and copy a tag in with its `tools/vendor.ps1`.
- Data is in `src/Catalog.*` (no window, under test), running other programs in `src/Job.*`, the screen in `src/App.*`. SDL and Dear ImGui stay at the same versions as MkAudio.
- Contributing: see the [MealKit contributing guide](https://github.com/MealKit-Engine/.github/blob/main/CONTRIBUTING.md).

## Third-party

[SDL3](https://github.com/libsdl-org/SDL) (zlib) and [Dear ImGui](https://github.com/ocornut/imgui) (MIT) in `third_party/`, the same versions as MkAudio (plus Fluent UI System Icons in `third_party/fluent-icons` and Pretendard in `third_party/pretendard`, copied next to the exe).
[mkcontract](https://github.com/MealKit-Engine/MealKit-Contract) (MIT) in `third_party/mkcontract/` reads and writes the shared files in the table above, the same code the MealKit editor uses
(its `docs/CONTRACT.md` is the spec). Update it with that repo's `tools/vendor.ps1 -To third_party/mkcontract`.
[MkKit](https://github.com/MealKit-Engine/MkKit) (MIT) in `third_party/mkkit/` is the suite's theme, widgets, strings and language setting. Change them there and copy a tag in with its `tools/vendor.ps1 -To third_party/mkkit`.

The project list has [Get Game...] (a git address and a folder: `--get`) and a Sync button on every project that lives in a git repository (`--sync`). `--get-dialog` opens the Get Game window for screen checks.

A private repository (or one without push rights) makes `--get`/`--sync` stop with `LOGIN-NEEDED` / `SYNC login-needed` (exit code 6); the screen offers [Sign in to GitHub] (`--login`: `install.ps1 login`, Git Credential Manager's browser sign-in, else `gh auth login`) and runs the action again. `install.ps1 check` reports git too; `install.ps1 setup -Name git|compiler` installs them with winget (the banner's [Install] buttons, Windows). `--login-dialog` is for screen checks.

Big binary files (a game whose `.gitattributes` has `filter=lfs` rules) go through Git LFS, so every PC needs git-lfs (Git for Windows includes it; `install.ps1 check` has an `lfs` line, the banner warns, `--get` and `--sync` stop with a clear message without it, and run `git lfs install --local` themselves). `--get` also pulls the LFS files after the clone. Files marked `lockable` can be locked so two people never edit one: the project menu's [Locks...] window (`--locks-dialog <folder>` for screen checks) lists who holds what and locks/unlocks; the same from a terminal: `--locks <folder>`, `--lockable <folder>`, `--lock <folder> <path>`, `--unlock <folder> <path> [--force]`. Locks live on the git host (GitHub supports them for LFS files); the GitHub LFS quota (1 GB storage, 1 GB bandwidth a month on a free account) is what limits a big game.

A game's change history is the project menu's [History...] window (`--history-dialog <folder>`): the saved steps newest first, the files each one changed, [Restore file] for one file and [Go back to this step] for the whole game. Going back never deletes anything: it commits my unsaved changes first ("Before going back to ..."), then adds a new entry with the old state, so it can be undone the same way; [Sync] shares it. From a terminal: `--history <folder> [<path>] [--limit N]`, `--history-files <folder> <hash>`, `--restore <folder> <hash> [<path>]`.

Review: the project menu's [Share for review...] (`--share <folder> [--title <text>]`, `--share-dialog <folder>` for screen checks) commits my changes, moves them to a branch of their own (`<account>/<title>-<time>`; the main branch here stays where the others left it), pushes it and opens a pull request with `gh` when it is installed and signed in, else prints the link that opens the page for it (`SHARE ok branch=...`, `PR <url>` / `LINK <url>`). On a branch, [Sync] keeps sending to the same branch and pull request. [Back to main] (`--back-to-main <folder>`) commits what is open and returns to the main branch; [Sync] then brings in what was merged.

Settings has a shared build cache: a ccache storage address (`http://host:8080|layout=bazel`, `file:/mnt/team/ccache`, kept as `buildCache` in manager_settings.txt) that every build the Manager starts inherits as `CCACHE_REMOTE_STORAGE` (a value already in the environment wins). Linux/macOS builds use ccache (cmake/MealKit.cmake); MSVC builds on Windows don't, so there it changes nothing.

The header's profile circle (left of Settings) shows the GitHub account git signs in with (its public picture, cached in the user folder; `install.ps1 avatar`) and opens the account window: sign in, sign out (`--logout`, `install.ps1 logout`) and git. `--account-dialog` is for screen checks.
