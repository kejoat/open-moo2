# Pictures

[Deutsch](pictures.de.md)

A PNG with the right name takes the place of a still picture of the game: a background, a planet, a portrait, a nebula of the map. Only in the Remake; Classic
keeps the original's. Animations, and buttons with a second picture for "pressed", cannot be replaced yet: such files are left out with a note.

## In five steps

You need your own copy of the game, already imported by OpenMOO2, and the tools `openmoo2-viewer` and `openmoo2-tool` that come with it.

1. **Find the picture.** `openmoo2-viewer` shows every archive of your copy (`BUFFER0.LBX` and so on) with all its pictures and their numbers.
2. **Write it out as a file,** straight into the folder of your mod:

   ```
   openmoo2-tool mod picture starbg 9 --out my-mod/pictures --colours
   ```

   Now there are `my-mod/pictures/starbg/9.png` and its colours, `9.gpl`. Without `--out` the command only tells size and number of colours.
3. **Paint.** Keep the size, and use the colours of `9.gpl` only. GIMP: *Windows > Dockable Dialogs > Palettes*, right click, *Import Palette*; at the end
   *Image > Mode > Indexed* with this palette as your own one turns every other colour into the nearest. Not for a picture with half clear dots (shadows, glass): this step would make them solid. Krita and Aseprite read the file, too.
4. **Check:** `openmoo2-tool mod check my-mod` names the first dot that does not fit, with its place and colour.
5. **Switch it on** in the window Mods. The picture changes as soon as you close that window, also in a running game.

`9.gpl` may stay in the folder: `mod pack` leaves it out. The head `mod.json` is described in [`package.md`](package.md), a first mod in
[`getting-started.md`](getting-started.md).

## What a file must be

| | |
|---|---|
| Name | `pictures/ARCHIVE/NUMBER.png`, the archive in small letters without `.lbx`: `pictures/starbg/9.png`. No zeros in front of the number |
| Kind | PNG, not interlaced, with 8 bits for each colour; or with a list of colours, whatever its size |
| Size | exactly that of the picture it replaces, to the dot |
| Colours | only those of the palette the game shows this picture with. Where a picture is shown on several screens with different colours, only those that are the same on all of them, and those it has itself. Colours that the game changes while the screen is open (the planets of the star box, shots in a battle) are not in the list |
| Clear dots | fully clear or fully solid. Some pictures have dots that let the one below shine through (shadows, glass). `mod picture` writes them half clear; you may move and copy such dots, but not invent other ones |
| Limits | 4 MiB for a file; all pictures of one mod together 16 million dots, about 50 whole screens. More is a second mod |

With a damaged file nothing of the mod counts until it is repaired; the window Mods and `mod check` say which one and why. The sizes, numbers and colours are those
of the player's own copy. So a picture with painted words may fit an English copy and not a German one: a picture that a copy has in another size or without one of your colours, or does not have at all, is left out there by itself, the window names it, and the rest of the mod counts, in a network game, too. For `mod check` it is a mistake.
Pictures need OpenMOO2 0.174.0: an older one leaves them out. If your mod is nothing without them, write `"needs_game": "0.174.0"` into `mod.json`; then it says why it cannot use the mod.

## What happens with your picture

- **The rules do not see it.** A nebula painted as a small cloud slows ships in the same place as before, for the game goes by the player's own data.
- **It is in no save and no recording.** When the mod is switched off or deleted, the game's own picture is back.
- **Of two mods with the same picture** the lower one in the window Mods wins, as with sounds.
- **Open windows:** the map, the main menu and the menus show the new picture at once, every other window when it is opened the next time.
- **The frame of the map** (`buffer0`, number 0): it is widened for wide windows with pieces of your picture, so keep the joints between the buttons where they are. While the bar with the six buttons stays
  grey metal (the numbers 0 to 31 of `0.gpl`), OpenMOO2 writes its own words on it and adds its two buttons in wide windows. A bar in any other colour is shown just as you have painted it, so paint the
  words, too; the two buttons are then missing. Buttons that are held down keep the game's own grey pictures, for they have two pictures each.
- **The scroll bar of the planets list** (`plntsum`, number 13): the Remake has a bar of its own there. As soon as a mod brings this picture, the bar of the original is shown with it, with the
  original's arrows. A new background (number 0) keeps the Remake's bar.
- **The colonies list** (`colsum`, number 0): the track of its scroll bar is part of this background. The Remake tidies the bar of the original; with your background it stands as you have painted it.
- **The main menu** (`mainmenu`): what you see there is the end of its animation, which covers the whole screen and the still painting below it (number 1). A new painting for it has to wait until animations can be replaced.

What `mod picture` writes is a picture of the game. Do not pass it on as it is: a mod needs only the files that you have painted.
