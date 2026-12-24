# 0014: Single-player campaigns: data evaluated by the simulation, one shared package format, an editor inside the game

- Date: 2026-12-19
- Status: proposed (issues #287, #288; the story is #289); steps 1, 5 and most of 6 are built (#620, #621, design sections 18, 19);
  the start through the windows of a new game and ways by race (S105, #994), the first campaign with all thirteen peoples at once (Q62) and loading
  from a link with what the system has (Q63) are decided (2026-12-24), not built
- Design: [`../design/campaign.md`](../design/campaign.md), the next steps [`../design/campaign-next.md`](../design/campaign-next.md),
  [`../design/campaign-editor.md`](../design/campaign-editor.md), [format
  files](../design/campaign-format/campaign.schema.json)

## Context

The owner wants a single-player campaign for the Remake (2026-12-19): maps one after another that split and join,
sequences (video or scenes of the game), a briefing box, required and optional goals, defeats, things taken along, a
score card over the whole run; and an easy editor with which every player can build such campaigns. Campaigns come from
strangers, must not contain anything of the original, and the simulation has to stay pure and deterministic (ADR 0005).
When this was written nothing of it existed; the mod layer (ADR 0009, #158) is empty too. ADR 0013 puts a "galaxy / scenario editor" after
1.0, while #287 and #288 carry the milestone 1.0.

## Options considered

- **Where goals and events live:** (a) data evaluated by the simulation at the end of each turn; (b) Lua scripts in
  every campaign; (c) code in the app layer that looks at the game from outside. (b) is the most powerful, but authors
  must program, an editor cannot show a script as sentences, and every campaign needs the sandbox; (c) breaks replays,
  hotseat and network play.
- **How effects change the game:** (a) through the command layer with an issuer *campaign*; (b) direct changes of the
  state. (b) is quicker to write, but goes around validation, journal and replays.
- **File format:** (a) JSON + media in a zip, as ADR 0009 plans for mods; (b) an own text format like the rule tables;
  (c) a binary format. (b) needs an own parser and tools for nested data, (c) cannot be compared or repaired by hand.
- **Map:** (a) generator settings with a seed and changes, (b) a hand-made galaxy as numbers, (c) a saved game inside
  the package. (c) would publish names and texts of the player's copy.
- **Things taken along:** limits (a) at the map that is left, (b) at the map that is entered. With (a) every branch has
  to know all maps behind it.
- **Video:** nothing new (pictures, scenes, Smacker); WebM with AV1 / Opus through dav1d and libopus; MPEG-1 with an own
  decoder; FFmpeg; the system's decoders. Comparison in the design, section 8.
- **Editor:** (a) part of the game, own widgets in the look of the original at window resolution; (b) a separate
  program; (c) ready-made interface library (Dear ImGui); (d) a web page. (b) and (d) cannot show the real previews, (c)
  looks technical.

## Proposed decision

1. A campaign is a directed chart without loops: **map, sequence, choice, ending**, joined by ordered links with
   conditions. Two stations may use the same map, so a story can come back to a place without a loop in the chart. Remake
   only.
2. **Goals, defeats and events are data** with one vocabulary of conditions and one of effects. The simulation evaluates
   them once before the first and once after each turn, in a fixed order, with whole numbers and an own random stream.
   No scripts are needed; a campaign may name script mods it needs.
3. **Effects are commands** with the issuer *campaign*, validated and journaled like all others.
4. **The entered map decides what comes along**, with upper and lower limits; the player may choose among it.
5. **Format:** `campaign.json` (versioned, strict, with a published schema), texts per language, media; packed as
   `.omcampaign`, a zip that follows the package rules of #158. Things of the game are named by number only; saves of
   the game and files of the original are refused (pictures and sounds of the original in campaigns of others: open,
   Q79, see the next steps, section 6.5).
6. **Saves:** the Remake save gets critical sections for the run and the mission and a copy of the campaign's data, so a
   run never breaks when a campaign changes.
7. **Editor inside the game**, simple and extended view of the same data, goals as sentences with fields, checks in
   plain words, undo for everything, play from here.
8. **First step** of the work: two generated maps from start to score card, written by hand as JSON, before any editor
   work.

## Reasons

- Data can be checked, shown as sentences, translated, fuzzed and replayed; scripts can do none of this by themselves.
  The list of conditions grows with what authors ask for.
- The command layer already gives validation, journal and refusals; a campaign then also works in hotseat and over a
  network later.
- One package format for mods and campaigns means one reader, one security review, one folder for the player.
- Playing first and editing later keeps every step playable and lets the first story (#289) test the format before the
  editor fixes it.

## Consequences

- New layers `campaign`, `editor`, `editor_ui`; a strict JSON reader (copy of a4's); three critical save sections (older
  programs refuse such saves, which is right).
- The simulation needs: a mission state, given instead of drawn opponents, gifts and reinforcements as commands,
  counters of battles and losses, marks for ship groups, locks for treaties, forbidden technologies, later a galaxy from
  a file.
- Without a campaign nothing changes: no draw, no byte of a save, no parity test.
- The editor is the first screen at window resolution. It needs an own font and own widgets; this is a first piece of
  "presentation level 4" of ADR 0004, limited to the editor.
- Every condition and effect must have a sentence in each language of the program.

## Open questions for the owner

Answered on 2026-12-23: 2 = yes for the editor, and the player can choose the size of the display, in the game too (S54, #454);
4 = as recommended (S55); 5 = as recommended, and saving works at any time, map and campaign together (S56); 6 = as
recommended (S57); 8 = files are passed on and imported freely, the project's server offers campaigns as well but takes no
uploads (S58), how players find those of others is Q30. The low priority stays.

1. **Look of the editor:** decided by the owner on 2026-12-19. Bridge console (A) everywhere, with the goals at the
   stars from the star chart (B). The helper from the storyboard (C) is kept as a function in the look of A; C's visual
   style is not used.
2. **Window resolution and an own font for the editor**, although the game's other screens stay at 480 rows (ADR 0004,
   D1)? *Recommendation: yes, only for the editor and the campaign's own pictures; the font is a free one (open font
   licence), you approve it by name.*
3. **Video:** decided by the owner on 2026-12-19: own video files are deferred (#290). Sequences use only what the game
   already has: its scenes and clips, played from the player's own data, with the author's texts. No new library.
4. **Scope of 1.0:** everything, or a part? ADR 0013 has the scenario editor after 1.0. *Recommendation: steps 1 to 14
   of the plan in 1.0 (playing, editor on generated galaxies, first campaign); galaxies drawn star by star and own video
   after it.* The first campaign comes with all thirteen peoples at once; 1.0 is in no hurry and has no beta tests (decided 2026-12-24, Q62).
5. **A defeat without a branch:** try again from the start of the map without any cost, shown on the score card?
   *Recommendation: yes; authors can make a defeat part of the story.*
6. **Rule options:** fixed by the author for the whole campaign, the player chooses the difficulty only?
   *Recommendation: yes, the goals are balanced for them.*
7. **Scripts:** campaigns without Lua, scripts only through a named mod? **Decided (S61): Lua is allowed in campaigns too**, as one
   more block, in a sandbox: only functions of the game made for it, no files, network or system, text only (no bytecode),
   limits on time and memory, a question to the player before the first start, an own security check.
8. **Sharing:** **Decided (S63):** official campaigns come from the project; others are passed on by the players: a file copied into the
   campaigns folder, or a link pasted in the game, which loads the file there (#464). No list, no upload server, no checking of others'
   files. The browser shows name, description, version and hash; a network game needs the same file for everybody (#465).
