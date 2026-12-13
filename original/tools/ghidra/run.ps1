<#
.SYNOPSIS
    Runs a Ghidra headless command against the local MOO2 project (local\ghidra\projects\moo2_v131).
.EXAMPLE
    powershell -File original\tools\ghidra\run.ps1 -Script Disasm.java -ScriptArgs 10ff18,40
#>
[CmdletBinding()]
param(
    [string]$Project = 'moo2_v131',
    [string]$Program = 'ORION2.EXE',
    [string]$Script,
    [string[]]$ScriptArgs = @(),
    [switch]$Analyze,        # run auto-analysis (otherwise -noanalysis)
    [string]$Log             # optional log file (default: local\tmp\ghidra\last.log)
)
$ErrorActionPreference = 'Stop'
# MOO2_REPO_ROOT: use the local\ folder of another checkout (e.g. when run from a git worktree)
$Repo = if ($env:MOO2_REPO_ROOT) { $env:MOO2_REPO_ROOT } else { Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) }
$env:JAVA_HOME = Join-Path $Repo 'local\tools\jdk'
if (-not $Log) { $Log = Join-Path $Repo 'local\tmp\ghidra\last.log' }
$a = @((Join-Path $Repo 'local\ghidra\projects'), $Project, '-process', $Program, '-scriptPath', $PSScriptRoot)
if (-not $Analyze) { $a += '-noanalysis' }
if ($Script) { $a += @('-postScript', $Script) + $ScriptArgs }
Write-Verbose "analyzeHeadless $($a -join ' ')"
& (Join-Path $Repo 'local\tools\ghidra\support\analyzeHeadless.bat') @a *> $Log
if ($LASTEXITCODE -ne 0) { Write-Warning "analyzeHeadless exit code $LASTEXITCODE, see $Log" }
Get-Content $Log | Where-Object { $_ -match '\.java>|ERROR|error:' }
