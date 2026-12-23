# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
<#
.SYNOPSIS
    Builds the third-party LX/LE loader (oshogbo/ghidra-lx-loader) from source and installs it into the local Ghidra.

.DESCRIPTION
    Pinned to a commit and a source-tarball SHA-256 (security-checked, see docs\re\ghidra.md). The upstream release zip
    targets Ghidra 12.0.4 and a Ghidra extension must match the exact version, so it is built here against the
    installed Ghidra with Gradle (downloaded with SHA-256 check). The extension folder AND the jar must be named "LX"
    (Ghidra's class search ignores a jar named differently). Nothing outside the repo's local\ folder is touched; the
    third-party sources are not modified.
#>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
# MOO2_REPO_ROOT: use the local\ folder of another checkout (e.g. when run from a git worktree)
$Repo = if ($env:MOO2_REPO_ROOT) { $env:MOO2_REPO_ROOT } else { Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) }
$Local = Join-Path $Repo 'local'
$Commit = '4bfa9ccbf0ab5789053265f77209053a1773f0f8'
$TarSha = '6ae42094a112e0df09e59777bb5209a47271e786e46f0e3f88152a3aa55245c5'
$GradleVer = '8.14.3'
$GradleSha = 'bd71102213493060956ec229d946beee57158dbd89d0e62b91bca0fa2c5f3531'
$Dl = Join-Path $Local 'downloads'
$Work = Join-Path $Local 'tmp\ghidra-lx-src'
$Ext = Join-Path $Local 'tools\ghidra\Ghidra\Extensions\LX'
New-Item -ItemType Directory -Force $Dl, $Work | Out-Null

# Downloads a file unless it is there and stops when its SHA-256 differs.
function Get-Checked([string]$url, [string]$file, [string]$sha) {
    $p = Join-Path $Dl $file
    if (-not (Test-Path $p)) { Invoke-WebRequest -Uri $url -OutFile "$p.part" -UseBasicParsing; Move-Item "$p.part" $p }
    $h = (Get-FileHash $p -Algorithm SHA256).Hash.ToLower()
    if ($h -ne $sha) { throw "SHA-256 mismatch for ${file}: $h (expected $sha)" }
    $p
}

$tar = Get-Checked "https://github.com/oshogbo/ghidra-lx-loader/archive/$Commit.tar.gz" "ghidra-lx-loader-$Commit.tar.gz" $TarSha
$gz = Get-Checked "https://services.gradle.org/distributions/gradle-$GradleVer-bin.zip" "gradle-$GradleVer-bin.zip" $GradleSha
$gradleDir = Join-Path $Local "tools\gradle-$GradleVer"
if (-not (Test-Path $gradleDir)) { & "$env:SystemRoot\System32\tar.exe" -xf $gz -C (Join-Path $Local 'tools'); if ($LASTEXITCODE) { throw 'gradle unpack failed' } }

$src = Join-Path $Work 'LX'   # folder name = extension name
if (Test-Path $src) { Remove-Item $src -Recurse -Force }
New-Item -ItemType Directory $src | Out-Null
& "$env:SystemRoot\System32\tar.exe" -xzf $tar -C $src --strip-components=1
if ($LASTEXITCODE) { throw 'source unpack failed' }

$env:JAVA_HOME = Join-Path $Local 'tools\jdk'
$env:GRADLE_USER_HOME = Join-Path $Local 'cache\gradle'
$env:GHIDRA_INSTALL_DIR = Join-Path $Local 'tools\ghidra'
Push-Location $src
try { & (Join-Path $gradleDir 'bin\gradle.bat') --no-daemon -q buildExtension; if ($LASTEXITCODE) { throw 'gradle build failed' } } finally { Pop-Location }

$zip = Get-ChildItem (Join-Path $src 'dist') -Filter *.zip | Select-Object -First 1
if (Test-Path $Ext) { Remove-Item $Ext -Recurse -Force }
Expand-Archive $zip.FullName -DestinationPath (Join-Path $Local 'tools\ghidra\Ghidra\Extensions') -Force
if (-not (Test-Path (Join-Path $Ext 'lib\LX.jar'))) { throw "unexpected extension layout under $Ext" }
Write-Host "installed LX loader -> $Ext"
