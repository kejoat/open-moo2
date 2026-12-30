# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
<#
.SYNOPSIS
    Tries out the finished Windows setup on the throw-away machine of a package run (.github/workflows/package.yml).

.DESCRIPTION
    It really installs and removes OpenMOO2, also for all users, so it refuses to run anywhere but on a machine that GitHub
    provides for one run. Everything is unattended: install, a first start, update over an installed copy, portable mode in
    folders it must refuse and in one of its own beside the installed copy, uninstall. The first thing that is wrong ends it
    with an error. <PackageDir>\contents.txt (packaging\contents.py) says what the installed folder must hold.
#>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$PackageDir)
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted') {
    throw 'this test installs and removes OpenMOO2: it runs only on a hosted machine of a package run, never on a PC in use'
}

$found = @(Get-ChildItem $PackageDir -Filter 'OpenMOO2-*-setup-x64.exe')
if ($found.Count -ne 1) { throw "expected one setup in $PackageDir, found $($found.Count)" }
$setup = $found[0]
if ($setup.Name -notmatch '^OpenMOO2-(\d+\.\d+\.\d+)-setup') { throw "no version in the name of the setup: $($setup.Name)" }
$version = $Matches[1]

# Runs a program without a window and gives back its exit code; one that still waits after five minutes (a message box) is an error.
function Invoke-Unattended([string]$exe, [string[]]$options) {
    $p = Start-Process $exe -ArgumentList (@('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART') + $options) -PassThru
    $null = $p.Handle  # without it the exit code is lost
    if (-not $p.WaitForExit(300000)) { $p.Kill($true); throw "still running after 5 minutes: $exe $options" }
    return $p.ExitCode
}

# A setup that must succeed.
function Install-Package([string]$what, [string[]]$options) {
    $code = Invoke-Unattended $setup.FullName $options
    if ($code -ne 0) { throw "${what}: the setup failed with exit code $code" }
    Write-Host "ok: $what"
}

# A portable setup that must refuse the folder: exit code not 0 and no portable.txt there.
function Assert-PortableRefused([string]$what, [string]$folder, [string[]]$options) {
    $code = Invoke-Unattended $setup.FullName (@('/TASKS=portable') + $options)
    if ($code -eq 0) { throw "${what}: the setup accepted the folder $folder" }
    if (Test-Path (Join-Path $folder 'portable.txt')) { throw "${what}: portable.txt was written into $folder" }
    Write-Host "ok: $what (exit code $code)"
}

# Runs a check of the folder packaging; it names what is wrong itself.
function Invoke-Check([string]$what, [string]$script, [string[]]$options) {
    & python -I (Join-Path $PSScriptRoot "..\$script") @options
    if ($LASTEXITCODE -ne 0) { throw "${what}: see above" }
    Write-Host "ok: $what"
}

# The program a shortcut on the desktop starts.
function Get-DesktopTarget([string]$name) {
    $file = Join-Path ([Environment]::GetFolderPath('Desktop')) "$name.lnk"
    if (-not (Test-Path $file)) { throw "no shortcut on the desktop: $name" }
    return (New-Object -ComObject WScript.Shell).CreateShortcut($file).TargetPath
}

