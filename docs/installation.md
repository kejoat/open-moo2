# Installing OpenMOO2 and importing the game

OpenMOO2 contains no game data. Every player brings an own copy of the original game; the program reads it once on
the first start and afterwards runs from its own verified copy of the data files (no disc, no image needed). Decisions:
[ADR 0010](decisions/0010-platforms-and-packaging.md) (packages), [ADR 0001](decisions/0001-reference-edition-and-import-sources.md)
(which copies work), design of the screen: [`design/first-start.md`](design/first-start.md).

## Which copies work

The English and German retail CDs, the current GOG and Steam versions, and installs updated with the community
1.50 patch. Version 1.31, the last official one, is what the program is made for. An older copy (1.1, 1.2, 1.30)
together with the official 1.31 patch becomes version 1.31 during the import; nothing has to be installed, and your
copy itself is not changed. **Versions 1.1 and 1.2 need the patch (the English one):** they lack files that came with later
versions, so no game can be started or loaded from them; the import takes them and says so, and the program says it at
every start until the patch is added. A 1.30 copy also works without the patch, and you can add it later.
OpenMOO2 does not contain the patch: its files belong to the publisher. The
screen tells you what it found, what is missing and what that means; a copy it does not recognise is refused with the
reason instead of being imported half.

## Installing

