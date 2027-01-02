# Added screens look like the original's (#233)

Screens the original does not have (the Rules window, the settings dialog, help boxes, whatever comes later) are built
from the original's own parts, so a player cannot tell them from the original's screens. Owner's wish of 2026-12-18.
This page is the rule book for them; the code is `ui/native_look.hpp` (shared parts), `ui/settings_screen.cpp` and
`ui/rules_screen.cpp` (examples). The original's screens themselves never change.

## Rules

1. **Nothing of the game is in the repository.** Every picture, colour and font comes from the player's data at run
   time. The code holds archive and entry numbers, cut positions and 6-bit colour values only.
2. **Pick the look by the place.** A dialog over a running game is *metal*; a step of the new-game flow is *console*.
   Do not mix them and do not invent a third one: no flat boxes, no thin one-colour frames, no own palettes.
3. **Reuse the parts** below. A part that is missing goes into `native_look`, not into a screen.
4. **Behave like the original**: a button shows its pressed picture while it is held and acts on the release; Escape
   leaves; a click beside a dialog leaves it (a page of the settings only while nothing is changed on it); the right button on an option opens its help box and elsewhere leaves;
   the wheel scrolls lists (an addition). What can be clicked sounds (`Screen::click_sound`: field or button), what
   cannot stays silent.
5. **Readable**: group long lists under headings; labels are short because the heading names the group; one
   explanation belongs to the row under the pointer and stands at a fixed place; the state is shown by a switch or box,
   never by colour alone; what cannot be chosen is dimmed and says why.
6. **English and German**, both checked for room by the test "every text has room" (`tests/ui/native_look_test.cpp`,
   needs `MOO2_LBX_DIR`).
7. **Transitions**: the new-game steps keep the original's fades; a dialog opens and closes at once, as the original's.

## The metal look (`MetalArt`, `MetalPanel`)

The original's settings dialog ([`../re/game-menu.md`](../re/game-menu.md)), palette 0.

| Part | How |
|---|---|
| Frame | the dialog's picture with its title, switch column and button wiped (`fill_with_tile`: plain rows or columns next to them are repeated over them), made larger by `stretched`, which repeats a range whose ends fit together without a seam: rows 173..230 (the notches of the side pipes repeat every 58 rows; a lower dialog leaves out whole pieces of 58), columns 74..179, or 99..177 for a dialog wider by whole pieces of 79 |
| Title | our lettering (`draw_metal_title`), capitals 9 high, light grey with a shadow, centred, 17 below the top |
| List field | 22 from the left, 32 below the top; rows 17 apart, the first at 38; labels 52 from the left |
| Labels | font 2, spacing 1, orange (63,34,0); outline black, at the shade pixels (15,5,0) |
| Headings | font 3, grey (41,41,44), no switch beside them |
| Dimmed row | the label at about half its brightness; the explanation says why it cannot be changed |
| Switch | the 22 x 12 switch in the column, 26 from the left, 3 below the row's top; the column runs on without a switch beside other rows |
| Choice | its value right-aligned in the label's colours; a click takes the next one |
| Volume | the ten segments of the original's volume bars, 155 x 12 |
| Explanation | below a line of the field's own border; font 2, green (18,36,14), at most three lines of 13 |
| Buttons | in a recess (`draw_socket`), 20 high, as wide as the longer of both languages needs; further rows 33 apart, so that the recesses meet (`MetalPanel::rows`); a word that is no button stands in the same recess (`draw_socket_field`) |

**Other palettes**: the dialog opens over any screen and keeps that screen's palette. `NativePainter` turns every colour
into the closest one there, with the original's own colour search (as its message boxes do). Lit parts
(`NativePainter::lamp`) are blue; where the palette has no usable blue (the new-game screens) they are green, otherwise
on and off would look alike.

## The console look (`ConsoleArt`)

The original's custom race screen ([`../re/new-game.md`](../re/new-game.md)), palette 9 with that screen's colours.

