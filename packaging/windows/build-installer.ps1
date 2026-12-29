# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
<#
.SYNOPSIS
    Builds the OpenMOO2 Windows setup (Inno Setup, ADR 0010, issue #292) from a configured and built release build folder.

.DESCRIPTION
    1. cmake --install <BuildDir> into <OutDir>\stage (programs, MSVC runtime, rule tables, licences, notices; never game data)
    2. the version from "openmoo2.exe --version" (the CMake project version, the one place it is set)
    3. the symbols (.pdb) of both programs into <OutDir>\symbols: a crash report of this package is read with them
    4. ISCC packaging\windows\openmoo2.iss -> <OutDir>\OpenMOO2-<version>-setup-x64.exe
    5. the source of OpenAL Soft beside it (packaging\library_source.py; needs Python 3)

    Inno Setup 7 is looked up in -Iscc, $env:OPENMOO2_ISCC, local\tools\innosetup-*\ISCC.exe (main working tree) and
    Program Files. It is never installed by this script. Nothing is published: the setup stays in <OutDir>
    (docs/building.md "Release packages").

.EXAMPLE
    .\build.ps1 configure -Preset windows-release -BuildDir local\build\windows-release
    .\build.ps1 build -Preset windows-release -BuildDir local\build\windows-release
    .\packaging\windows\build-installer.ps1 -BuildDir local\build\windows-release -Verbose
#>
[CmdletBinding()]
param(
    [string]$BuildDir = 'local\build\windows-release',
    [string]$OutDir = 'local\package\windows',
    [string]$Iscc
)
$ErrorActionPreference = 'Stop'
$Repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path

# Absolute path; relative ones count from the repository root.
function Resolve-RepoPath([string]$path) {
    if ([IO.Path]::IsPathRooted($path)) { return [IO.Path]::GetFullPath($path) }
    return [IO.Path]::GetFullPath((Join-Path $Repo $path))
}

# The Inno Setup compiler, in the order the help names.
function Find-Iscc {
    if ($Iscc) { return $Iscc }
    if ($env:OPENMOO2_ISCC) { return $env:OPENMOO2_ISCC }
    # Tools live in the main working tree's local\ (also when building from a git worktree)
    $ErrorActionPreference = 'Continue'  # in this function only: Windows PowerShell 5.1 stops at the error text of git otherwise
    $common = & git -C $Repo rev-parse --path-format=absolute --git-common-dir 2>$null
    $locals = @(Join-Path $Repo 'local')
    if ($LASTEXITCODE -eq 0 -and $common) { $locals += Join-Path (Split-Path -Parent ([string]$common).Trim()) 'local' }
    foreach ($l in $locals) {
        $found = Get-ChildItem -Path (Join-Path $l 'tools') -Filter 'innosetup-*' -Directory -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending | ForEach-Object { Join-Path $_.FullName 'ISCC.exe' } |
            Where-Object { Test-Path $_ } | Select-Object -First 1
        if ($found) { return $found }
    }
    foreach ($pf in @(${env:ProgramFiles}, ${env:ProgramFiles(x86)})) {
        $candidate = Join-Path $pf 'Inno Setup 7\ISCC.exe'
        if ($pf -and (Test-Path $candidate)) { return $candidate }
    }
    throw 'Inno Setup 7 (ISCC.exe) not found: install it (docs/building.md "Release packages") or pass -Iscc'
}

# How to call Python 3, the program first. The usual setup of Python puts only its launcher py on PATH; python is then missing or
# Windows' own stand-in (WindowsApps), which only opens the store.
function Get-PythonCall {
    $python = Get-Command python.exe -CommandType Application -ErrorAction SilentlyContinue |
        Where-Object { $_.Source -notlike '*\WindowsApps\*' } | Select-Object -First 1
    if ($python) { return $python.Source }
    if (Get-Command py.exe -CommandType Application -ErrorAction SilentlyContinue) { return 'py.exe', '-3' }
    throw 'Python 3 not found (neither python nor py): the source of OpenAL Soft has to go out with the setup; see docs/building.md'
}

$build = Resolve-RepoPath $BuildDir
$out = Resolve-RepoPath $OutDir
$stage = Join-Path $out 'stage'
if (-not (Test-Path (Join-Path $build 'CMakeCache.txt'))) { throw "no configured build in $build (configure and build windows-release first)" }
$python = @(Get-PythonCall)  # asked first: without it the package would not be complete

# The cmake that configured the build (Visual Studio's copy is not on PATH outside a developer shell)
$cmake = (Select-String -Path (Join-Path $build 'CMakeCache.txt') -Pattern '^CMAKE_COMMAND:INTERNAL=(.+)$' |
    Select-Object -First 1).Matches.Groups[1].Value
if (-not $cmake -or -not (Test-Path $cmake)) { $cmake = 'cmake' }
Write-Verbose "staging $build -> $stage ($cmake)"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
& $cmake --install $build --prefix $stage
if ($LASTEXITCODE -ne 0) { throw "cmake --install failed ($LASTEXITCODE)" }
$exe = Join-Path $stage 'bin\openmoo2.exe'
if (-not (Test-Path $exe)) { throw "the install step did not produce $exe" }
if (-not (Test-Path (Join-Path $stage 'data\rules'))) { throw 'the install step copied no rule tables (data\rules)' }
# OpenAL Soft (#1878): a file of its own beside the program, which the player can exchange (LGPL)
$library = Join-Path $stage 'bin\OpenAL32.dll'
if (-not (Test-Path $library)) { throw 'the install step copied no OpenAL32.dll (sounds with a place)' }
# Every Visual C++ runtime file the programs name must lie beside them: CMake only warns when it does not find them, and
# a start on this PC would not notice, because a PC that builds has them anyway.
$runtime = foreach ($program in @(Get-ChildItem (Join-Path $stage 'bin') -Filter 'openmoo2*.exe') + (Get-Item $library)) {
    $text = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($program.FullName))
    [regex]::Matches($text, '(?i)\b(msvcp|vcruntime|concrt|vccorlib)140\w*\.dll') | ForEach-Object { $_.Value.ToLowerInvariant() }
}
$runtime = @($runtime | Sort-Object -Unique)
if ($runtime.Count -eq 0) { throw 'the programs name no Visual C++ runtime file: this check does not fit the build any more' }
foreach ($dll in $runtime) {
    if (-not (Test-Path (Join-Path $stage "bin\$dll"))) { throw "the install step copied no $dll (Visual C++ runtime; are the redistributable files of the Build Tools installed?)" }
}
Write-Verbose "Visual C++ runtime: $($runtime -join ', ')"
$licences = @(Get-ChildItem (Join-Path $stage 'share\doc\OpenMOO2\licenses') -Filter '*.txt' -ErrorAction SilentlyContinue)
if ($licences.Count -eq 0) { throw 'the install step copied no third-party licence texts (vcpkg build?)' }
foreach ($doc in 'LICENSE', 'THIRD_PARTY_NOTICES.md') {
    if (-not (Test-Path (Join-Path $stage "share\doc\OpenMOO2\$doc"))) { throw "the install step copied no $doc" }
}
if ($licences.Name -notcontains 'openmoo2-openal.txt') { throw 'the licence text of OpenAL Soft is missing (openmoo2-openal.txt)' }
Write-Verbose "$($licences.Count) third-party licence texts"

