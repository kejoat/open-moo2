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
#>
[CmdletBinding()]
param(
    [string]$Exe = '',               # default: local\tmp\ghidra\ORION2.EXE (copy of the 1.31 EXE from the reference edition)
    [string]$Project = 'moo2_v131',
    [long]$LeOffset = 168676,        # file offset of the LE header (0x292E4 in the 1.31 EXE)
    [string]$FixupMode = ''          # 'data-only': leave fixups to code targets raw (experiment)
)
$ErrorActionPreference = 'Stop'
# MOO2_REPO_ROOT: use the local\ folder of another checkout (e.g. when run from a git worktree)
$Repo = if ($env:MOO2_REPO_ROOT) { $env:MOO2_REPO_ROOT } else { Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) }
if (-not $Exe) { $Exe = Join-Path $Repo 'local\tmp\ghidra\ORION2.EXE' }
if (-not (Test-Path $Exe)) { throw "EXE not found: $Exe (copy ORION2.EXE from local\editions\v1.31-fr there)" }
if (-not (Test-Path (Join-Path $Repo 'local\tools\ghidra\Ghidra\Extensions\LX\lib\LX.jar'))) { throw "LX loader not installed: run original\tools\ghidra\build-lx-loader.ps1" }
$env:JAVA_HOME = Join-Path $Repo 'local\tools\jdk'
$log = Join-Path $Repo 'local\tmp\ghidra\import.log'
$a = @((Join-Path $Repo 'local\ghidra\projects'), $Project, '-import', $Exe, '-overwrite', '-loader', 'LXLoader',
      '-scriptPath', $PSScriptRoot, '-preScript', 'ReapplyFixups.java', $Exe, "$LeOffset")
if ($FixupMode) { $a += $FixupMode }
Write-Verbose "analyzeHeadless $($a -join ' ')"
& (Join-Path $Repo 'local\tools\ghidra\support\analyzeHeadless.bat') @a *> $log
if ($LASTEXITCODE -ne 0) { Write-Warning "analyzeHeadless exit code $LASTEXITCODE, see $log" }
Get-Content $log | Where-Object { $_ -match 'REAPPLY|REPORT|ERROR|Using Loader' }

# Seed Watcom functions that nothing calls directly, re-analyze (calls inside the seeds are followed); two rounds.
$run = Join-Path $PSScriptRoot 'run.ps1'
foreach ($round in 1..2) {
    & $run -Project $Project -Script ClearNoReturn.java | Where-Object { $_ -match 'CLEARNORETURN' }
    & $run -Project $Project -Script SeedFunctions.java | Where-Object { $_ -match 'SEED' }
    & $run -Project $Project -Analyze | Out-Null
}
