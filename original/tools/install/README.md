# install: reference install of Master of Orion II 1.31

`install_moo2.py` builds the **reference install** (official 1.31 DOS build, the owner's own CD content from
`original/cd/`) into `original/install/1.31/` (git-ignored, never commit).

```
py -3 -I original\tools\install\install_moo2.py [-v|-vv] [--force] [--write-manifest] [--target DIR]
```

| Step | What |
|---|---|
| 1 | extracts the single RAR in `original/cd/` with 7-Zip into `local/tmp/install-stage/` (nothing runs from the archive) |
| 2 | picks all files of the CD root a DOS install needs (all 418 LBX incl. every language set, `ORION2.EXE`, `SETSOUND.EXE`, sound drivers, readmes) and drops the Windows parts (installer DLLs, `ORION95.EXE`, icons, `DIRECTX/`, `TEN/`, `FUNSTUFF/`) |
| 3 | generates the four small config files (`ORIONCD.INI`, `LANGUAGE.INI`, `DIG.INI`, `MDI.INI`), byte-identical to what the original DOS installer and `SETSOUND.EXE` write |
| 4 | hashes everything (SHA-256) and compares with the committed `manifest-1.31.sha256` (461 files); `ORION2.EXE` must be `f9006a4e...ae744f4`; stops with the differing names otherwise |
| 5 | writes the install (file times kept), verifies it again from disk, writes `original/install/1.31.manifest.sha256` |

Running it again only verifies (`already matches the manifest`); `--force` rewrites all files. Extra files in the
install folder (saves) are ignored by the check. Verified 2026-12-13: three runs (create, verify, `--force`) gave an
identical manifest.

**Why extraction and not the DOS installer.** The CD's own `INSTALL.EXE` works in headless DOSBox (see
`docs/re/setup.md`) but is a mouse-driven graphical program that asks for a drive, runs `SETSOUND.EXE` and takes a
choice between a normal and a complete install; scripting it means timed clicks, and its output depends on that
click path. Its result is a plain file copy plus four config files, so extracting gives the same files
byte-identically, deterministically and in 5 s. The installer run is kept as the cross-check for the file set and
config bytes (all 113 files of its normal install were byte-identical to the CD).

Never patches anything. The game's own writes (saves, `MOX.SET`) must not go into the install: the runners mount
`original/install/saves-1.31/` (play) or `local/headless/N/save/` (headless) as a DOSBox overlay drive.
Needs: 7-Zip (`C:\Program Files\7-Zip\7z.exe` or on PATH), Python 3. The tool finds the main repo folder by walking
up to `original/cd`, so it also works from a worktree.
