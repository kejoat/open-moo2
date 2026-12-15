# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
<#
.SYNOPSIS
    Creates the local Ghidra project for the MOO2 DOS EXE (LE behind the DOS/4G stub), repairs the fixups and analyzes.

.DESCRIPTION
    Needs the third-party LX loader built for the installed Ghidra version (original\tools\ghidra\build-lx-loader.ps1).
    Steps: import with the LX loader (-loader LXLoader: the class name, not the display name), pre-script
    ReapplyFixups.java (own code; the loader drops ~19% of the fixups), then auto-analysis.
    The project holds game code: local\ghidra\projects\ only, never commit.

.EXAMPLE
    powershell -File original\tools\ghidra\import.ps1 -Verbose
.EXAMPLE
    # shared-project quality: function starts from the local symbol list (names stay out)
    powershell -File original\tools\ghidra\import.ps1 -Symbols local\re\watcom-symbols\1.31-fr.csv
#>
[CmdletBinding()]
param(
    [string]$Exe = '',               # default: local\tmp\ghidra\ORION2.EXE (copy of the 1.31 EXE from the reference edition)
    [string]$Project = 'moo2_v131',
    [long]$LeOffset = 168676,        # file offset of the LE header (0x292E4 in the 1.31 EXE)
    [string]$FixupMode = '',         # 'data-only': leave fixups to code targets raw (experiment)
    [string]$ProjectDir = '',        # folder for the project (default local\ghidra\projects; relative = to the repo root)
    [string]$Symbols = '',           # optional local symbol CSV (watcomdbg.py --csv): seeds function starts, no names stored
    [string]$Types = '',             # optional export of watcomtypes.py: applies struct types and register prototypes
    [string]$DataShift = '0',        # data address shift of the build for ApplyGameTypes (1.40b23: 0x8000)
    [switch]$NoGameTypes,            # skip our own table struct types (game-types.json)
    [switch]$Names,                  # with -Symbols: also apply the names (private local projects only)
    [string]$LogDir = '',            # folder for the logs (default local\tmp\ghidra)
    [switch]$KeepNoReturnDiscovery   # leave Ghidra's non-returning discovery on (old behaviour, for comparisons)
)
$ErrorActionPreference = 'Stop'
# MOO2_REPO_ROOT: use the local\ folder of another checkout (e.g. when run from a git worktree)
$Repo = if ($env:MOO2_REPO_ROOT) { $env:MOO2_REPO_ROOT } else { Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) }
if (-not $Exe) { $Exe = Join-Path $Repo 'local\tmp\ghidra\ORION2.EXE' }
if (-not (Test-Path $Exe)) { throw "EXE not found: $Exe (copy ORION2.EXE from local\editions\v1.31-fr there)" }
if (-not (Test-Path (Join-Path $Repo 'local\tools\ghidra\Ghidra\Extensions\LX\lib\LX.jar'))) { throw "LX loader not installed: run original\tools\ghidra\build-lx-loader.ps1" }
$env:JAVA_HOME = Join-Path $Repo 'local\tools\jdk'
if (-not $LogDir) { $LogDir = Join-Path $Repo 'local\tmp\ghidra' }
New-Item -ItemType Directory -Force $LogDir | Out-Null
$log = Join-Path $LogDir 'import.log'
if (-not $ProjectDir) { $ProjectDir = 'local\ghidra\projects' }
if (-not [IO.Path]::IsPathRooted($ProjectDir)) { $ProjectDir = Join-Path $Repo $ProjectDir }
New-Item -ItemType Directory -Force $ProjectDir | Out-Null
if ($Symbols -and -not [IO.Path]::IsPathRooted($Symbols)) { $Symbols = Join-Path $Repo $Symbols }
if ($Symbols -and -not (Test-Path $Symbols)) { throw "Symbol CSV not found: $Symbols" }
$Program = Split-Path -Leaf $Exe
$a = @($ProjectDir, $Project, '-import', $Exe, '-overwrite', '-loader', 'LXLoader',
      '-scriptPath', $PSScriptRoot, '-preScript', 'ReapplyFixups.java', $Exe, "$LeOffset")
if ($FixupMode) { $a += $FixupMode }
if (-not $KeepNoReturnDiscovery) { $a += @('-preScript', 'DisableNoReturnDiscovery.java') }
Write-Verbose "analyzeHeadless $($a -join ' ')"
& (Join-Path $Repo 'local\tools\ghidra\support\analyzeHeadless.bat') @a *> $log
if ($LASTEXITCODE -ne 0) { Write-Warning "analyzeHeadless exit code $LASTEXITCODE, see $log" }
Get-Content $log | Where-Object { $_ -match 'REAPPLY|REPORT|ERROR|Using Loader' }

# Seed Watcom functions that nothing calls directly, re-analyze (calls inside the seeds are followed); two rounds.
# Each round: clear wrong non-return flags and CALL_RETURN overrides, seed from the symbol list (if given), seed by
# prologue pattern (never behind a stack-check prologue), analyze, remove false starts that split a prologue off its
# function, read the switch jump tables (case blocks), disassemble fall-through/branch targets that stayed undisassembled
# (FillFallThroughGaps). A last clearing, splitting, switch and gap pass follows the final analysis.
$run = Join-Path $PSScriptRoot 'run.ps1'
$common = @{ Project = $Project; ProjectDir = $ProjectDir; Program = $Program; Log = (Join-Path $LogDir 'last.log') }
foreach ($round in 1..2) {
    & $run @common -Script ClearNoReturn.java | Where-Object { $_ -match 'CLEARNORETURN' }
    if ($Symbols) { & $run @common -Script SeedFromSymbols.java -ScriptArgs (@($Symbols) + $(if ($Names) { 'names' } else { @() })) | Where-Object { $_ -match 'SEEDSYM' } }
    & $run @common -Script SeedFunctions.java | Where-Object { $_ -match 'SEED ' }
    & $run @common -Analyze | Out-Null
    & $run @common -Script RemoveSplitStarts.java | Where-Object { $_ -match 'SPLIT' }
    & $run @common -Script SwitchTables.java | Where-Object { $_ -match 'SWITCH' }
    & $run @common -Script FillFallThroughGaps.java | Where-Object { $_ -match 'FILLGAPS' }
}
& $run @common -Script ClearNoReturn.java | Where-Object { $_ -match 'CLEARNORETURN' }
& $run @common -Script RemoveSplitStarts.java | Where-Object { $_ -match 'SPLIT' }
& $run @common -Script SwitchTables.java | Where-Object { $_ -match 'SWITCH' }
& $run @common -Script FillFallThroughGaps.java | Where-Object { $_ -match 'FILLGAPS' }
if ($Types) {
    if (-not [IO.Path]::IsPathRooted($Types)) { $Types = Join-Path $Repo $Types }
    & $run @common -Script ApplyWatcomPrototypes.java -ScriptArgs $Types | Where-Object { $_ -match 'PROTO' }
}
if (-not $NoGameTypes) {
    & $run @common -Script ApplyGameTypes.java -ScriptArgs @((Join-Path $PSScriptRoot 'game-types.json'), $DataShift) | Where-Object { $_ -match 'GAMETYPES' }
}
& $run @common -Script Coverage.java | Where-Object { $_ -match 'COVER' }
