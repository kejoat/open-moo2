# Your first campaign in half an hour

[Deutsch](campaign-first.de.md)

A story of two maps, by hand with a text editor: a goal, a neighbour who speaks, a road that parts, two endings. You need OpenMOO2, started once with your copy of the
game, and no programming. (The game can also build campaigns with you, with a guide and a picture of the story: **Campaign**, **Make your own**.)

**On Windows, first let the endings of files be shown:** in the window of any folder "View", "Show", "File name extensions". Without that a file called `campaign.json`
may really be `campaign.json.txt`. In Notepad choose "All files" as the type when you save, and "UTF-8" as the encoding.

## 1. One map

Make a folder `two-roads` and in it a folder `text`:

```
two-roads
├── campaign.json
└── text
    └── en.json
```

`campaign.json` says what happens. Copy it as it is:

```json
{
  "format": "openmoo2-campaign",
  "format_version": "1.0",
  "package": {
    "id": "your-name.two-roads",
    "version": "1.0.0",
    "title": "title",
    "summary": "summary",
    "authors": [{ "name": "Your Name" }],
    "licence": "CC0-1.0",
    "languages": ["en"],
    "default_language": "en"
  },
  "start": "valley",
  "player": { "race": 5 },
  "nodes": [
    {
      "id": "valley",
      "kind": "map",
      "title": "valley.title",
      "galaxy": { "source": "generated", "seed": "random", "size": 0 },
      "game": { "random_events": false, "invaders": false },
      "empires": [
        { "id": "you", "control": "human" },
        { "id": "neighbour", "control": "computer" }
      ],
      "briefing": { "pages": [{ "text": "valley.briefing" }] },
      "goals": [
        {
          "id": "settle",
          "need": "required",
          "when": { "is": "owns_systems", "who": "you", "count": 3 },
          "until_turn": { "easy": 90, "normal": 70, "hard": 50 }
        }
      ],
      "links": [{ "on": "won", "to": "alone" }]
    },
    {
      "id": "alone",
      "kind": "ending",
      "title": "alone.title",
      "result": "victory",
      "epilogue": [{ "text": "alone.text" }]
    }
  ]
}
```

`text/en.json` has the words. Wherever `campaign.json` wants a text, it names one of these:

```json
{
  "title": "Two roads",
  "summary": "A small valley of stars, and a neighbour who wants to talk.",
  "valley.title": "The valley",
  "valley.briefing": "Your ships have found a quiet valley of stars.\nSettle it before somebody else does.",
  "alone.title": "Alone",
  "alone.text": "The valley is yours, and very quiet."
}
```

How to read it:

- `nodes` are the **stations** of the story, here a map and an ending. `start` names the first one, `links` say where it goes from there. Every `id` is a name you invent
  (small letters, digits, `_`), and you use it again wherever you mean the thing.
- `empires` are who plays on this map: you, and one player of the computer. A race that is not named is drawn by lot.
- `goals`: you win when you hold 3 star systems by turn 90, 70 or 50, depending on the difficulty. The game writes the sentence about it itself. Miss it, and you may try
  the map again.
- `"seed": "random"` makes another galaxy every time.

**Four rules of the writing** (it is called JSON): names and texts stand between straight quotation marks `"`; numbers, `true` and `false` have none; between two entries
stands a comma, behind the last one none; every `{` and `[` is closed again. A new line inside of a text is written `\n`.

## 2. Check it

Open a terminal in the folder that **holds** `two-roads`, not inside of it.

*Windows:* right-click on an empty place in the window of that folder, "Open in Terminal" (Windows 10: with Shift held, "Open PowerShell window here"). Then these two
lines; if you chose another folder in the setup, or a portable copy, write that folder instead (installed for all users it is `C:\Program Files\OpenMOO2`):

```powershell
Set-Alias openmoo2 "$HOME\AppData\Local\Programs\OpenMOO2\openmoo2.exe"
Set-Alias openmoo2-tool "$HOME\AppData\Local\Programs\OpenMOO2\openmoo2-tool.exe"
```

*Linux:* the AppImage holds both programs. Write the place and the name of yours:

```sh
alias openmoo2="'$HOME/Downloads/OpenMOO2-1.0.0-x86_64.AppImage'"
alias openmoo2-tool="'$HOME/Downloads/OpenMOO2-1.0.0-x86_64.AppImage' --tool"
```

Then, now and after every change:

```
openmoo2-tool campaign check two-roads
```

