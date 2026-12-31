---
title: Install and first start
description: There is no OpenMOO2 release yet. What you will need, what the current development build can do and where it keeps the game data it imports.
sidebar:
  order: 1
---

:::note[No release yet]
There is no OpenMOO2 release to download yet (state of 2026-12-24). Windows and Linux packages are planned for
version 1.0; this page will explain them once the first release is out. Until then OpenMOO2 can only be built from
its source code, which is meant for developers.
:::

## What you will need

- **Your own copy of Master of Orion II.** OpenMOO2 contains nothing of the original game. It reads the game's data
  files (graphics, sounds, music, texts) from your installation. Which copies work: [Supported
  versions](/open-moo2/start/versions/).
- **Windows or Linux.** These are the two platforms OpenMOO2 is built and tested for. On Linux you will need Ubuntu 24.04, Debian 13,
  Fedora 39 or a newer system: the package does not start on older ones (it needs glibc 2.38). On a Linux desktop with GNOME the title
  bar of the window comes from the library libdecor of your system. If it is missing, the window has no title bar; then play
  in full screen (F11) or install it (Debian, Ubuntu: `libdecor-0-0` and `libdecor-0-plugin-1-gtk`).

## What the current build can do

Developers who build OpenMOO2 from source (instructions in
[`docs/building.md`](https://github.com/kejoat/open-moo2/blob/main/docs/building.md)) get three programs:

- **`openmoo2-tool import run`** finds your copy of the game, recognises its version and copies the data files
  OpenMOO2 needs into its own data folder. Every copy is checked after it is written. Only the game's data archives
  are copied, never programs, saves or settings, and your installation is only read, never changed.
- **`openmoo2`** is the game. At the first start it opens a window that does the same import without a command line.
  If you press **Esc** during the search, the empty list tells you the search stopped. You can still add a folder or disc.
  A whole game can be played with the development build, from the new game to the end; testing and repairs go on. How to
  begin: [Your first game](/open-moo2/start/first-game/).
- **`openmoo2-viewer`** shows archives, pictures and fonts of your own copy in a window: [Fan
  tools](/open-moo2/tools/fan-tools/).

The project status on the [home page](/open-moo2/) shows how far each part is.

## When your copy lacks a file

- **A file the game cannot run without** (to start, or in every game): the copy is not imported, and the program names the
  missing files. A second copy that has them, added as a further source, helps.
- **A file that only some games need, or only later:** the copy is imported and the game starts. At each start a notice
  names the files and what will not work. A missing file no longer stops your turns at a question; its box says what helps.

## Where the imported data goes

| System | Data folder |
| --- | --- |
| Windows | `%APPDATA%\OpenMOO2\data` |
| Linux | `~/.local/share/OpenMOO2/data` (or below `$XDG_DATA_HOME`) |

Sometimes the import has to unpack something first, for example the archive of a patch. It then checks whether the disk has
enough room. If not, it says how much is needed and how much is free, and writes nothing.

A different folder can be given with `--data-dir` (for the game itself `--data`) or the environment variable `OPENMOO2_DATA_DIR`; write its full path.
When that folder is empty, gone or cannot be opened, the game names it and says so. Running the import
a second time skips every file that is already there and correct, and `openmoo2-tool import verify` checks the folder
against the list written during the import. The full reference of the import command, with all options and messages,
is [`docs/tools/import.md`](https://github.com/kejoat/open-moo2/blob/main/docs/tools/import.md) in the repository.

When you replace an import, OpenMOO2 checks every installed archive again before accepting the new copy.
If a check fails, it restores the earlier files. Even one extra language file held open by another program can delay this.
Close that program and restart OpenMOO2 to finish restoring the earlier copy.

## Moving to a newer version

Put the newer version into the **same folder** as the old one, and everything of yours stays: OpenMOO2 brings no
settings and no saves with it, so it cannot replace yours.

If you put it into a **new folder**, take along what stands next to the old program, best before the first start:

| You use | Take along | If you forget it |
| --- | --- | --- |
| the program as usual | the file `openmoo2.ini` | settings, your own keys and your build lists begin anew. If the file names a folder of your own for saves (`save_dir`) or for the imported game (`data_dir`), the program does not find those either. If it is only a name without a full path, the folder usually lies beside the old program: take it along, too |
| portable mode (a file `portable.txt` stands next to the program, on Linux next to the AppImage) | `portable.txt` and the folder `userdata` | the program looks in the usual folders: saves, settings and the imported game seem to be gone |

**Nothing is lost** if you have started already: your files are still where they were. Close the game, copy them into the new
folder over the new ones and start again. Saves in the [usual folder](/open-moo2/play/saving/#where-the-files-are) and the
imported game are found by every version. The same goes for the settings when they lie in your user folder, as with the Linux
AppImage or an installation for all users.
