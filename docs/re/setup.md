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
| `LANGUAGE.INI` | installer | 2 bytes, digit + NUL; `2` written by the French-box installer, `1` in the German digital release | *verified* content; **no effect** on the language (see Language) |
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

Everything in this section *verified* in the running original 2026-12-13 (DOSBox Staging 0.83.1 Linux, headless, test
config, boot to the main menu and into New Game, two runs per language with byte-identical screenshots for en and de).

- **The text language is compiled into `ORION2.EXE`, not read from a file.** `LANGUAGE.INI` has no effect (tests with
  `0..5` as ASCII and binary: unchanged French; an English install made by the official English installer has no such file).
  The CD is a French box, so its EXE defaults to French.
- The language is one byte (global at `DS:0x21cae`, index order **0 English, 1 German, 2 French, 3 Spanish, 4 Italian**).
  Its default is set by two instructions `mov byte [0x21cae], N`; the file offsets of the immediate `N` in the 1.31
  CD EXE are **615156** and **1048607** (value 2 = French). These are exactly the **2 bytes** in which the CD EXE
  differs from the English 1.31 EXE of an installed English game (value 0, SHA-256 4e11be14...c260419f): setting both to 0
  reproduces that EXE byte for byte (checked: the runner printed that hash for the EXE with only these 2 bytes set). The German-box
  1.30 EXE has `1` at the analogue of the first place, i.e. German = 1 is confirmed by an independent build.
- *static (2026-12-27, #1565):* the program does read `LANGUAGE.INI` at its start (routine 0x10C2F: a number above 5 counts as 0), and then writes its fixed number over it; the
  same fixed number is written once more where the texts are loaded anew (0x7A9B1). The end of the first routine has the same shape in the 1.30, 1.31 and 1.40b programs, only the
  address of the language byte differs: `88 0D <address> EB 07 C6 05 <address> 00 C6 05 <address> N`. OpenMOO2 finds N by it (`content::language_of_program`). The settings record has a
  word for the language too (+0x25E), but the page of the settings offers none in these programs. The installer has a screen that asks for the language and the entries
  for all six, Polish included (names in its debug information); the French one did not show it.
- **Second mechanism, needed as well:** right after the language byte the EXE selects a per-language record (table at
  file offset 1048247, 24 bytes per language, in language order: file-name pointer, **expected record size of the
  string table `H?STRNGS.LBX`**, a count) and stops with `H?STRNGS.LBX [entry 0]  has an incorrect record size` if the
  file differs. Expected sizes in the 1.31 EXE: E 13521, G 15617, F 16525, S 15592, I 14031. The CD ships only the
  French table with the matching size (16525); its E/G/S/I tables are older (1.30-like: 13455, 15547, 15494, 13922) so
  the game exits on boot after a bare byte patch (seen: English and German). The English 1.31 release has an
  `HESTRNGS.LBX` with 13521 (preinstalled and digital installs); no matching 1.31 German/Spanish/Italian table exists in
  the owner's editions.
- **Interim install tool solution** (used for en without `--english-data`, and for de/es/it; `original/tools/install`, `--language en|de|fr|it|es`): language byte at both places set,
  and the expected size of that language adapted to the CD's own string table. That is a patch the original installer
  would not make (it ships a box-specific EXE); the CD EXE stays as `ORION2.EXE.orig`; `fr` is unpatched. Result: all
  five boot to the main menu and show the New Game texts in their language (en: Tutor / Medium / Average / 5 Players,
  de: Anfaenger / Mittelgross / Durchschnitt / 5 Spieler, es: Mediano / 5 Jugadores, it: Pueril... / Medio /
  Intermedia / 5 Giocatori). The button art, `TACTICAL COMBAT`, `CANCEL` etc. stay English in every language.
- *hypothesis:* because the CD's E/G/S/I string tables are the 1.30 ones while the EXE is 1.31 (+7 strings in the
  English table: count 378 in 1.30, 385 in 1.31), a few texts may be shifted or missing in places not looked at yet.
  The interim install above is therefore **not** the original English install; the exact one is the next section.

### Official 1.31 patch (EN/DE) as an import source (issue #63, *verified* 2026-12-13)

