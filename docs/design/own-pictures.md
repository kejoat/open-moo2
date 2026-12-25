# Pictures of the player's own (issues #904, #1021)

Status 2026-12-24: council, audience, news and the invaders' room. Remake only; Classic never looks for such pictures.

A player may put his own painting behind these scenes. The council, which has seats and figures of its own rules, comes first; "The other scenes" below says
what is different there. The council's painting is shown in true colours with the window's own pixels, as wide as
the window, and may have up to 32 round windows for the voters. Everything else is the player's data as before: the leaders' heads, the
candidates, the texts and the menus. **The program contains and ships no such picture**, and nobody needs one: without it every pixel is as before.

## For players

1. Folder `pictures/council` beside the folder of the save games (Windows `%APPDATA%\OpenMOO2\pictures\council`, Linux
   `~/.local/share/OpenMOO2/pictures/council`; with a save folder of your own beside that one).
2. One picture for each shape of window you use, as an ordinary PNG file (8 bits, not interlaced), with any name: `16x9.png`, `21x9.png`, `32x9.png`.
3. Beside each a text file with the same name, `16x9.txt`: where its windows are. `openmoo2-tool picture windows 16x9.png --out 16x9.txt` makes
   it ([`../tools/picture.md`](../tools/picture.md)).
4. The setting `own_pictures` (options, page Graphics, on by default) switches them off without removing the files. The setting `widescreen` must
   be on, because the picture fills the window.

The folder is read when a council meets, so a new picture shows at the next meeting.

The other scenes have folders beside it, need no text file, and are switched off by the same setting:

| Folder | Scene |
|---|---|
| `pictures/audience` | the room of an audience with another empire, one painting for all races, whoever opens it: the player, a message of the empire, its words before an attack; also the answer of a second human |
| `pictures/news` | the news studio |
| `pictures/invaders` | the invaders' speaker close up |
| `pictures/invaders-cave` | their cave, with which that scene begins (less than 3 seconds) |

## Which picture, and where

| Question | Rule | Code |
|---|---|---|
| Which picture? | the narrowest one that covers the window; one up to 5 % too narrow counts as covering (a 21:9 screen is 2.39 wide, a 21:9 picture 2.33); if none covers it, the widest | `ui::choose_hall` |
| How large? | its own proportions, as large as needed to cover the window, cut evenly at both sides (in the 5 % a hair above and below) | `ui::place_hall` |
| A window much wider than every picture | full height, at the sides its mirror image, which gets dark | `HallPainter` |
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
| kind | PNG by its first bytes, whatever its name; chunks with their check sums; the decoder is our own (`formats::decode_png`) |
| dimensions | from the header, before anything is unpacked: 8192 on a side, 20 million pixels |
| unpacked data | exactly as much as the dimensions say |
| text file | every number is whole and fits the picture, at most 32 windows of at most a third of its width and height, the size line equals the picture's size |
| folder | the first 16 PNG files among the first 1000 entries |

What fails gives the usual painting and **one line in the small log** (`logs/openmoo2.log`, always kept) with the file and the reason. It also says how many pictures of a folder can be used. A picture that changed between the look at the folder and the
meeting is checked again.

A picture is read once: it stays in memory until the program ends (as many bytes as it has pixels, times 3; at most 64 MB for all of them, the oldest goes first), so only the
first meeting waits for the file. A changed file is read again, and so is one that only could not be read at that moment, for example because it was still being copied.

## Limits of the trial

- PNG only, because the program reads nothing else. A JPEG has to be saved as PNG first; the program says so in its log when it finds one. Reading it would need another library.
- The player's part of a picture stands still.
- The films and the main menu do not take such pictures.
