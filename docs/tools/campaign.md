# openmoo2-tool campaign

For authors who write a single-player campaign by hand (the first one: [`../campaign-first.md`](../campaign-first.md); the format:
[`../design/campaign.md`](../design/campaign.md)). Only `numbers` needs game data. Implementation: `src/cli/src/campaign_commands.cpp` (`format` on the document of the
campaign editor, `src/editor`, #1498) and `campaign_numbers.cpp`.

## `campaign check`

Says whether the game can play the campaign, and names every mistake and warning with file, line and station. It reads only (#1748).

```
usage: openmoo2-tool [--json] campaign check FILE|FOLDER [--language en|de]
```

```
openmoo2-tool campaign check my-campaign                          # the folder, or its campaign.json
openmoo2-tool campaign check my-campaign.omcampaign               # one file, as somebody gave it to you
openmoo2-tool campaign check my-campaign --language de            # the sentences in German
```

- **It ends with 1 when there is a mistake,** with 0 when the campaign can be played, also with warnings. The sentences are those of the game and of the campaign editor.
- **A warning** is something the player would not see as you mean it: a text that is not translated, a sign the letters of the game do not have, a way nobody ever takes, a file
  with a wrong name.
- **Three things only the game itself can tell,** for it needs its data: the name of a star that is too wide, a page of the guide that is too long, a star the galaxy does not have.

- **A script** ([`../modding/scripts.md`](../modding/scripts.md)) is run here, in its closed room and without a game: every function, on every map, with made-up answers, in at most 16 turns: 1,
  20, 100 and the numbers of the script, those on a line with `turn` first (`turns_left_out` in the JSON and a sentence when some were left out); a battle also without its place or sides, and `goal_reached` once for each goal. A name the campaign does not have, and a fault that comes with every answer, are mistakes; one that comes only with some answers is a warning.
  A script that calculates very much is not tried on every map; the command says so.

With `--json`, `data` of a campaign that can be played is `id`, `version`, `title`, `stations`, `sha256`, `file_sha256` (empty for a folder), `script` (`null`, or `bytes`, `events`, `trials`,
`cut_short`, `turns_left_out` and `most_instructions`) and `warnings` (a list of `file`, `line`, `station`, `text`).

## `campaign pack`

Makes the one file you give away (#465). Drop the `.omcampaign` file on the Remake window to check and copy it, or put it into the folder `campaigns` as it is.

```
usage: openmoo2-tool [--json] campaign pack FOLDER FILE.omcampaign [--force] [--language en|de]
```

```
openmoo2-tool campaign pack my-campaign my-campaign.omcampaign
```

- **Only a campaign that can be played is packed.** With a mistake nothing is written, and you read the same sentences as from `campaign check`. Warnings are shown and do not stop it.
- **Into the file go** `campaign.json`, `text/<language>.json`, `script/main.lua`, and `readme.txt` and `licence.txt` when you have them. What else lies in the folder stays out and is named.
- **The same folder always gives the same file** with the same check number. The tool reads what it has made like a stranger's file before it writes it.
- An existing file is replaced only with `--force`.

A zip you make by hand works, too, when `campaign.json` lies at the top of it and not in a folder: change the ending to `.omcampaign` and check that file.

## `campaign info`

What a campaign is, of a folder or of one file: title, authors, licence, languages, how many maps, the size of the script, the files and the two check numbers. It reads only.

```
usage: openmoo2-tool [--json] campaign info FILE|FOLDER [--language en|de]
```

`file_sha256` is the SHA-256 of the file as it lies on the disk, the number the list of campaigns shows; any program that computes SHA-256 gives the same. `sha256` is that of the texts the game reads out
of it. A folder has only the second one, for it may change at any time.

## `campaign numbers`

A campaign names races, technologies, buildings and parts of ships by number only. This lists which number is what, with the names of **your** copy of the game: for your
screen, never for publishing.

```
usage: openmoo2-tool [--json] campaign numbers [KIND] [--find WORD] [--language LANGUAGE] [--data-dir DIR]
```

```
openmoo2-tool campaign numbers                                    # the kinds, and where the file uses them (needs no data)
openmoo2-tool campaign numbers race
openmoo2-tool campaign numbers --find laser                       # in every kind
```

`KIND`: `race`, `technology`, `building`, `leader`, `hull`, `weapon`, `special`, `armour`, `shield`, `computer`, `drive`, `star-name` (the names for `{star:12}`; the number of a
star on a map is another one: `campaign stars`). `--data-dir` is the folder of the imported data, else the usual one; `--language` (`en`, `de`, `fr`, `es`, `it`) another language your copy has.
With `--json`: `names`, a list of `kind`, `number`, `name`; without a kind `kinds`, a list of `kind`, `lowest`, `highest`.

## `campaign stars`

A place names its star by a number. This lists the stars of a saved game with number, name and place on the map (#1750), also of a game of a campaign, which `save dump` does not
read. The map needs a number as its `seed`, or the next run has other stars. It reads only.

```
usage: openmoo2-tool [--json] campaign stars SAVE [--find NAME] [--language LANGUAGE]
```

With `--json`: `stars`, a list of `number`, `name`, `x`, `y`. `--language` is that of the game data the save was made with (names with an umlaut or accent); without it what the save says itself (#2149), else English.

## `campaign format`

Writes `campaign.json` and the files of texts tidily. **What they say stays the same:** every value, the order, notes, and parts that this version of the
program does not know.

```
usage: openmoo2-tool [--json] campaign format FILE [--check]
```

```
openmoo2-tool campaign format my-campaign                         # the folder, or its campaign.json
openmoo2-tool campaign format my-campaign --check                 # writes nothing, names the mistakes; ends with 1 when a file is not tidy
openmoo2-tool --json campaign format my-campaign
```

- **The layout:** two spaces, a list or an object in one line when it has at most 120 letters, the outermost one never; UTF-8; the lines end as they did in the file, on Windows or elsewhere. Letters like
  `ä` stand as they are, signs nobody can see (a hard blank, a mark of width zero) as `\u00a0`. A second time changes nothing, so it suits a campaign kept in Git.
- **The files of your campaign are changed in place,** which is the purpose of the command. Each new file is written beside the old one and takes its place in one step, and only when it reads the
  same as before; so a full disk or a power cut costs nothing. No copy is left behind.
- **What the game finds wrong is told** with file, line and station, in the lines of the files as they are afterwards. Mistakes inside a campaign do not keep the command
  from its work, and its exit code is 0 all the same.
- **Not touched** is a folder with a file that is no JSON (the message names the line), one that holds no campaign, a campaign of a newer major format, a file that is a link, and one that
  grows beyond 1 MiB, more than the game reads.

With `--json`, `data` is:

```json
{"campaign": "my-campaign", "files": ["campaign.json", "text/en.json"], "changed": ["campaign.json"],
 "problems": [{"warning": false, "file": "campaign.json", "line": 31, "station": "first",
               "place": "campaign.json: nodes[0].places[0].star", "text": "..."}]}
```

Error codes: `file-not-found`, `bad-campaign`, `not-tidy` (only with `--check`), `io`; of `numbers` also `no-game-data` (exit 3) and `bad-game-data`, of `stars` `bad-save`.
