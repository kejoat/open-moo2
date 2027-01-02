# Pictures of the player's own (issues #904, #1021, #1177)

Status 2026-12-26: council, audience, news and the invaders' room; PNG, JPEG, WebP, BMP, TGA and GIF files. Remake only; Classic never looks for such pictures.

A player may put his own painting behind these scenes. The council, which has seats and figures of its own rules, comes first; "The other scenes" below says
what is different there. The council's painting is shown in true colours with the window's own pixels, as wide as
the window, and may have up to 32 round windows for the voters. Everything else is the player's data as before: the leaders' heads, the
candidates, the texts and the menus. **The program contains and ships no such picture**, and nobody needs one: without it every pixel is as before.

## For players

1. Folder `pictures/council` beside the folder of the save games (Windows `%APPDATA%\OpenMOO2\pictures\council`, Linux
   `~/.local/share/OpenMOO2/pictures/council`; with a save folder of your own beside that one).
2. One picture for each shape of window you use, with any name: `16x9.jpg`, `21x9.png`, `32x9.webp`. "Kinds of files" below says which files work.
3. Beside each a text file with the same name, `16x9.txt`: where its windows are. At least six windows are needed. `openmoo2-tool picture windows 16x9.jpg --out 16x9.txt` makes
   it ([`../tools/picture.md`](../tools/picture.md)).
4. The setting `own_pictures` (options, page Graphics, on by default) switches them off without removing the files. The setting `widescreen` must
   be on, because the picture fills the window.

The folder is read when a council meets, so a new picture shows at the next meeting. Which picture is in use, and why another one is not, says a list in the game: options, page Graphics,
"Own pictures in use..." ([`own-files.md`](own-files.md)).

The other scenes have folders beside it, need no text file, and are switched off by the same setting:

| Folder | Scene |
|---|---|
| `pictures/audience` | the room of an audience with another empire, one painting for all races, whoever opens it: the player, a message of the empire, its words before an attack; also the answer of a second human |
| `pictures/news` | the news studio |
| `pictures/invaders` | the invaders' speaker close up |
| `pictures/invaders-cave` | their cave, with which that scene begins (less than 3 seconds) |

`pictures/pointers` holds mouse pointers and has rules of its own: [`mouse-pointers.md`](mouse-pointers.md) "The player's own pictures".

The talks of a campaign do not use these pictures yet: they show the original's rooms (`RoomScreen`, #2465).

### Kinds of files

| Ending | Works | Does not |
|---|---|---|
| `.png` | 8 bits for each colour, not interlaced | 16 bits, interlaced |
| `.jpg`, `.jpeg` | colour and grey, also progressive ones | colours for printing (CMYK), 12 bits, lossless, arithmetic coding |
| `.webp` | with and without loss | animations |
| `.bmp`, `.tga` | the usual ones, also packed | rare variants, a BMP with a JPEG or PNG inside |
| `.gif` | the first picture of an animation | the other pictures |

- **Two files with the same name:** the first of this order wins: PNG, `.jpg`, `.jpeg`, WebP, BMP, TGA, GIF. With `16x9.png` and `16x9.jpg` in the folder only the PNG
  is used, even when it is damaged. Large and small letters count as the same. The log names the file that was left out.
