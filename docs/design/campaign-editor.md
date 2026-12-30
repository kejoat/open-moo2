# Campaign editor (issue #288)

Status 2026-12-28: **design; building has begun with low priority (S154)**: the document (step E2, #1498), the guide of five pages (step E3, #1638) the first large page in the frame of the main screen (step E4, #1726) the chart in the simple view (step E5, #1948) goals and events on the star map (step E6, #2100) the list of mistakes and gaps and the texts in two languages (step E7, #2491 and #2515) are there. The first ten minutes, what is missing in the program and the steps to the first
line of code: [`campaign-editor-steps.md`](campaign-editor-steps.md) (font, order and frame decided 2026-12-24). The campaign system it edits: [`campaign.md`](campaign.md)
(#287); decisions: ADR [0014](../decisions/0014-campaigns.md). The owner chose the look from three local
mock-ups (section 9).

**The owner's wish:** an intuitive editor for everyone, in which a whole campaign is put together as a flow chart, with
videos, texts, goals, conditions and flags per map. It must not look like a complicated technical editor, but have lots
of options. In the style of the original, made for high resolutions and wide screens.

## 1. Who uses it

| Who | Wants | Gets |
|---|---|---|
| **The storyteller** (most people): knows the game, never made a mission | a story with three to five maps in one evening | guided start, templates, generated maps, sentences, play from here |
| **The map maker**: likes to balance and to surprise | exact starts, reinforcements, branches, values per difficulty | the extended view, the map page, events |
| **The translator** | all texts of one language beside another | the text page, nothing else is needed |
| **Our own first campaign** | maps to build and try, its finished files to look at and to test | its texts stay in files of their own ([steps](campaign-editor-steps.md), section 6) |

**Five rules for every page**

1. Words of the game, no words of programming: *station, goal, event, what comes along*. Never *node, trigger, boolean,
   ID*.
2. Nothing can be broken: everything can be undone, everything is saved, no question "are you sure" except for deleting
   a whole campaign.
3. One page, one question. What most people never need is behind **More options**, and a dot shows when something is set
   there.
4. Always visible: what is missing and what to do next, in one sentence with a button that does it.
5. What you see is what the player sees: previews use the real screens of the game.

## 2. The five most common tasks

**A. A new campaign in five steps** (the guide; every step can be skipped and repeated)

1. NEW. Pick a template: *two maps*, *a choice in the middle*, *three acts*, *last stand*, *empty*. Each is a complete,
   playable campaign.
2. Title, one sentence about it, your name. Who is the player: a race, or "the player chooses".
3. The chart appears with the template's stations. Click a title to rename it.
4. For each map: size and opponents (three pictures: *small and quick*, *normal*, *large*) and one goal from a list of
   eight.
5. PLAY. The editor starts at the opening; after leaving the game you are back where you were.

**B. Add a map with a goal**

1. Drag MAP from the bar onto the chart, or onto a line: then it is inserted between the two stations.
2. Double click: the map's pages open (*Galaxy, Start, Briefing, Goals, Events*). Galaxy: NEW GALAXY until you like it,
   KEEP THIS ONE.
3. Goals: ADD A GOAL, pick a card ("Hold systems"), and the sentence appears: *The player must* [hold] [3] *systems*
   [until turn 80]. Click a field, choose a value.
4. Click a star on the small map while a field asks for a place: it is filled in.

**C. Let the story split and join**

1. Drag CHOICE behind a station; it starts with two options.
2. Type the two answers; drag the line of each to a station. To join, drag both lines to the same station.
3. For "the story goes on after a defeat" drag the red socket of a map to a station. Without a line it says *try again*.
4. An option only for some players: *This answer needs* [the envoy is safe]. The flag can be made right there.

**D. A scene before the map**

1. Drag SCENE onto the line in front of the map.
2. ADD: *Somebody speaks* (race, text), *Picture and text*, *Film*, *Clip of the game*, *Text on stars*. Files can be
   dropped from the desktop.
3. Write the text under the picture; the preview beside it plays the step as in the game, with sound.
4. Order by dragging. PLAY THE SCENE shows it from the start in full size.

**E. Test and share**

1. PLAY FROM HERE on any station. A small box asks for what would have happened before: flags, what comes along
   (*typical values* are filled in).
2. CHECK shows a list: red = cannot be started, yellow = should be looked at. A click leads to the place and marks the
   field.
3. PACK: cover, version, authors, licence, languages. Result: one file `name.omcampaign` and a button that shows the
   folder.
4. The file is loaded again and checked as a stranger's file would be, before the editor says *ready*.

## 3. The screens

```
┌ title plate: name of the campaign, saved state ── pages: Chart · Texts · Check · Pack ── Simple/Extended ┐
│                                                                                     │ selected station   │
│   chart (pan, zoom)                                                                 │ picture, title     │
│                                                                                     │ the few important  │
│                                                                                     │ fields, big buttons│
├ add: Map · Scene · Choice · Ending ─ undo, redo ─ zoom ─ what is missing ────────────┴──── PLAY FROM HERE ┤
```

| Page | What it shows | Simple | Extended adds |
|---|---|---|---|
| **Chart** | stations with picture, title, one line of content, lamp for the state; lines with *won*, *lost*, the answer | add, move, join, rename | conditions on lines, colours and comments, variables, order of links |
| **Galaxy** (map) | the galaxy as the game draws it; size, age, opponents | size, opponents, new galaxy | seed, all generator options, freeze, stars and planets by hand, from a saved game |
| **Start** (map) | who owns and knows what; what comes along | strength of each opponent (weak, equal, strong), peace or war, "fleet comes along" yes / no | money, technologies, leaders, ships, colonies per empire; limits of the bag |
| **Briefing** (map) | the real briefing box, texts are edited in it | one page, picture | several pages, voice, music |
| **Goals** (map) | sentences for goals and defeats; the small map; the tracker as the player will see it | eight goal cards, required / optional | all conditions, *all of / any of / not*, hidden goals, points, values per difficulty, effects |
| **Events** (map) | a time line of the turns with the events on it, sentences below | eight cards (*message on turn*, *reinforcements*, *attack*, *new goal* ...) | all conditions and effects, repeating, order |
| **Scene** | steps as a strip, the preview, the text | five kinds of steps | duration, movement, music, voice, conditions, time marks of subtitles |
| **Choice / Ending** | the real screen, edited in place | texts, picture, target | conditions, effects, points, parts of the epilogue |
| **Texts** | a table: station, text in language A, text in language B, state | type and go on with Tab | export and import as a table (CSV), notes for translators |
| **Check** | section 5 | list with *show me* | the same |
| **Pack** | cover, authors, licence, version, languages, size | all needed | needed mods, rule options, names of ranks |

**Simple and extended are the same data.** Switching never changes anything. If a map uses something that only the
extended view can edit, the simple view shows the whole sentence, readable but with a lock, and a button *edit this in
the extended view*.

## 4. Goals and events as sentences

- A goal is a **sentence with fields**. A field looks like a lit key of the game, with a small arrow; click = a list, a
  number with + and -, a star on the map, or an empire by its banner. The sentence stays grammatical in every language,
  because each language has its own pattern with places for the fields; the order of the fields may differ.
- Parts in square brackets are fields, parts in round brackets are optional and appear as a dim *+ until a turn*:

| Card | Sentence |
|---|---|
| Hold systems | *The player must* [hold] [3] *systems* (*for* [5] *turns*) (*until turn* [80]) |
| Settle a place | *The player* [must] *have a colony at* [the gate] (*until turn* [40]) |
| Destroy an empire | [The rival] *must be destroyed* |
| Make an ally | *The player must have* [an alliance] *with* [the rival] |
| Survive | *The player must survive until turn* [60] |
| Know something | *The player must know* [technology] |
| Bring a fleet home | [The convoy] *must reach* [home] *with at least* [2] *ships* |
| Save money | *The player must have* [500] *BC* |

- *must / can* switches between required and optional and turns the lamp from red to blue.
- **Events** read the same way: *On turn* [20], *if* [the gate] *belongs to* [nobody]: [the rival] *says* [text] *and*
  [2 cruisers] *appear at* [the gate] *for* [the rival].
- Several conditions are lines below each other with *and* / *or* in front; groups only in the extended view.
- A value per difficulty: a right click on a number (or its small triangle) opens three fields.
- **Nothing to type twice:** the text for the player is the sentence itself until the author writes an own one.
- Typing works too: in ADD, "hold 5" finds the card and fills the number.

## 5. Checks in plain words

They run all the time on a copy, after each change and within a blink; the lamp of a station and the line at the bottom
show the result. Each has a sentence, the place, and a button where a repair is safe.

| Kind | Example |
|---|---|
| Way | "Nobody ever gets to *The long way back*: no line leads there." · "After *Convoy 7* the story stops: it needs a line or an ending." |
| Goals | "*Hold 12 systems* cannot be reached: this galaxy has 9 systems the player can settle." · "The limit is turn 10, but the place must be held for 15 turns." · "The goal names a star, but every run has another galaxy. KEEP THIS GALAXY" |
| Contradictions | "Winning and losing ask for the same thing." · "This flag is asked for but never set." · "The counter can reach 8 at most on this way, the line asks for 10." |
| Opponents | "*Second moon* has no opponent and no turn limit: nothing can happen." |
| What comes along | "On the way over *Exile* the player may arrive without ships. Give a lower bound?" |
| Words | "3 texts have no German version." · "This text is longer than the box (14 lines, 11 fit)." · "There is no empire *friend* on this map, the player would see `{empire:friend}`." |
| Files | "The film is an MP4. The game plays WebM; here is how to convert it." · "The picture is 4000 pixels wide; it will be reduced to 1920. DO IT" |
| Packing | "The package would contain a file of the original game: media/x.png." · "No licence chosen." |

A goal that is merely hard is not an error: the checks say only what is certain. Whether a map is fun is found out by
playing; after a test the editor shows the result ("won on turn 63; gold is set to 50").

## 6. Undo, saving, play from here, sharing

- **Undo and redo** for everything, at least 500 steps, with words ("Undo: goal *Hold 3 systems* deleted"). Every change
  is a command on the document (as in a4's editor), so undo and the checks share one path. Typing in one
  field is one step; moving a station is one step.
- **Saving**: there is no unsaved state. The file is written one second after the last change. **Backups**: one per day and one
  before each pack, ten of them, with a list of what differs. (Simpler than first written here, where a journal was played again after
  a crash: [steps](campaign-editor-steps.md), section 3.4.)
- **Versions**: SAVE AS A VERSION with a name, the author's own milestones.
- **Files**: one folder per campaign in the player's user folder (`campaigns/work/<id>/`), the same layout as inside the
  package. Text files in a fixed order, so friends of Git are happy.
- **Play from here** starts the real game in the same window with a run made for the test: flags, bag, difficulty, also
  "with the goals reached" to see what follows. In the test game a small bar offers: *back to the editor*, *turn 10
  further* (the computer players play on), *this goal is reached*, *show conditions* (each with its present value). Such
  runs never give medals.
- **Share**: PACK makes the file. **Change the work of others**: OPEN A COPY; the editor gives it a new id, writes the
  original into `based_on` and keeps the list of authors; names are only added. The licence the author chose is shown
  first; with "do not change" the editor opens the campaign to look at, not to pack.

## 7. Keyboard, mouse, controller

| Input | Effect |
|---|---|
| Left click / double click | select / open |
| Drag on a station, on a socket, on empty space | move, draw a line, pan |
| Wheel | zoom about the pointer; in lists scroll |
| Right click | a short menu with the three to five things that make sense there; on a field the help, as in the game |
| Arrow keys, Enter, Escape | walk along the lines, open, back |
| Tab / Shift + Tab | next / previous field |
| M, S, C, E | add a map, scene, choice, ending behind the selected station |
| Ctrl + Z, Ctrl + Y, Ctrl + C, Ctrl + V, Delete | as everywhere; stations can be copied between campaigns |
| F5 | play from here |
| F8 | next point of the check list |
| F1 | help for this page; a first visit shows three short hints, never again |
| Ctrl + F | find a station, a text, a flag |

All of it is reachable without the mouse, and nothing needs a double click or a right click: there is always a button.
Targets are at least 44 units high in the large size, so that a controller or a touch screen works: directions walk the
lines and the fields, two buttons open and go back. Controller support comes with that of the game, not before.

Colour never stands alone: *must* and *can*, *won* and *lost* differ in colour **and** in shape and word.

## 8. Sizes from 1280 x 720 to 4K

The game draws in 480 rows. An editor in that size would have room for four stations, so the editor is drawn **at window
resolution**; this is the first screen of the project that does so (decision 2 in ADR 0014).

- One unit = window height / 1080, times the size the user sets (80 % to 150 %), but text is never smaller than 13
  pixels.
- All positions are in units; the pages are grids whose columns have a smallest width.

| Window | What changes |
|---|---|
| 1280 x 720 | the side panel is 300 pixels wide, the bars are lower, the chart shows about 6 x 4 stations; secondary words of buttons are left out, the picture stays |
| 1920 x 1080 | the reference |
| 2560 x 1440, 3840 x 2160 | the same picture, sharper (by units); with a smaller user size more stations |
| 21:9 | the chart gets the room; the side panel may show two columns |
| 4:3 from 1280 x 960 | as 1280 x 720 with more rows |

- Own drawing (lines, lamps, stars) is made by code at any size. Parts of the game are enlarged by whole numbers (2 at
  1080, 3 at 1440, 4 at 2160), so that they stay crisp; frames are put together from tiles
  ([`native-look.md`](native-look.md)), so their width does not depend on the factor.

## 9. The look of the game

- **From the player's data at run time**, cut and put together with the rules of [`native-look.md`](native-look.md):
  frame of the dialogs, button faces without letters, switches, scroll bars, star field, portraits of races and leaders,
  ships, planets, buildings, the rooms of the scenes. Nothing of it is in our files or in a package. The previews are
  the game's own screens.
- **Without** (for example a missing archive): plain frames drawn by code, everything works. Automatic tests run this
  way.
- **Letters**: headings and buttons in the game's fonts; texts that are read and written for a long time, the table of
  texts and foreign characters in **Inter** (decided, S101; SIL Open Font License, Latin, Greek and Cyrillic; with its
  second forms of capital I and small l), as ready pictures in six sizes made by a tool of ours at build time. So no font library is
  needed at run time.
- **Motion**: a pulse runs along the lines from the selected station to show what comes next; lamps fade instead of
  blinking; it can be switched off with the game's animations setting.
- **Sound**: the click sounds of the game.

**Three directions were drawn as mock-ups** (chart and goals page each, plus briefing box and score card):

| | Idea | Strong | Weak |
|---|---|---|---|
| A **Bridge console** | metal frames, dark blue screens, stations as plates on glowing conduits, panel at the right | nearest to the original and to the dialogs that already exist; most room for options | needs most care not to look technical |
| B **Star chart** | the campaign is a galaxy: maps are planets, scenes are stations in space, lines are star lanes; goals hang at the stars of the map | most beautiful, goals at places are obvious | goals without a place need a list anyway; large campaigns get confusing |
| C **Storyboard** | acts as columns, large picture cards, a helper that always names the next step; the goals page is a written order with fields | easiest for beginners, best for stories | least like the original; fewer stations on a page |

**Decided (owner, 2026-12-19):** the bridge console (A) is the look of the whole editor. From B it takes the goals at
the stars on the goals page: the galaxy of the map stands in the middle, goals with a place hang at their star, goals
without one stand in the list beside it. From C it takes only the idea of the helper that names the next step, drawn as
a panel of the bridge console; nothing of C's visual style (gold frames, serif letters, columns of acts) is used.
**Decided (owner, 2026-12-24, S99):** the frame round it is that of the game's main screen, with one row of large keys at
the bottom whose words are brighter than in the drafts and can be read at every size.

## 10. How it is built

- **Part of the game**, opened from the campaign screen; no program of its own:
  "play from here" and the previews need the whole game, and players find it.
- `editor` (no pictures, no SDL): document, commands with undo, checks, templates, sentence patterns, import of
  `.srt` and saved games, pack. Testable without a window. `editor_ui`: pages and widgets. The structure is that of a4's
  editor; its code can be copied where it is independent of the game.
- Own widgets, no ready-made interface library: Dear ImGui stays a tool for developers (ADR 0004), because its look is
  exactly what the owner does not want here. New widgets: chart, sentence field, text field for several lines with input
  of all languages (SDL text input), strip of steps, time line, table.
- Headless: an input script and `--snap-at` as for the game, so agents can test every page without a visible window.
- Tests: every document command with its undo gives the same file byte for byte; each check has one campaign that
  triggers it; no text leaves its box in English and German at 1280 x 720 (as the test "every text has room"); opening
  and saving the example changes nothing.

## 11. Order

Steps 9, 10, 11 and 13 of the plan in [`campaign.md`](campaign.md) section 15, cut into twelve smaller ones (E1 to E12) in
[`campaign-editor-steps.md`](campaign-editor-steps.md) section 5: typing and the document first, then the guided start as the first version,
then the large console with the chart.

Later, not planned now: working together on one campaign over a network, a gallery inside the game, drawing pictures,
recording voice.
