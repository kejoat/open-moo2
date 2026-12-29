# turncmp: one-turn comparison harness for the original 1.31 (issue #36, milestone M1)

Runs the original game headless from a save, ends **one turn** with a fixed RNG state and saves before and after
states, so two runs (or later the remake's simulation) can be compared field by field. Data-gated: it needs the
owner's own installed game (`original/install/1.31-en`) and saves; it runs on the owner's PC only (ADR 0012), never in CI.
Saves and screenshots stay in git-ignored folders (`local/tmp/turncmp/runs/`, `original/capture/`).

Needs: the headless runner ([`../headless/README.md`](../headless/README.md): WSL Ubuntu, Xvfb, DOSBox Staging
Linux) and Python 3 on Windows. No visible window, no sound. The tool uses the instance ids **3, 4 and 5 only**
(`--id`), so it does not collide with other runner users; it stops its instance when it ends.

```
py -3 -I original/tools/turncmp/turncmp.py run --save SAVE.GAM --seed 0x12345678 --run mytest --id 3 -v
py -3 -I original/tools/turncmp/turncmp.py compare mytest other [--before] [--json] [--ignore 0x43] [--limit 40]
py -3 -I original/tools/turncmp/turncmp.py verify --save SAVE.GAM --seed 0x12345678 [--other-seed 0x9ABCDEF1]
py -3 -I original/tools/turncmp/savecmp.py BEFORE.GAM AFTER.GAM [--json] [--ignore 0x43] [--limit 40]
```

## What `run` does

1. `start --fresh`, copies the save to slot 1 of the instance's overlay drive, boots to the main menu (~25 s).
2. **Load Game** through the load screen with mouse clicks; the load is complete when the RNG state read over the
   REST API equals the seed stored in the save (the game restores it on load, verified).
3. Writes `--seed` (4 bytes, little endian) to the RNG state (`rng_state`, DOSBox linear 0x3CFE34, see
   [`docs/re/rng.md`](../../../docs/re/rng.md)) and reads it back. Without `--seed` the saved state is kept.
4. Saves to slot 4 (the **before** state), checks the RNG state did not move, clicks **TURN**.
5. Waits until the galaxy map shows a changed stardate readout (screenshot comparison, 1.5 s stability check).
6. Saves to slot 5 (the **after** state) and copies `before.GAM`, `after.GAM`, `source.GAM`, `run.json` (parameters,
   hashes, seeds, timings, EXE hash) and `run.log` to `local/tmp/turncmp/runs/<run>/`.

The save must be loadable straight to the galaxy map **and end a turn with the TURN click alone**. A save at the very
start of a game still asks for the home star name, and the first turn asks for a research choice; end such a turn by
hand once and save (the sample used for the first results was taken at stardate 3500.1). If a dialog appears the run
fails with exit code 3 and names the screenshot (`original/capture/headless-N/turncmp-<run>-turn.png`).

## longrun.py and series_cmp.py: whole games (2026-12-23)

`longrun.py` (runs inside WSL, one process per instance) lets the original play for hundreds of turns: it presses TURN,
answers every box by script and keeps one save per turn, about 7 seconds each. The human empire does nothing, so it
lives longest with defences put into the start save. `more` goes on with an instance that stopped at an unknown
screen, `new` records a list of new games.

```
wsl -d Ubuntu --exec python3 -u .../longrun.py game ID local/tmp/x/series/A 200 --load .../START.GAM
wsl -d Ubuntu --exec python3 -u .../longrun.py more ID local/tmp/x/series/A 100
py -3 -I original/tools/turncmp/series_cmp.py openmoo2.exe original/install/1.31-en local/tmp/x/series/A local/tmp/x/out
```

`series_cmp.py` plays every turn once in the remake (Classic, no fixes) and compares all bytes. Turns with an answer of the
script (an officer sent away, a research target, an audience clicked through) differ in just that; the tool's text says what it
takes out and what it lists. Copy the start save to `t000.GAM` when the series began with `--load`.

## human_rec.py and human_cmp.py: games with a human who plays (2026-12-23, #235)

`human_plan.py` chooses a few actions per turn from the save alone (queues, purchases, jobs, transfers, designs, refits, fleets,
settling, leaders, spies, audiences, war, taxes, research, selling and scrapping) and writes them down as clicks. `human_rec.py`
(inside WSL, one process per instance) does them in the original, saves, ends the turn, fights the battles with AUTO, votes and
answers, and saves again: about 40 seconds per turn. `human_cmp.py` plays the same clicks and answers in the remake and
compares all bytes after the orders and after the turn. A start save with money and a few ships gives more to do.

```
wsl -d Ubuntu --exec python3 -u .../human_rec.py ID local/tmp/x/series/A 100 SEED --load .../START.GAM
py -3 -I original/tools/turncmp/human_cmp.py openmoo2.exe original/install/1.31-en local/tmp/x/series/A local/tmp/x/out --rules data/rules
```

In a turn where the galactic council met, `human_cmp.py` puts its own clicks at the place of the recorded council clicks (after the
turn's battles, as in the original) and tries the menu rows until the vote stored in the next save (player +0xE71) comes out.

Thirteen recorded games and three sets of prepared saves are runs of the reference suite (`recorded-game-*`, #1827, #1934, #2102). `--known 6:orders,11:turn` names differences that are explained, only others give exit code 1. `--orders-only`: records without a save after the turn are meant so and counted apart; without it each of them is an error.

What differs without being a wrong rule: a click the original lost, turns ended by a stray click (named as such), and what the running
original keeps from turn to turn and no save holds: the order of the colonies list, the place in the fleets and leaders lists, a war declared for the end of the turn. Now and then a lone ship of a computer empire also leaves a star it blocks, or stays,
unlike ours: an unset byte on the original's stack decides it (`docs/re/original-bugs.md` U13). The save loaded fresh into the original gives our result.

The replay waits as long as the recording did where that is more than three seconds (a bombardment plays on), and presses AUTO once per battle
unless the recording shows that the button had gone out.

A recording that ends at the main menu is no fault of the tool: the human has lost the last colony and the game is over (2026-12-23,
two games; the remake ends in the same turn).

## again.py: is it our fault or the original's memory? (2026-12-28, #1934)

`again.py` lets the running original do one recorded turn once more from the save alone. Of the 24 turns that differed in four games of 55 to 110 turns seven showed faults of ours this way (the
original gave the recording again; four faults in all); for the others the original gave **our** result: the recording hung on something no save holds, or a click had been lost.

```
wsl -d Ubuntu --exec python3 -u .../again.py ID local/tmp/x/series/A local/tmp/x/again 48:orders 60:turn
```

`openmoo2 --log sim=trace` writes the ranges of all random draws of every step; beside a recording of the original's calls they show where two turns part.

## session.py: one-action experiments (issue #40)

`session.py` keeps an instance running between calls (`load`, `click`, `move`, `snap`, `fin`, `exp`, `stop`; see its
docstring), so a change can be made through the game's screens, saved as the "before" state, and one turn ended with a
pinned RNG state. The experiments and the fields they named are in
[`docs/re/formats/save.md`](../../../docs/re/formats/save.md) ("Named 2026-12-13 ..."). Start saves are local only
(`local/tmp/savefields/saves/`).

## window_cmp.py: what the player sees, window by window (2026-12-27)

`human_rec.py ... --pictures` also keeps a picture before every order (`oTTT-N`), before every answer at the end of the turn (`aTTT-N`) and of the
map after it (`mTTT`). `window_cmp.py` does the same clicks in our program (Classic, no fixes) and lists every picture that differs:

```
wsl -d Ubuntu --exec python3 -u .../human_rec.py ID local/tmp/x/series/A 30 SEED --load .../START.GAM --pictures
py -3 -I original/tools/turncmp/window_cmp.py openmoo2.exe original/install/1.31-en local/tmp/x/series/A local/tmp/x/out --rules data/rules
```

`--by-hand` fights the first 36 clicks of every battle by hand (with `--actions 0` and a save right before the battle it is quick). A recording serves every later version of our program. `out/sheets` holds original, ours and the differing pixels side by side, `out/windows.jsonl` all
numbers. Run `human_cmp.py` on the same recording too: where the saves differ, so do the pictures.

**A listed picture is no fault yet.** The original answers a click later than the recorder looks (a page not turned yet, a colonist not picked up yet), its
pointer passes over stars and rows on its way, planets, lights and ambassadors are in another phase, quick clicks on one
button (next fleet) are sometimes lost, and a running game keeps an order of the colonies that no save holds. So load the save fresh into the original, do the clicks with pauses of two seconds and compare again; only what stays is a difference.

## savecmp: what the diff reports

`savecmp.diff_saves(a, b, ignore)` returns (and `--json` prints):

```
{ "size_a", "size_b", "size_equal", "changed_bytes", "ignored_offsets", "identical",
  "regions": [ { "name": "header|colony|planet|star|player|ship|planet_count|star_count|player_count|ship_count|leader|turn_counter|event|msg|invaders|council|galaxy|... (every table of the file map, save.md part 4)",
                 "start", "end", "changed_bytes",
                 "elements": [ { "index", "offset",
                                 "fields":  [ { "field", "offset", "before", "after" } ],     # named fields
                                 "unknown": [ { "offset", "length", "before", "after" } ] } ] } ],   # hex, inside the element
  "raw_ranges": [ { "start", "end", "length", "before", "after", "region": "tail|other" } ] }   # outside all tables
```

Region and field names follow [`docs/re/formats/save.md`](../../../docs/re/formats/save.md); each element lists its
named fields that changed and every other changed byte as an unknown range relative to the element, so nothing is
hidden. The leader table (67 x 59 from 0x19A9B), the player table (0x1AA0E, including the six ship design slots) and the ship table (500 x 0x81 from 0x21F58) are named regions, each with its u16 count region before it; every table after the ship table (0x31B4C .. 0x32898: popup boxes, galaxy scalars, history block, report and message queues, event slots, council and race 13 state, map view) is a named region too, so `raw_ranges` only reports changes in the reserved last 1000 bytes. Field values of kind hex (history arrays, trait bytes) are cut in the text summary; `--json` has them in full.
`--ignore 0x43` (repeatable, `a-b` ranges) removes offsets before comparing: the byte at 0x43 holds the slot of the last
save (settings copy), so a before and an after save always differ there.

## Exit codes

| code | meaning |
|---|---|
| 0 | ok; `compare` / `savecmp`: the saves are identical (after `--ignore`) |
| 1 | the saves differ (`verify`: an unexpected result) |
| 2 | usage or setup error (bad id, save of wrong size, runner missing) |
| 3 | the game did not behave as expected (dialog on screen, RNG not restored); message names the screenshot |
| 4 | timeout or REST / process error |

## Tests

`py -3 -I -m unittest discover original/tools/tests` runs `test_savecmp.py` (synthetic bytes, no game data).
Typical timing: one run about 70 s; `verify` runs three instances in parallel.