- The content decides how a file is read, not its ending: a JPEG named `.png` works.
- The picture is shown as it is stored. A note "turn me" of a camera and colour profiles are not followed, and transparent places are not see-through (in a GIF they are black).
- **A picture that cannot be used** is left out: another one of the folder is shown, or the usual painting. The first one in a run of the program is named in a box, in English or German, with the reason and what
  helps; the log names all of them. The same goes for a damaged PNG, and for a picture of the council whose text file is missing or does not say where the windows are (#1733).

## Which picture, and where

| Question | Rule | Code |
|---|---|---|
| Which picture? | the narrowest one that covers the window; one up to 5 % too narrow counts as covering (a 21:9 screen is 2.39 wide, a 21:9 picture 2.33); make a picture for such screens 2.4 times as wide as high (they have 2.37 to 2.39, and 2.33 leaves a strip at both sides that the picture does not fill); if none covers it, the widest | `ui::choose_hall` |
| How large? | its own proportions, as large as needed to cover the window, cut evenly at both sides (in the 5 % a hair above and below) | `ui::place_hall` |
| A window much wider than every picture | full height, at the sides its mirror image, which gets dark; in the audience black instead, and the picture's outer edge fades into it (#2618) | `paint_own_picture`, `OwnSides` |
| Which windows are seats? | those of which at least four fifths are seen; so the outermost pair of a 16:9 picture is used on a 16:10 screen, a little cut | `ui::seen_windows` |
| Fewer than six seats | the usual hall and a line in the log | `CouncilScreen` |

## The voters

- **The vote does not change.** The rules, the order of the votes, the count and the random numbers are those of the simulation, which knows
  nothing of the picture. The screen's stages, clicks and keys are the same (test "the vote is the same with and without").
- **Order of the seats:** the lines of the text file, and the tool writes them from outside to inside, left and right in turn. The voter with the
  most votes takes the first, as in the original's hall.
- **More than six voters** (only with more than eight empires) sit there all at once when there are seats for them. The original's six seats need
  rounds, in which the human comes last because he votes last (S60). Here he sits at his place by votes
  (`CouncilVoterView::place`) and still votes last. With fewer seats than voters there are rounds as before.
- **Heads:** each empire's largest picture, of the left side or the right one, fitted into the ellipse: half way between stretching it onto the window
  and keeping the face's proportions. The speaking head moves at the original's pace.
- **Candidates and the figures of the ceremony** are half transparent in the original, and the old hall is painted into them. How much of it, was measured
  with the hall's own edges that are found again in the figures of all 13 races (2026-12-24): 0.36 in the upper rows, from row 347 growing evenly to the
  whole at row 445. That part is taken out of their colours, and the new hall shines through instead: 0.1 in the upper rows, everything at the feet. So
  they keep their own colours, no edge of the old floor or wall is left, and their outline gets a soft edge of one pixel.
- The candidates stand further to their side than in the original, so that the middle of the hall is seen between them: as many columns as the line
  `candidates` of the text file says (0 to 110; 45 without it).
- The painting itself stands still: the flicker of the original's lights belongs to its own picture.

## How it is drawn

1. `CouncilScreen::true_scene` paints picture, heads and figures as large as the window (`ui/own_hall.*`, `render/true_colour.*`). Layers are kept, and
   it is painted again only when something moves.
2. The 640x480 screen draws only texts and menus and leaves the rest open in a colour no text uses. It is drawn twice, with a dark and a light such colour;
   `app::SceneStage` sees from the difference where the scene shows through, wholly or in part. So boxes of every kind lie
   over it, and one that darkens what is below darkens the scene.
3. Texts and boxes are enlarged with sharp edges as in every other window; pointer and fades go over all.

It does not use the canvas (640 to 1280 columns), so **32:9 costs no wider canvas**: only this scene is painted that wide.

## The other scenes

There the original draws figures and lights **onto** its painting. So the middle of the picture, as high as the picture and 4:3 wide, has to show the original's painting at the same
place; it may be finer. Left and right of it the player paints what he likes. The picture is always as high as the painting (`ui::place_scene`), and the window's
sides cut it evenly. A window higher than 4:3 keeps the original's painting.

**A window wider than the picture:** news and invaders have the picture's mirror image at the sides, as the council. The audience has none, for its slanted pillars would meet their image in a V (#2618):
beside the picture it is black, and the picture's outermost columns fade softly into it. The fade is as wide as what the picture has beside the painting, 24 to 120 of the painting's columns. So the
painting itself is darkened only when the picture has less than 24 columns beside it (a 4:3 picture). The answer of a second human is the same room. A window that the picture covers shows all of it, without a fade.

Code: `ui::ScenePainter` and `ui::OwnScene` (`ui/own_scene.*`). For every picture of the animation:

1. The program knows from all pictures of the scene which pixels ever change by more than 8 of 255 (`ScenePainting::moving`), grows that area by 4 pixels and gives it a soft edge.
2. Outside of it the window shows the player's picture alone.
3. Inside it shows the original's picture of the moment, and as much of the player's picture as the original lets its painting shine through:

| Scene | Moving pixels | Shines through | Why |
|---|---|---|---|
| audience | 21 to 27 % by race | 0.62 above row 320, below it nothing | the ambassador is half transparent, the lamp and the light at his feet are not; measured with the room's own lines in the pictures of all 13 races, 2026-12-24 (0.54 to 0.69 by rows) |
| news | 6 % | nothing | head and arms of the reader, the screens on the wall and in the desk are solid |
| invaders, speaker | 68 % | nothing | the creature fills the painting |
| invaders, cave | 31 % | everything | only the light of the fire moves, so just the difference to the painting at rest is added to the picture |

4. Towards the left and right edge of the painting (24 columns) the original fades into the picture, so a light that flickers does not end in a line. The news studio's wall screen that the painting's edge
   cuts off is still at its outer end for the same reason.

If the middle equals the original's painting, nothing of this can be seen; the more it differs, the more a soft outline of the old painting shows around what moves. While a
room fills at the beginning of an audience, and in the empty room of a refusal, only what is there at that moment is the original's.

Painting at rest: the first picture of the audience's entrance, the first of the studio and of the cave, the first of the speaker's loop (picture 25 of the room).

## Files from outside

A picture may come from anywhere. Before it is used:

| Check | Limit |
|---|---|
| ordinary file, size | 64 MB (a painting of 7680x2160 has about 33); the text file 16 KB |
| kind | by its first bytes, whatever its name (`formats::picture_kind`); TGA has no mark, so its header must be a possible one |
| dimensions | from the header, before anything is unpacked: 8192 on a side, 20 million pixels |
| memory | the library says before it unpacks how much it needs; more than 16 bytes for each pixel and 16 MB is refused |
| content | whole and without contradiction: a file that ends too early is refused, never shown half. PNG has check sums; in the other formats a changed byte can also give a picture with wrong spots |
| time | a JPEG with more than 32 passes is refused (the library's own limit) |
| text file | every number is whole and fits the picture, at most 32 windows of at most a third of its width and height, the size line equals the picture's size |
| folder | 16 pictures among the first 1000 entries, PNG files first |

What fails makes room for the next best picture of the folder, or the usual painting, with **one line in the small log** (`logs/openmoo2.log`, always kept) with the file and the reason. It also says how many pictures of a folder can be used. A picture that changed between the look at the folder and the
meeting is checked again.

A picture is read once: it stays in memory until the program ends (as many bytes as it has pixels, times 3; at most 64 MB for all of them, the oldest goes first), so only the
first meeting waits for the file. A changed file is read again, and so is one that only could not be read at that moment, for example because it was still being copied.

## Who reads what

`formats::decode_picture` (`formats/picture_file.*`) is the one way for the game and for `openmoo2-tool picture`.

- **PNG: our own reader**, as before #1177. The library can read PNG too, also the 16-bit and interlaced files ours refuses. Ours stays, because the program needs it anyway (tests,
  captures), because every file that worked works the same, and because one reader for each format is enough.
- **JPEG, WebP, BMP, TGA, GIF: [Wuffs](https://github.com/google/wuffs)** 0.4.0-alpha.13 (decision S133), a library made for files from anywhere: its code is generated from a
  language in which limits and overflows are proved when it is compiled. Our own lines around it are not proved, so they are few: `picture_file.cpp`.
- How it comes in: a recipe in `cmake/vcpkg-ports/openmoo2-wuffs` loads the project's release file, one C file, and checks its hash. We compile it ourselves
  (`wuffs_library.cpp`), only the parts named in `wuffs_parts.hpp`, so the memory check and the fuzzer see into it. Its special code for single processors is off.
- On Windows that one file is compiled without optimisation, see "A check that the compiler dropped" below.
- Not taken in, though the library has them: QOI, netpbm, WBMP, ETC2, NIE, handsum and thumbhash. Hardly a player has a painting in one of them, and every reader is one more way in.
- Fuzz target `fuzz_picture` with seeds of our own making (`tests/fuzz/make_picture_seeds.py`). New versions: [`../release.md`](../release.md).

### A check that the compiler dropped

Found by our own test on 2026-12-26, before the library was in any release: a packed BMP file that was cut was read behind its end, one byte or more, in the optimised Windows build.

- **What happens.** The library unpacks such a file in a loop with a state: state 0 reads the first byte of a pair, states 1 and 2 the second. Each state first compares the
  read position with the end of the data. MSVC 19.52 with `/O2` or `/Ox` sees that state 0 always goes on to state 1 or 2 and jumps there directly, but to the place *behind* their
  comparison, as if the one in state 0 still counted. In between the position has moved on by one byte (seen in the machine code it writes).
- **With which switches.** Only with `/O2 /Ob2` (the preset `windows-checked`), not with the `/O2 /Ob1` of `windows-release`, in which the setup is built: tried 2026-12-26 with MSVC 19.52, the line below
  taken out. So the tests in the release build alone would not have shown it, and the released program would not have had the fault with this compiler. The next one may decide otherwise.
- **Whose fault it is.** By our reading the compiler's: the source compares every time, and we found nothing in it that would allow leaving a comparison out. The library's proof covers its
  source, not what a compiler makes of it. With `/Od`, `/O1`, or `/O2` and the stage of the optimiser switched off that joins such jumps (`/d2SSAOptimizer-`), the result is right.
- **How it is stopped.** `wuffs_library.cpp` has `#pragma optimize("", off)` for MSVC. It stands in the source and not in the build options, so it holds for every Windows build: the release,
  the checked one and those of the server. `/O1` was right in the trial too, but only without the optimiser no other place can be hit that we have not seen.
- **Price.** A picture of 7680x2160, the largest shape we know, takes 0.8 (JPEG) or 1.6 seconds (WebP) instead of 0.3 or 0.6, once a run of the program.
- **Linux.** Not affected: GCC 15.2 with `-O2` (the release) and `-O3`, and Clang 21 with `-O2`. There the file is optimised as usual.
- **A second precaution there.** The library calls `memset` with a null pointer and the length 0 for an empty row. Nothing happens by it, but the rules of C++ let GCC and Clang conclude that the
  pointer is not null, and drop checks. `-fno-delete-null-pointer-checks` for this one file forbids that in every Linux build (`src/formats/CMakeLists.txt`). Found by the fuzzer, 2026-12-26.
- **How it stays so.** The test "what lies in memory behind the end of a file is never read" reads every cut file with different bytes behind it, in every format; it fails in an optimised build
  without the line above. The memory check on Linux cannot find such a fault, because it runs without optimisation and with another compiler. So these tests have to run in an optimised build of
  every compiler we ship with (the server does it with every run: for Linux in the complete release build, for Windows in the small program `openmoo2_reader_tests` of the preset `windows-checked`, #1401), after each new version of the library or of a compiler ([`../release.md`](../release.md)).

## Limits of the trial

- The player's part of a picture stands still.
- The films and the main menu do not take such pictures.