The official 1.31 patch archives (English and German, zip, deflate only) hold: English 27 `*.LBX` + `ORION2.EXE`
(2612010 bytes, SHA-256 `4e11be14...c260419f`, the known English 1.31 EXE) + `ORION95.EXE` + a readme; German 17
`*.LBX` + `ORION2.EXE` (2612010 bytes, SHA-256 `e38efc27...a829`, the known German 1.31 build) + `ORION95.EXE`. Every LBX hash is
already in the edition table: the English `HESTRNGS`/`HELP` are the installed-1.31 ones, the German `HGSTRNGS`/`GER_HELP`
are the digital German 1.31 ones, the rest equals the box CD. `openmoo2-tool import run --source <CD> --source
<patch.zip>` replaces `HESTRNGS`/`HELP` from the English patch (the other four English text files, `IFONTS`, `WARNING`,
`INSTALL`, `FILEDATA`, are not in it; *verified* with a French box CD) and both German text files from the German patch. Without them Classic mode shows a one-time warning (1.30 English texts). Details: `docs/tools/import.md`.

### Exact English 1.31 install (issue #21, *verified* 2026-12-13)

`install_moo2.py --language en --english-data <GOG or Steam install folder>`: the CD's `ORION2.EXE` with **only the two
language bytes set to 0** (no size patch) has SHA-256 `4e11be14...c260419f` = the EXE of the installed English 1.31 game
(the tool checks it), and 13 files that are English in an English install come from the English source, each verified
by SHA-256. Without `--english-data` the tool keeps the interim patch and prints a warning (`manifest-1.31-en-interim`).
Conditions: CD content (French box, 1.31) vs. the owner's GOG install (`digital-a-installed`, `Orion2.exe` = community
1.40b23, data mostly 1.31; the Steam install `digital-b-installed`, snapshot deleted later as redundant, had identical
hashes for every file used) vs. the
English 1.31 installed game (`preinstalled-a`: disc 1.1 + 1.31 patch + community 1.50 add-on; *comparison only*).

The 23 files that differ between the CD and the GOG install (same names; the CD has all 418 LBX):

| File | CD vs GOG | What it is | English 1.31 install has | Taken from |
|---|---|---|---|---|
| `ORION2.EXE` | 2612010 vs 2644842 | game EXE; GOG = community 1.40b23 | CD EXE with language bytes 0 (2612010 B, `4e11be14`) | CD, 2 bytes set |
| `HESTRNGS.LBX` | 15507 vs 15573 | English string table; the CD's is 1.30 (378 strings), GOG's 1.31 (385, records of 13521) | GOG version (`a3193f56`) | source |
| `HELP.LBX` | same size, other hash | English help texts, 1.31 text fixes | GOG version | source |
| `IFONTS.LBX` | 102557 vs 102553 | interface fonts (English set) | GOG version | source |
| `WARNING.LBX` | same size, other hash | warning screen/texts, English | GOG version | source |
| `DIPLOMSF/G/S.LBX` | same size, other hash | diplomacy texts of French/German/Spanish; an English install holds the English texts under all three names (one hash `69f0c918`) | GOG version | source |
| `EVENTMSF/G/S.LBX` | same size, other hash | random-event texts, same pattern (`93cdf2af`) | GOG version | source |
| `INSTALL.LBX` | 686156 vs 544784 | installer graphics/texts; the CD's is the multi-language build | GOG version (`29455bbf`, same as the English install) | source |
| `FILEDATA.LBX` | 9767 vs 3511 | installer file list; its padding holds uninitialised memory, so every build differs in ~1500 bytes | GOG version (3511 B; the English install has a 3511 B variant with other padding, it comes from the 1.1 disc) | source |
| `README.TXT` | 15498 vs 18735 | English readme (1.31) | GOG version (`bd6e43b6`) | source |
| `ANWINFIN`, `CMBTSHP`, `COUNCIL`, `DIPLOMAT`, `LOSERFIN`, `STREAMHD`, `TANM_114` `.LBX` | same size, other hash | data revised in the 1.40b era; the English 1.31 installed game has the **CD's** bytes | CD version | CD |
| `RKERNEL.COM` | same size, other hash | DOS/4G-style kernel stub, GOG's is modified; the English install has the CD's | CD version | CD |
| `ORION95.EXE` | same size, other hash | Win95 build, not part of a DOS install | not installed | - |

(23 names: the 19 LBX files plus `ORION2.EXE`, `ORION95.EXE`, `README.TXT`, `RKERNEL.COM`.) Rule: a file
comes from the English source only if the English 1.31 game and the GOG/Steam install agree on it and the CD differs.
Where GOG differs from the CD but the English 1.31 game equals the CD, GOG's file is newer (1.40b era) and the CD wins.
Also dropped for English: the other languages' sets (`READMEI/LISEZ/LIESMCHD/LEAESTO.TXT`, `DIPLOMSI`, `EVENTMSI`,
`ESTR*`, `FONTS?`, `FRE/GER/ITA/SPA` credits/skills/tech/help, `HERODAT?`, `H?STRNGS`, `MAIN*`, `RSTRING1-4`/`RSTRINGS`,
`SIMTEX`): the English install and GOG have none of them and language 0 never loads them (boot and New Game verified
without them). Result: 412 files (411 + `ORION2.EXE.orig`, the unmodified CD EXE).

