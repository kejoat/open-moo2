# dosbox: DOSBox Staging configs for Master of Orion II

DOSBox Staging 0.83.1 (REST API in `[webserver]`), installed per user in
`%LOCALAPPDATA%\Programs\DOSBox Staging\`.

| File | Use |
|---|---|
| `moo2-test.conf` | deterministic test config for the headless runner: `core = normal`, fixed `cpu_cycles = 50000` / `cpu_cycles_protected = 100000` (hypothesis: the game runs protected mode, so the protected value counts), `nosound`, `mididevice = none`, S3 SVGA, 16 MB, XMS + EMS, SB16 on 220h IRQ 7 DMA 1/5, raw 640x480 screenshots, REST API on 8086 |
| `moo2-play.conf` | play config for the owner: 1280x960 window, `cycles max`, real sound, same SB16 settings, REST API on 8086 (the memory tools need it; set `webserver_enabled = off` if you do not want it) |
| `play.ps1 [-Setup] [-Verbose]` | starts the game (or `SETSOUND.EXE`) from `original\install\1.31-<Language>` (`-Language <code>`, default en) on the desktop; **agents never use it** (window + sound) |

Neither config mounts the game: the starters pass `-c "mount c <install>"` and an overlay drive
(`-t overlay`) for saves/settings, so `original/install/1.31-<lang>` stays identical to its manifest. No CD image is
mounted: `ORIONCD.INI` in the install points at the install folder itself (`.\`), see `docs/re/setup.md`.
Settings are verified 2026-12-13 only as far as the game boots to the main menu with them; the cycle numbers are
a choice, not a measured match of any real PC.