# ---- install
$dir = Join-Path $env:RUNNER_TEMP 'OpenMOO2'
$exe = Join-Path $dir 'openmoo2.exe'
Install-Package 'installed for one user' @('/CURRENTUSER', '/TASKS=desktopicon', "/DIR=`"$dir`"")
$line = (& $exe --version | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $line -notlike "OpenMOO2 $version*") { throw "the installed program says '$line', expected version $version" }
$list = Join-Path $PackageDir 'contents.txt'
Invoke-Check 'every file is installed' 'contents.py' @('package', $dir, '--list', $list)
# Both programs tell Windows that they can use long paths (#2094).
foreach ($f in 'openmoo2.exe', 'openmoo2-tool.exe') {
    $bytes = [System.Text.Encoding]::Latin1.GetString([System.IO.File]::ReadAllBytes((Join-Path $dir $f)))
    if (-not $bytes.Contains('longPathAware')) { throw "$f was built without the manifest entry for long paths" }
}
# A headless run without game data must not open the import screen and must end with 0.
& $exe --headless --mute --frames 3 --window 640x480
if ($LASTEXITCODE -ne 0) { throw "headless start failed: $LASTEXITCODE" }
# A first start without game data on an invisible screen: settings file, log, import screen (#2533).
Invoke-Check 'a first start in English' 'first_start.py' @('--', $exe)
Invoke-Check 'a first start in German' 'first_start.py' @('--german', '--', $exe)

# Without the sound library (a player may exchange or remove it) the program starts all the same.
$library = Join-Path $dir 'OpenAL32.dll'
Rename-Item $library 'OpenAL32.away'
& $exe --headless --mute --frames 3 --window 640x480
if ($LASTEXITCODE -ne 0) { throw "headless start without OpenAL32.dll failed: $LASTEXITCODE" }
Rename-Item (Join-Path $dir 'OpenAL32.away') 'OpenAL32.dll'

# The guide for authors of mods (docs/modding/getting-started.md): the tool stands beside the game and works from any folder.
$often = Join-Path $env:RUNNER_TEMP 'often-council'
New-Item -ItemType Directory -Force (Join-Path $often 'text'), (Join-Path $often 'rules') | Out-Null
Set-Content (Join-Path $often 'mod.json') ('{ "format": "openmoo2-mod", "format_version": "1.0", "package": { "id": "test.often", "version": "1.0.0", ' +
    '"title": "title", "authors": [{ "name": "Test" }], "licence": "CC0-1.0", "languages": ["en"], "default_language": "en" } }')
Set-Content (Join-Path $often 'text\en.json') '{ "title": "Often" }'
Set-Content (Join-Path $often 'rules\council.json') '{ "set": { "council.interval": 10 } }'
Push-Location $env:RUNNER_TEMP
$answer = & (Join-Path $dir 'openmoo2-tool.exe') mod check often-council 2>&1 | Out-String
Pop-Location
if ($LASTEXITCODE -ne 0 -or -not $answer.Contains('council.interval: 10 instead of')) { throw "the installed tool says about a mod: $answer" }

# ---- update: the folder is found again, the player's files stay, files of an older version go
$settings = Join-Path $dir 'openmoo2.ini'
Set-Content $settings '# of the player'
$oldRules = Join-Path $dir 'data\rules\classic-1.31\old.rules'
Copy-Item (Join-Path $dir 'data\rules\classic-1.31\galaxy.rules') $oldRules
$oldText = Join-Path $dir 'data\campaigns\tutorial\text\fr.json'
Copy-Item (Join-Path $dir 'data\campaigns\tutorial\text\en.json') $oldText
Install-Package 'update without naming the folder' @('/CURRENTUSER')
foreach ($old in $oldRules, $oldText) { if (Test-Path $old) { throw "the update left a file of the older version: $old" } }
Invoke-Check 'every file is there after the update' 'contents.py' @('package', $dir, '--list', $list)
& $exe --headless --mute --frames 3 --window 640x480
if ($LASTEXITCODE -ne 0) { throw "headless start after the update failed: $LASTEXITCODE" }

# ---- portable mode refuses the installed copy and "Program Files"
Assert-PortableRefused 'portable mode over an installed copy' $dir @('/CURRENTUSER')
$programFiles = Join-Path $env:ProgramFiles 'OpenMOO2-portable'
Assert-PortableRefused 'portable mode in Program Files, one user' $programFiles @('/CURRENTUSER', "/DIR=`"$programFiles`"")
Assert-PortableRefused 'portable mode in Program Files, all users' $programFiles @('/ALLUSERS', "/DIR=`"$programFiles`"")

# ---- portable mode in a folder of its own, and an update of it; the installed copy keeps its icons and its uninstaller (#2529)
$portable = Join-Path $env:RUNNER_TEMP 'OpenMOO2-portable'
Install-Package 'portable copy' @('/CURRENTUSER', '/TASKS="portable,desktopicon"', "/DIR=`"$portable`"")
function Assert-Portable([string]$what) {
    if (-not (Test-Path (Join-Path $portable 'portable.txt'))) { throw "${what}: portable.txt missing" }
    if (Test-Path (Join-Path $portable 'unins000.exe')) { throw "${what}: a portable copy must have no uninstaller" }
    foreach ($name in 'OpenMOO2', 'OpenMOO2 Classic') {
        $target = Get-DesktopTarget $name
        if ($target -ne $exe) { throw "${what}: the icon '$name' of the installed copy now starts $target" }
        $target = Get-DesktopTarget "$name (portable)"
        if ($target -ne (Join-Path $portable 'openmoo2.exe')) { throw "${what}: the icon '$name (portable)' starts $target" }
    }
    Write-Host "ok: $what"
}
Assert-Portable 'portable copy beside an installed one'
Invoke-Check 'every file is in the portable copy' 'contents.py' @('package', $portable, '--list', $list)
# Nothing is imported yet, so this command fails and names the folder in which it looked.
$answer = (& (Join-Path $portable 'openmoo2-tool.exe') import verify 2>&1 | Out-String) -replace '\s+', ' '
$data = Join-Path $portable 'userdata\data'
if (-not $answer.Contains($data)) { throw "a portable copy must look for the game in $data, but says: $answer" }
$save = Join-Path $portable 'userdata\saves\mine.txt'
New-Item -ItemType File -Force $save | Out-Null
# Without a word about portable mode: the folder says it.
Install-Package 'update of the portable copy' @('/CURRENTUSER', '/TASKS=', "/DIR=`"$portable`"")
if (-not (Test-Path $save)) { throw 'the update of a portable copy removed a file of the player' }
Assert-Portable 'the updated copy is still portable'

# ---- uninstall: the program goes, the player's files stay (the uninstaller's copy may still work after its exit code)
$code = Invoke-Unattended (Join-Path $dir 'unins000.exe') @()
if ($code -ne 0) { throw "uninstall failed: $code" }
for ($i = 0; $i -lt 30 -and (Test-Path $exe); $i++) { Start-Sleep -Seconds 1 }
if (Test-Path $exe) { throw 'the uninstaller left the program' }
if (-not (Test-Path $settings) -or (Get-Content $settings -Raw).Trim() -ne '# of the player') { throw 'the settings of the player are gone' }
if (-not (Test-Path (Join-Path $portable 'openmoo2.exe'))) { throw 'the uninstaller of the installed copy took the portable one away' }
Write-Host 'ok: uninstalled, the settings and the portable copy stayed'
Write-Host 'ok: every check of the setup passed'
exit 0
