# Setup facts: install, launch chain, CD check, sound files (Master of Orion II 1.31)

Everything here is own words, no game data. *verified* = observed in the running original (DOSBox Staging 0.83.1,
Linux build in WSL, headless, 2026-12-13, config `original/tools/dosbox/moo2-test.conf`: fixed cycles, `nosound`),
*hypothesis* = inferred, not yet tested. Edition: official 1.31 DOS build from the owner's own CD content,
`ORION2.EXE` 2612010 bytes, SHA-256 f9006a4e344ccdde...ae744f4 (CD content as a RAR in `original/cd/`).

## What the CD content holds

- *verified (7-Zip listing, 2026-12-13):* the archive has 853 files / 24 folders. The root has 485 files: 418 `.LBX`,
  the DOS game (`ORION2.EXE`, `SETSOUND.EXE`, `INSTALL.EXE`, `RKERNEL.COM`), Windows parts (`ORION95.EXE`, `SETUP.*`,
  `ARUN.*`, `AUTORUN.INF`, DirectX/Smacker/InstallShield DLLs, icons) and readmes in several languages
  (`README.TXT`, `LISEZ.TXT`, `LEAESTO.TXT`, `LIESMCHD.TXT`, `READMEI.TXT`, plus `*W.TXT` Windows variants). Folders:
  `DIRECTX/` (343 files), `TEN/` (online gaming kit), `FUNSTUFF/` (screensaver, wallpaper, logo bitmaps): all Windows only.
- *verified:* the Miles Design sound drivers (`*.DIG` digital, `*.MDI` music, `SAMPLE.*` timbre banks, `AILDRVR.LST`) are on the CD root.
- *verified:* 23 shared files differ between this CD and the digital 1.40b install (`ORION2.EXE`, several text/event
  LBX, `README.TXT`, ...), the other 354 shared LBX are identical; the digital install lacks all 45 language-set LBX of the CD.

## The CD's DOS installer (INSTALL.EXE)

- *verified:* it runs in DOSBox (CD folder mounted `-t cdrom` as D:, target folder mounted as E:), is a mouse-driven
  640x480 graphical program with French labels ("Lecteur / Tapez / Libre") and needs a mouse.
- *verified:* screen: list of drives with free space, two install options (normal about 81.7 MB, complete about
  343.8 MB), target folder (default `C:\MPS\ORION2`, follows the chosen drive), INSTALL and EXIT buttons. After the
  copy it starts `SETSOUND.EXE` by itself and, when that is left, prints a "type ORION2 to start" line (French here).
- *verified:* the **normal** install copied 113 files, all byte-identical to the CD, plus 5 generated files. It does
  not copy the big streamed/video data (e.g. `STREAM.LBX`, the `TANM_*.LBX` animations, `SR_R0..RB_*.LBX`
  race screens, many text/picture LBX): these stay on the CD and are read from the path in `ORIONCD.INI`. It copies
  *all* language sets (`FONTSF.LBX`, `*CRDTS`, `HELP` variants, ...), so the language is not a file selection.
- *hypothesis:* the complete install copies every LBX (its 343.8 MB roughly matches all LBX plus the DOS files:
  all 418 LBX are 325 MiB); not run to the end.
- The reference install is **not** made with it but by extraction (`original/tools/install`); the file set and the
  config bytes below were cross-checked against this run.

## Files the game reads at start

