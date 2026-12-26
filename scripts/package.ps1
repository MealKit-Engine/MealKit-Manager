# Packs MkManager as the one download users get (engine ROADMAP R2, docs/DECISIONS.md "Users download only MkManager"):
#   scripts\package.ps1 [-Out <folder>]        (after build.bat)
# Writes <Out>\mkmanager-<version>-windows-x64.zip (linux-x64 on Linux, PowerShell 7): MkManager.exe (MkManager), the icon font, install.ps1, LICENSE and SETUP.
# On Linux "installs itself" puts the Manager in ~/.local/share/MealKit/manager with an application menu entry (icon MkManager.png beside the exe; no desktop icon).
# Unzipped and run, the exe sees SETUP, installs itself into %LOCALAPPDATA%\MealKit\manager with a Start menu and a desktop
# shortcut (install.ps1 self) and starts the installed copy. Prints the zip's size and SHA-256.
param([string]$Out = "")
$ErrorActionPreference = "Stop"
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
if (-not $Out) { $Out = Join-Path $repo "build\package" }
$onLinux = ($PSVersionTable.PSVersion.Major -ge 6) -and $IsLinux
$platform = if ($onLinux) { "linux-x64" } else { "windows-x64" }
if ($onLinux -and (& uname -m) -ne "x86_64") { Write-Host "[MkManager] only x86_64 Linux is packaged"; exit 1 }
$build = if ($onLinux) { Join-Path $repo "build/linux/bin" } else { Join-Path $repo "build\windows\bin" }
$exe = Join-Path $build $(if ($onLinux) { "MkManager" } else { "MkManager.exe" })
if (-not (Test-Path $exe)) { Write-Host "[MkManager] $exe not found. Build first (build.bat, or mk-build.ps1 on Linux)."; exit 1 }
$version = (& $exe --version | Out-String).Trim() -replace '^MkManager\s+', ''
if ($version -notmatch '^\d+\.\d+\.\d+$') { Write-Host "[MkManager] unexpected --version output: $version"; exit 1 }

$stage = Join-Path $Out "mkmanager-$version"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item $exe $stage
Copy-Item $exe (Join-Path $stage ((Split-Path $exe -Leaf) -replace '^MkManager', 'MealKitManager')) # a Manager before 0.8 updates itself with the file of its own name; that copy then takes the new one (main.cpp)
Copy-Item (Join-Path $repo "third_party/fluent-icons/FluentSystemIcons-Regular.ttf") $stage # the icon font is loaded from beside the exe
foreach ($font in "Pretendard-Regular.ttf", "Pretendard-SemiBold.ttf") { Copy-Item (Join-Path $repo "third_party/pretendard/$font") $stage } # the UI font, too
Copy-Item (Join-Path $repo "third_party/pretendard/LICENSE") (Join-Path $stage "Pretendard-OFL.txt")
if ($onLinux) { Copy-Item (Join-Path $repo "res/MkManager.png") $stage } # the .desktop entry's icon
Copy-Item (Join-Path $repo "scripts/install.ps1") $stage
Copy-Item (Join-Path $repo "LICENSE") $stage
[IO.File]::WriteAllText((Join-Path $stage "SETUP"), "Run $(Split-Path $exe -Leaf) to install MkManager.`n")

$zip = Join-Path $Out "mkmanager-$version-$platform.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip, [IO.Compression.CompressionLevel]::Optimal, $false)
Write-Host "[MkManager] $zip"
Write-Host "size $((Get-Item $zip).Length)"
Write-Host "sha256 $((Get-FileHash $zip -Algorithm SHA256).Hash.ToLower())"
exit 0
