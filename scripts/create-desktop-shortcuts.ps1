<#
.SYNOPSIS
    Creates (or refreshes) the owner's three desktop shortcuts: OpenMOO2 (Remake), OpenMOO2 Classic, Master of Orion II
    (Original 1.31).
.DESCRIPTION
    Each shortcut runs scripts\launch.ps1 without a console window. Remake and Classic always start the newest local
    build, so the shortcuts never need updating; run this script again only to refresh the icons once a build exists.
#>
[CmdletBinding()]
param([string]$Desktop = [Environment]::GetFolderPath('Desktop'))
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$launcher = Join-Path $PSScriptRoot 'launch.ps1'
$ps = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
$dosbox = "$env:LOCALAPPDATA\Programs\DOSBox Staging\dosbox.exe"

# icon of the newest build if there is one, else a generic Windows icon
$built = Get-ChildItem -LiteralPath (Join-Path $repo 'local\build') -Recurse -Filter 'openmoo2.exe' -File -ErrorAction SilentlyContinue |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
$gameIcon = if ($built) { "$($built.FullName),0" } else { "$env:SystemRoot\System32\shell32.dll,13" }
$origIcon = if (Test-Path $dosbox) { "$dosbox,0" } else { "$env:SystemRoot\System32\shell32.dll,13" }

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
