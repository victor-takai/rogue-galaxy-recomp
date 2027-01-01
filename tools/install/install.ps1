# Rogue Galaxy Recompiled: the installer behind Install.bat.
#
# Builds the game on this PC from the player's own disc image. It downloads
# pinned build tools into toolchain\ (nothing is installed in Windows, and
# each archive must match its SHA-256 below), asks for the disc image, and
# runs `python setup.py install`: verify the image, extract it, build the
# recompiler, recompile, build the game. Everything it writes stays in this
# folder; run it again after a failure and what is done is skipped. The
# folder can be anywhere but in OneDrive or on a network share: a long path,
# or one with spaces or letters of any language, is built through a short
# name for it (short-name.ps1).
#
#   Install.bat                         (or drop the .iso onto it)
#   Install.bat -Iso "D:\Rogue Galaxy (USA).iso"
#   Install.bat -UseToolsOnPath         (developers: the toolchain already on PATH)
#   Install.bat -Yes                    (no questions: a copy is made if the folder cannot hold
#                                        the build, no shortcut is made and the game is not started)
#   Install.bat -Updating               (from Update.bat or "Rogue Galaxy.exe": rebuilds what changed, no
#                                        shortcut question; all of it after a zip unpacked over the folder,
#                                        Update-Unpacked)
#
# Started by a launcher with no window to show in, it opens one
# (launchers.ps1). "Rogue Galaxy.exe" is built as soon as the compiler is
# here, before the game, and offers to run Install.bat while the game is not
# built (Build-Launcher). One install or update runs at a time in a folder
# (Lock-Folder, in launchers.ps1). A game started at the end from
# Install.bat's window closes that window when it closes (Main's end).
#
# Windows PowerShell 5.1, so no newer syntax; plain ASCII, which 5.1 reads
# without a byte order mark.

param(
    [string]$Iso = "",
    [switch]$UseToolsOnPath,
    [switch]$Yes,
    [switch]$Updating
)

$ErrorActionPreference = "Stop"
# The exit code once the game started at the end has closed, with
# RG_CLOSE_WITH_GAME set (Main's end): the batch files then end without
# their pause.
$ClosedWithGame = 10
# Started with no arguments: as a launcher's Play starts it (launchers.ps1).
$NoArguments = ($PSBoundParameters.Count -eq 0)
. (Join-Path $PSScriptRoot "short-name.ps1")
. (Join-Path $PSScriptRoot "launchers.ps1")
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..\..")).Path
# What the build sees: $Root, or its short name (Main sets both).
$BuildRoot = $Root
$ToolDir = Join-Path $Root "toolchain"
# The same, as the player sees it: $ToolDir becomes the short name's.
$ShownToolDir = $ToolDir
$Downloads = Join-Path $ToolDir "downloads"
$System32 = Join-Path $env:SystemRoot "System32"

# The tools the build was tested with (docs/BUILDING.md). A new pin needs
# its archive's SHA-256 from the release page: GitHub shows each asset's.
# The compiler and Python come first: Build-Launcher needs them.
$Tools = @(
    @{ Name = "llvm-mingw"; Label = "LLVM 22.1.8 (llvm-mingw 20260616)"; Exe = "bin\clang.exe"; Ext = ".zip"; MB = 179
       Url = "https://github.com/mstorsjo/llvm-mingw/releases/download/20260616/llvm-mingw-20260616-ucrt-x86_64.zip"
       Sha256 = "b9b68a4d276e16fa25802aaba458e4638f64b3884c290aaccdc2d87083b6ca35" },
    @{ Name = "python"; Label = "Python 3.12.13"; Exe = "python.exe"; Ext = ".tar.gz"; MB = 44
       Url = "https://github.com/astral-sh/python-build-standalone/releases/download/20260807/cpython-3.12.13%2B20260807-x86_64-pc-windows-msvc-install_only.tar.gz"
       Sha256 = "6cf2be701aa7e9470454c9c86285c1bcc1832518d63e39c3e34e9d8ea1cbb99f" },
    @{ Name = "git"; Label = "Git 2.56.0 (MinGit)"; Exe = "cmd\git.exe"; Ext = ".zip"; MB = 38
       Url = "https://github.com/git-for-windows/git/releases/download/v2.56.0.windows.2/MinGit-2.56.0.2-64-bit.zip"
       Sha256 = "da35e72aa21c005a5a0d298cfbae110bc1609a815730ea0dde84b01a1b3cd3be" },
    @{ Name = "cmake"; Label = "CMake 3.31.12"; Exe = "bin\cmake.exe"; Ext = ".zip"; MB = 45
       Url = "https://github.com/Kitware/CMake/releases/download/v3.31.12/cmake-3.31.12-windows-x86_64.zip"
       Sha256 = "0c4baa40f28b3f8225eb3fdf6946c987b4fe901403b4eaf2fbbd9378100aaa0c" },
    @{ Name = "ninja"; Label = "Ninja 1.13.2"; Exe = "ninja.exe"; Ext = ".zip"; MB = 1
       Url = "https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip"
       Sha256 = "07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65" }
)