*Comparison with the English 1.31 installed game* (`preinstalled-a`): of the 411 game files 407 are byte-identical
(SHA-256). The rest, with reasons:
- `ORIONCD.INI`: generated (`.\`, 2 bytes), the English game holds a CD path (`D:\`, 50 bytes); no CD is needed.
- `GENWINFN.LBX` (4533028 vs 4739776) and `WININFIN.LBX` (6028076 vs 5540012): the English game still has the disc 1.1
  versions (byte-identical to its disc image), the patch never replaced them; the CD and the GOG install have the same
  newer ones. The tool keeps the CD's (the data of the official 1.31 release); these are the endgame/win intro sets.
- `FILEDATA.LBX`: installer file list with different padding, see table (source: GOG).
- Not in the install by design: Windows installer/Win95 parts (`SETUP.*`, `INSTALL.EXE`, `ARUN.*`, `DSETUP*`,
  `ORION95.EXE`, `SMACKW32.DLL`, icons, ...), and the English game's own extras (the community 1.50 add-on:
  `ORION150.EXE`, `150/`, `150.SET`, `CHANGELOG_150.TXT`, runner batches; saves, `MOX.SET`, `ORION2.LOG`).

Boot check (headless DOSBox Staging, instance 41, 2026-12-13): main menu ("Version 1.31") and New Game screen
(Tutor / Medium / Organic Rich / 5 Players / Average) with the exact English install (a fresh start of the English 1.31 on 2026-12-27 shows galaxy age **Average**; why this look differed is not known); screenshots in
`original/capture/headless-41/exact-en-*.png`. Two runs of the tool (`--force`) gave byte-identical manifests.

### Exact German 1.31 install (issue #22, *verified* 2026-12-13)

The German store installation holds a separately compiled
official German 1.31 `Orion2.exe` (2612010 B, SHA-256 e38efc27...a764a829, "Version 1.31"; the store labels it 1.40b).
Same LE objects as the CD EXE (code 1410709 B, data 384208 B), entry EIP 1048316 vs 1048344, 1.6 MB of 2.6 MB bytes
differ (code shifted by 5/16/28 bytes in blocks, plus real changes), default language byte 1 at offset 615156; the
CD's second `mov [lang],2` is not present. Its size table (E 13521, G 15617, ...) is the CD EXE's, and its `HGSTRNGS.LBX`
has exactly 15617 B: this is the 1.31 German table that no CD of the owner holds. File comparison: of its 453 DOS
install files 408 equal the 1.31 CD, the others are the German 1.31 `HGSTRNGS`/`GER_HELP`/`HESTRNGS`/`HELP`/`HERODATA`
etc. and the 1.30-box F/I/S text sets (equal to the 1.30 German box); the 7 LBX that differ in the English GOG data (`ANWINFIN`, `CMBTSHP`, `COUNCIL`, `DIPLOMAT`, `LOSERFIN`, `STREAMHD`,
`TANM_114`) are the CD versions in the installed English 1.31 game (`preinstalled-a`), in the 1.31 CD and in the German
store data; only the English GOG/Steam data (the 1.40b23 build) differs, so they are **1.40b-era revisions**, not
English-edition files. The 1.30 box agrees with the CD too. **Decision:** use the
source's own EXE (a), because it is the real build, needs no patch and no string-table size hack (b would need the
size patch again). `install_moo2.py --german-data <dir>` builds `install/1.31-de` (457 files incl. 4 generated, own
manifest `manifest-1.31-de.sha256`); `--language de` alone stays as interim `1.31-de-interim`. There is no official
hash list for 1.31 German, so "exact" rests on the evidence above (version, sizes, matching table). Verified boot
to "Version 1.31" and New Game in German, two runs byte-identical screenshots.
- There is no Polish translation: `ESTRPOLI.LBX` is on the CD, but its sentences are English (about as an early version of `ESTRINGS.LBX`; *verified* in the file 2026-12-27), and no
  other file for language 5 exists. So no `pl`.
- With all files present the game starts without `LANGUAGE.INI`; with the French fonts missing it asks for
  `FONTSF.LBX` (*verified*: the font set follows the language).

## Sound setup (SETSOUND.EXE, Miles Design Audio Interface Library 3.02)

- *verified:* text-mode menu "Sound Configuration Options": select MIDI music driver, select digital audio driver,
  no MIDI, no digital audio, Done. Both driver lists autodetect: in DOSBox "Sound Blaster 16 or AWE32" is found
  ("Device detected successfully") and the files hold I/O 220h with IRQ and DMA **-1** (take them from the `BLASTER`
  variable that DOSBox sets).
- *verified:* the result of choosing digital = SB16 and music = "Free-research Labs Sound Blaster 16": `DIG.INI` with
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

1. Setup chain, CD check (ORIONCD.INI path only, `.\` = no CD), file set, language mechanism (see Language: EXE byte + string table size), sound files: as above.
2. `original/README.md` "Setup" section: reference installs = `original/install/1.31-<lang>/` (en default, de, fr, it, es) from
   `py -3 -I original\tools\install\install_moo2.py --language <lang>` (manifests `original/tools/install/manifest-1.31-<lang>.sha256`, 461 files each); runner `original/tools/headless/headless.ps1`; configs `original/tools/dosbox/`.
3. Skill `moo2`: add "ORIONCD.INI holds the CD path; `.\` works", "ESC twice to skip the intro", mouse gain 0.645,
   overlay-drive trick, headless boot time 29 s, the `moo2headless.py boot` smoke test.
4. Skill `dos-game-re`: (a) a graphical DOS installer can be driven headless with the X11 mouse tool; check its output
   byte-wise against the media and then replace it with a scripted extraction; (b) DOSBox overlay drives keep an install
   pristine; (c) a `boot` command that detects the menu by pixel colours is a cheap smoke test; (d) the Sysinternals
   `strings` shadows GNU strings in Git Bash, use a Python `re` over the bytes.
5. `.gitignore` already covers `original/install/`, `original/capture/`, `local/`; the committed manifest holds only
   file names and SHA-256.
6. Language (2026-12-13, issue #18), for `original/README.md` and skill `moo2`: the text language is a byte inside
   `ORION2.EXE` (file offsets 615156 and 1048607 in the 1.31 CD EXE; 0 en, 1 de, 2 fr, 3 es, 4 it), `LANGUAGE.INI` is
   irrelevant; the 2-byte difference between the CD EXE and the English installed 1.31 EXE is exactly this. The EXE also
   checks the record size of `H?STRNGS.LBX` per language (table at 1048247, stride 24); the CD only has a matching French
   table. The `edition table` entry "differs from v1.31-fr in 2 bytes" can say "= language byte, 0 vs 2". Skill
   `dos-game-re`: when a text language will not switch by config, compare an installed copy of another language
   byte-wise with the media EXE first; a default can be an immediate in code, and a hidden size check can then
   make the game quit silently (read the DOS text screen after exit via the REST memory dump to see the message).
   Runner: `MOO2_INSTALL=1.31-de` picks the install (default `1.31-en`).
7. Exact English 1.31 (2026-12-13, issue #21), for `original/README.md` and skill `moo2`: the English 1.31 release =
   CD `ORION2.EXE` with the 2 language bytes 0 (SHA-256 `4e11be14...c260419f`) + English `HESTRNGS`, `HELP`, `IFONTS`,
   `WARNING`, `INSTALL`, `FILEDATA`, `README.TXT`, `DIPLOMSF/G/S`, `EVENTMSF/G/S` (English texts under the F/G/S names);
   the rest is the CD's. A GOG/Steam install is a valid English data source for exactly those 13 files, but NOT for 8
   others (`ANWINFIN`, `CMBTSHP`, `COUNCIL`, `DIPLOMAT`, `LOSERFIN`, `STREAMHD`, `TANM_114`, `RKERNEL.COM`: 1.40b-era
   revisions; the English 1.31 game and the CD agree), so the "1.40b data = 1.31 data" statement of the edition table
   holds for texts, not byte for byte (equal except 7 LBX in the English digital data). `preinstalled-a` keeps the disc-1.1 `GENWINFN`/`WININFIN` (the 1.31 patch does not
   replace them), CD and GOG have newer ones. `FILEDATA.LBX` differs between builds only in padding (uninitialised
   memory). Tool: `--english-data DIR` (exact, 412 files, `manifest-1.31-en.sha256`), without it the interim patch
   with a warning (`manifest-1.31-en-interim.sha256`; de/es/it manifests are `-interim` too). Skill `dos-game-re`: when two
   editions' same-named files differ, check a third independent install to tell newer (revision) from language
   variant; build "exact" installs from a verified-hash allow-list, not from whatever a source folder holds.