| Part | How |
|---|---|
| Frame | the pipe frame with the green grid, 640 x 480, and the name plate at (131, 0) for the title |
| Headings | font 4, left edge 2 left of the boxes below them |
| Options | box 14 x 9 (free, taken, not available), label 20 right of it in font 2, then a dotted leader (a dot every 4 pixels) and a right-aligned remark; rows 16 or 17 apart |
| Explanation | below the list: the option's name in font 3, then up to six lines of 13 |
| Buttons | 21 high at y 448 in the lower corners of the frame |

Colours are palette entries of that screen: free 145/149, taken 122/157, not available 137/145 (shade/body), outline 119.
The row under the pointer is written as bright as a taken one; its box still shows the state.

## The frame of the main screen (`ConsoleFrame`, #1726)

For large pages the original does not have (the campaign editor, S99), on a canvas of any size. The keys are cut as on the wide galaxy map (`MapLayout`), the pipes grow by their own rows, the plate and the panel at the right are as wide as
asked for. Our words stand on a dark field in the metal, over the painted ones: letters {58,58,62} on {7,7,9}; keep these or lighter ones, a test measures at least 4.5 to 1.

## Shared parts

- **Buttons** (`ButtonArt`, `draw_button`, `ButtonRow`): the original's buttons carry their word in the picture.
  `blank_face` replaces the rows of the lettering by even steps between the plain rows above and below;
  `with_width` adds or removes columns in the middle; the label is written in our own lettering (below). Dimmed = the
  same face at 60 % brightness (the original darkens its dimmed buttons alike). Held = the pressed picture; the word turns
  orange, brighter at its upper and left edges.
- **Scroll bar** (`ScrollBarArt`, `ListScroller`, `draw_scroll_bar`): track and arrows of the original's fleet panel, the
  thumb in its green. Arrow = one row, wheel = three rows, the thumb can be dragged, a press in the track brings it there.
  It is only drawn when there is something to scroll.
