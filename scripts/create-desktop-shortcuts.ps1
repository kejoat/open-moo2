# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
<#
.SYNOPSIS
    Creates (or refreshes) the owner's four desktop shortcuts: OpenMOO2 (Remake), OpenMOO2 Classic, Master of Orion II
    (Original 1.31) and the page with the open questions (#428, #431).
.DESCRIPTION
    The three games run scripts\launch.ps1 without a console window. Remake and Classic always start the newest local
    build, so the shortcuts never need updating. All three use the original game's icon (from ORION95.EXE of the
    owner's own copy). The fourth starts the local decisions page without a window and opens it in the default browser;
    without Python it leads to the public page, which is only for reading.
#>
[CmdletBinding()]
param([string]$Desktop = [Environment]::GetFolderPath('Desktop'))
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$launcher = Join-Path $PSScriptRoot 'launch.ps1'
$ps = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
$dosbox = "$env:LOCALAPPDATA\Programs\DOSBox Staging\dosbox.exe"

# Owner's choice (2026-12-13): all three shortcuts show the original game's icon. It lives in the Windows 95 build
# ORION95.EXE of the owner's own copy (referenced in place, never copied into the repo). Fallbacks: the newest build's
# icon, DOSBox Staging, a generic Windows icon.
$original = @(
    (Join-Path $repo 'original\editions\digital-a-installed\ORION95.EXE'),
    (Join-Path $repo 'local\editions\v1.31-fr\ORION95.EXE')
) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
$built = Get-ChildItem -LiteralPath (Join-Path $repo 'local\build') -Recurse -Filter 'openmoo2.exe' -File -ErrorAction SilentlyContinue |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
$generic = "$env:SystemRoot\System32\shell32.dll,13"
$gameIcon = if ($original) { "$original,0" } elseif ($built) { "$($built.FullName),0" } else { $generic }
$origIcon = if ($original) { "$original,0" } elseif (Test-Path $dosbox) { "$dosbox,0" } else { $generic }
Write-Verbose "icons: game $gameIcon, original $origIcon"

$shortcuts = @(
    @{ Name = 'OpenMOO2 (Remake)';                Mode = 'remake';   Icon = $gameIcon; Tip = 'Starts the newest local OpenMOO2 build' }
    @{ Name = 'OpenMOO2 Classic';                 Mode = 'classic';  Icon = $gameIcon; Tip = 'Starts the newest local OpenMOO2 build in Classic mode (original 1.31 rules and look)' }
    @{ Name = 'Master of Orion II (Original 1.31)'; Mode = 'original'; Icon = $origIcon; Tip = 'Starts the original 1.31 in DOSBox Staging (exact English install)' }
)
$shell = New-Object -ComObject WScript.Shell
foreach ($s in $shortcuts) {
    $path = Join-Path $Desktop "$($s.Name).lnk"
    $lnk = $shell.CreateShortcut($path)
    $lnk.TargetPath = $ps
    $lnk.Arguments = "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$launcher`" -Mode $($s.Mode)"
    $lnk.WorkingDirectory = $repo
    $lnk.IconLocation = $s.Icon
    $lnk.Description = $s.Tip
    $lnk.WindowStyle = 7   # minimized: no console flash
    $lnk.Save()
    Write-Output "created: $path"
}

# The decisions page: the local one, where a click answers (#431); its answers lie in local\decisions.
$url = Join-Path $Desktop 'OpenMOO2 Decisions.url'
$local = Join-Path $Desktop 'OpenMOO2 Decisions.lnk'
$pyw = Get-Command pyw.exe -ErrorAction SilentlyContinue   # Python without a console window
if ($pyw) {
    $lnk = $shell.CreateShortcut($local)
    $lnk.TargetPath = $pyw.Source
    $lnk.Arguments = "-3 -I `"$(Join-Path $repo 'website\scripts\decisions_local.py')`" --open --folder `"$(Join-Path $repo 'local\decisions')`""
    $lnk.WorkingDirectory = $repo
    $lnk.IconLocation = $gameIcon
    $lnk.Description = 'Open questions about OpenMOO2: answer by a click (only on this computer)'
    $lnk.Save()
    if (Test-Path -LiteralPath $url) { Remove-Item -LiteralPath $url }   # the link to the public page made by an older version
    Write-Output "created: $local"
} else {
    Write-Warning 'pyw.exe not found: the shortcut leads to the public decisions page (only for reading)'
    $iconFile, $iconIndex = $gameIcon -split ',(?=\d+$)'   # 'file,number'
    Set-Content -LiteralPath $url -Encoding Unicode -Value @(
        '[InternetShortcut]'
        'URL=https://kejoat.github.io/open-moo2/about/decisions/'
        "IconFile=$iconFile"
        "IconIndex=$iconIndex"
    )
    Write-Output "created: $url"
}
