# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
<#
.SYNOPSIS
    Configure, build and test OpenMOO2 on Windows (MSVC + Ninja + vcpkg), one command.

.DESCRIPTION
    Loads the Visual Studio C++ environment (Build Tools with the C++ x64 workload, found with vswhere), bootstraps
    vcpkg in local\tools\vcpkg if needed and keeps all caches inside the repository (local\cache; in a git worktree
    those of the main tree, override: OPENMOO2_LOCAL_DIR). Build output goes to local\build\<preset>. Adapted from OpenA4.

.EXAMPLE
    .\build.ps1                          # configure + build + test, preset windows-debug
    .\build.ps1 build -Preset windows-release
    .\build.ps1 test -Preset windows-asan
    .\build.ps1 -BuildDir local\build\agent-x   # own build folder (parallel builds)
    .\build.ps1 clean
#>
[CmdletBinding()]
param(
    [ValidateSet('all', 'configure', 'build', 'test', 'clean')][string]$Action = 'all',
    [ValidateSet('windows-debug', 'windows-release', 'windows-checked', 'windows-debug-fast', 'windows-asan')][string]$Preset = 'windows-debug',
    # Separate build folder, relative to the repo root or absolute (default local\build\<preset>)
    [string]$BuildDir,
    # Only this target of the build, with what it needs (cmake --build --target); default: everything
    [string]$Target,
    # Only the tests whose name matches this regular expression (ctest -R)
    [string]$TestRegex
)
$ErrorActionPreference = 'Stop'
$Repo = $PSScriptRoot

# Keep the PC usable: lower priority (children inherit it) and cap the parallelism. Default jobs = max(2, logical
# cores / 4); OPENMOO2_JOBS overrides; CI (env CI set) keeps full speed.
if (-not $env:CI) {
    try { (Get-Process -Id $PID).PriorityClass = 'BelowNormal' } catch { Write-Warning "cannot lower the priority: $_" }
    $jobs = 0
    if (-not [int]::TryParse([string]$env:OPENMOO2_JOBS, [ref]$jobs) -or $jobs -lt 1) {
        $jobs = [Math]::Max(2, [int]([Environment]::ProcessorCount / 4))
    }
    $env:CMAKE_BUILD_PARALLEL_LEVEL = "$jobs"
    $env:CTEST_PARALLEL_LEVEL = "$jobs"
    $env:VCPKG_MAX_CONCURRENCY = "$jobs"
    Write-Verbose "BelowNormal priority, $jobs jobs"
} elseif (-not $env:CTEST_PARALLEL_LEVEL) {
    $env:CTEST_PARALLEL_LEVEL = "$([Environment]::ProcessorCount)"
}

# Tools and caches (vcpkg, downloads, binary cache) are shared: in a linked git worktree they come from the main
# working tree's local\. Build output stays per worktree.
function Get-LocalDir {
    if ($env:OPENMOO2_LOCAL_DIR) { return [IO.Path]::GetFullPath($env:OPENMOO2_LOCAL_DIR) }
    $ErrorActionPreference = 'Continue'  # in this function only: Windows PowerShell 5.1 stops at the error text of git otherwise
    $common = & git -C $Repo rev-parse --path-format=absolute --git-common-dir 2>$null
    if ($LASTEXITCODE -eq 0 -and $common) {
        $main = Split-Path -Parent ([string]$common).Trim()
        return [IO.Path]::GetFullPath((Join-Path $main 'local'))
    }
    Write-Warning 'git-common-dir not available, using local\ of this folder'
    return Join-Path $Repo 'local'
}
$Local = Get-LocalDir
Write-Verbose "tools/cache dir: $Local"

# Runs a program and stops the script when it fails.
function Invoke-Step([string]$exe, [string[]]$argv) {
    Write-Verbose "$exe $($argv -join ' ')"
    & $exe @argv
    if ($LASTEXITCODE -ne 0) { throw "$exe $($argv[0]) failed with exit code $LASTEXITCODE" }
}

# Takes over the lines NAME=VALUE that `set` prints. A line with an empty value is left alone: Windows PowerShell 5.1
# removes a variable that is set to nothing, and git then fails on an empty GIT_CONFIG_VALUE_n (#1935).
function Set-VsVariables([string[]]$lines) {
    foreach ($l in $lines) { if ($l -match '^([^=]+)=(.+)$') { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] } }
}

# What to say before the build about a tools/cache folder with a long path, or nothing. The libraries of vcpkg put deep
# trees below it and Windows programs stop at 260 characters; 60 leaves them 200 (#1935).
function Get-LongFolderWarning([string]$dir) {
    if ($dir.Length -le 60) { return }
    "the folder for tools and caches has a long path ($($dir.Length) characters: $dir); the libraries of vcpkg may not " +
    "build below more than 60. Set OPENMOO2_LOCAL_DIR to a short folder, for example C:\om2local; see docs/building.md"
}

