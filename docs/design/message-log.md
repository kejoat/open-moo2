# Message log and run turns (issues #293 and #294)

Status 2026-12-20. Two comforts of the Remake ([`comfort-features.md`](comfort-features.md)) that need the same thing:
**one list of what happens in a turn**, with its kind and its place. Both are switches in the settings, exist in the
Remake only and are forced off in Classic. Neither changes a rule, a random draw, the order of the windows after a turn
or a byte of the original's saves.

## One source: the events of a turn

`app::collect_turn_events` (`app/turn_events.*`) reads, after a turn, what the windows after a turn already use, for the
one empire that is played (`Session::viewer`):

| Source | Kind | Place | Stops a run as |
|---|---|---|---|
| the news of the random events (`collect_turn_reports`, with the place its story names) | events | colony, star or empire | events |
| a wave of invaders | events | none | events |
| the records of the turn summary (`save::queued_messages`, worded by `ui::summary_texts`) | colonies, fleets, spies, diplomacy, research, leaders, events by the kind of the record | the colony the record names | what its switch names (below); else the summary |
| a finished research field | research | none | a question |
| a ship arrived at a star for the first time (the arrival report), an officer waits there | fleets, leaders | star | arrivals, leaders |
| any other arrival of an own ship, only while turns run (`note_arrivals`) | no line in the log | - | arrivals |
| a leader reached a new level | leaders | none | leaders |
| what the spies did | spies | none, or the colony | spies |
| an empire speaks / asks | diplomacy | empire | diplomacy / a question |
| a colony builds nothing, conquered people wait | colonies | colony | a question |
| a ship waits for the colonise answer | fleets | star | a question |
| a fleet of another empire is new at a star with a colony, or on its way to it | fleets | fleet | other fleets |
| a box of the Remake about something the original does not tell: a colony taken over by mind control, a planet destroyed by a computer player, a leader who died with a lost colony (#2192), spies who left in a debt (#2216) | events | none | always |
| a notice of the program (a failed auto-save), the end of the game | events | none | always |

- **Records of the summary** stop a run by what they are, also when the summary is switched off or shows serious messages only
  (`record_cause`, #1373): a treaty = diplomacy; a dismissed leader = leaders; a lost or caught spy = spies; a lost colony, a
  rising, lost, scrapped or swallowed own ships = battles; a monster that is born or leaves = events. What is told again in every
  turn it lasts (the flux, an anomaly, a plague, a boom, a comet) stops nothing here: its news did when it began.
- The texts are the ones the windows show: the player's own E and R strings with the names filled in, the summary rows
  of the turn summary. Where a window shows a scene without a sentence (a message of an empire, a finished field) the
  log has a short sentence of its own, in English and German. Texts of the game stay out of the repository: the log
  holds what the player's data said at run time.
- It **only reads**. The windows' own routines are not called to collect; the sim's `next_*` functions run on a **copy**
  of the game, and the reading commands (`ReadReport`, the answers that clear a question) are applied to that copy only,
  so what is told never differs from what the windows show. No command, no draw, nothing written to the save.
- **What the player may not know never enters**: the same state and the same view (`session_galaxy_view`) the screens use;
  a fleet counts only when the viewer sees it. The log belongs to one empire; it is never filled for another one.
- Fleets of others at a colony are "new" when they were not there after the last turn (kept in memory, not saved). A fleet
  that flies to the colony's star is told as such, and once more when it is there. **When a
  game is loaded** the fleets seen at the colonies at that moment count as known (`note_known_fleets`), so the first turn
  after loading tells only fleets that came after. With several humans at one computer this is done for everybody who has
  looked at the turn or is done with it (`restore_seat_logs`, #1170). Who had not sat down yet when the game was saved is
  told every fleet at his colonies once more, because one of them may have come in this very turn.
- Collection runs at the end of `end_turn`, before the save is written, only while the log or a run needs it. With the log
  off the Remake still takes the fleets that stand at the colonies, so none of them is new later (#2224).

### Battles inside a turn

A turn stops in its battle step for the questions of a battle. The player clicks these windows away before the turn ends,
so their lines are written when the window opens (`app/src/battle_log.*`), all of the kind "fleets":

| Window | Line | A click leads to |
|---|---|---|
| the player is attacked | who attacks him and where | the star (the colony may be lost a moment later) |
| the report after an automatic battle | the sides, the winner, the ships lost | his colony there, else the star |
| a battle fought by hand (#2633) | the same report for each participant, without another window | his colony there, else the star |
| his colony is bombed, or he bombs one | the colony and the attacker | his colony, else the star |
| an invasion | the attacker, taken / lost / held / failed as seen by the reader | the colony when it is his now, else the star |

- A battle fought by hand leaves its line when the turn settles the losses. A captured ship is a loss of the side that brought it; bases and ships that escaped do not count. What the defender's mines took before the first picture only the owner of those ships reads.
  When no battle follows, mostly because the mines took them all, he gets the same line, and a human defender gets none (#2892).
  A battle that the program has to fight to its end leaves the line as well.
  A save showing the battle's end still needs the line. A later save already holds it, so replay skips it; one made at the council says so (`told`), and for an old one without a checksum the log is asked. A save made in a turn that it does not hold loses the lines of that turn when it is loaded.
- A bombing by the player himself has no window of its own to hang the line on: it is written when the popup in which he
  drops the bombs is closed, and only when a bomb has hit (#2189). One colony bombed again in the same turn end is one line; two
  colonies whose stars have the same name are two, told apart by their star (#2190). A colony the bombs destroyed is not a place to
  go to; the line leads to the star.
- The turn number of a battle line is the date after the turn end, as on every other line of it (the battle step runs
  before the date goes on). Lines of saves written before keep their number.
- The line keeps its star without asking whether the reader knows it: the turn still runs, and in the game of before it a star
  his ships have just come to is unexplored. It is asked when he opens the log and at the click (#1347).
- **Hot seat**: the line goes only to the humans who took part, each with the words for his side, into the log in his own
  drawer (or the session's, when he sits at the computer). An attack is told to the attacked human only.
- The questions themselves (attack or not, bomb or invade) leave no line.
- In a network game the host keeps a line for each guest in a calculated battle, even if its own log is off. The guest's translated line replaces it when their log comes back. Only the [lines between computers](network-messages.md) carry the game and window number.

## Places (what the player may know)

A message has a place only when the player knows it at that moment: a star when it is explored or its name shows on the
map (also through the lore officer or an all-seeing empire), a colony when it is his own (a fleet and an empire are shown by
the screens that open for them, which show only what he sees). A story of the news about another empire's unexplored star
therefore has no place (`event_place_known`). It is checked when the message is recorded (a battle's line: not then), **when the log is
opened and again at every click**, so a place stored in an older save is checked as well. The window shows where a line leads now
(`reachable_place`): a line without a way has no `>` and offers no click (#1351).

What stays when a number is used again (#1144): the rules give the number of a lost colony or of a ship that is gone to the
next one. A message about a colony therefore also keeps its planet, one about a fleet its star and its empire
(`TurnEvent::anchor`, `owner`; written by `anchor_place`, for a battle's line by `battle_log.cpp`). A click asks `place_now` first:

- the viewer's colony on that planet, whatever its number is now; has he none there, the star of the planet;
- the fleet, when the ship with that number is that empire's, at the star or on its way to it, and the viewer sees it; else the
  star.

A line of a save written before has only the number and leads where it led before: nothing in the save says whether the number
is still the same colony's. Only a fleet's line whose number is one of the viewer's own ships has no place: the log tells of
fleets of others. Such lines go out of the log with the time.

## The message log (#293)

One log belongs to one empire. With several humans at one computer (hot seat) **every human has a log of his own**, kept
in his drawer (`SeatView`, with what else the screens keep per human): the turn's end collects nothing, and when a human
sits down and sees the reports of the new turn for the first time (`take_seat`, once per turn: the same moment the news and
the turn summary are made for him) the events of **his** reports go into **his** log. M shows only the log of the human at the
computer; when the next one sits down the session's log is replaced by his, nothing of the human before stays. Running
turns stays off with several humans.

Every story of the news is a line of the log. When several empires fall or give themselves up in one turn, each has its own story and its
own line (#1437); the original tells only one of them. Not told are those that join the elected empire when a ruling of the council is
refused: the council's screen tells of the refusal.

Key **M** on the galaxy map (switch `message_log`, default on) opens the window; M (or the player's own key for it, #1353, unless it is A, 0 to 7 or Space, which keep their meaning here, #2560), Escape or a click beside closes it.
It is built from the original's own parts like the settings dialog ([`native-look.md`](native-look.md), metal look):

- Newest first: turn (`T12`, German `Z12`), a small coloured letter for the kind, centred on its line, the text, a `>`
  when the message has a place. The row of switches above says what the letters and colours mean (below). A long text is shortened with "..."; the explanation below the list shows it in full: three lines, for a long one four lines closer together, and if that is not enough the small letters (#1843).
- **Filter** by kind: seven switches in two rows (four and three), each with its number key and its **word** in the colour
  of the kind (Colonies, Research, Fleets, Spies, Diplomacy, Leaders, Events; German Kolonien, Forschung, Flotten, Spione,
  Diplomatie, Anführer, Ereignisse). The letter in front of a message is the word's first letter; where it is not (German
  research, letter W) the row shows it in brackets after the word. A click or the keys 1 to 7 switch a kind; 0 or ALL KINDS
  shows everything. The choice is kept while the program runs. The two rows leave 15 messages visible.
- **Click** on a message with a place goes there (only a place the player knows, see "Places" below): the star (the star box over the map), the colony (its screen), the fleet
  (its panel) or the empire (the races screen). The log closes for it. A message without a place only shows its text.
- Wheel, scroll bar, Up / Down / Page Up / Page Down / Home / End scroll and take the mark along, so the marked
  message is always one that is seen; Enter or Space goes to the place of the marked
  message.
- It is a popup of 640x480, so on a wide canvas (up to 1280 columns) it stands in the middle as the settings dialog does.
- The number of kept messages is limited (`log_keep`, 50 to 2000, default 500; the settings offer 100 to 2000): the oldest
  go first. A smaller number counts in the window at once; the log itself is cut with the next turn (#2223). A line holds at most 240 bytes of text; a longer message (the list of rules switched in a running game) is stored as several lines, broken after a comma or at a blank, the later ones beginning with "...", so nothing is lost and a save stays readable for every program (#1843). The explanation of a part that goes on ends in "..." (#2224). With the log switched off, and in the Classic program, nobody has chosen a number: a save that brings more messages keeps them all (#989).

### Where it is kept

- **Remake save**: the ancillary section `mlog` ([`remake-save.md`](remake-save.md)), one line per message
  `turn kind place number text`; after a message about a colony a line `at <planet>`, after one about a fleet
  `at <star> <empire>` (#1144), and then, only when a ship, star, ruler or leader in the text is called like a thing or a people of the game, a line
  `names <bytes> <name> ...` (#2503, "Names in a line" below). A program of before skips these lines and keeps the messages. A file without the section (every save of before) loads with an empty log; a program that
  does not know the section keeps it and writes it back (ancillary).
- **Hot seat**: the section holds one group per empire, each after a line `@<empire>` (see `remake-save.md`); a file with one
  log (written before) loads into the drawer of the human of the game. After a load or a quick load every drawer has its own
  log again. A test checks that no text of the other human's log is in the session, the window's list, a save or the original's
  bytes.
- **Saves in the original's format** (Classic, or an export of a Remake game): **no log**. The game then starts with an
  empty log. Reason: the sidecar describes what is needed to *replay* a game (rules, options, the journal of commands); the log is
  presentation only, derived from the turns, and the original has no place for it. Putting it into the sidecar would
  make a file that Classic and the original never read grow with data nobody uses, and a stale sidecar (the save changed
  after it was written) would show messages of another state. Classic keeps no log at all (forced off).
- A game imported from an original save starts with an empty log.

### Names in a line (#2503)

A line is stored with the names of the player's data. The own names of a mod and the natural German names (#1051) come in when it is shown,
once. **Given names** never change: those of ships, rulers, stars, leaders and races of one's own. Two rules say how, each in one place:

- **Which given names count** (`app/src/shown_names.cpp`). **Every line keeps its given names when it is written** (the line `names`): the rulers, stars,
  leaders and own races of the game that stand in its text (`given_names`, `keep_given_names`), and the ships its message names (`names_to_keep`; the game
  calls many ships after their size, so no other line and no box counts a ship). So it does not matter what the game knows later, when a star has got another
  name, a ship is gone or a leader has left. Only names that a mod or the natural names could change are kept (`Assets::names_something`), whether a mod is on
  or not: a mod may come later. A window or a box, and a line of before without its names, asks the running game (`given_names`).
- **How names are compared** (`core/own_words.hpp`), for things and given names alike: as whole words, without the blanks at their ends, which some names of
  the data have (`name_key`), and without the marks where a long word may be parted. Another sign belongs to the name, so a ship may be called
  `*Lamp*`. Where a given name and the name of a thing begin at one place, the longer one is meant, of two equal ones the given one. A people is
  found by the name of the data, by its natural German name and by the dative of that.
  `OwnWords::in_text` applies German grammar only to the original text between substitutions. A mod name is inserted once, with all its words unchanged.

In a line that keeps a name, every place with this word stays, also one that means the thing. A line written before has no line `names`: a ship in it that is called
like a thing is shown with the thing's own name.

**Long German words** have a mark (0x08) in the data where they may be parted. It is left out of every line (`font_text_to_utf8`, #2643); programs of before wrote a blank for it. In
such an older line the window closes the gap where the words with the blank are just a name of the data (`Assets::closed_gaps`); the saved line stays as it is.

**Not covered:** `inflected_text`, which puts the dative of a people into talks and the report of a bombing (natural German names only), knows no given names: a
star or a ruler called like the natural German name of a people would get the dative behind "von" or "mit".

## Run turns (#294)

Key **Shift + T** on the galaxy map (switch `run_turns`, off at first since S132, page Gameplay; with it off Shift + T does nothing in the Remake, and in Classic it ends the turn like T, as in the original) ends
turns one after the other. A box in the original's help-box look (turn, how far, "press any key or click to stop") stands
over the map from the first turn to the last; **any key or click** ends the run. Inside, the box closes for each turn; no picture is shown then,
so the player sees it all the time (`between_run_turns`, #2449). The run takes keys before the menus, both on the box and between turns.
F10 stops the run and leaves the GAME menu closed. The box still ignores a second Enter or Space in the third of a second after the press that began the run (#2600).

It **stops before anything wants the player**, with a note on the map that says why. The note waits until the map is in
front again with no further window of the turn to come, so it never covers the council, a battle or a report (#523):

- **Always** (a question or a notice the program must show): a research field to choose, race picks again, an offer of a
  leader, a colonise question, a request of another empire, a colony that builds nothing, conquered people, a tactical
  battle and the council (the turn pauses for them), a notice of the program (a failed auto-save), the end of the game, an error of the
  turn. A run **never answers a question**.
- **The warning before a turn** (`turn_warning`, on by default since #433) asks once, before the run starts; YES starts
  the run, which then goes on without it. A colony that runs out of work later stops the run as above.
- **By the settings** (each a switch, all on by default): `stop_arrivals` (an own ship that was under way
  is in orbit now, at any star), `stop_fleets` (a new fleet of another empire at a colony or on its way there), `stop_battles`, `stop_diplomacy` (messages and contact), `stop_leaders`, `stop_spies`, `stop_events`,
  `stop_summary` (the turn summary would open; the original's own switches for it decide that).
- **With `stop_battles` off** (#1443) the windows of the battle step that only tell something (who attacks, the report, a bombing, a ground battle, a film, ships lost without a fight, captured
  technologies) are read like the windows after a turn; their lines stand in the log (of the films only that of a beaten guardian with its reward; the others show what another line tells). Whom to attack, what to do with a beaten colony, a monster's demand and a battle by hand still stop the run. With
  Tactical Combat on the notice of an attack stops it too, because the player's own battle may follow; the speech of a leader before his attack also stops it while `stop_diplomacy` is on.
- **The limit**: `run_limit` turns at most (1 to 100, default 20; the settings offer 5 to 100). The turn that reaches it
  is shown as after a single turn.
- **A turn that stops a run does not go on by itself** (#2249), also with "wait after every turn" off: the note says why, and the
  next turn is the player's.

When nothing stops a run, the windows of the turn are **read as a click on each of them would**: the same commands in the same
order, so a run of N turns ends in exactly the game N single turns with every window clicked away would reach (tested
byte for byte). What they told is in the log. When a run stops, **all windows of that turn open** as after a single turn (so
a window of a kind that does not stop is shown too, once, together with the one that stopped it).
The new turn sound plays once at the end of a run, whatever ends it: the turn itself, the turn limit, a key, a click or a question (#2832; then it comes with the
note on the map, `RunState::call_owed`). Quiet turns in between are silent. A key pressed while a turn is worked out adds none: that turn sounds when it is over.

Autosaves work as with single turns (`end_turn` does them). Running turns is **off with more than one human** (hot seat) and
says so.

## Keys and settings

M and Shift + T are in the F1 list ([`comfort-features.md`](comfort-features.md)). Settings rows: page Interface,
"Messages" (Message log, Messages kept in the log) and page Gameplay, "End of the turn" (Run turns, Turns in one run) and "A run of turns stops at";
file keys `message_log`, `run_turns`, `stop_*`, `log_keep`, `run_limit` ([`settings.md`](settings.md)).

## Not done, decided

- No extra button on the map's button bar or in the GAME menu: the bar is the original's art and the menu's lines are the
  original's; the keys, the F1 list and the settings are the entry. A button is a later wish.
- The audience text of a message of another empire is a scene with spoken wording drawn at random when it opens; the
  log has a sentence of its own instead (the draw is not made for the log, it would change the game's random sequence).

## Code

| Part | Where |
|---|---|
| kinds, the log, its lines | `core/message_log.*` |
| switches, limits | `core/comfort_features.hpp` (`kComfortFlags`, `log_keep`, `run_limit`) |
| events of a turn, stop reasons | `app/turn_events.*`, `app/run_state.hpp` |
| lines of the battle step | `app/src/battle_log.*`, `log_tactical_battle` in `app/src/battle_questions.cpp`, `app/src/turn_run.cpp` |
| run, window of the log | `app/src/run_turns.*` |
| the windows | `ui/message_log_screen.*`, `ui/run_status_screen.*` |
| names in a line | `app/src/shown_names.*`, `core/own_words.*` |
| save | `save/remake_save.*` (`mlog`), `Sidecar::message_log` |

## Tests

`tests/core/message_log_test.cpp`, `tests/ui/message_log_screen_test.cpp`, `tests/ui/comfort_keys_log_test.cpp`,
`tests/save/remake_save_log_test.cpp`, `tests/app/run_turns_test.cpp`, `tests/app/battle_log_test.cpp`, `tests/app/own_names_turn_test.cpp`, and with the player's data
`tests/app/turn_events_data_test.cpp` (the events of real turns equal the windows, a run equals single turns byte for byte)
and `tests/app/battle_save_data_test.cpp` (the same battle reports with and without reloading).