It says `The campaign can be played`, or names every mistake with file and line ([the most common ones](#when-something-is-wrong)). It changes nothing.

## 3. Play it

```
openmoo2 --campaign two-roads
```

Or put the folder `two-roads` into the folder `campaigns` beside your saves (`%APPDATA%\OpenMOO2\campaigns` on Windows, `~/.local/share/OpenMOO2/campaigns` on Linux); then
it stands in the list **Campaign** of the main menu. The key O on the map shows the goals.

## 4. The neighbour speaks

An **event** waits for something and then does something. Put this into the map, between `goals` and `links`:

```json
      "triggers": [
        {
          "id": "greeting",
          "when": { "is": "turn_reached", "turn": 2 },
          "then": [{ "do": "message", "from": "neighbour", "text": "greeting" }]
        }
      ],
```

and this line into `text/en.json` (mind the comma behind the line before it):

```json
  "greeting": "This valley has room for both of us, {ruler}.\nSign a pact with us, or stay alone."
```

In turn 2 the neighbour speaks. `{ruler}` becomes the name of the player; there are more such names in the [format](design/campaign.md#11-texts-and-languages).
What an event can wait for and what it can do: [conditions](design/campaign.md#4-goals-failures-conditions), [effects](design/campaign.md#5-events-and-effects); lost ships, battles, hunger and more: [what a map counts](campaign-start-guide.md#9-what-a-map-counts).

## 5. The road parts

The player answers by what happens on the map. With a pact of non-aggression the map ends in peace; without one the player wins alone, and the war comes. Three changes:

1. A second event, `pact`, ends the map with a result you name yourself, here `peace`.
2. The `links` of the map have a way for each result. **The first one that fits counts.** A way without `on` fits everything but a defeat, so it belongs at the end.
3. Two more stations: the second map `siege`, and the ending `together`.

The whole `campaign.json` now:

```json
{
  "format": "openmoo2-campaign",
  "format_version": "1.0",
  "package": {
    "id": "your-name.two-roads",
    "version": "1.0.0",
    "title": "title",
    "summary": "summary",
    "authors": [{ "name": "Your Name" }],
    "licence": "CC0-1.0",
    "languages": ["en", "de"],
    "default_language": "en"
  },
  "start": "valley",
  "player": { "race": 5 },
  "nodes": [
    {
      "id": "valley",
      "kind": "map",
      "title": "valley.title",
      "galaxy": { "source": "generated", "seed": "random", "size": 0 },
      "game": { "random_events": false, "invaders": false },
      "empires": [
        { "id": "you", "control": "human" },
        { "id": "neighbour", "control": "computer" }
      ],
      "briefing": { "pages": [{ "text": "valley.briefing" }] },
      "goals": [
        {
          "id": "settle",
          "need": "required",
          "when": { "is": "owns_systems", "who": "you", "count": 3 },
          "until_turn": { "easy": 90, "normal": 70, "hard": 50 }
        }
      ],
      "triggers": [
        {
          "id": "greeting",
          "when": { "is": "turn_reached", "turn": 2 },
          "then": [{ "do": "message", "from": "neighbour", "text": "greeting" }]
        },
        {
          "id": "pact",
          "when": { "is": "treaty", "who": "you", "whom": "neighbour", "treaty": "non_aggression" },
          "then": [{ "do": "end_map", "outcome": "peace" }]
        }
      ],
      "links": [{ "on": "peace", "to": "together" }, { "on": "won", "to": "siege" }]
    },
    {
      "id": "siege",
      "kind": "map",
      "title": "siege.title",
      "galaxy": { "source": "generated", "seed": "random", "size": 0 },
      "game": { "random_events": false, "invaders": false },
      "empires": [
        { "id": "you", "control": "human" },
        { "id": "neighbour", "control": "computer" }
      ],
      "at_start": [
        { "do": "give_money", "who": "you", "amount": { "easy": 300, "normal": 200, "hard": 100 } },
        { "do": "declare_war", "who": "neighbour", "whom": "you" }
      ],
      "briefing": { "pages": [{ "text": "siege.briefing" }] },
      "goals": [
        {
          "id": "hold",
          "need": "required",
          "when": { "is": "owns_systems", "who": "you", "count": 2 },
          "hold_turns": 20
        }
      ],
      "links": [{ "on": "won", "to": "alone" }]
    },
    {
      "id": "together",
      "kind": "ending",
      "title": "together.title",
      "result": "victory",
      "epilogue": [{ "text": "together.text" }]
    },
    {
      "id": "alone",
      "kind": "ending",
      "title": "alone.title",
      "result": "victory",
      "epilogue": [{ "text": "alone.text" }]
    }
  ]
}
```

The new texts in `text/en.json`:

```json
  "together.title": "Together",
  "together.text": "You shared the valley, and nobody ever fired a shot.",
  "siege.title": "The siege",
  "siege.briefing": "You gave no answer. Now the {empire:neighbour} are at war with you.\nHold two star systems until help is there."
```

New here: `at_start` happens before the first turn, and `hold_turns` wants the goal to be true for 20 turns in a row. Without a link for `lost`, the player tries the map
again after a defeat; `{ "on": "lost", "to": ... }` lets the story go on instead.

**To see the second map at once,** write `"start": "siege"` for a while. The check then warns that nobody gets to `valley` and `together`; put it back at the end.

## 6. Another language

`languages` above already names German, so the check says `There are no texts in the language de at all`. Copy `text/en.json` to `text/de.json` and translate
what stands behind the colons, never the names before them. A text that is missing there is shown in the `default_language`. The game shows English and
German; its letters have the signs of these two languages, and the check names every sign that would become a question mark.

The finished campaign: [`two-roads`](design/campaign-format/two-roads/campaign.json).

## 7. Somebody speaks in a room

In section 4 the neighbour speaks in a box. In a room of the game he can be seen, too. Write the talk at the top of the file, before `nodes`, and let the event `greeting` show it in place of its `message`. First give the neighbour a race of its own on both maps, `{ "id": "neighbour", "control": "computer", "race": 9 }`:
the `race` of the room is the same number, or somebody else's envoy speaks:

```json
  "scenes": [
    {
      "id": "visit",
      "room": { "scene": "audience", "race": 9 },
      "talk": [
        { "by": "neighbour", "text": "visit.one" },
        { "by": { "name": "visit.clerk" }, "text": "visit.two" }
      ]
    }
  ],
```

```json
          "then": [{ "do": "scene", "scene": "visit" }]
```

Three texts go with it: `visit.one`, `visit.two` and the name `visit.clerk`.

| `scene` in `room` | Where |
|---|---|
| `audience`, with `race` | the audience room of this race, with its envoy |
| `news` | the news studio |
| `invaders` | the hall of the invaders |
| `council`, with `race` or without | the council hall, with a delegate of this race or empty |
| `leader`, with `leader` | the portrait of this leader in a box |
| no `room` at all | the usual box |

`by` says who speaks: an empire of the map, `{ "leader": 12 }`, or `{ "name": "visit.clerk" }` for somebody of your own, whose name stands in the file of texts. Without it only the words are
shown. Any key goes on, Escape leaves the talk, between two maps the whole sequence; when a question still comes, it leads there. If a room is missing in the player's game data, the words come in the usual box, and the player reads once why; a missing clip is left out, its text stays. More, also for the time between two maps: [somebody speaks](campaign-start-guide.md#10-somebody-speaks). To copy from: [`the-visitors`](design/campaign-format/the-visitors/campaign.json).

**And the player answers.** Put `answers` behind the `talk` of the scene, with a comma between them:

```json
      "answers": [
        { "id": "why", "text": "visit.why", "reply": [{ "by": "neighbour", "text": "visit.because" }], "again": true },
        { "id": "pact", "text": "visit.pact",
          "then": [{ "do": "set_treaty", "who": "you", "whom": "neighbour", "treaty": "non_aggression" }] },
        { "id": "no", "text": "visit.no" }
      ]
```

The four texts `visit.why`, `visit.because`, `visit.pact` and `visit.no` go with it. `again` brings the question back behind the reply; `then` happens at once. One answer must have neither `again` nor `needs`, so that the talk ends. The turn does not
end before the player has answered; Escape lets him look at the map first. More: [the player answers](campaign-start-guide.md#the-player-answers).

**A date of its own:** `"date": 41200` in a map lets it begin with stardate 4120.0, and `{date}` in a text names it.

**Between two maps** the same is done in a sequence (`"kind": "sequence"`), with these steps:

| Step | Shows |
|---|---|
| `{ "show": "game_scene", "scene": "news", "by": { "name": "..." }, "text": "..." }` | somebody speaks in a room; `race` and `leader` as above. Steps one after the other in the same room are one talk |
| `{ "show": "game_video", "clip": "defeat", "text": "..." }` | a film of the game, then the text in a box (`text` may be left out) |
| `{ "show": "scene", "scene": "visit" }` | a talk from `scenes`. No empire can speak in it: between two maps there is none |

The films: `intro`, `victory`, `council_victory`, `invaders_beaten`, `defeat`, `invaders_attack`, `invaders_home`, `colony_devoured`, `planet_destroyed`, `guardian_beaten`. Escape leaves the whole sequence; what
stands in its `then` happens all the same.

## Which number is what

Races, technologies, buildings and parts of ships are named by number, for their names belong to your copy of the game. It tells you:

```
openmoo2-tool campaign numbers race
openmoo2-tool campaign numbers --find laser
```

**The number of a star** you need for a goal at a certain place. Give the map a `seed` that is a number, so that it is the same galaxy every time. Start it, save, and let the
tool list the stars of the save, each with its number and its name (`SAVE` is the file, for example `SAVE3.omsave`):

```
openmoo2-tool campaign stars SAVE
```

Then write `"places": [{ "id": "gate", "star": 12 }]` into the map, and the goal `{ "is": "owns_star", "who": "you", "place": "gate" }`. A place may have a `name`, too.

**Play the end again and again:** once you have reached a station, the list of campaigns leads back to it: choose your campaign, press **Stations**, then **Start again here**. Such a run plays the files as they were when it began;
after a change begin the campaign anew.

## When something is wrong

A mistake reads `campaign.json, line 31, station valley: ...`. Notepad shows the line of the cursor at the bottom.

| The check says | What helps |
|---|---|
| `a comma is missing at the end of this line` | put it behind the last sign of this line |
| `from sign 24 on something follows that does not belong there` | a comma is missing before that sign; or a text has a quotation mark in it: write `\"` there |
| `something new begins here, but the { of line 22 is still open` | the entry before it was not closed: put the `}` or `]` behind it, before the comma |
| `the last comma before } is one too many` | the last entry has none |
| `the file ends, but the { of line 20 is still open` | a bracket is missing, most often not at the very end but behind the part you changed last |
| `only the straight quotation mark " counts here` | a word processor makes curly ones; take a plain text editor |
| `a map does not know "gaols"; do you mean "goals"?` | a slip in a name of the format |
| `There is no empire "neighbor" on this map.` | the `id` is written in another way there |
| `A text is missing: "greeting" (en).` | the line is not in `text/en.json`; if its name is only misspelt, the check says so |
| `The file text/en.json.txt is not used.` | the ending is hidden: let Windows show it, then rename the file |
| `is not saved as UTF-8` | save the file again and choose the encoding UTF-8 |
| `The way to "siege" is never taken` | a link before it fits first: put that one at the end |

The campaign stands dimmed in the list of the game while it has a mistake, and the list says which. What the check only warns of can be played; the game writes it
into its detailed [log](logging.md), which you get with `--log-file campaign.log` behind the command that starts it.

## Next

- What the player may choose at the start, other ways for other races, a story in which he decides and which has several endings: [`campaign-start-guide.md`](campaign-start-guide.md).
- The whole format: [`design/campaign.md`](design/campaign.md); section 18 says what this version plays and what comes later (pictures of your own, ships that come along to the next map).
  An editor that knows JSON Schema helps while you type: write `"$schema": "campaign.schema.json"` at the top and put
  [this file](design/campaign-format/campaign.schema.json) beside yours.
- When goals and events are not enough, a script can calculate: [`modding/scripts.md`](modding/scripts.md).
- The tool: [`tools/campaign.md`](tools/campaign.md).
- **To give it to others:** `openmoo2-tool campaign pack two-roads two-roads.omcampaign` makes one file of it. Drop it on the Remake window or put it into the folder `campaigns` as it is ([more](campaign-start-guide.md#15-give-it-to-others)). A
  campaign that is running keeps the files it was begun with, also when you change yours.

## How long a text may be

- **A title** (of the campaign and of a map): one line of at most 60 characters. A longer one is shown with "..."; an empty one is a heading without words. `campaign check` warns at both.
- **The description** of the campaign: about 380 characters show in the list; the player opens the rest with R or a click. Line breaks are kept.
- **A page of the guide** holds six lines. Write it to fit; if names filled in for `{ruler}`, `{race:N}` or `{technology:N}` make it longer, the box goes on in a second piece behind "Next". Line breaks are kept.
- **A name of a place** has at most 14 characters, names of rulers and ship designs are cut to their fields.
