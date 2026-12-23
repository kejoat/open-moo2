# headless: Master of Orion II in DOSBox Staging without a window or sound

`moo2headless.py` (runs inside WSL) starts DOSBox Staging for **Linux** on an invisible Xvfb screen
(`SDL_AUDIODRIVER=dummy`, `nosound`), several instances in parallel; `headless.ps1` is the Windows wrapper
(`wsl.exe -d Ubuntu --exec python3 ...`, distro override `$env:MOO2_WSL_DISTRO`). Adapted from the a4 project's runner.

```
.\original\tools\headless\headless.ps1 start --id 1            # Xvfb :1, REST API on 127.0.0.1:8087 (8086+id)
.\original\tools\headless\headless.ps1 boot  --id 1 main-menu  # run game, skip intro, screenshot (smoke test, ~30 s)
.\original\tools\headless\headless.ps1 run   --id 1 game|dos|setsound [--config test|play]
.\original\tools\headless\headless.ps1 wait  --id 1 [--stable 3 | --text "C:\>"] [--timeout 120]
.\original\tools\headless\headless.ps1 keys  --id 1 "orion2{ENTER}"   # {ESC} {F1} {CTRL+F5} {WAIT500}
.\original\tools\headless\headless.ps1 mouse --id 1 490 232 [left|right|move|down|up|drag|right-down|right-up]   # 640x480 game pixels
.\original\tools\headless\headless.ps1 snap  --id 1 name [--screen]    # -> original\capture\headless-1\name.png
.\original\tools\headless\headless.ps1 text  --id 1                    # DOS text screen via REST
.\original\tools\headless\headless.ps1 rest  --id 1 memory/0xB8000/64  # REST passthrough (memory, cpu/state, PUT --put HEX)
.\original\tools\headless\headless.ps1 stop  --id 1 | --all            # always stop what you started
```
`-v` / `-vv` give info / debug logging.

- **Needs:** WSL Ubuntu with `xvfb xdotool libsdl2-2.0-0` (present, 2026-12-13); DOSBox Staging 0.83.1 Linux in
  `local/tools/dosbox-staging-linux/` (copied from the a4 project's identical download, not downloaded again; the
  Windows build is the same version, 0.83.1); the reference install (`../install`; `MOO2_INSTALL=1.31-<lang>` chooses the language install, default `1.31-en`).
- **Per instance** `local/headless/N/`: state, `headless.conf` overlay on `../dosbox/moo2-<config>.conf`, `dosbox.log`,
  `save/` (overlay drive: saves, `MOX.SET`, settings). `start --fresh` clears `save/`. The install is shared and
  read-only in practice; its `ORION2.EXE` hash is printed on every `run` (language installs carry a patched EXE next to `ORION2.EXE.orig`, see `../install/README.md`).
- **Screenshots** are DOSBox raw captures (Ctrl+F5, exact 640x480 game picture) in `original/capture/headless-N/`
  (git-ignored). Verified: two cold boots to the main menu gave byte-identical PNGs.
- **Mouse:** the game sees relative motion only; the tool homes the pointer into the corner, then moves in mickeys.
  Default gain 0.645 (`--gx/--gy`) measured on the installer and the game menu: 1 X pixel moves the pointer about
  1.55 game pixels here.
  **Narrow targets need `--exact`** (2026-12-15, #146): inside the 1.31 game the default gain leaves the pointer 1.5 %
  short (7 px at x = 427) and the homing leaves y a few pixels low, so 11-pixel scroll arrows and 5 x 5 map stars were
  missed (that was the "clicks do not register" problem of #114 / #133; the game's own mouse code is fine). `mouse X Y
  left --exact` uses gain 0.6548 and reads the game's pointer variable back over REST to correct it (ORION2.EXE 1.31
  only: data VA 0x1B3A36 + 0x21E000, y then x as s16).
- **Timing:** key presses before the game reads input are lost; `boot` waits 20 s after the start, then presses ESC
  every 4 s until the main menu's green panel is detected (two ESC are needed: logo + intro).
- A DOS-prompt session needs a few seconds after `run ... dos` before keys are accepted (the autoexec still prints).
- REST API also reachable from Windows on `http://127.0.0.1:8087` (WSL localhost forwarding).
