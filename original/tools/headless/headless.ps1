# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
<#
.SYNOPSIS
    Runs the original game headless in WSL (Xvfb + DOSBox Staging for Linux): no window, no sound, parallel instances.

.DESCRIPTION
    Thin wrapper: passes all arguments to moo2headless.py inside the WSL distribution (default Ubuntu). See that
    script's help (headless.ps1 -h) and original\tools\headless\README.md.
      start --id N [--fresh]   run --id N [game|dos|setsound] [--config test|play]   wait --id N [--stable S|--text T]
      keys --id N "<text>"   mouse --id N X Y [right|move]   click --id N [right]   snap --id N [name] [--screen]
      text --id N   rest --id N <path>   stop --id N | --all   list
    Runs in the WSL distribution 'Ubuntu' (override with $env:MOO2_WSL_DISTRO).
    The REST API of instance N is on http://127.0.0.1:(8086+N) from Windows too (WSL localhost forwarding).

.EXAMPLE
    .\original\tools\headless\headless.ps1 start --id 1
    .\original\tools\headless\headless.ps1 run --id 1 game
    .\original\tools\headless\headless.ps1 wait --id 1
    .\original\tools\headless\headless.ps1 snap --id 1 mainmenu
    .\original\tools\headless\headless.ps1 stop --id 1
#>
# No param block: every argument (also -v, --id) goes to moo2headless.py unchanged.
$ErrorActionPreference = 'Stop'
$Distro = if ($env:MOO2_WSL_DISTRO) { $env:MOO2_WSL_DISTRO } else { 'Ubuntu' }

# Pass the process tag (see local/run PID files) and the install choice (MOO2_INSTALL) into WSL
foreach ($v in 'MOO2_AGENT', 'MOO2_INSTALL') { if (Get-Item "env:$v" -ErrorAction SilentlyContinue) { $env:WSLENV = if ($env:WSLENV) { "$env:WSLENV`:$v" } else { $v } } }
$script = Join-Path $PSScriptRoot 'moo2headless.py'
# C:\x\y -> /mnt/c/x/y (WSL's default automount)
$wslPath = '/mnt/' + $script.Substring(0, 1).ToLower() + ($script.Substring(2) -replace '\\', '/')
# --exec: no shell inside WSL, so arguments like "orion2{ENTER}" arrive unchanged
& wsl.exe -d $Distro --exec python3 $wslPath @args
exit $LASTEXITCODE