Packages are built on request from the sources (an action of the project's CI, [`building.md`](building.md#release-packages));
nothing is published yet.

- **Windows 10/11 (x64):** run `OpenMOO2-<version>-setup-x64.exe`. It installs for the current user without
  administrator rights (the setup offers "all users" if you want it) and adds start menu entries **OpenMOO2** (Remake)
  and **OpenMOO2 Classic** (the original's 640x480 picture); the task *desktop shortcuts* adds both to the desktop.
  The task **portable mode** puts `portable.txt` next to the program: saves, settings and the imported game then stay in
  the folder `userdata` beside it (choose a folder you can write to, e.g. on a USB stick). The setup refuses it in the
  folder of an installed copy, whose saves and settings the program would no longer find, and below *Program Files*. A
  portable install has no uninstaller and no start menu entries, and its desktop shortcuts are called *(portable)*, so those of an
  installed copy stay as they are. To update a portable copy choose its folder: the setup sees `portable.txt` and ticks the task
  by itself, also unattended (#2529). The setup is not code-signed yet, so Windows SmartScreen may warn about an
  unknown publisher. Unattended:
  `OpenMOO2-<version>-setup-x64.exe /VERYSILENT /SUPPRESSMSGBOXES /CURRENTUSER [/DIR="..."] [/TASKS="portable,desktopicon"] [/LOG="setup.log"]`.
  Updating and uninstalling keep saves, settings and the imported game (`%APPDATA%\OpenMOO2`, `openmoo2.ini` and `logs` in
  the program folder, or `userdata` of a portable folder); the uninstaller says at its end what stays and in which folders (#2607), delete them by hand to remove them. Installed for all users, everybody has settings of
  their own and begins with the defaults; what somebody sets while the program runs *as administrator* counts only in such starts
  ([`configuration.md`](configuration.md#where-it-is)). Only the
  rule tables in `data\rules\classic-1.31` are the program's own: an update replaces all `*.rules` files there, added
  ones included.
  Closing the console window (`cmd`, PowerShell) the game was started from ends it like closing its window: the game is
  saved. Windows allows only some seconds, so a turn that is just being worked out may not make it.
- **Linux (x64, also Steam Deck):** make `OpenMOO2-<version>-x86_64.AppImage` executable and run it. Its menu entry has
  the action *OpenMOO2 Classic*; `./OpenMOO2-<version>-x86_64.AppImage --classic` starts Classic, and
  `./OpenMOO2-<version>-x86_64.AppImage --tool import detect` runs the command line tool. Portable mode: put a file `portable.txt`
  beside the AppImage. Closing the terminal the game was started from ends it like closing its window: the game is saved.
- **macOS:** no package, not tested. The server only tries once a week whether it compiles
  ([ADR 0010](decisions/0010-platforms-and-packaging.md), [`ci-runners.md`](ci-runners.md)).

**What the system needs.** Windows 10 version 1903 or later, or Windows 11, 64 bit; the Visual C++ runtime is inside
the package, nothing else has to be installed. Linux: 64-bit x86 with a desktop (X11 or Wayland) and the
system's libraries glibc 2.38 or later and libstdc++ of GCC 13.2 or later: Ubuntu 24.04 (the package is built there), Debian 13,
Fedora 39 and newer ones. On an older system, such as Ubuntu 22.04 or Debian 12, nothing opens; started in a terminal the program says
that a `GLIBC` version was not found (#2390; measured on the programs of a release build, and `packaging/linux/check-needs.sh` checks
it for every package). On GNOME
the title bar of the window comes from the library libdecor of the system (Debian and Ubuntu: `libdecor-0-0` with
`libdecor-0-plugin-1-gtk`). Without it the game runs, but its window is
bare: full screen (F11) works, or start it with `SDL_VIDEO_DRIVER=x11` (#1578). The package's own
short readme (`docs\README.txt`, in the AppImage `usr/share/doc/OpenMOO2/README.txt`) says the same in English and
German.

## The sound library

In the Remake a library of others works out where the sounds of a battle come from: OpenAL Soft (LGPL 2.1), a file of its
own. You may put another file of the same library in its place, for example one you built yourself:

- **Windows:** `OpenAL32.dll` beside `openmoo2.exe` (64 bit). An update of OpenMOO2 brings its own file again.
- **Linux:** `usr/lib/libopenal.so.1` in the AppImage. Unpack it (`./OpenMOO2-<version>-x86_64.AppImage --appimage-extract`),
  exchange the file in `squashfs-root` and start `squashfs-root/AppRun`.

Nothing checks the file. It has to be OpenAL Soft 1.17 or later (the program uses its loopback mode and `ALC_SOFT_HRTF`), with head data built in for
headphones. A file of yours may also read OpenAL Soft's own settings (`alsoft.ini`, `ALSOFT_...`); ours does not. If the file is missing or cannot be used, the
program works out left, right and distance itself and says so in one line of the log; with headphones the sounds are then
not around the head. Classic never uses it. Its source lies beside the packages (`OpenMOO2-<version>-openal-soft-source.zip`).

## The first start

Start OpenMOO2. Without imported game data it opens the **import screen** (also the first thing you see in Classic):

1. It looks for installed copies by itself (GOG, Steam, Heroic, Lutris, Wine prefixes, discs in drives) and lists them
   with a colour mark and one word each: *ready*, *ready, with differences*, *incomplete*, *not recognised*, *cannot be
   read*, *damaged*. The text box below says in plain words what was found in the selected copy, what is missing and what
   it means. While a copy is being looked at, a bar and the name of the file in work show the progress and **Stop
   checking** (Esc) drops that check at once, also the search in a large folder or a drive that does not answer; the
   window never freezes, and closing it waits only for an import that is writing files (#2527, #2536).
   If you stop the search before any copy appears, the empty list says that the search was stopped.
2. Not found, or you have another one? **Folder...** (the folder of an installed game), **Disc image...** (ISO, BIN/CUE,
   IMG/CCD, MDS/MDF, or an official patch archive) and **Disc drive** add it to the list; the system's file dialogs open
   (on Linux they need xdg-desktop-portal or zenity; without them name the copy at the start:
   `--import-screen --import-source PATH`).
   The program only reads what you give it. A disc image is read once, through a temporary folder (about 330 MB for the
   retail CD) that stays until the import is done (or the copy is removed from the list) and is removed then.
   *Damaged* means that a data file is cut off or not an archive (a broken download or copy), which is something else
   than *with differences* (another version, a patch, a modification: that still imports). A damaged copy cannot be
   imported alone: add a second copy that has those files in good order (the disc, another install) and the import
   takes exactly those files from it; the list says so ("ready, will be repaired"). *Needed files are missing*
   means that the game would not start, or one of its main screens would stay shut, without files that are not there
   (#1442); a second copy that has them helps in the same way.
   **An older copy:** when the selected copy is older than 1.31, the button **Patch 1.31...** (P) appears. Choose the
   archive of the official patch there, or its unpacked folder with **Folder...**; the copy is then marked *ready,
   becomes version 1.31*, and the import lays the patch over it by itself. The patch comes in English and German: the
   English one fits every older copy, the German one a copy with German texts; a German box with version 1.30 can take
   both. A patch with changed or missing files, or one for another language, is not used, and the screen says why.
3. **Import** (Enter) copies and verifies the files of the selected copy into the program's own data folder; the other
   ready copies in the list supply the exact English 1.31 texts where the selected one has older ones. A bar shows the
   progress; **Stop** (Esc) ends it, what is copied stays and a new import carries on from there.
   If a game was imported before, it stays whole until all new files are there and checked.
4. When it is done, **Start the game** (Enter) goes to the main menu. After a copy of version 1.1 or 1.2 without the patch
   there is no such button: the page says that the patch is missing and **Back** returns to the list, where you add it and
   press **Import** again. A failed import names the file and the reason;
   **Back** returns to the list.

Keys: Up/Down/Home/End choose a copy, Delete removes it from the list, `F`, `I` and `D` (German: `O`, `A`, `L`) add a
folder, an image or a drive, Enter imports or continues, Esc leaves; the mouse does the same; F11 or Alt+Enter switches full screen.
The screen speaks English or German like the rest of the program (`--language en|de`, the settings, else the system's
language), and so does everything the importer says itself (errors, notes, differences).

**Another copy later.** In the Remake, the page Interface of the settings (F10) has the row **Other copy of the game...**.
It asks first: the running game is saved to the auto-save slot (when a game is running), then the import screen opens
over the game, in the same window. If the game you imported is older than 1.31, it stands first in the list: add the
patch, press **Import**, and it becomes version 1.31; the disc is not needed again. A game of version 1.1 or 1.2 has no
main menu and no settings: start the program with `--import-screen`. If your settings or `--data` name an installed
game of one of these versions, nothing can be imported into it: name an empty folder instead. **Cancel** (Esc) goes back with nothing changed. After an import the only way on is
**Restart the game**: the program restarts with the new data and plays the start-up videos as usual (unless switched
off). The same screen is `--import-screen` on the command line.

The screen opens by itself only when a person starts the program without usable data. It never opens in headless,
scripted or direct-entry runs (`--headless`, `--frames`, `--input-script`, `--snap`, `--snap-at`, `--window-shot`, an
invisible `SDL_VIDEO_DRIVER`, `--load`, `--tactical`, `--settings-screen`, `--settings-page`) or when a
data folder is named (`--data`, `OPENMOO2_DATA_DIR`); `--import-screen` opens it on request (add `--import-source PATH`
to list given sources instead of searching; a headless or scripted run also needs `--data`).

## Where things are kept

| What | Windows | Linux |
|---|---|---|
| imported game data | `%APPDATA%\OpenMOO2\data` | `~/.local/share/OpenMOO2/data` |
| saves | `%APPDATA%\OpenMOO2\saves` | `~/.local/share/OpenMOO2/saves` |
| settings: [`openmoo2.ini`](configuration.md) | next to the program; if that folder cannot be written to (installed for all users): `%APPDATA%\OpenMOO2` | next to the program; AppImage: `~/.config/OpenMOO2` |
| files of your own, only in the Remake: [mods](modding/README.md), [campaigns](campaign-first.md), [pictures and mouse pointers](design/own-pictures.md), [music and sounds](design/own-sounds.md) | the folders `mods`, `campaigns`, `pictures` (pointers: `pictures\pointers`) and `own-sounds` beside `saves` | the same |
| [logs](logging.md) and crash reports | the folder `logs` beside `openmoo2.ini` | the same |
| halls of fame (`HOF.M2` of Classic, `HOF-REMAKE.M2` of the Remake) | `%APPDATA%\OpenMOO2` | `~/.config/OpenMOO2` |

Portable mode (a `portable.txt` next to the program, on Linux next to the AppImage) keeps everything in `userdata` beside it.
`OPENMOO2_DATA_DIR` and `OPENMOO2_CONFIG_DIR` override the folders. On Linux `XDG_DATA_HOME` and `XDG_CONFIG_HOME` replace
`~/.local/share` and `~/.config`; a relative path in them is ignored, as the system's rules say. The same import without a window: `openmoo2-tool import run` (see
[`tools/`](tools/README.md)).