| File | Written by | Content | Status |
|---|---|---|---|
| `ORIONCD.INI` | installer | the CD path as a NUL-padded string: 50 bytes, `D:\` for the run above; the digital release has `.\` (2 bytes) | *verified* both |
| `LANGUAGE.INI` | installer | 2 bytes, digit + NUL; `2` written by the French-box installer | *verified* content; effect see below |
| `DIG.INI`, `MDI.INI` | `SETSOUND.EXE` | Miles Design driver choice (below) | *verified* |
| `MOX.SET` | the game, first run | 553 bytes of settings (starts with a run of 0/1 option flags, a `MOX-0` tag, a modem init string `ATZ`) | *verified* it appears; fields unknown |

The game opens them relative to its own folder (the DOS current dir); a missing `ORIONCD.INI` makes it stop with an
"ORIONCD.INI not found, please re-install" text in five languages (*verified* as strings in the EXE, not provoked).

## The CD check

- *verified:* there is **no disc detection by label or serial**. The only link to the CD is the path in
  `ORIONCD.INI`; with `.\` the game takes everything, including the streamed intro video, from the install folder and
  boots to the main menu without any CD or CD image mounted (reference install, 2026-12-13, no patch).
- *verified:* with the path `D:\` and the extracted CD folder mounted as a `-t cdrom` drive D: the game also boots
  (this was the installer's own normal install).
- *hypothesis:* a path to a missing drive would stop the game when it first needs streamed data; not tested.
- Solution used by the tools: full copy of the CD data into the install and `ORIONCD.INI` = `.\`.

## Language

- *verified:* the game looks for the French font set (`FONTSF.LBX`) when `LANGUAGE.INI` is absent and the file is
  missing; with all files present it starts without `LANGUAGE.INI`.
- *verified:* on this 1.31 French-box build the main-menu credits and the New Game screen texts are **French**
  ("Debutant", "Moyenne", "5 joueurs") for `LANGUAGE.INI` containing `0..5` as ASCII digit + NUL and as the binary
  byte `0..4` + NUL, i.e. the file contents did not change the text language in these tests. The menu button art is English.
- *hypothesis:* the language comes from somewhere else on this build (a default compiled in, the 2-byte difference
  between this EXE and the other 1.31 EXE, a setting in the game's options). The EXE contains the language order
  English, German, French, Spanish, Italian by the order of the font file names. Open: find how to get English text
  (for the owner: the digital 1.40b install is English by default).

## Sound setup (SETSOUND.EXE, Miles Design Audio Interface Library 3.02)

- *verified:* text-mode menu "Sound Configuration Options": select MIDI music driver, select digital audio driver,
  no MIDI, no digital audio, Done. Both driver lists autodetect: in DOSBox "Sound Blaster 16 or AWE32" is found
  ("Device detected successfully") and the files hold I/O 220h with IRQ and DMA **-1** (take them from the `BLASTER`
  variable that DOSBox sets).
- *verified:* the result of choosing digital = SB16 and music = "Creative Labs Sound Blaster 16": `DIG.INI` with
  `DRIVER SB16.DIG`, `MDI.INI` with `DRIVER SBPRO2.MDI` (FM music through the emulated OPL). The install tool writes
  exactly these bytes. The digital release instead uses SB16 digital + Roland MT-32/MPU-401 music (330h, IRQ 7).
- With no config files the sound setup shows "MIDI music: None, Digital audio: None" (*verified*).
- DOSBox side: `sbtype = sb16`, `sbbase 220`, `irq 7`, `dma 1`, `hdma 5` as in the digital release's config.

## Launch chain and screen

- *verified:* DOSBox -> `ORION2.EXE` (MZ + DOS/4G, no arguments) -> Simtex logo -> intro video from `STREAM.LBX`
  -> **ESC twice** (logo/intro; keys sent before the game polls are lost) -> main menu "Continue / Load Game / New
  Game / Multi Player / Hall of Fame / Quit Game", text "Version 1.31" bottom right.
- *verified:* graphics mode VESA 640x480 256 colours (mode 101h) as reported by DOSBox; the installer uses the same mode.
- *verified:* the game window title in DOSBox shows `ORION2.EXE - <cycles>`.
- Cold boot to the main menu: about 29 s of wall time at 50000/100000 cycles (headless, WSL, files on /mnt/c).
  Two cold boots gave byte-identical screenshots (*verified*).
- The digital release starts the same EXE from a small DOSBox batch launcher (menu: game / `SETSOUND.EXE` / exit).
- Mouse in DOSBox headless: the game reads relative motion; gain 0.645 per X pixel puts the pointer on target.

## Tooling facts (2026-12-13)

- DOSBox Staging 0.83.1 is installed for the user on Windows; WSL Ubuntu has `xvfb`, `xdotool`, `libsdl2` but no
  DOSBox, so the Linux release of the same version is kept in `local/tools/dosbox-staging-linux/`. The REST API
  (`/api/v1/memory/<addr>/<len>`, `/api/v1/cpu/state`) works in the Linux build and is reachable from Windows.
- Overlay drives (`mount c <saves dir> -t overlay` after `mount c <install>`) keep the install untouched; writes (here
  `MOX.SET`) go to the overlay folder.

## Findings for README / skill (to be merged by the one writer)

1. Setup chain, CD check (ORIONCD.INI path only, `.\` = no CD), file set, language open question, sound files: as above.
2. `original/README.md` "Setup" section: reference install = `original/install/1.31/` from
   `py -3 -I original\tools\install\install_moo2.py` (manifest `original/tools/install/manifest-1.31.sha256`, 461 files,
   incl. 4 generated config files); runner `original/tools/headless/headless.ps1`; configs `original/tools/dosbox/`.
3. Skill `moo2`: add "ORIONCD.INI holds the CD path; `.\` works", "ESC twice to skip the intro", mouse gain 0.645,
   overlay-drive trick, headless boot time 29 s, the `moo2headless.py boot` smoke test.
4. Skill `dos-game-re`: (a) a graphical DOS installer can be driven headless with the X11 mouse tool; check its output
   byte-wise against the media and then replace it with a scripted extraction; (b) DOSBox overlay drives keep an install
   pristine; (c) a `boot` command that detects the menu by pixel colours is a cheap smoke test; (d) the Sysinternals
   `strings` shadows GNU strings in Git Bash, use a Python `re` over the bytes.
5. `.gitignore` already covers `original/install/`, `original/capture/`, `local/`; the committed manifest holds only
   file names and SHA-256.
