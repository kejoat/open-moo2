# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
<#
.SYNOPSIS
    Starts the newest local OpenMOO2 build (Remake or Classic) or the original game in DOSBox Staging.
.DESCRIPTION
    Used by the owner's desktop shortcuts (scripts\create-desktop-shortcuts.ps1).
      -Mode remake    newest openmoo2.exe under local\build (sanitizer builds skipped), normal start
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

function Show-Error([string]$Message) {
    if ($DryRun) { Write-Warning $Message; return }
    Add-Type -AssemblyName System.Windows.Forms
    [void][System.Windows.Forms.MessageBox]::Show($Message, 'OpenMOO2 launcher', 'OK', 'Warning')
}

function Find-NewestBuild {
    $buildRoot = Join-Path $repo 'local\build'
    if (-not (Test-Path $buildRoot)) { return $null }
    # newest executable wins; sanitizer and test builds are not meant for playing
    Get-ChildItem -LiteralPath $buildRoot -Recurse -Filter 'openmoo2.exe' -File -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -notmatch '(?i)[\\/][^\\/]*(asan|ubsan|sanitize|fuzz)[^\\/]*[\\/]' } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
}

try {
    switch ($Mode) {
        { $_ -in 'remake', 'classic' } {
            $exe = Find-NewestBuild
            if (-not $exe) {
                Show-Error "No OpenMOO2 build found yet under $repo\local\build.`n`nThe remake is still being set up (milestone M0). Once a build exists, this shortcut starts the newest one automatically."
                exit 1
            }
            $gameArgs = if ($Mode -eq 'classic') { @('--classic') } else { @() }
            Write-Verbose "starting $($exe.FullName) $($gameArgs -join ' ') (built $($exe.LastWriteTime))"
            if ($DryRun) { "would start: $($exe.FullName) $($gameArgs -join ' ')  (built $($exe.LastWriteTime))"; break }
            if ($gameArgs) { Start-Process -FilePath $exe.FullName -ArgumentList $gameArgs -WorkingDirectory $exe.DirectoryName }
            else { Start-Process -FilePath $exe.FullName -WorkingDirectory $exe.DirectoryName }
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
