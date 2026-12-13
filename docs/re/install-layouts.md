# Install layouts of the GOG and Steam versions

Input for the data import (#7, ADR 0001). *Static inspection 2026-12-13 of current installs (GOG: version string
"1.40b", Steam: build 1251164), not verified in the running game.* Store paths and registry keys are given as the
stores define them, not as found on any particular machine.

## Same game, different wrapper

- **The game files are identical:** `Orion2.exe` (1.40b23), `ORION95.EXE` (official 1.31 Win95 build), all 373
  `.LBX` files and every other game file (415 files in total) are bit-identical between the two versions.
- **GOG's version choice "1.31" is not an unpatched 1.31** (checked 2026-12-13): GOG Galaxy offers "1.40b" and "1.31";
  the "1.31" build has the same game files, including the community 1.40b23 `Orion2.exe`, and differs only in its
  older wrapper (DOSBox 0.74 and the same configs and shortcuts as the Steam version). The German GOG version is
  different: it carries the official German 1.31 EXE (the community patch exists only for English). Its "1.31"
  choice again has the same game files as its "1.40b" choice (same German 1.31 EXE, all `.LBX` identical) and the
  same older wrapper. So for the import, the GOG version label makes no difference; only the language does.
- Both run the DOS game in a bundled DOSBox and differ only in that wrapper:

| | GOG | Steam |
|---|---|---|
| Bundled DOSBox | 0.74-2 (`DOSBOX\DOSBox.exe`) | 0.74 |
| Sound config of the game (`DIG.INI`, `MDI.INI`) | IRQ 7 | IRQ 5 |
| DOSBox mixer `prebuffer` | 20 | 80 |
| Saves | DOSBox overlay mount of a `cloud_saves` folder next to the game folder: saves written by the game land there, not in the game folder | in the game folder |
| Start | DOS menu in the single-player config (game / sound setup / exit) | separate shortcuts for game, multiplayer, sound setup (`dosboxMOO2_settings.conf`), DOSBox configuration |
| Store files | `goggame-1207661633.*`, `goggame-galaxyFileList.ini`, Inno Setup uninstaller `unins000.*` | none in the game folder |
| Extras | separate downloads (manual, soundtrack, wallpaper) | `OST\` (26 MP3 + cover) and `wallpaper\` in the game folder: identical to the GOG extras |

Both ship `Manual.PDF` in the game folder and the DOSBox configs `dosboxMOO2.conf`, `dosboxMOO2_single.conf`,
`dosboxMOO2_client.conf`, `dosboxMOO2_server.conf` (IPX multiplayer).

## How to find an install

- **GOG:** registry `HKLM\SOFTWARE\WOW6432Node\GOG.com\Games\1207661633` (32-bit view) with `path` (game folder),
  `ver` (e.g. `1.40b`), `language`, `BUILDID`; the game folder holds `goggame-1207661633.info` (JSON).
- **Steam:** app id **410980**. Steam root from `HKCU\Software\Valve\Steam` value `SteamPath`; library folders listed in
  `<SteamPath>\steamapps\libraryfolders.vdf`; per library `steamapps\appmanifest_410980.acf` (`installdir` =
  `Master of Orion 2`, `buildid`); game folder `<library>\steamapps\common\Master of Orion 2`.

- **Linux and macOS (#33, static knowledge, not run on a real Linux/Mac install):** GOG installs live in a Wine prefix
  (`drive_c/GOG Games/<game>` or `drive_c/Program Files (x86)/GOG Galaxy/Games/<game>`), managed by **Heroic**
  (`~/.config/heroic/gog_store/installed.json` with `appName` and `install_path`; Flatpak config under
  `~/.var/app/com.heroicgameslauncher.hgl`) or **Lutris** (`~/.config/lutris/games/*.yml` with `exe`, `prefix`, and for
  GOG library games `service_id`; Flatpak under `~/.var/app/net.lutris.Lutris`). macOS: Steam under
  `~/Library/Application Support/Steam`, Heroic under `~/Library/Application Support/heroic` (hypothesis), CrossOver
  and Whisky bottles. Details and the list of searched folders: [`../tools/import.md`](../tools/import.md).

## Consequences for the importer

- Identify the version by the hashes of the data files, not by the store: both stores give the same data set (1.31
  data); `Orion2.exe` = 1.40b23 can be reported but must not be required.
- Look for saves in the game folder **and**, for GOG, in the `cloud_saves` folder next to it.
- Accept either store's layout and also a plain folder (retail install, 1.50-patched install) chosen by the user.

## Implementation

The importer implements exactly this (registry keys, Steam library and manifest lookup, hash-based recognition,
installs in a sub folder such as `MPS/ORION2`): `src/content` and `openmoo2-tool import`, documented in
[`../tools/import.md`](../tools/import.md). The `cloud_saves` overlay is not read yet (saves import comes with the
save work package).