# Takes over the environment of vcvars64.bat, unless this shell has it already.
function Import-VsEnvironment {
    if ($env:VSCMD_VER) { Write-Verbose "VS environment already loaded ($env:VSCMD_VER)"; return }
    $installer = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer'
    $vswhere = Join-Path $installer 'vswhere.exe'
    if (-not (Test-Path $vswhere)) {
        throw "Visual Studio Build Tools not found: $vswhere is missing. Install the Build Tools with the C++ x64 workload; see docs/building.md"
    }
    # vcvars64.bat calls vswhere.exe by name, so its folder must be on PATH.
    if (($env:PATH -split ';') -notcontains $installer) { $env:PATH = "$installer;$env:PATH" }
    $vs = & $vswhere -products * -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'No Visual Studio installation with the C++ x64 tools found; see docs/building.md' }
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    Write-Verbose "loading $vcvars"
    $lines = cmd /c "`"$vcvars`" >nul && set"
    if ($LASTEXITCODE -ne 0) { throw "vcvars64.bat failed ($LASTEXITCODE)" }
    Set-VsVariables $lines
}

# Brings an older clone of vcpkg to the commit that vcpkg.json names (builtin-baseline): vcpkg never fetches by itself. Its program belongs
# to the scripts of that commit, so it is made anew. A clone that stands on the commit or later stays as it is. The files count, not what
# git knows: an update may have stopped halfway.
function Update-Vcpkg([string]$vcpkg, [string]$commit) {
    $ErrorActionPreference = 'Continue'  # in this function only: Windows PowerShell 5.1 stops at the error text of git otherwise
    & git -C $vcpkg merge-base --is-ancestor $commit HEAD 2>$null
    if ($LASTEXITCODE -eq 0) { return }
    Write-Host "vcpkg in $vcpkg is older than commit $commit of vcpkg.json: updating"
    & git -C $vcpkg cat-file -e "$commit^{commit}" 2>$null
    if ($LASTEXITCODE -ne 0) { Invoke-Step git @('-C', $vcpkg, 'fetch', '-q', 'origin') }
    if (Test-Path "$vcpkg\vcpkg.exe") { Remove-Item "$vcpkg\vcpkg.exe" -Force -ErrorAction Stop }  # first: it may be in use
    Invoke-Step git @('-C', $vcpkg, 'checkout', '-q', '--detach', $commit)
}

# Clones and bootstraps vcpkg on first use and points its caches into local\.
function Initialize-Vcpkg {
    $vcpkg = Join-Path $Local 'tools\vcpkg'
    if (-not (Test-Path "$vcpkg\.git")) {
        Write-Host 'cloning vcpkg into local\tools\vcpkg'
        Invoke-Step git @('clone', '-q', 'https://github.com/microsoft/vcpkg', $vcpkg)
    }
    Update-Vcpkg $vcpkg (Get-Content (Join-Path $Repo 'vcpkg.json') -Raw | ConvertFrom-Json).'builtin-baseline'
    if (-not (Test-Path "$vcpkg\vcpkg.exe")) {
        Write-Host 'bootstrapping vcpkg'
        & "$vcpkg\bootstrap-vcpkg.bat" -disableMetrics
        if ($LASTEXITCODE -ne 0) { throw "vcpkg bootstrap failed ($LASTEXITCODE)" }
    }
    # Everything vcpkg downloads or caches stays inside the repository (project rule: nothing in AppData).
    $env:VCPKG_ROOT = $vcpkg
    $env:VCPKG_DOWNLOADS = Join-Path $Local 'cache\vcpkg-downloads'
    $env:VCPKG_DEFAULT_BINARY_CACHE = Join-Path $Local 'cache\vcpkg-binary'
    $env:VCPKG_DISABLE_METRICS = '1'
    New-Item -ItemType Directory -Force $env:VCPKG_DOWNLOADS, $env:VCPKG_DEFAULT_BINARY_CACHE | Out-Null
}

Push-Location $Repo
try {
    # Combine (not Join-Path) so an absolute -BuildDir is kept as it is
    $dir = if ($BuildDir) { [IO.Path]::GetFullPath([IO.Path]::Combine($Repo, $BuildDir)) } else { Join-Path $Repo "local\build\$Preset" }
    Write-Verbose "build dir: $dir"
    if ($Action -eq 'clean') {
        # A file in use stops the script here, so that "removed" is only said when it is true
        if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
        Write-Host "removed $dir"
        return
    }
    $long = Get-LongFolderWarning $Local
    if ($long) { Write-Warning $long }
    Import-VsEnvironment
    Initialize-Vcpkg
    if ($Action -in 'all', 'configure') {
        $configureArgs = @('--preset', $Preset, '-B', $dir)
        if (-not $env:CI) {
            # Own vcpkg buildtrees/packages per build folder (the shared ones hold a lock that serialises parallel
            # configures) at a short path (port builds can exceed MAX_PATH); finished ports come from the binary cache,
            # and what a library needed while it was built goes at once.
            $sha = [Security.Cryptography.SHA256]::Create()
            $hash = -join ($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($dir.ToLowerInvariant()))[0..3] | ForEach-Object { $_.ToString('x2') })
            $configureArgs += "-DVCPKG_INSTALL_OPTIONS=--x-buildtrees-root=$Local\vt\$hash;--x-packages-root=$Local\vp\$hash;--clean-buildtrees-after-build;--clean-packages-after-build"
        }
        Invoke-Step cmake $configureArgs
    }
    if ($Action -in 'build', 'test' -and -not (Test-Path (Join-Path $dir 'CMakeCache.txt'))) {
        throw "'$dir' is not configured yet: run '.\build.ps1 configure' (or no action, which configures first) with the same -Preset/-BuildDir"
    }
    if ($Action -in 'all', 'build') {
        $buildArgs = @('--build', $dir)
        if ($Target) { $buildArgs += '--target', $Target }
        Invoke-Step cmake $buildArgs
    }
    if ($Action -in 'all', 'test') {
        $ctestArgs = @('--test-dir', $dir, '--output-on-failure', '--no-tests=error')
        if ($TestRegex) { $ctestArgs += '-R', $TestRegex }
        # Tests never open an audio device or a window on the desktop (CMake sets the same per test).
        $env:SDL_AUDIO_DRIVER = 'dummy'; $env:SDL_AUDIODRIVER = 'dummy'; $env:OPENMOO2_MUTE = '1'
        $env:SDL_VIDEO_DRIVER = 'offscreen'
        Invoke-Step ctest $ctestArgs
    }
    Write-Host "done: $Action ($Preset)"
} finally {
    Pop-Location
}
