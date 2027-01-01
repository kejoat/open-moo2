# From the editor's design to its first line of code (issue #288)

Status 2026-12-28: **released with low priority (S154). Built: step E1, typing (#1459, [`text-fields.md`](text-fields.md)), step E2, the document (#1498), section 3.10, step E3, the guide (#1638), section 3.11, step E4, the size (#1726), section 3.12, step E5, the chart (#1948), section 3.13, step E6, goals and events (#2100), section 3.14, and step E7, the list of mistakes and gaps (#2491), section 3.15, and the texts in two languages (#2515), section 3.16.** What it is, looks like and offers is decided and written in
[`campaign-editor.md`](campaign-editor.md) (S30, S54, S58, S61, S63). **Decided with this page (2026-12-24):** the font (S101), the guide first (S100), the frame (S99); see section 9. This page fills only the gap to the first line of code: the first ten minutes of
somebody who has never done this, what is missing in the program, the steps with size and order, and the risks. The campaign itself:
[`campaign.md`](campaign.md), its next steps: [`campaign-next.md`](campaign-next.md).

In short:

- **The first small version is the guide** (decided, S100; design section 2 A), five pages in the size and look the game's dialogs have today. It makes a campaign of one map
  and one ending, and needs nothing of the campaign that is not built. The large console with the chart comes after it and keeps the guide.
- **The largest gap was not the chart, it was typing.** Closed with step E1: cursor, marking, copying, line breaks, and every sign the game's
  fonts have. Letters of other languages can be shown since E4 ([`reading-font.md`](reading-font.md)); fields still take only what the player's box can show.
- **The document is the file.** The editor keeps the same JSON tree the game reads, writes it after every change and lets the game's own reader judge it. Nothing is
  stored beside it but backups.
- A long story that exists as text already **is not typed in here** (section 6).

## 1. The first ten minutes, minute by minute

Who: plays the game, has never made a map, reads no manual. Thought through at the desk against what the program does today, **not measured**; section 8 says how it is
measured.

| Minute | What he does | Where he would get stuck | What the editor does about it |
|---|---|---|---|
| 0:00 | Main menu, CAMPAIGN. The list shows the tutorial and an example | He does not know that an editor exists | a third button in the list, MAKE YOUR OWN, and the same words in the text of an empty list |
| 0:20 | Page 1, **Name**. The cursor stands in the field, "My campaign" is marked | He types "Who stole the sun?" and wonders which signs a name may have | every sign the fonts can draw (E1). Nothing else on this page: author, licence, id and language are not asked, the program fills them in |
| 0:50 | Page 2, **Who**. His people (portraits), one, two or three others, each *weak*, *equal* or *strong* | "What is the difference between them?" - "How many are good?" | the line about each people that the new game shows; one opponent, equal, is chosen already: NEXT works at once |
| 1:50 | Page 3, **Galaxy**. A small galaxy is there. NEW GALAXY makes another one | He presses it thirty times, because he cannot tell a good one | one sentence below the map judges it: "Your neighbour is 5 turns away. 9 good planets are nearer to you than to him. Suits a quick map." BACK shows the one before |
| | | He waits for each galaxy | must be there within a third of a second; step 3 measures it first |
| 3:00 | Page 4, **What to do**. Six cards; he takes *Hold systems*. The sentence stands there with numbers | "Is 3 much?" | the numbers come from this galaxy, not from a table: so many systems that a fair start reaches, and twice the turns the way needs |
| 3:40 | He takes a second card, *Settle a place*, as "if the player likes" | The field asks for a place, and he looks for a list | the field pulses, the map beside it says "click a star"; the star is named then and there, with the rule of 14 letters shown **while** he types, not afterwards |
| 4:40 | He writes 12 systems until turn 10 | Nothing says no, the map cannot be won, and he finds out after an hour | the line at the bottom turns yellow: "This galaxy has 9 systems you can settle." With a button that puts in the number that fits |
| 5:10 | Page 5, **Words**: what stands in the box at the start and at the end | The empty page. Most people stop here | nothing is empty: the texts are written from his choices ("The neighbours claim the gate. Hold 3 systems for 5 turns."). He changes what he likes. The page shows the real box |
| 7:30 | PLAY IT | He looks for SAVE first | the lamp *saved* stands beside the title from the first letter on; there is no button SAVE |
| 7:50 | The game starts with his box, his goals, his galaxy | He is in the game and does not know how to get back | a small bar over the map as long as he tests: BACK TO THE EDITOR, *this goal is reached*, *10 turns further* |
| 8:30 | *This goal is reached*: he sees his own words of the victory | He would play an hour to see the end | that button |
| 9:00 | BACK. He is on page 5 again, changes a word, PLAY | He fears that he has lost something | the same page, the same cursor; UNDO says what it takes back |
| 10:00 | He leaves. His campaign stands in the list, marked *mine* | "How do I give it to my brother?" | PACK comes with step 8 of `campaign-next.md`; until then the button says where the folder lies and opens nothing by itself |

**What follows from it for the first version:** real typing; every page can be left with NEXT without touching it; numbers from the galaxy; texts written by the program; the way
back from a test; one line that says what is wrong **and** offers the repair.

**What may wait:** the chart, a second map, scenes, events, more than one language, extended view, packing.

## 2. What the program has, and what is missing

Checked in the code of batch 135 and in the documents of its parts.

| Needed | There today | Missing |
|---|---|---|
| Reading and judging a campaign | strict reader with line and station, 90 places that report a mistake (#620) | the sentences are English and speak of the file ("a map has one empire with `control`: `human`"); see section 3.3 |
| Writing a campaign | `core/json_write` and `src/editor` (#1498) | nothing |
| A galaxy as a picture, without a game | `sim::new_game_galaxy_view` gives the map view of a galaxy that has just been made | a small star map that takes a click; the judgement in one sentence |
| Typing | `ui/text_edit` (E1): text events of SDL, cursor, marking, copy and paste, several lines | letters the game's fonts do not have (E4) ([SDL_StartTextInput](https://wiki.libsdl.org/SDL3/SDL_StartTextInput), read 2026-12-24: text comes as events only after this call) |
| Parts in the look of the game | frames of any size, buttons with own letters, switches, lists, scroll bars, help boxes (`native_look`, `lettering`) | the console frame of the drafts, sentence fields, the chart, a strip of steps, a table |
| Window resolution | the surface the screens draw on may have any size from 640 x 480 up, at most 1280 columns today; the step of enlargement is chosen by the program, and the visible screen already has a say in it (`fills_height`, for the painted scenes) | a screen that asks for a **step of its own** (1 = one dot of the window) and may be wider than 1280 columns; the chosen step for the whole game is #454. No new way of drawing: this is much less than ADR 0004 "level 4" sounds |
| Many colours on one page | one palette of 256 for the surface, pictures are matched to it (`NativePainter`) | judged on the chart: if portraits and planets look poor beside each other, the stage lays them over with their own colours. It works in true colours already |
| A font for long texts | the game's fonts, small and without foreign letters | Inter (decided, S101; section 3.9) |
| Back from a test game | a campaign ends in the main menu | one hook: where a test goes back to |
| Undo, copies | `src/editor` (#1498) | nothing |

## 3. How it is built

### 3.1 Two parts

- **`editor`**: document, commands, undo, writer, copies, templates, cards, numbers that fit, checks in plain words. No SDL, no picture; tested without a window.
- **`editor_ui`**: the pages. They change nothing themselves, they send commands.

### 3.2 The document is the file

The document is the ordered tree of `campaign.json` and the lists of `text/*.json`, not a model of its own. That answers four questions at once: what the editor does not know
stays where it was; the order of the author stays; nothing can be stored that the game does not read; and one kind of command is enough.

- **Commands:** set a value, put in, take out, move, rename an id everywhere, set a text. Each keeps what was there before; that is the undo step. A page may join several into one
  step with a name ("goal *Hold 3 systems* deleted"). Typing in one field is one step until the field is left. 1000 steps, all kept in memory; closing the editor ends them.
- **Writer:** two spaces, short objects in one line, like the samples. **Opening and saving changes the layout once and never again**, and never a value (test: read, write, read
  gives the same tree; write, read, write the same bytes).
- **Notes and places on the chart** are in the format (`at` of a station; `note` only of an event so far, the reader refuses it elsewhere; to be widened with the extended view of the chart); free notes on the chart become a list `notes` at the top of the file. A `note` is allowed on everything, not only on events. Both can be
  left out without harm, so they are fields and need no new version.
- **Ids are made from what the author types** ("The envoy is safe" becomes `the_envoy_is_safe`) and are shown with spaces. They never change by themselves, so links and saved runs keep working.

### 3.3 Checking

After each change the writer gives the text, the game's own reader judges it (as designed, on a copy, within a blink). **The editor finds the place by itself:** a line holds many values, so when there are mistakes the
reader reads the same campaign once more, written with a line for each value; the same mistakes come in the same order, now with a line that means one value. So `campaign-next.md` section 7 asks for more than needed: the reader need not return a path.

The words are another matter. Most mistakes of the reader cannot happen here, because the editor makes no wrong ids and no double names. The ones an author **can** make, some 25, get a **number and its values** beside
the English sentence; the editor has its own sentence for them in both languages, and a repair where one is safe. Any other mistake (a file written by hand) is shown as it is, with "this part was not made with the editor".

Checks that are certain and need the galaxy (more systems asked than there are, a place out of reach) are the editor's own and never stop a start. What is merely hard is not said.

### 3.4 Saving (#2840)

One second after the last change everything is saved, and ten seconds after the first one when somebody types on and on; a new campaign after three seconds, for its folder gets the name of its title. A field that was just emptied waits until it has words again or is left. There is no journal: what is younger than that is lost when the program stops. The lamp says *saved*, *saving* or *not saved* with the reason. **First the whole campaign goes into ONE file, the state,
in one step; then its single files are written into the folder, which is what the author and other programs see.** So at every moment one whole version lies on the disk, and only one question is ever left: *is the folder what the
state says?*

**The state** is `campaigns/copies/NAME/saved.omcampaign`: a campaign as one file, written by the writer of `campaign pack`, so any zip program opens it. Its `readme.txt` says in lines for people and for us: the time, the program, whether the folder
is done, the SHA-256 of each file in it, that of each file that lay in the folder **before**, and last its own. It is read with the same zip reader but without the strict list of a campaign's places, because a version of somebody else is kept
the same way and may be anything (31 languages, no `campaign.json`). What is written is first read back in memory; then it goes to a temporary name of this one call, is flushed, and renamed. Reading it has three answers: **not there** (the folder counts), **whole** (every hash is right),
**not readable**: held by another program = nothing is done now, it is tried again; made by a newer program = the campaign asks for that one; damaged = it is renamed, never deleted, the folder is opened and the author is told so.

**Four rules**

1. **A copy first.** Before anything is written over that is not exactly what this program wrote or read last, all of it goes to the copies, at that moment and every time, and is read again there. The page names the file.
2. **Only our own goes.** Deleted are day copies with a name we give, that hold what we wrote, and the last copy of the own version while the question is open, when a newer one lies there (#2888); nothing else. A new file never takes a name that is there.
3. **An error is no answer.** When the question cannot be shown nothing is chosen; an answer counts only for the versions that were shown, and *saved* is said only when the whole state was read again.
4. **One way to read.** Whoever plays, lists, checks or packs a campaign asks `read_work()`, under the same lock.

**Saving:** lock the folder; read state and folder; is there a version this program neither wrote nor read, and nobody has answered about it: ask. Else write the state (*not done*, with the hashes of what lies in the folder); replace the single files that differ, each
compared once more right before; read everything again; write the state *done* and read it. Nothing is ever rolled back: a new campaign, a second try and a save that was cut off are this same way.

| Stopped, or a fault | What the author finds |
|---|---|
| before the state has its name (disk full, too) | the version before, state and folder |
| after it, before, between or behind the single files (killed; a file held or write-protected; disk full) | the new version, from the state. Every file of the folder is the one before or the one after, so the saving goes on without a question, after a copy of the folder as it was found; the lamp says which file is in the way. Leaving is safe |
| after *done* | the new version |
| the folder is anything else than *done* says, or than before and after allow (a text program, OpenMOO2 before 0.169, a restored backup) | the question. Both lie there whole; nothing is written before the answer |

**The question** shows for each version whose it is, its time and in how many texts and stations they differ. TAKE IT / KEEP MINE: the other one goes to the copies first and is read again there; only then it may be written over. A folder that is no
campaign, or in which some files are new, some old and one is neither (a saving was cut off and then a file changed), cannot be taken, only the other answer is offered.

- **Two programs at once:** one lock for the whole computer; who finds another version than its own asks. Where a folder cannot be locked, the comparison before each file and the reading behind the last one are what is left: *saved* is said only when state and folder are both this version.
- **Files of others** in the folder are never read as ours, moved or deleted, nor are temporary files: each of ours has a name of its own, one that a stop leaves behind stays and is no fault of the campaign.
- **The folder deleted:** the state stays, as the copies do, and the list shows it only when a saving was cut off or a part of the folder is left. **Renamed:** it opens under the new name like a folder without a state. **New:** a name is free only when neither a folder nor a state has it.
- **Whoever else reads** gets the state while a saving is not done, else the folder; when the state cannot be read, or an older program has left a note, the line says so and CHANGE opens the campaign. The tool never writes where the editor saves.
- **Leaving with the question open:** the own version becomes the state and the state of before a copy, so the next start asks again with all of it. A state of another program stays, then the own version goes to the copies. The page says which of the two it was before it lets go.
- **Going on with the question open (#2888):** PLAY IT does the same, and the editor by itself every five minutes. Each time the new one takes the place of the own version that was kept last since the question came, so there is one and not one for each time. The state of before the question stays a copy, and a copy goes only when it still holds what was written there.
- **Copies** are files like the state: one for each day of work (ten; the oldest go), and every version that was not chosen (these stay). The folders that programs before 0.169 have made stay as they are.
- **What 0.165 to 0.168 left:** their note `unfinished` is never finished. It is renamed in one step to a copy, and the author is told where it lies, unless the folder says the same. **Opened with one of them again** a campaign is a folder as always; that program does not see the state, and what it saves is a version of somebody else here: the question.
- **What this does not hold:** somebody who swaps a file in the instant between our look and our writing; files that are moved by hand between the folders of the editor; a program before 0.169 that brings a file of a cut-off saving back to exactly its old
  bytes. It has to hold for a stop at any moment, two windows of the editor, a text program, an older version, a folder that is kept in step with others, and a disk that is full or write-protected.

**What goes:** the note with its rules, finishing it for oneself and for others, the way back after a fault, the first saving as a way of its own, taking copies apart file by file.

**An open field that has just been emptied** is not written; what may be written when stands in section 3.17.

### 3.5 A file made by a newer version

| The file | What happens |
|---|---|
| newer in the second number, with parts this program does not know | opens. Known parts can be edited, unknown ones stand there with a lock, "made with a newer version, kept as it is". The number of the format is **never lowered** and nothing is left out when writing: the tree still has it |
| newer in the second number, and a station that holds something unknown is deleted or copied | allowed, with one sentence that something unknown goes with it |
| newer in the first number | is not opened: "this campaign needs a newer version of the program". It is not touched |
| older | opens, is changed only when something is changed, after a copy |
| broken (no readable file at all) | the line and the reason, and the last copy is offered. The editor never writes over a file it could not read |

### 3.6 Sizes, from 640 columns to a large screen

S54: the player chooses how large everything is. The design has 1280 x 720 as its smallest window; a large size on a small window, or an old 4:3 screen, gives less. So the pages are made for three widths of the **canvas**:

| Canvas | What is shown |
|---|---|
| **640 x 480 to 959 columns** | one thing at a time. The guide as it is. The chart becomes a list of the stations in the order of the way, with the branches set in; a station opens as a page over it. Goals and the star map are two tabs. Nothing is left out, only one click further |
| **960 to 1599 columns** | the drafts: chart or map with the panel at the right |
| **1600 and more** | the same with more stations; the panel may show two columns. Lines of text never get longer than about 90 letters, the rest stays free |

Buttons and lines grow by whole steps, like everything of the game; the text font has its own sizes, so 1366 x 768 or 1600 x 900 are no special case.

### 3.7 Without a mouse

One rule instead of many: every page has an **order of its fields**, the lit frame shows where one is, Tab goes on, Enter opens or presses, Escape goes back, arrows move inside a list, a map or the chart (to the nearest
station or star in that direction). A page cannot be handed in without it: a test walks through every page with Tab and Enter alone and must reach each field once and get back. The screens of today have no such order; it is made
for the editor and can be used by others later. The keys of the design (section 7 there) come on top.

### 3.8 English and German

Two different things, both easy to mix up:

- **The words of the editor** come in both languages like all others of the program, with the test that every word has room.
- **The words of the campaign** start in one language: that of the program. A campaign may stay in one language for ever; whoever plays in another one reads the first. The second language is an offer on the page *Texts*, never a duty,
  and the check says only "42 texts have no German version", yellow.
- The sentences of goals are the game's and exist in both languages at no cost: a reason to leave them as they are.

The words for the things, everywhere the same: map - *Karte*, scene - *Szene*, choice - *Entscheidung*, ending - *Ende*, goal - *Ziel*, event - *Ereignis*, way - *Weg*, "comes along" - *kommt mit*, "must" and "may" - *muss* and *kann*.

### 3.9 Font and frame (decided, S101 and S99)

**Font: Inter** ([github.com/rsms/inter](https://github.com/rsms/inter), SIL Open Font License 1.1; version 4.1 of 2024-11-16 when this was written), for the fields authors write in, the table of texts and letters the game's
fonts do not have. Headings, buttons and everything a player of a campaign sees keep the game's fonts.

- Capital I and small l look almost alike in its usual form. The font brings **second forms** of the two; the tool that makes our pictures of the letters takes these, so the usual ones never appear in the editor.
- Our tool makes the pictures at build time; the program opens no font file. The build takes one fixed version, checked against its SHA-256. Version, address and hash stand beside the tool, the font gets its line in
  `THIRD_PARTY_NOTICES.md`, and its licence text lies in the packages like those of the libraries.
- Tests: I, l, 1 and | differ in every size; every letter of the languages offered has a picture; a wrong hash stops the build with both values.

**Frame: that of the game's main screen**, with thick pipes, the title on a plate at the top and one row of large keys that belongs to the frame. **The words on these large keys are brighter than in the draft**, where they were too dark,
and can be read at every size. How this is kept: a test measures the letters against the face of the key, at the three widths of 3.6 and in every size a player can choose; at least 4.5 to 1 for every key that can be pressed. A key that
cannot be pressed now is dimmer than the others, but its word can still be read (at least 3 to 1). The two numbers are ours and may grow when the first page is seen.

### 3.10 What step E2 has built (#1498)

| Part | Where |
|---|---|
| The writer, one layout | `core/json_write`; the reader keeps numbers with a fraction whole now, so nothing is lost by writing |
| Tree, commands, undo and redo, typing as one step, the place of a mistake | `editor/document` |
| Ids from words, renaming everywhere | `editor/ids`. The table of the members that name an id stands there once; a new part of the format that names something needs its line, and the test that renames every id of every sample finds a missing one |
| Copies, what differs in numbers, the note of an unfinished writing | `editor/copies` |
| Opening, saving, "changed outside" | `editor/storage` |
| The mistakes in plain words, English and German | `campaign/fault.hpp` (the reader names them with their values), `campaign/fault_words`: one table for the editor, the game and the tool (#1744); `editor/plain_words` shows them without what only the file needs |
| `openmoo2-tool campaign format` | [`../tools/campaign.md`](../tools/campaign.md) |

- **What is refused at once** (not as a mistake to be shown): a change after which the files could not be opened again, that is a name twice, more than 64 levels, a file of more than 1 MiB, bytes that are no UTF-8, another
  `format`. Everything else goes in, and the reader says what it thinks of it.
- **As long as a file says the same as its author wrote, it keeps the author's bytes**, also after undoing everything, TAKE IT and GO BACK TO among it. `campaign format` is the way to our layout without a change.
- **Left for the pages:** repairs with a button, the checks that need the galaxy (both 3.3), when to save, the lock on unknown parts (3.5), which only a page can show; the tree keeps them.

### 3.11 What step E3 has built (#1638)

**The way in:** MAKE YOUR OWN in the list of campaigns, and CHANGE for one the player has made. Classic has no list, and the editor refuses to open there.

| Part | Where |
|---|---|
| A campaign of one map and one ending as the guide sees it; what differs goes back into the document as one step | `editor/plan` |
| The galaxy in numbers, made by the same way as the start of a map, so it is the one the player finds | `editor/galaxy_facts`, `app/campaign_editor` |
| Numbers that fit, the judgement of a galaxy, the program's own texts, goals as sentences with fields, what is certain to go wrong with its repair | `editor/advice` |
| Document, plan, galaxy, undo and saving together | `editor/work` |
| The five pages; a page is a list of spots, which the mouse, Tab, the drawing and the tests all use | `ui/editor_screen`, `editor_draw`, `editor_places` |
| The small star map | `ui/star_map` |
| The test game, the bar over it, the way back | `app/campaign_editor` |

- **Where campaigns lie:** `work/<name>` in the player's folder of campaigns, their older states in `copies/<name>`. Nothing is written before the first change or DONE on the last page, which keeps the proposal of the program too (#2296); a new folder waits three seconds without typing, so that it gets the whole name.
- **What nobody has touched follows.** A number, a limit or a text that is still the program's own is made anew when the galaxy or a goal changes; the author's own never is. Nothing is stored for that: a value is the program's as long as it is
  what the program would write.
- **Weak, equal, strong** change only the start of the opponent: without its first ships, as in every game, with 300 BC and a second colony ship.
- **A test** is the campaign with `"saving": "never"`: nothing of it is kept. Medals, points and the card are shown as a player will see them (#2929). The bar: to the editor (Ctrl + E), a goal counts as reached (Ctrl + G), ten turns (Ctrl + T, up to the first question), the goals (Ctrl + O or O). It can be
  folded. The end of the campaign leads back to the desk, too, and so does leaving it before its first map. Only a game that keeps nothing and was begun by the editor is a test; every start of a campaign forgets an older one.
- **Every way out** (table in `tests/app/campaign_editor_ways_data_test.cpp`): Escape, QUIT, the X of the window, the end of Windows and an error in the program save first. When that fails the player is asked where he can answer (X, QUIT) or told
  first (Escape, PLAY IT); behind a test it is tried again every five seconds. When another program has changed the files, the own version goes to the copies. A real crash costs at most what was changed since the last saving, usually a second.
- **The line at the bottom** promises only that no mistake was found: it looks at names, at stars, at the ways of the first ships, at the number of systems and at peoples that sign no treaties. Whether a goal is too hard, it does not know.
- **The numbers, measured** (2026-12-27, `tests/app/editor_numbers_data_test.cpp`, hidden): the computer in the player's place, which knows nothing of the goal, on 100 small galaxies a new campaign begins with. It held the proposed 3 or 4
  systems in time in 66, saved 500 BC in 98 and was still there at turn 60 in all 100. The first proposal (up to 5 systems, 20 turns for each) was reached in 8 of 30, so it was made easier. Not measured: the other cards and larger galaxies.
- **Keys:** Tab and Shift + Tab, arrows to the nearest spot, Enter; Page Up and Page Down turn the pages. In a goal Left and Right change a field, digits write it, Delete removes the goal; on the map the arrows walk from star to star.
  Ctrl + Z and Ctrl + Y everywhere. A right click explains; on the line at the bottom it shows the whole sentence, which ends in "..." when two lines are not enough (#2826).
  Without a repair CHECK stands at the end of a narrow line, so the sentence has the room before it.
- **A title** (of the campaign or a station) has 60 letters, whatever letters they are (#2825); the format counts them the same way.
- **A campaign with more in it** opens on the chart (3.13); the guide shows its maps one at a time. A map with more than three opponents, several pages in its box, a guide or switches of its own is made by hand: no page of the guide opens for it but goals and events (3.14). Of more than five goals the guide shows the first five. Sequences, choices and more endings that somebody has written round the one map stay word for word (#1778), and the guide changes the map and the first ending. A goal the cards do not know is shown and can be removed, but not changed.
- **Not in the first version:** the player chooses the people; more than one language; other ages of the galaxy; a name for the ruler. They belong to the console (E5, E6).

### 3.12 What step E4 has built (#1726)

One page of the later editor in the right size: **the whole map at once**, with its goals and its words. ALL AT ONCE on the pages 4 and 5 of the guide opens it, BACK or Escape leads back to the page it came from. It shows and
changes the same work as the guide, so undo, saving and the test are the same.

| Part | Where |
|---|---|
| The frame of the main screen on a canvas of any size, put together from the player's own picture: the title on its plate, the panel at the right, six large keys, ZOOM and PLAY | `ui/console_frame` |
| Where everything stands, and what only this page does | `ui/editor_console`; what both have in common stays in `editor_screen` and asks `Places` where it is |
| Its pictures | `ui/editor_console_draw` |
| The font for long texts | `ui/reading_font`, [`reading-font.md`](reading-font.md) |
| Dots of a size of its own | `Screen::own_size`, `app::own_step`, [`tall-screens.md`](tall-screens.md) "A size of its own" |

- **Three widths of the canvas.** Below 960 columns one thing at a time, with the tabs MAP, GOALS and WORDS; a goal that asks for a star goes to the map by itself. From 960 on the map with the panel beside it, goals or words. From 1600 on
  the panel has two columns and shows both. Lines are never longer than about 90 letters.
- **Letters:** a small x is 7 pixels high, from 1280 columns 8, from 1920 columns 9; with "Larger boxes" one or two more. When many goals have no room, their letters get smaller before anything goes out of sight.
- **Large keys:** the words are ours, on a dark field in the metal of the key. Measured on the drawn picture in both languages at eight sizes: at least 4.5 to 1, a key that cannot be pressed at least 3 to 1.
- **Its size:** the largest whole step that gives 960 x 540 dots, also where the rest of the game stands at half steps; a size chosen in the settings counts here, too. ZOOM and Ctrl + Plus or Minus change it while the editor is open. In
  a window that is too small for that it has the size of all other screens.
- **Keys:** as in the guide; Page Up and Page Down change between the parts. Light alone shows the place (S159): a field of a goal lights its ground, on the map the star.
- **Another canvas** (ZOOM, another window) keeps the part the keys are at in sight, and in a text its cursor; the same after undo. REMOVE GOAL works only while the goals are in sight.
- **Time for a picture** at 2560 x 720 with 254 stars, five goals and a long text: 4 to 8 ms (2026-12-28, hidden test `[.editor-speed]`), before that 20 ms: the star field is put together once.
- **Not in it, because it belongs to later steps:** a list of all mistakes (E7). Goals at their star and events have a page of their own (3.14); EVENTS beside the cards leads there. The choice of ZOOM is not kept when the editor is closed.

### 3.13 What step E5 has built (#1948)

**The chart in the simple view:** a campaign with several stations as a picture that can be changed. THE STORY on the first and the last page of the guide opens it; a campaign with more than one map and its ending opens there by itself. BACK leads
to the page of the guide it was opened from as long as there is one map, else to the list.

| Part | Where |
|---|---|
| Stations, ways, their conditions in plain words, places in the picture; read out of the document, never kept beside it | `editor/chart` |
| Everything that can be done, each as one step to undo | `editor/chart_edit` |
| Five ready-made stories: one map, two maps, a choice in the middle, three acts, last stand. The author's first map stays in each | `editor/story` |
| What is missing, by station, with its repair | `editor/chart_check` |
| Whether the player may stay on a won map (#2444): a lamp for the campaign and one for each map; a map has a word of its own only where it differs from the campaign | `ChartEdit::set_play_on` |
| Whether money, technologies and leaders come along into a map (#2488): a lamp for each map that another one can come before; limits written by hand stay until it is switched off. The help explains how `bring.leaders.choose` lets the player choose up to a set number (#2524) | `ChartEdit::set_bring` |
| Separate Ships and Designs lamps set `bring.ships` and `bring.designs` (#2525). Limits, group and reserve are set in the file. The goals editor offers the arrival group. | `ChartEdit::toggle_fleet`, `groups_of` |
| The map's Reserve lamp steps through leaders 0 to 66 and changes `reserved_leaders` (#2543). Events can give, reserve or release one leader. Lists stay as written. | `ChartEdit::toggle_leader`, `rule_forms` |
| A map with `research`, `knows` or `lacks` is one made by hand (#2502). Technology effects `allow` and `forbid` stay word for word. | - |
| Several maps in one work: the pages of the guide show the one that is chosen (`Work::show_map`) | `editor/plan`, `editor/work` |
| Where the cards stand and how the lines run: right-angled, in the strips between the cards, never through one | `ui/chart_ways` |
| The page: places, input, drawing | `ui/editor_chart_places`, `editor_chart`, `editor_chart_draw` |
| Frames of the cards, pipes, plates, lamps and small scenes out of the player's data | `ui/chart_art` |
| Typing in a field and the parts all large pages share | `ui/editor_parts` |

- **A new station stands inside a way** and can be played at once: what stood behind the chosen station stands behind the new one. A new choice has two answers that lead to the same station; an ending goes to a way that leads nowhere, to an
  answer that shares its target, or to the defeat of a map. When every way leads somewhere, one has to be chosen first.
- **A way gets its target** by pressing it (in the panel, or its word in the picture) and then a station; a new station can be added there, too. Or the line is pulled from the edge of the card. A circle is not possible: those stations are dim.
- **Removing a station joins the ways** before and behind it and takes its texts along, in all languages, unless something else shows them or there is a script. **A victory and a defeat never lead into each other,** neither by a new map nor by removing one: a map put before the end of a defeat leads there when it is lost, and its victory is still open; without a map that came after a defeat the way goes where the defeat of that map led, else the map before it is tried again. What stays open the chart says. Where a scene or a victory has several ways with conditions and only a defeat would be left beside the one that goes, that way stays, with its condition and without a target, until the author gives it one (#2074).
- **A text that two parts of a file share** (only by hand) belongs to both: whoever changes one of them gives it a text of its own first.
- **Places** are the field `at`. A file without them, or with two stations at one place, is put in order by the way through the story; the first step that moves something writes them down.
- **Tidying up** puts five stations beside each other, in a story of more than 15 eight; then it goes on below at the left.
- **Five sizes of the cards**, chosen by the room there is, by the wheel, by + and -, or by OVERVIEW. On the smallest the answers of a choice cannot be told apart, so a press there chooses the card only. Below 960 columns the chart is the list of section 4 with a page for the station and one for the campaign.
- **The line at the bottom** tells what stops the story first; SHOW ME (F8 for the next one) goes there, the button beside it repairs it. Each card has a lamp, and with yellow and red a sign, too. The galaxies of all maps are looked at one after
  the other while nobody does anything; only then the advice of the guide holds for them.
- **Another people for the player** changes the galaxy of every map: all of them are made anew in the same step, and an opponent of that people gets the one the player had. While a map made by hand is fixed to its galaxy, this is refused with a sentence. Galaxies are made with the campaign's own rules. **A map whose fingerprint is not that of its galaxy** (rules, seed or size changed by hand) would be refused by the game: the chart says so and makes it anew by a button. Fingerprints of another kind (chosen peoples, the first form) cannot be compared here.
- **Made by hand** is what this page cannot show: conditions, flags, counts, scripts, events, a part of a newer version. It stays word for word, also when its station is moved or its way gets another target. Conditions are told in plain words where
  that is possible. Ready-made stories are not offered then, because they would throw such parts away. Where the ways of a station have conditions, the chart does not judge whether one more is needed; the game's reader does. A new way without a condition stands behind them; where only that one is missing, the button "An ending" makes it.
- **One truth:** a test changes eleven stories in thousands of ways, also as a slip in a text program would, and holds each time that the chart and the reader agree whether the campaign can be played, that the document takes every step the chart offers, that an offered repair removes its point, and that a map of another galaxy is told.
- **Keys:** the arrows walk from card to card, Enter opens, M, S, C and E add, Delete removes, Page Up and Page Down change between picture, station and campaign, F5 plays, F1 lists the keys of the page (`ui/editor_keys`, #2446). While the mouse holds something, Escape lets go of it and all other keys wait.
- **Measured** (2026-12-28, hidden tests `[.editor-speed]`): with 60 stations a picture takes 7 ms at 960 x 540 and 15 ms at 2560 x 720, a typed letter 4 ms; with 200 stations 9, 17 and 19 ms. The galaxy of a map takes 3 ms.
- **Not in it:** conditions on ways and flags of one's own, free notes and colours (extended view), copying stations between campaigns, finding a station by its name, playing from a station (E9). A test always begins at the beginning.

### 3.14 What step E6 has built (#2100)

**One page for everything that is to be done on a map and that happens there.** EVENTS, MORE on the fourth page of the guide, EVENTS on the large page and GOALS on a map of the chart open it; BACK leads where it was opened from. It works
on every map, also on one made by hand.

| Part | Where |
|---|---|
| Every condition and every effect of the format with its members, limits and words in both languages: **one table**. A new part of the format needs its line here, and a test finds one that is missing | `editor/rule_forms` |
| Goals, defeats, events and what is there at the start as sentences with fields; read out of the document, never kept beside it | `editor/rules` |
| Everything that can be done, each as one step to undo. A step works on a copy of the map and hands over only what differs | `editor/rule_edit` |
| What the step belongs to: the words of the map that follow its goals, names that are typed, repairs | `editor/work` (`change_rules`, `type_id`, `type_place`) |
| The page: places, input, drawing | `ui/editor_rules_places`, `editor_rules`, `editor_rules_draw` |

- **The parts of the page:** the star map with a mark at each star something speaks of (round = goal, diamond = event, cross = defeat, square = the start); below it the **time line** with a mark for every event that waits for a turn and a flag
  for the last turn of a goal; the **list** of all of them; and the chosen one in **sentences**, below them the open field and how it is answered. Below 960 columns three tabs show one thing at a time, from 1600 on list and sentences stand side by side.
  A turn above 9999, which no game reaches, stands with its real number, and its mark at the end of the line.
- **Time passed** (*some turns after something*) is one condition for the three that the format has under `after`: its field lists the events and goals of the map, but not the one that waits, and the scenes this map shows. A new one never waits for something that waits for it in turn, nor for the only goal the player has to reach: with that one the map is won, and only who plays on would see what comes some turns later (#2436). The author can choose that goal in the list and gets a yellow line; when nothing else is there yet the page says to add another event first, and that the goal can then be chosen, too; a circle the author chooses, a scene this map does not show and a goal without words of its own bring a yellow line. *The player opens a talk*
  (`asked_for`, extended view) takes only the player on its first side and only others on the second. Alone in an event it brings a yellow line, for who never talks would never see that event; with "or" and a turn the line goes (#2321).
- **A field** is changed by a list (technologies, buildings, leaders, empires ... with the names of the player's data; letters that are typed look for a row), by a number, by typing, or by a click on a star. A star that is chosen
  gets a place in the file; it keeps its own name until the author types one. A place with a name of the author's that nothing else speaks of moves with its name.
- **Simple and extended** are the same data, and changing the view changes nothing. The simple view has eight ready-made goals, eight ready-made events, "and" and "or"; what it cannot change it shows in full and says so. The extended view has every
  condition and effect, groups (*all*, *one*, *at least so many*), *not*, hidden goals, points, own words, numbers for each level, shares of what there was at the start, repeating, the order, defeats, and what is there at the start.
- **What belongs together stays together.** Ships with a name, something to remember, another end of the map and ready-made kinds of ships are made where they are needed, and they go with the last one that names them, as long as no text, no script, no scene of this map or of none and no other
  station speaks of them. Another end gets a way on the chart, which begins where a victory leads. Giving something another name renames it everywhere.
- **Another galaxy** takes all places along: a home stays the home of the same empire, any other place stays or goes to the nearest star at the same place of the picture where nobody lives. The same holds when the opponents change. A place at the home of a removed
  opponent becomes an ordinary star; a sentence says when a place has moved. An opponent of whom an event speaks cannot be taken away; a sentence says why.
- **Made by hand** is what no form knows (`only_if`, answers of the start, one of several buildings, a part of a newer version): a line of its own in another colour, which stays word for word and can only be taken out or moved.
- **One truth:** two tests change hundreds of maps in thousands of steps, also as a slip in a text program would, and hold each time that the editor and the game's reader agree whether the map can be played, that the document takes every step that is offered,
  and that undoing it gives the same bytes. What speaks of something that is gone is told at its place, with TAKE IT OUT.
- **Changed for it in the guide:** effects at the start that are no strength of an opponent, events, defeats and more goals than five no longer make a map one by hand; a victory by an event counts; the home of an opponent may be a goal.
- **Keys:** the arrows walk through the list, Enter goes on to the sentences, Left and Right take the next value, digits write a number, Delete takes out; on the time line Left and Right go from mark to mark, with Shift they move the event. Page Up and
  Page Down change the tabs, F1 lists the keys of this page, F5 plays, F8 goes to the next point.
- **Not in it:** conditions on the ways between stations (they need the chart), the briefing with several pages, scenes (E8; one that is in the file can be shown by an event), and designs of ships of one's own (nine ready-made kinds are offered).
- **A count the player sees** (#2927): the fields of a count (its name for the player, its largest number, the bar) stand in the sentence of every condition and effect that names it, and are written into `variables`, not into the map (`Slot::of_count`).
  A bar brings its largest number along; without a name there is no bar; the name goes with the count.

### 3.15 What the first half of step E7 has built (#2491)

**One list of everything that is wrong or missing,** for the whole campaign. CHECK or F7 on the three large pages (the chart, the map with its goals and words, goals and events) opens it; BACK leads where it was opened from. The five pages of the guide
have no list: they are about one map and tell its worst mistake.

| Part | Where |
|---|---|
| The points themselves, as before, now with their place in `campaign.json` and the reader's file and line | `editor/chart_check` |
| Every text the campaign names, with the member that names it; which of them a language lacks | `editor/named_texts` |
| What a point leads to: a way, a title, a page, an answer, the words before a map, who plays, the galaxy, a goal or event, else file and line | `editor/show_me` |
| Which page that is, and the way back to the list | `ui/editor_parts` (`aim_at`), `EditorPlace::aim`, `from_check` |
| The page: places, input, drawing | `ui/editor_check`, `editor_check_draw` |

- **What stops the campaign comes first** (red), then the hints (yellow), each with its station and its sentence in full. A repair is a button at the bottom, one step to undo.
- **SHOW ME leads to the place itself:** a way asks for its target, a text gets the cursor, a goal or event is chosen with the field that is wrong, and a star whose name does not fit gets the cursor in its name. BACK from there leads to the list again, to the
  same line, and from the list to the page it was opened from, with the map it was about. SHOW ME in the line at the bottom of the other pages does the same (it chose only the station before).
- **What no page can change** (scenes, conditions on ways, a map made by hand, the description of the campaign) stands there with its file and line. The line is that of the saved file. A mistake in the words of another language leads to that text in the table of all texts.
- **Another language is one line,** with the number of texts it lacks: fifty sentences would hide everything else. It is never a duty. SHOW ME leads to the first of them in the table of all texts (3.16).
- **Looking changes nothing:** no page writes anything because it is opened or left; a text that is missing in a file by hand is told, not filled.
- **Nothing hides anything else:** a way that is missing no longer keeps other mistakes of its station out of the list, and the guide says everything it knows about a map, not only the first. The reader tells at most fifty mistakes and fifty hints; how many more there are is said below the list. **It works in three stages,**
  the file, the ways and names, the texts, and a later one begins when the one before is right: then the line says that more may come up.
- **A hint of the guide leads to the value it is about** (#2822): the number of systems, the last turn, the opponent, the star. A time that is too short is told once (#2823), by the reader only for goals the guide does not know (numbers for each difficulty).
  A number of systems above what any galaxy has is a hint, however large it is (#2821). An empty page, question or answer is a hint (#2824).
- **A sentence calls a goal and a text as the pages do** (#2921): a goal, defeat or event by its line in the list of goals and events, a text by its station and "page 2". Only a text that is missing keeps its name of the file: who mends it looks for that.
  With too many systems each level has its own number (#2920), and a star that does not exist is one line, the one with the repair (#2922).
- **Every map has its galaxy** (#2820), also those behind the first one: the program looks at it in a small campaign of its own, whose one map is always called `map`.
- **Keys:** the arrows walk through the list, Page Up and Page Down, Home and End, Enter = SHOW ME, F8 the next one, F5 plays, F1 lists the keys of the page. A double click on a line is SHOW ME, too.

### 3.16 What the second half of step E7 has built (#2515)

**All texts of a campaign with two languages side by side.** TEXTS on the page of the check, F6 on every large page, and the check's line about a language open it; BACK leads where it was opened from.

| Part | Where |
|---|---|
| The table: every text once, at its first place, in the order of the way; which language a campaign can begin; how long a text may be | `editor/text_table` |
| The file: writing and reading it | `editor/text_table` (`table_file`, `read_table_file`) |
| Typing in both languages, writing the file and taking it, each as one step to undo | `editor/work` |
| The page: places, input, drawing | `ui/editor_texts`, `editor_texts_draw` |
| The attack on the reader | `tests/fuzz/text_table_fuzz.cpp` |

- **A second language is an offer.** The page offers German to a campaign that is not German, and English to a German one; other languages are begun in the files, and then the page shows them, too (a button goes from one to the next). A text without a version is
  shown to the player in the first language, so nothing has to be complete. A translation that is emptied is none any more.
- **Typing:** below the list stand the two texts of the chosen line. Tab goes from one translation to the next, Enter does the same where a text has one line only, F8 goes to the next text that is missing, Escape leads back to the list. A new translation stands in
  its file where the first language has it. The first language can be changed here as on the other pages; left empty it gets back what it said, a title and the name of a star, too.
- **The table as a file** lies in `campaigns/tables/`, with the name of the campaign's folder: `key`, `where`, and a column for each of the two languages. Behind `where` stands in brackets which campaign it was written for and what its first language is. It is CSV (RFC 4180) in UTF-8 with its mark. A German program writes a semicolon between the cells, an English one a
  comma, because their spreadsheet programs expect that; reading takes both, and a tab. The editor opens no window for files: it says where the table lies, and reads it from the same place.
- **Out and in again changes no letter.** Every cell stands between quotation marks. A text that a spreadsheet program would run (it begins with `=`, `+`, `-` or `@`) gets an apostrophe in front, and reading takes exactly that one off.
- **The file comes from a stranger.** Refused as a whole, with a sentence: a language file of the campaign that holds something else than texts, and a table of more than 8 MB, not UTF-8, a quotation mark that is never closed, no column `key`, a column twice, more lines than a campaign may have texts. A single line is left out and told with its number: a text the
  campaign does not have, one that is there twice, one that is too long or has a sign no text may have, a star whose name does not fit, and a line with more columns than the first one (a separator in a text without quotation marks: a piece of it would be lost or taken for the other language). Nothing else of the campaign can be changed by it.
- **The first language stays as it is,** also when the file has other words there. How many of the translations belong to words that have changed since is said, and how many took the place of another translation, which may be the newer one; Undo brings those back.
- **A table of another campaign** writes over nothing by itself: every campaign made here has a text called `title`. One with another first language is refused. Where the table names another campaign or none, where the first language says something else by now, or where its column is missing, a translation that is there stays until READ TABLE is pressed once more; that counts for the very file that asked. Each reading is one step for Undo.
- **Limits:** no language gets more texts than the game reads (5000). A text that is the name of a star somewhere has the room of one in every other language. An empty cell changes nothing.
- **Texts of a script** are named in no part of the campaign, and only the script knows them. When a campaign has one, all other texts of its first language stand at the end of the table as "script"; one that nobody uses any more is among them. The second text of a guide's page (`.light`) stands behind the first one; it is never counted as missing.
- **Typing (#2684)** updates the document and chart at once. The lamp says “checking” and the previous findings disappear until a 300 ms pause, leaving the field, opening the list, PLAY or saving. A pause keeps the undo step open. Checks that protect references during a rename still run immediately.
- **What somebody has put into the file is not lost:** before it is written over, a copy is kept beside it, unless this program has written it just so. While it is written, the folder of the tables is locked for every program on this computer, also those of another login; where a folder cannot be locked (some network drives), no table is written, and the editor says so. Reading it changes nothing about that: what was not taken, or was taken back, stands nowhere else.
- **Not in it:** notes for translators, a mark at translations whose first language has changed later, a table with more than two languages, and the same for the command line.

### 3.17 The rule that keeps every text (#2738, #2750, #2795)

**A text stays, in every language and wherever the player reads it, until its author changes or removes it.** Three readings of the editor in a row found ways in which one was lost, each time in another of the many places that write. So the rule stands
in one place now, and every step passes it before anything is changed.

| Part | Where |
|---|---|
| The rule: which text the way from one state to the other would take | `editor/src/text_rule` (`lost_text`) |
| The only ways into the document: a step, the step before, the letters of an open field, a ready-made story. Each is tried on a copy first; one that would take a text is refused with its name, and nothing is changed | `editor/work` (`carry_out`, `type_into`, `tell_story`, all through `kept`) |
| The one record of the field that is open: who shows the text, what becomes of it when it is left empty | `editor/work` (`Typed`, `finish_typing`) |
| What counts as the name of a text: the word of a member that names one, and the second text of a guide's page, which nobody names | `editor/src/own_text` (`names_text`, `uses_of_text`) |
| An author who does anything at random, beside somebody who knows every text | `tests/editor/text_walk.hpp`, `text_model.hpp` |

**A step may** give other words to the texts it is meant for, take a text away together with the last part of the campaign that showed it (not when there is a script, which may show any), and write the new id of what was renamed into its braces, that one and nothing else. **It never** touches another
text, nor something that is no text (a list that stands there by a slip), and a new part never begins with words that lay there for something else.

| How a text gets into the files | What may be written then | What never |
|---|---|---|
| **Typing** (guide, chart, rules, table) | The words of this one field. A text that other parts share gets a name of its own first, with what it says in all languages; a map without a name goes along with the title of the campaign, an ending or a choice that was called so does not | Another text, another language; a list in the place of a text |
| **A field that is open and empty** | Nothing: the files keep the words of before until the field has some again or is left | An empty text |
| **An empty field that is left** | In the step of the typing: what the text said before (table), the program's words (box before and after a map, title, page), no version any more (translation), no name any more (star on the page of goals). In the guide an empty title and star stay empty, and the page asks for them. Words that have no room in the file any more take the typing back, and the page says why | Words for a text that was not typed; an empty text that nobody is told of |
| **Filled by the program** | The words of a new part; the words of a box that nobody has touched follow the goals, each box by itself; those of an ending follow on every page when it turns from victory to defeat. The goals and the words about them are one step: when there is no room for the words, the goals stay, too, and the page says why | Over the words of an author; over a leftover, also one in another language |
| **A text gets a name of its own** | A copy in every language, with the second text of a guide's page (`.light`) | The old name with other words; a name that something has in any language |
| **A part is removed** | Its texts go in all languages when nobody else shows them | A text with another place to be read, or a script that may show it; a list that stands in the place of a text; a draft that only has the name of some word in the file |
| **A ready-made story** | The texts of the stations | Those of the campaign, and what no part shows |
| **A table is read** | Translations of texts the campaign has, each named by the reader of the table; over another one only when it belongs to this table's words, or the author says so twice | The first language; a text the table does not have; a file that holds something else than texts |
| **Undo, Redo** | The state before or after a step, as a whole. An open field is finished first, so what it became belongs to its step; when its typing had to be taken back for want of room, that was the step | A state that never was, as an empty translation |
| **TAKE IT** | All files of the other version, as one step; the own version is kept among the copies and comes back with Undo (3.4) | A mixture of both, half of a saving |
| **KEEP MINE** | The own version; every other one is kept among the copies first | - |
| **By itself, one second after the last change, ten after the first** | What the document says, unless the open field is empty | - |
| **At once: PLAY, leaving, writing a table, the end of the program** | The same, after the open field is finished. While the question is open, the own version is kept beside the other one, also every five minutes, and the next start asks again (3.4) | - |
| **The first saving of a new campaign** | The same as every other: the state first, then the files | Over what somebody else has put into the folder meanwhile: that is the question |
| **Another program at the same time** | One writes, the other waits up to a second and tries again, whoever is signed in at this computer (`FolderLock`). Each file is compared with what was read right before it is replaced | Over a version that is not known |

- **Never more than can be read again:** what a step would make is measured as the game measures it: the size of each file and of all together, the texts of a language, and the languages (30). What is too much is refused with a sentence before anything is changed.
- **What the page has to say is said:** DONE and closing the program wait once for a sentence nobody would read any more.
- **How the files get onto the disk,** and what is found after a stop, stands in 3.4. The rule there: after any stop every version somebody was told is saved lies there whole.
- **The walk** makes a small campaign with two languages, texts that several parts share, leftovers, lists in the place of texts, a guide with second texts, sometimes a script; then it types, leaves fields, changes chart, goals, events and the plan, repairs, undoes, does again, waits,
  loses the program, sends a table and lets a second program write in between: that one may be stopped in the middle of saving, or close in the same second. Some campaigns have a file that is nearly full, a language without its file, or drafts called like words of the file. The walk knows each text by the place where
  the player reads it, from the files alone and not with the editor's functions, and says after each step what is gone, new or different without a reason. A step that runs into the editor's own rule is a fault, too: the rule is the last net, not the way. The normal test
  goes 24 ways of 60 steps; the hidden one `[.text-walk]` goes as many as `OPENMOO2_WALK="FIRST COUNT STEPS"` says.

## 4. Windows that were not drawn yet

The drafts of 2026-12-19 have the chart, the goals page, the briefing box and the score card. Missing were:

**The guide** (first version, the size of the game's dialogs, metal look as the list of campaigns):

```
┌──────────────── WHAT IS THERE TO DO? ───────────── 4 of 5 ┐
│ ┌ star map ───────────────┐  The player must                │
│ │      *home     . Star 2 │   [hold] [3] systems            │
│ │   .         .           │   for [5] turns, until [60]     │
│ │        *the gate        │  The player may                 │
│ │  .              *rival  │   settle [the gate] until [40]  │
│ └─────────────────────────┘  + another one                  │
│ Hold  Settle  Destroy  Ally  Survive  Save money            │
│ ● All of this can be done.                                  │
└── BACK ─────────── UNDO ─────────── PLAY IT ────── NEXT ───┘
```

**The bar of a test game**, over the map, at the top, only while testing: `TEST: first map, turn 12 · BACK TO THE EDITOR · THIS GOAL IS REACHED · 10 TURNS FURTHER · CONDITIONS`. It is no part of the game: a test writes no save, no medal, no points.

**A talk with answers** (new with `campaign-next.md` section 3.1, needed by every story): the real room above, below it the lines; an answer unfolds to its reply and what it does.

```
┌ the room as the player sees it ─────────┬ the talk ────────────────────────┐
│                                         │ 1 the rival: "You were seen."    │
│                                         │ 2 the rival: "..."  only if [met]│
│                                         ├ answers ─────────────────────────┤
│   "You were seen."                      │ ▸ We come in peace.   → trade    │
│    1 We come in peace.                  │ ▾ Who saw us?         → again    │
│    2 Who saw us?                        │     the rival: "Everybody."      │
│    3 (needs 200 BC) Here is a present.  │     does: nothing                │
│                                         │ ▸ Here is a present.  → − 200 BC │
└─────────────────────────────────────────┴ + line   + answer   PLAY THE TALK┘
```

**The small chart** (below 960 columns): one line for each station, `1 A signal (scene)`, `2 The first map (map) · won → 3 · lost → 6`, with the lamp at the left.

## 5. The steps

S = up to a day, M = a few days, L = a week or more of agent work. In brackets: the steps of `campaign.md` section 15 they belong to.

| # | Step | What somebody can do then | Size | Needs from the campaign |
|---|---|---|---|---|
| E1 | **Typing** (built 2026-12-27, #1459): text events, cursor, marking, copy and paste, several lines | write a name or a note with any sign, everywhere in the Remake | M | nothing |
| E2 | **The document**: tree, writer, commands, undo, copies, plain words for mistakes; `openmoo2-tool campaign format FILE` | authors who write by hand get a tidy file and undo nothing; the base is proved without a window | M | nothing |
| E3 | **The guide**: five pages, numbers that fit, texts by themselves, PLAY IT, the way back, the bar (9) | **the ten minutes: one map, built and played** | M to L | nothing: what is built today is enough |
| E4 | **The size** (built, #1726): a step of its own, the console frame, three widths, the text font | see one page of the later editor in the right size | M | nothing; font and frame are decided (3.9) |
| E5 | **The chart** (built, #1948) in the simple view: stations, ways, panel, templates with more than one map (9) | a story with a choice and two endings | L | step 1 of `campaign-next.md` |
| E6 | **Goals and events on the star map** (built, #2100), extended view of both (10) | everything a map can do today, without a manual | M | nothing more |
| E7 | **Checks and texts** (built, #2491 and #2515): the list with *show me*, the table with two languages, export and import as a table | translate; find what is missing | M | nothing |
| E8 | **Scenes and talks** with the real rooms as preview (11) | somebody speaks, the player answers | M | steps 3 and 4 |
| E9 | **Play from here** at every station: flags, what came along | test the end without playing the beginning | S to M | steps 2 and 5 |
| E10 | **Pack, open a copy**, the button in the list | give it to others | S | step 8 |
| E11 | **What each new part of the campaign brings**: what comes along, counts, raids, council, card | the same as the story can | S each | its step; from then on **no step of the campaign is finished without its part here** |
| E12 | **The map page**: who has what at the start, changed planets, freeze (13) | exact starts | M to L | step 10 |

**What must be built of `campaign-next.md` before the editor makes sense? For the first version nothing.** For the chart its step 1, for scenes its steps 3 and 4, for giving away its step 8. The two plans can run side by side: E1 to E4 touch nothing the
campaign steps touch, except the hook for the way back.

**Order and why** (the guide before the console is decided, S100)**:** E1 first, because it is useful alone and everything needs it. E3 before E4 and E5, because it gives something to use early and shows whether people understand the words, before the expensive pages repeat them. After E5 the order E6, E8, E7 can change with what authors ask for.

**Later:** galaxies drawn star by star (S55), own pictures and sound, scripts as a block (S61, after their second check; until then the button is not there), controller.

## 6. Can a long story be entered with it?

**Honestly: no, and it should not be.** Our first campaign comes with all peoples at once, and its texts are written in files. Typing them into fields would take longer than writing them did, and a change in a shared station would have to
be made once for each people. They stay in their text files; a tool of ours turns them into the campaign files (`campaign-next.md` step 13).

What the editor does for such a story is still a lot:

- **The maps are made here.** A galaxy with its places, opponents, goals and events is easier to find and to balance with the star map and PLAY than in a text file. The tool takes a map station out of a campaign made with the editor by its id, for every file that uses it.
- **Looking and testing:** the finished files open in it like any other; the chart shows the way of a people, PLAY FROM HERE starts any station, the checks find missing texts.
- **Not for changing the finished files:** the next run of the tool would write over it. The tool leaves a mark in the file (`made_by`), and the editor says so at the top and offers a copy.

This also says for whom the editor is: for stories of one to perhaps twenty stations by one person. That is what it has to be good at. It must **open** a file at the limits (200 stations, 5000 texts) without getting slow; it need not make it pleasant.

## 7. Risks, the largest first

1. **It becomes a technical tool after all.** Every single addition is sensible, and after twenty of them nobody finds the way. Answer: the simple view may show at most eight cards and one panel, a new part goes to the extended view first; and the ten minutes are tried again after every step.
2. **The first version stays the last.** The guide is quickly good enough and the chart never comes. Answer: the guide is a permanent part of the design, so nothing is thrown away; E5 has its own issue from the start.
3. **Text input** has traps no test without a window shows: dead keys, other keyboards, a language that is typed with an extra window. Answer: E1 is a step of its own and is tried on Windows and Linux by hand.
4. **Two truths:** the editor accepts what the game refuses, or the other way round. Answer: one reader, and every template, card and repair is run through it in a test.
5. **Lost work.** Answer: section 3.4, and tests that stop the program at every step of a saving.
6. **The numbers that fit are wrong** and the first map is boring or impossible. Answer: a test plays the maps of the guide with the computer in the player's place, 100 galaxies, and counts how often the goal is reached in time.

## 8. How it is tested

- **The document:** every command with its undo gives the same bytes; random commands on random campaigns, 10,000 steps, then undo everything; the samples, the tutorial and files with unknown parts come through unchanged; broken files are never written over.
- **The pages:** by script without a window, in English and German, at 640 x 480, 1280 x 720 and 1920 x 1080; every word has room; every page with Tab and Enter alone.
- **The ten minutes:** three agents that have not seen this page get only pictures of the screen and the sentence "make a campaign with one map and play it". Counted: inputs until PLAY, wrong ways, questions. Good enough: all three arrive, none needs more than twice the
  inputs of the shortest way. **That is no proof for people.** So before the chart is built, the owner and, if he likes, somebody who does not know the project try it with a clock; where they stop is written down here.
- **Letters:** the measurements of 3.9, for the font and for the words on the large keys.
- **Speed:** a new galaxy, a check of the largest allowed file, the chart with 200 stations: measured in the step that brings them.

## 9. What the owner decided (2026-12-24)

| Question | Answer | Where it stands here |
|---|---|---|
| S101 (asked as Q68), the font for reading and writing long texts | **Inter**, with the second forms of capital I and small l | 3.9, step E4 |
| S100 (asked as Q69), what comes first | **the guide first, then the console** | section 5 |
| S99 (asked as Q70), which of the two frames | **the frame of the main screen**; the words on the large keys brighter, readable at every size | 3.9, step E4 |

No question of this plan is open. Building was released on 2026-12-26 with low priority (S154).