- **The bar in a frame** (`ui/frame_bar.*`, #2986, S220): for a list whose bar stands in the metal of its screen; so far the planets list of the Remake. Two rails from end to end,
  a button of 25 rows at each end with a silver arrow on a dark blue recess, a dark well without a gap, and a silver handle with three grooves in its middle that is never lower than 19 rows. It is
  our own drawing, one letter for each of 32 shades (6-bit values); `make_frame_bar` looks each shade up in the palette of the screen. Pressed: the light falls on the other edges, the recess is
  darker and the arrow a row lower. Held: the handle is two shades lighter. It only draws; places and clicks stay with the list. Where a mod has painted the picture of the old bar
  (`plntsum` 13, #2945), that bar is shown with the original's arrows. Classic never asks for it (`PlanetsBarLook::original` is the default).
- **The tidied bar of the colonies list** (`ui/colony_bar.*`, #2987, S223): the original's blue bar on one axis. The arrows are the player's own pictures, moved at run time; the right half of the free one
  stands on the left, too, and the lower one is the upper one upside down. The metal is drawn in eleven greys of our own. The round ends of the track lie over the handle: silver of grey 121, partly see-through,
  each mixed tone as the closest colour of the palette. The handle has the length of the original's and goes evenly from one end of the track to the other. Where a mod has painted the background
  (`colsum` 0), the bar is shown as painted.
- **Help box** (`HelpBoxScreen`, `draw_help_box`): the original's text box with a title. Any click or key closes it. The
  original's own help boxes (a right click on a part of a screen, texts from the player's data) are `HelpWindow` with one table
  per screen in `help_areas.*` (#258, [`../re/help-areas.md`](../re/help-areas.md)); a screen names its table in `Screen::help()`. The
  list of keys (F1, `KeyHelpScreen`) is one with two columns.
- **Without game data** (tests) the screens work the same and draw nothing, so behaviour is tested with made-up data.

## Lettering (`ui/lettering.*`, #537)

The words on the original's buttons are painted: wide capitals, thick stems, thin bars, soft edges. They are the same
English pictures in all five language editions, in many sizes, and F, K, Q, X, Z, the umlauts and the digits do not occur in the wide
style. Letters cut out of them at run time (tried 2026-12-24) look mixed within one word, so the letters are **our own
drawing**: `lettering.cpp` builds each from a few strokes on a grid of quarter pixels. No shape is taken from the game, and
they need no game data.

- **Styles** (`LetterStyle`: height, widths, strokes, gaps): metal buttons (capitals 8 high, stems 3.5 pixels), console
  buttons (7, 2.5), titles of metal dialogs (9, 4.25), tabs of the lists with small letters (7, 2; a one-pixel ring). A further place
  is a new set of numbers, not new letters. The three menus have letters of their own with thick and thin strokes: `ui/menu_letters.*`
  ([`menus.md`](menus.md) "Letters").
- **Broad letters** (`LetterFace::broad` and `serif`, `src/broad_letters.cpp`, #1439): the names on the buttons of the race choice (15
  high, small letters 11, stems 3.25, narrower in long names, bars 1.75) and the title above them (27 high, stems 7, little feet). Small letters
  and the slanting capitals have drawings of their own there, the other capitals are the common ones in these measures.
- **Colours** (`LetterLook`, one for each state): soft edges are mixed with what is on the screen and matched to its
  palette.
- **Long words**: `fitted_word` takes the widest of five widths that fits; the letters and stems get narrower, the height stays.
- **A character without a drawing** (`can_letter`): the whole word is written in the game's font, never two styles in one word.
  Drawn are A to Z, a to z, German umlauts, digits and ` .,:;!?-+/()'&%`. A new language adds its letters there.
- **Used by** `draw_button`, `draw_metal_panel`, the four added sort words of the colonies list and the added column
  headings of the wide colonies and planets lists. Use it for a word beside
  painted ones; texts, lists and values stay in the player's fonts, as in the original.
- **German words on the race choice** (`ui/race_words.*`, #1439): German data and the Remake only. All 14 buttons, the one for the last
  own race and both titles. Where a button's lit picture differs from the normal one, there is the word; the plate under it is taken
  from the other buttons of the column, whose words leave that place free. A place darker than the way from the clean metal above it to that below is the soft edge of a letter and does
  not count; such places and those never seen are filled from the row or the column, whichever changes less (#2431: the shining ends of a button say
  nothing about its middle). The names are
  the data's as the lists show them (natural names, #1051); "Eigenes", "Letztes", "VOLK WÄHLEN" and "BILD WÄHLEN" are ours. Letters
  only use palette entries of the painted pictures, because the portrait's part of the palette changes with every people.
  **Soft edges** (#1682): the painted strokes end in one pixel of half-tone, which `LetterLook::soft` lays around ours by side: beside a
  dark stroke the metal keeps about 2/3 of its light, in an inner corner 1/3; beside a lit one it shines a tenth brighter, and the lit strokes are a
  pixel wider (on our buttons that pixel is two thirds full), but not into the holes of closed letters (#2344); the title's edges are half as bright as the title. On the buttons ours go two thirds
  of this way, as in the menus (`kLetterSoftness`, S176); how wide the letters of a name are does not depend on it. The strokes themselves keep the painted colour. A word that would need letters
  narrower than the painted ones (`race_name_tier` over `kNarrowestName`) wants another word, not narrower letters.
  `race_words_data_test.cpp` compares each painted button with ours and the same word, and checks Classic and the English data.
- **Tests**: `tests/ui/lettering_test.cpp`; `lettering_data_test.cpp` compares our words with the painted ones
  (`MOO2_LBX_DIR`) and writes enlarged pictures of both and of all our buttons with `OPENMOO2_PICTURES_DIR`.

## A new setting

[`menus.md`](menus.md) "Where a new setting goes": one line in `core/setting_places.hpp`, and a row in `src/ui/src/settings_rows.cpp`
(`switch_row`, `choice_row`, `volume_row`, `action_row`) unless it is a switch of a shared table such as `kComfortFlags`. Headings, height, scrolling,
keys, help box and the checks of the tests follow by themselves.
