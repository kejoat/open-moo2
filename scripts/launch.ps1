# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
<#
.SYNOPSIS
    Starts the newest local OpenMOO2 build (Remake or Classic) or the original game in DOSBox Staging.
.DESCRIPTION
    Used by the owner's desktop shortcuts (scripts\create-desktop-shortcuts.ps1).
      -Mode remake    the main build local\build\windows-debug (or windows-release; agents' feature builds in other
                      folders are ignored), started with the player's installed 1.31 data (--data)
      -Mode classic   the same build with --classic
      -Mode original  the original 1.31 in DOSBox Staging (exact install original\install\1.31-<Language>, see
                      original\tools\install\README.md), via original\tools\dosbox\play.ps1
    Errors are shown in a message box, because the shortcuts run this script without a console window.
    -DryRun only prints what would be started (for checks; opens no window).
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('remake', 'classic', 'original')][string]$Mode,
    [ValidateSet('en', 'de')][string]$Language = 'en',
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent

# Message box (a warning line with -DryRun).
function Show-Error([string]$Message) {
    if ($DryRun) { Write-Warning $Message; return }
    Add-Type -AssemblyName System.Windows.Forms
    [void][System.Windows.Forms.MessageBox]::Show($Message, 'OpenMOO2 launcher', 'OK', 'Warning')
}

# The newer of the two main builds, or nothing.
function Find-NewestBuild {
    $buildRoot = Join-Path $repo 'local\build'
    if (-not (Test-Path $buildRoot)) { return $null }
    $found = @()
    # Only the coordinator's main builds: the other folders hold agents' unfinished feature branches.
    foreach ($preset in 'windows-release', 'windows-debug') {
        $exe = Join-Path $buildRoot "$preset\src\app\openmoo2.exe"
        if (Test-Path $exe) { $found += @(Get-Item $exe) }
    }
    $found | Sort-Object LastWriteTime -Descending | Select-Object -First 1
}

try {
    switch ($Mode) {
        { $_ -in 'remake', 'classic' } {
            $exe = Find-NewestBuild
            if (-not $exe) {
                Show-Error "No OpenMOO2 build found yet under $repo\local\build.`n`nThe remake is still being set up (milestone M0). Once a build exists, this shortcut starts the newest one automatically."
                exit 1
            }
            # The remake needs the player's own data; without it it shows only its test picture.
            $data = Join-Path $repo "original\install\1.31-$Language"
            if (-not (Test-Path (Join-Path $data 'ORION2.EXE'))) {
                Show-Error "No installed 1.31 game found at $data (see original\tools\install\README.md)."
                exit 1
            }
            $gameArgs = @('--data', $data)
            if ($Mode -eq 'classic') { $gameArgs += '--classic' }
            Write-Verbose "starting $($exe.FullName) $($gameArgs -join ' ') (built $($exe.LastWriteTime))"
            if ($DryRun) { "would start: $($exe.FullName) $($gameArgs -join ' ')  (built $($exe.LastWriteTime))"; break }
            Start-Process -FilePath $exe.FullName -ArgumentList ($gameArgs | ForEach-Object { "`"$_`"" }) -WorkingDirectory $exe.DirectoryName
        }
        'original' {
            $play = Join-Path $repo 'original\tools\dosbox\play.ps1'
            if ($DryRun) { "would start: $play -Language $Language (original 1.31 in DOSBox Staging)"; break }
            & $play -Language $Language
        }
    }
} catch {
    Show-Error "Could not start ($Mode): $($_.Exception.Message)"
    exit 1
}