# Kept beside the package, never inside: without them the addresses in a crash report cannot be turned into names.
$symbols = Join-Path $out 'symbols'
if (Test-Path $symbols) { Remove-Item $symbols -Recurse -Force }
New-Item -ItemType Directory -Force $symbols | Out-Null
foreach ($pdb in 'src\app\openmoo2.pdb', 'src\cli\openmoo2-tool.pdb') {
    if (-not (Test-Path (Join-Path $build $pdb))) { throw "the build has no symbols: $(Join-Path $build $pdb)" }
    Copy-Item (Join-Path $build $pdb) $symbols
}

# The version comes from the program itself, so it can never disagree with CMakeLists.txt
$versionLine = (& $exe --version | Out-String).Trim()
if ($versionLine -notmatch '^OpenMOO2 (\d+\.\d+\.\d+)') { throw "unexpected output of openmoo2.exe --version: '$versionLine'" }
$version = $Matches[1]
Write-Host "OpenMOO2 $version"

$icon = Join-Path $Repo 'packaging\icon\openmoo2.ico'
if (-not (Test-Path $icon)) { throw "the program icon is missing: $icon" }

$isccExe = Find-Iscc
Write-Verbose "ISCC: $isccExe"
& $isccExe -q "/DAppVersion=$version" "/DStageDir=$stage" "/DOutputDir=$out" "/DIconFile=$icon" (Join-Path $PSScriptRoot 'openmoo2.iss')
if ($LASTEXITCODE -ne 0) { throw "ISCC failed ($LASTEXITCODE)" }
$setup = Join-Path $out "OpenMOO2-$version-setup-x64.exe"
if (-not (Test-Path $setup)) { throw "ISCC did not write $setup" }
# The source of OpenAL Soft goes out at the same place as the setup.
$local = if ($env:VCPKG_DOWNLOADS) { $env:VCPKG_DOWNLOADS }
    elseif ($env:OPENMOO2_LOCAL_DIR) { Join-Path $env:OPENMOO2_LOCAL_DIR 'cache\vcpkg-downloads' }
    else { Join-Path $Repo 'local\cache\vcpkg-downloads' }
$words = @($python | Select-Object -Skip 1) + @('-I', (Join-Path $Repo 'packaging\library_source.py'), '--out', $out, '--downloads', $local)
& $python[0] @words
if ($LASTEXITCODE -ne 0) { throw "the source of OpenAL Soft could not be put beside the setup ($LASTEXITCODE)" }
Write-Host "setup: $setup ($([math]::Round((Get-Item $setup).Length / 1MB, 1)) MB)"