function Write-Step([string]$Text) {
    Write-Host ""
    Write-Host "== $Text" -ForegroundColor Cyan
}

function Stop-Install([string]$Text) {
    Write-Host ""
    Write-Host $Text -ForegroundColor Red
    exit 1
}

function Confirm-Step([string]$Question) {
    if ($Yes) { return $true }
    $answer = Read-Host "$Question [Y/n]"
    return ($answer -eq "" -or $answer -match "^(y|yes|s|sim)$")
}

# Why this folder cannot hold the game, or "" when it can. A long path, or
# one with spaces or letters of any language, can: the build goes through a
# short name for it (short-name.ps1).
function Get-PathProblem([string]$Path) {
    if ($Path.StartsWith("\\")) { return "it is on a network share" }
    foreach ($cloud in @($env:OneDrive, $env:OneDriveConsumer, $env:OneDriveCommercial)) {
        if ($cloud -and ($Path + "\").StartsWith($cloud.TrimEnd("\") + "\", [StringComparison]::OrdinalIgnoreCase)) {
            return "it is inside OneDrive, which would upload the 10 GB the build writes"
        }
    }
    # The game's runtime passes its folder's path on as narrow text, in the
    # process's code page: UTF-8 by the game's manifest (src\roguegalaxy.manifest)
    # from Windows 10 version 1903 (build 18362) on, the system's code page
    # before it, where a letter that code page lacks stops the game as it
    # starts (2026-11-13: a folder named in Cyrillic and Japanese, code
    # page 1252).
    $ansi = [System.Text.Encoding]::Default
    if ($ansi.GetString($ansi.GetBytes($Path)) -cne $Path -and [Environment]::OSVersion.Version.Build -lt 18362) {
        return "its path has letters this Windows' language settings cannot hold (code page $($ansi.CodePage)), which the game opens only on Windows 10 version 1903 or later"
    }
    return ""
}

function Get-Drive([string]$Path) {
    if ($Path -match "^[A-Za-z]:") { return $Path.Substring(0, 2) }
    return ""
}

# Offers a copy of this folder at a short path and continues the install
# there; returns only when the player says no.
function Move-ToShortPath([string]$Problem) {
    $drive = Get-Drive $Root
    if (-not $drive -or $Problem -match "OneDrive|network") { $drive = $env:SystemDrive }
    $target = "$drive\RogueGalaxy"
    Write-Host ""
    Write-Host "This folder cannot hold the game's build: $Problem." -ForegroundColor Yellow
    Write-Host "  $Root"
    # It is the copy already: nothing to offer.
    if ($Root.TrimEnd("\") -eq $target) { return }
    $script = Join-Path $target "tools\install\install.ps1"
    if (Test-Path -LiteralPath $script) {
        if (-not (Confirm-Step "An earlier copy is in $target. Continue the install there?")) { return }
    } else {
        if ((Test-Path -LiteralPath $target) -and @(Get-ChildItem -LiteralPath $target -Force).Count -gt 0) {
            Stop-Install "Move this folder to a short path without spaces, outside OneDrive, such as $target (which already holds other files), and run Install.bat there."
        }
        if (-not (Confirm-Step "Copy it to $target and install there?")) { return }
        Write-Step "Copying to $target"
        # The install goes on there: this folder's lock is no longer needed,
        # and robocopy cannot read a file held unshared.
        if ($script:InstallLock) { $script:InstallLock.Dispose(); $script:InstallLock = $null }
        # Without this folder's short name: the copy's path needs none.
        & (Join-Path $System32 "robocopy.exe") $Root $target /E /R:1 /W:1 /NFL /NDL /NJH /NJS /NP `
            /XF (Join-Path $Root $ShortNameRecord) | Out-Host
        if ($LASTEXITCODE -ge 8) { Stop-Install "Copying to $target failed (robocopy code $LASTEXITCODE)." }
        Write-Host "Copied. The game will live in $target; this folder can be deleted afterwards."
    }
    $forward = @()
    if ($Iso) { $forward += @("-Iso", $Iso) }
    if ($UseToolsOnPath) { $forward += "-UseToolsOnPath" }
    if ($Yes) { $forward += "-Yes" }
    if ($Updating) { $forward += "-Updating" }
    # This window says where the game lives now: it stays open after the
    # game, as the copy's install would otherwise close it (Main's end).
    Remove-Item -LiteralPath Env:RG_CLOSE_WITH_GAME -ErrorAction SilentlyContinue
    & (Join-Path $System32 "WindowsPowerShell\v1.0\powershell.exe") -NoProfile -ExecutionPolicy Bypass -File $script @forward
    exit $LASTEXITCODE
}

# An antivirus looks at the files just written and holds them meanwhile:
# Windows then refuses to delete or rename them, or to rename the folder
# they are in, which stopped the first install from the internet (unpacking
# MinGit, 2026-10-27; tools are unpacked in place since). So each such step
# tries again for half a minute before it gives up.
function Invoke-Patiently([string]$What, [scriptblock]$Action, [switch]$Optional) {
    for ($try = 1; ; $try++) {
        try { & $Action; return }
        catch {
            if ($try -lt 60) { Start-Sleep -Milliseconds 500; continue }
            if ($Optional) { return }
            Stop-Install ("Windows did not let the installer $What ($($_.Exception.Message)) " +
                "An antivirus may still be looking at the files: wait a minute and run Install.bat again.")
        }
    }
}

function Get-Download([hashtable]$Tool, [string]$File) {
    $part = "$File.part"
    Invoke-Patiently "delete $part" { if (Test-Path -LiteralPath $part) { Remove-Item -LiteralPath $part -Force } }
    $curl = Join-Path $System32 "curl.exe"
    if (Test-Path -LiteralPath $curl) {
        & $curl -L --fail --retry 3 --retry-delay 2 --progress-bar -o $part $Tool.Url
        if ($LASTEXITCODE -ne 0) { Stop-Install "Downloading $($Tool.Label) failed (curl code $LASTEXITCODE). Check the internet connection and run Install.bat again." }
    } else {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        $progress = $ProgressPreference
        $ProgressPreference = "SilentlyContinue"
        try { Invoke-WebRequest -Uri $Tool.Url -OutFile $part -UseBasicParsing }
        catch { Stop-Install "Downloading $($Tool.Label) failed: $($_.Exception.Message)" }
        finally { $ProgressPreference = $progress }
    }
    $hash = (Get-FileHash -LiteralPath $part -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($hash -ne $Tool.Sha256) {
        Invoke-Patiently "delete $part" { Remove-Item -LiteralPath $part -Force } -Optional
        Stop-Install "The download of $($Tool.Label) is not the expected file (its SHA-256 differs). Run Install.bat again; if this repeats, something on this network alters downloads."
    }
    Invoke-Patiently "rename $part" { Move-Item -LiteralPath $part -Destination $File -Force }
}

function Install-Tool([hashtable]$Tool) {
    $dir = Join-Path $ToolDir $Tool.Name
    $stamp = Join-Path $dir ".rg-sha256"
    if ((Test-Path -LiteralPath (Join-Path $dir $Tool.Exe)) -and (Test-Path -LiteralPath $stamp) -and
        ((Get-Content -LiteralPath $stamp -Raw).Trim() -eq $Tool.Sha256)) {
        Write-Host "  $($Tool.Label): ready"
        return
    }
    $file = Join-Path $Downloads ($Tool.Name + $Tool.Ext)
    $have = (Test-Path -LiteralPath $file) -and
        ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant() -eq $Tool.Sha256)
    if (-not $have) {
        Write-Host "  $($Tool.Label): downloading ($($Tool.MB) MB)"
        Get-Download $Tool $file
    }
    Write-Host "  $($Tool.Label): unpacking"
    # Python's archive is a .tar.gz, so tar.exe is needed in any case.
    $tar = Join-Path $System32 "tar.exe"
    if (-not (Test-Path -LiteralPath $tar)) {
        Stop-Install "This Windows has no tar.exe (Windows 10 version 1803 or later has it), needed to unpack $($Tool.Label)."
    }
    # Unpacked in place (see Invoke-Patiently). Archives that hold everything
    # in one folder give what is inside it.
    $names = @(& $tar -tf $file | ForEach-Object { $_ -replace '\\', '/' })
    if ($LASTEXITCODE -ne 0 -or $names.Count -eq 0) { Stop-Install "Unpacking $($Tool.Label) failed: its archive cannot be read." }
    $prefix = ""
    $strip = 0
    while ($true) {
        $deeper = @($names | Where-Object { $_.IndexOf("/", $prefix.Length) -ge 0 })
        if ($deeper.Count -eq 0) { break }
        $next = $deeper[0].Substring(0, $deeper[0].IndexOf("/", $prefix.Length) + 1)
        $outside = @($names | Where-Object { -not ($_ + "/").StartsWith($next) })
        if ($outside.Count -gt 0) { break }
        $prefix = $next
        $strip++
    }
    Invoke-Patiently "delete $dir" { if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force } }
    New-Item -ItemType Directory -Path $dir | Out-Null
    $options = @()
    if ($strip -gt 0) { $options = @("--strip-components=$strip") }
    & $tar -xf $file -C $dir @options
    if ($LASTEXITCODE -ne 0) { Stop-Install "Unpacking $($Tool.Label) failed. If an antivirus is running, it may be holding the files; run Install.bat again." }
    if (-not (Test-Path -LiteralPath (Join-Path $dir $Tool.Exe))) {
        Stop-Install ("$($Tool.Exe) is missing from $($Tool.Label) after unpacking. An antivirus may have removed it: " +
            "restore it from the antivirus's quarantine (or allow the folder $ShownToolDir) and run Install.bat again.")
    }
    Set-Content -LiteralPath $stamp -Value $Tool.Sha256 -Encoding Ascii
    Invoke-Patiently "delete $file" { Remove-Item -LiteralPath $file -Force } -Optional
}

# Builds "Rogue Galaxy.exe" (src\launcher) with the compiler and Python, the
# first tools, before the rest is downloaded; the game's build makes it
# again later. Until then, a launcher that starts the folder's first program
# (QuiverLauncher's Play) would find a build tool's, which does nothing; so
# it finds this one, which offers Install.bat while the game is not built.
# Nothing stops when this fails: the game's build makes it anyway.
function Build-Launcher([string]$Python, [string]$Clang) {
    $out = Join-Path $BuildRoot "Rogue Galaxy.exe"
    if (Test-Path -LiteralPath $out) { return }
    $source = Join-Path $BuildRoot "src\launcher"
    $res = Join-Path $BuildRoot "build\launcher.res"
    # Native programs' error output arrives as error records (see Main).
    $ErrorActionPreference = "Continue"
    try {
        $null = & $Python -I (Join-Path $source "make_resources.py") (Join-Path $source "rogue-galaxy.ico") `
            (Join-Path $source "launcher.manifest") $res 2>&1
        if ($LASTEXITCODE -ne 0) { return }
        $null = & $Clang -O2 -mwindows -static -o $out (Join-Path $source "launcher.c") $res 2>&1
    } catch {
    } finally {
        Remove-Item -LiteralPath $res -Force -ErrorAction SilentlyContinue
        if (-not (Test-Path -LiteralPath $out)) { Write-Host "  Rogue Galaxy.exe: not built yet; the game's build makes it" }
    }
}

# A release's zip unpacked over this folder (QuiverLauncher's update, or a
# zip unpacked by hand; launchers.ps1), once for each archive: what the code
# folders hold beyond the archive's FILES goes, as Update.bat does, since the
# build would still take it by pattern (src\*.cpp, patches\ps2recomp\*.patch,
# the framework's own globs). Kept: Python's caches, the patch stamp and the
# files this version's patches create, which framework_patches.cmake removes
# itself when the framework is back unpatched (an unpack leaves it so). Then
# every file of the archive gets now's date: an unpack gives them the zip's,
# a day before their commit (tools/release/source_zip.py), which may be
# older than the build, so a changed file would not be built again, and the
# whole game is built again. Whoever wrote the files: 0.3.0's Update.bat,
# which wrote only those that changed, dated now, leaves no record either,
# so its update is built whole too, once. Nothing is touched while a file
# FILES lists is missing: the unpack did not finish. Through $BuildRoot, for
# the framework's deepest paths. True when a game built before is built again.
$CodeFolders = @("src", "patches", "config", "cmake", "tools", "docs", "debug", "thirdparty")
function Update-Unpacked {
    if (-not (Test-UnpackPending $Root)) { return $false }
    # A first install has nothing to say here.
    $built = Test-Path -LiteralPath (Join-Path $Root "build\game\src\roguegalaxy.exe")
    # "E:\" at a drive's root: the paths below it start one character later.
    $rootLength = $BuildRoot.TrimEnd("\").Length + 1
    # As source_zip.py writes it: UTF-8, which 5.1 would read as ANSI.
    $listed = @(Get-Content -LiteralPath (Join-Path $BuildRoot "FILES") -Encoding UTF8 | Where-Object { $_ })
    # An unpack cut short leaves some of the new files out, or the old FILES
    # beside them; what it left would be deleted below as stale.
    $missing = @($listed | Where-Object { -not (Test-Path -LiteralPath (Join-Path $BuildRoot $_.Replace("/", "\")) -PathType Leaf) })
    if ($missing.Count -gt 0) {
        Stop-Install ("$($missing.Count) of the files this version lists in FILES are missing, such as $($missing[0]): " +
            "its zip was not unpacked whole. Unpack it over this folder again (in QuiverLauncher, update the game " +
            "again), then run Install.bat. Nothing was changed.")
    }
    $keep = @{}
    foreach ($name in $listed) { $keep[$name.Replace("/", "\").ToLowerInvariant()] = $true }
    $keep["thirdparty\ps2recomp\.rg-patches-applied"] = $true
    foreach ($name in $listed) {
        if ($name -notmatch "^patches/ps2recomp/[^/]+\.patch$") { continue }
        $patch = Join-Path $BuildRoot $name.Replace("/", "\")
        if (-not (Test-Path -LiteralPath $patch -PathType Leaf)) { continue }
        $previous = ""
        foreach ($line in [System.IO.File]::ReadAllLines($patch)) {
            if ($previous -eq "--- /dev/null" -and $line.StartsWith("+++ b/")) {
                $keep[("thirdparty\PS2Recomp\" + $line.Substring(6).Trim().Replace("/", "\")).ToLowerInvariant()] = $true
            }
            $previous = $line
        }
    }
    $removed = @()
    foreach ($folder in $CodeFolders) {
        $dir = Join-Path $BuildRoot $folder
        if (-not (Test-Path -LiteralPath $dir)) { continue }
        foreach ($file in @(Get-ChildItem -LiteralPath $dir -File -Recurse -Force)) {
            $relative = $file.FullName.Substring($rootLength)
            if ($keep.ContainsKey($relative.ToLowerInvariant())) { continue }
            if ($relative -match "\\__pycache__\\|\.pyc$|(^|\\)\.git(\\|$)") { continue }
            Invoke-Patiently "delete $relative" { Remove-Item -LiteralPath $file.FullName -Force }
            $removed += $relative
        }
    }
    $now = [DateTime]::UtcNow
    $dated = 0
    foreach ($name in $listed) {
        $path = Join-Path $BuildRoot $name.Replace("/", "\")
        # Opened for writing to be dated: not while read-only, and an
        # antivirus may hold it (Invoke-Patiently).
        Invoke-Patiently "date $name" {
            $item = Get-Item -LiteralPath $path -Force
            if ($item.IsReadOnly) { $item.IsReadOnly = $false }
            [System.IO.File]::SetLastWriteTimeUtc($path, $now)
        }
        $dated++
    }
    if ($built) {
        Write-Step "The new version's files, unpacked over the old ones"
    } elseif ($removed.Count -gt 0) {
        Write-Step "The new version's files"
    }
    if ($removed.Count -gt 0) {
        Write-Host "  $($removed.Count) file(s) this version no longer has, removed:"
        foreach ($name in $removed) { Write-Host "    $name" }
    }
    if ($built) { Write-Host "  $dated file(s) given today's date, so that the build takes them all" }
    Set-UnpackStamp $Root
    return $built
}

# The build sees these tools and Windows only: compilers, Python or CMake
# settings installed for other projects change what it does.
function Set-BuildEnvironment {
    if (-not $UseToolsOnPath) {
        $env:PATH = (@(
            (Join-Path $ToolDir "llvm-mingw\bin"),
            (Join-Path $ToolDir "cmake\bin"),
            (Join-Path $ToolDir "ninja"),
            (Join-Path $ToolDir "python"),
            (Join-Path $ToolDir "git\cmd"),
            $System32,
            $env:SystemRoot,
            (Join-Path $System32 "Wbem"),
            (Join-Path $System32 "WindowsPowerShell\v1.0")
        ) -join ";")
    }
    foreach ($name in @("CC", "CXX", "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS", "CPATH", "C_INCLUDE_PATH",
                        "CPLUS_INCLUDE_PATH", "LIBRARY_PATH", "INCLUDE", "LIB", "CMAKE_GENERATOR",
                        "CMAKE_GENERATOR_PLATFORM", "CMAKE_GENERATOR_TOOLSET", "CMAKE_PREFIX_PATH",
                        "CMAKE_TOOLCHAIN_FILE", "PYTHONHOME", "PYTHONPATH", "PYTHONSTARTUP", "SDL3_DIR", "ZLIB_ROOT")) {
        Remove-Item -LiteralPath "Env:$name" -ErrorAction SilentlyContinue
    }
    $env:PYTHONUTF8 = "1"
    $env:PYTHONUNBUFFERED = "1"
    # The dependency clones (SDL3's) check out at fixed tags, and may
    # check out deep paths (a file in toml11's json submodule once passed
    # Windows' old limit; patch 0042 fetches toml11 as an archive, without
    # its submodules).
    $env:GIT_CONFIG_COUNT = "3"
    $env:GIT_CONFIG_KEY_0 = "core.longpaths"
    $env:GIT_CONFIG_VALUE_0 = "true"
    $env:GIT_CONFIG_KEY_1 = "safe.directory"
    $env:GIT_CONFIG_VALUE_1 = "*"
    $env:GIT_CONFIG_KEY_2 = "advice.detachedHead"
    $env:GIT_CONFIG_VALUE_2 = "false"
}

function Select-DiscImage {
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = New-Object System.Windows.Forms.OpenFileDialog
    $dialog.Title = "Choose your Rogue Galaxy (USA) disc image"
    $dialog.Filter = "Disc images (*.iso)|*.iso|All files (*.*)|*.*"
    $owner = New-Object System.Windows.Forms.Form
    $owner.TopMost = $true
    try {
        if ($dialog.ShowDialog($owner) -eq [System.Windows.Forms.DialogResult]::OK) { return $dialog.FileName }
    } finally {
        $owner.Dispose()
    }
    return ""
}

function Main {
    if ($NoArguments) {
        $code = Invoke-OwnWindow (Join-Path $Root "Install.bat")
        if ($null -ne $code) { exit $code }
    }
    try { [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false) } catch { }
    $version = "?"
    $project = Get-Content -LiteralPath (Join-Path $Root "CMakeLists.txt") -Raw -ErrorAction SilentlyContinue
    if ($project -match "VERSION\s+(\d+\.\d+\.\d+)") { $version = $Matches[1] }
    $Host.UI.RawUI.WindowTitle = "Rogue Galaxy Recompiled $version installer"
    Write-Host "Rogue Galaxy Recompiled $version installer" -ForegroundColor Green
    Write-Host "Builds the game on this PC from your own disc image. Everything goes into this folder:"
    Write-Host "  $Root"

    if (-not (Test-Path -LiteralPath (Join-Path $Root "setup.py"))) {
        Stop-Install "setup.py is not beside Install.bat. Extract the whole zip first, then run Install.bat from the extracted folder."
    }
    if (-not [Environment]::Is64BitOperatingSystem) { Stop-Install "The game needs 64-bit Windows 10 or later." }

    $problem = Get-PathProblem $Root
    if ($problem) {
        Move-ToShortPath $problem
        Stop-Install "Move this folder to a folder such as C:\RogueGalaxy and run Install.bat there."
    }
    $script:InstallLock = Lock-Folder $Root
    if ($script:InstallLock -is [string]) {
        Stop-Install "An install or update is already running in this folder, in another window. Let it end there."
    }

    $hashes = Get-Content -LiteralPath (Join-Path $Root "config\SCUS_974.90\hashes.json") -Raw | ConvertFrom-Json
    $extracted = (Test-Path -LiteralPath (Join-Path $Root "disc\manifest.json")) -and
        (Test-Path -LiteralPath (Join-Path $Root "disc\$($hashes.elf)"))
    $needGB = 9
    if (-not $extracted) { $needGB += 7 }
    $freeGB = [math]::Floor((New-Object System.IO.DriveInfo((Get-Drive $Root))).AvailableFreeSpace / 1GB)
    if ($freeGB -lt $needGB) {
        Stop-Install "The drive has $freeGB GB free; the install needs about $needGB GB. Free some space or move this folder to another drive."
    }

    if ($extracted -and $Iso) {
        Write-Host ""
        Write-Host "disc\ already holds the extracted disc, so $Iso is not used (delete disc\manifest.json to extract it instead)."
    }
    if (-not $extracted) {
        Write-Step "Your disc image"
        while ($true) {
            if (-not $Iso) {
                Write-Host "Choose the image of your Rogue Galaxy disc (USA, SCUS-97490) in the window that opens."
                $Iso = Select-DiscImage
                if (-not $Iso) { Stop-Install "No disc image chosen. Run Install.bat again when you have it." }
            }
            if (-not (Test-Path -LiteralPath $Iso -PathType Leaf)) { Stop-Install "There is no file $Iso." }
            $size = (Get-Item -LiteralPath $Iso).Length
            if ($size -eq $hashes.iso.size) { break }
            Write-Host ("$Iso is not the disc this project supports: the USA disc image is $($hashes.iso.size) bytes " +
                "(Redump's ""$($hashes.iso.name)""), this file is $size.") -ForegroundColor Yellow
            if ($Yes -or -not (Confirm-Step "Choose another file?")) { Stop-Install "No supported disc image chosen." }
            $Iso = ""
        }
        Write-Host "  $Iso"
    }

    # From here the build tools see the folder as $BuildRoot: its short name
    # when it needs one, made now and removed when the build ends, however
    # it ends (Stop-Install's exit runs the finally below too).
    $shortName = ""
    if (Test-NeedsShortName $Root) {
        $shortName = Use-ShortName $Root
        if (-not $shortName) {
            Move-ToShortPath "its path is long or has spaces, symbols or letters other than A-Z, and Windows did not let the installer make $(Get-ShortName $Root), the short name the build tools would see it by"
            Stop-Install "Move this folder to a short path without spaces, such as C:\RogueGalaxy, and run Install.bat there."
        }
        $script:BuildRoot = $shortName
        $script:ToolDir = Join-Path $BuildRoot "toolchain"
        $script:Downloads = Join-Path $ToolDir "downloads"
    }
    try {
        if ($shortName) {
            Write-Host ""
            Write-Host "The build tools see this folder by a short name while they run, ${shortName}:"
            Write-Host "it leads to this folder, nothing is copied, and it is removed afterwards."
        }
        # The revision these files are, read before they are built: once
        # "Rogue Galaxy.exe" has handed over to this window, QuiverLauncher
        # counts the game as closed and may unpack another zip meanwhile.
        $buildingRevision = ""
        $revisionFile = Join-Path $Root "REVISION"
        if (Test-Path -LiteralPath $revisionFile -PathType Leaf) {
            $buildingRevision = ([string](Get-Content -LiteralPath $revisionFile -TotalCount 1)).Trim()
        }
        $overOld = Update-Unpacked
        Write-Step "Build tools"
        # Before the tools run: Build-Launcher's compiler too.
        Set-BuildEnvironment
        if ($UseToolsOnPath) {
            foreach ($name in @("git", "python", "cmake", "ninja", "clang", "clang++")) {
                if (-not (Get-Command $name -ErrorAction SilentlyContinue)) { Stop-Install "-UseToolsOnPath: $name is not on PATH." }
            }
            $python = (Get-Command python).Source
            # Windows' own python.exe may be the Store's stand-in.
            & $python -c "import sys; sys.exit(sys.version_info < (3, 11))"
            if ($LASTEXITCODE -ne 0) { Stop-Install "-UseToolsOnPath: $python is not Python 3.11 or later." }
            Write-Host "  using the tools on PATH"
        } else {
            Write-Host "Downloaded into $ShownToolDir; nothing is installed in Windows."
            New-Item -ItemType Directory -Force -Path $Downloads | Out-Null
            foreach ($tool in $Tools) {
                Install-Tool $tool
                if ($tool.Name -eq "python") {
                    Build-Launcher (Join-Path $ToolDir "python\python.exe") (Join-Path $ToolDir "llvm-mingw\bin\clang.exe")
                }
            }
            Invoke-Patiently "delete $Downloads" { if (Test-Path -LiteralPath $Downloads) { Remove-Item -LiteralPath $Downloads -Recurse -Force } } -Optional
            $python = Join-Path $ToolDir "python\python.exe"
        }

        if (-not (Test-Path -LiteralPath (Join-Path $Root "thirdparty\PS2Recomp\CMakeLists.txt")) -or
            -not (Test-Path -LiteralPath (Join-Path $Root "thirdparty\imgui\imgui.h"))) {
            if (-not (Test-Path -LiteralPath (Join-Path $Root ".git"))) {
                Stop-Install ("thirdparty\PS2Recomp or thirdparty\imgui is empty. GitHub's ""Source code"" download leaves them out: " +
                    "download RogueGalaxy-$version.zip from the release page instead.")
            }
            Write-Step "The framework's source (git submodules)"
            & git -C $BuildRoot submodule update --init --recursive
            if ($LASTEXITCODE -ne 0) { Stop-Install "Fetching the git submodules failed." }
        }

        if ($overOld) {
            Write-Step "Building the new version"
            Write-Host "Its files were unpacked over the old ones, so the whole game is built again: about as long as the first install."
        } elseif ($Updating) {
            Write-Step "Rebuilding what changed"
            Write-Host "A few minutes when little changed; as long as the first install when the new version changed how the game's code is translated."
        } else {
            Write-Step "Building the game"
            Write-Host "This takes about 20 minutes on a fast PC, up to an hour on a slower one; it can be left alone."
        }
        Write-Host "Clicking inside this window pauses it (the title then starts with ""Select""); press Esc to go on."
        Write-Host "Everything shown here also goes to install.log."
        $log = Join-Path $Root "install.log"
        $arguments = @("-u", (Join-Path $BuildRoot "setup.py"), "install")
        if ($Iso -and -not $extracted) { $arguments += @("--iso", $Iso) }
        $writer = New-Object System.IO.StreamWriter($log, $false, (New-Object System.Text.UTF8Encoding($false)))
        $writer.AutoFlush = $true
        # Native programs' error output arrives as error records; with "Stop" the
        # first of them would end the script.
        $ErrorActionPreference = "Continue"
        Push-Location -LiteralPath $BuildRoot
        try {
            & $python @arguments 2>&1 | ForEach-Object {
                $line = "$_"
                $writer.WriteLine($line)
                Write-Host $line
            }
            $code = $LASTEXITCODE
        } finally {
            Pop-Location
            $writer.Close()
        }
        $ErrorActionPreference = "Stop"
        $game = Join-Path $Root "Rogue Galaxy.exe"
        # The launcher is there early (Build-Launcher): the game itself says
        # the build went through.
        if ($code -ne 0 -or -not (Test-Path -LiteralPath $game) -or
            -not (Test-Path -LiteralPath (Join-Path $Root "build\game\src\roguegalaxy.exe"))) {
            $hint = ""
            $text = Get-Content -LiteralPath $log -Raw
            if ($text -match "is different than the directory") {
                # CMake's words for a build folder made in another place
                # (setup.py's drop_moved sees to build\tools and build\game).
                $hint = " This folder was moved or copied after it was built: delete $(Join-Path $Root 'build\tools') and $(Join-Path $Root 'build\game')."
            } elseif ($text -match "cannot take .+ out of the way") {
                # setup.py's own message, just above, says what to do.
            } elseif ($text -match "No such file or directory|is not recognized|Access is denied") {
                $hint = " A build tool went missing or was blocked: an antivirus may have quarantined it (restore it, or allow $ShownToolDir)."
            }
            Stop-Install "The install stopped (code $code).$hint The full output is in $log. Run Install.bat again to continue from where it stopped."
        }
        # The revision built, for "Rogue Galaxy.exe" and Update.bat: a
        # release's zip unpacked over the folder names another one in
        # REVISION until it is built (launchers.ps1). A git checkout has none.
        if ($buildingRevision) {
            [System.IO.File]::WriteAllText((Join-Path $Root "build\installed-revision"), "$buildingRevision`n")
        }
        # After the record above: a window closed during the download leaves a
        # game that is built.
        $pictures = Get-HdPictures $python $BuildRoot $log
    } finally {
        Remove-ShortName $shortName
    }
    # Built: the game this script may start below must not find the lock.
    if ($script:InstallLock) { $script:InstallLock.Dispose(); $script:InstallLock = $null }

    Write-Step "Done"
    Write-Host "The game is $game"
    if (-not $pictures) {
        Write-Host "Its HD pictures could not be downloaded: run Install.bat again to get them." -ForegroundColor Yellow
    }
    # Install-European.bat's or Install-Undub.bat's own work, still to do
    # (Invoke-InstallFirst): said again here, as the window may close with
    # the game. Not passed on to it.
    if ($env:RG_INSTALL_THEN) {
        Write-Host $env:RG_INSTALL_THEN -ForegroundColor Yellow
        Remove-Item -LiteralPath Env:RG_INSTALL_THEN
    }
    if (-not $Yes -and -not $Updating -and -not $overOld -and (Confirm-Step "Put a shortcut to it on the desktop?")) {
        $shell = New-Object -ComObject WScript.Shell
        $link = $shell.CreateShortcut((Join-Path ([Environment]::GetFolderPath("Desktop")) "Rogue Galaxy.lnk"))
        $link.TargetPath = $game
        $link.WorkingDirectory = $Root
        $link.IconLocation = "$game,0"
        $link.Save()
        Write-Host "  shortcut made"
    }
    if (-not $Yes -and (Confirm-Step "Start the game now?")) {
        # The batch file's window then closes with the game, with nothing
        # left to read in it: a launcher such as QuiverLauncher counts the
        # game as running while it is open (RG_CLOSE_WITH_GAME, set by
        # Install.bat and the batch files that install the game first). Asked
        # for by the batch file, as the scripts that run this one themselves
        # take any code but 0 for a failure: update.ps1, 0.3.0's among them.
        # Not passed on to the game, nor to what it starts.
        $waitForGame = ($env:RG_CLOSE_WITH_GAME -eq "1")
        Remove-Item -LiteralPath Env:RG_CLOSE_WITH_GAME -ErrorAction SilentlyContinue
        $started = Start-Process -FilePath $game -WorkingDirectory $Root -PassThru
        if ($waitForGame) {
            Write-Host "Waiting for the game to close; this window closes with it."
            # Only "Rogue Galaxy.exe", which waits for the game itself.
            $null = $started.Handle
            $started.WaitForExit()
            exit $ClosedWithGame
        }
    }
}

# Dot-sourced (tests), only the functions.
if ($MyInvocation.InvocationName -ne ".") { Main }
