# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
<#
.SYNOPSIS
    Starts Master of Orion II (the reference install) in DOSBox Staging on the desktop, with sound, for the owner.
.DESCRIPTION
    Mounts original\install\1.31-<Language> as C: (read-only use) and an overlay folder original\install\saves-1.31-<Language> for saves and
    settings, so the install stays identical to its manifest. Run install_moo2.py first.
    -Setup starts SETSOUND.EXE instead of the game. Agents never use this script (it opens a window and plays sound);
    they use headless.ps1.
#>
[CmdletBinding()]
param([switch]$Setup, [ValidateSet('en','de','fr','it','es')][string]$Language = 'en', [string]$DosBox = "$env:LOCALAPPDATA\Programs\DOSBox Staging\dosbox.exe")
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
while ($root -and -not (Test-Path (Join-Path $root "original\install\1.31-$Language\ORION2.EXE"))) { $root = Split-Path $root -Parent }
if (-not $root) { throw "original\install\1.31-$Language\ORION2.EXE not found above ${PSScriptRoot}: run original\tools\install\install_moo2.py --language $Language first" }
if (-not (Test-Path $DosBox)) { throw "DOSBox Staging not found at $DosBox (use -DosBox <path>)" }
$install = Join-Path $root "original\install\1.31-$Language"
$saves = Join-Path $root "original\install\saves-1.31-$Language"
New-Item -ItemType Directory -Force $saves | Out-Null
$prog = if ($Setup) { 'SETSOUND' } else { 'ORION2' }
Write-Verbose "DOSBox $DosBox, install $install, saves $saves, program $prog"
& $DosBox --noprimaryconf -conf (Join-Path $PSScriptRoot 'moo2-play.conf') `
    -c "mount c `"$install`"" -c "mount c `"$saves`" -t overlay" -c 'c:' -c $prog -c 'exit'
