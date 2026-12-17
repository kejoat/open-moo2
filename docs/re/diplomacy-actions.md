# The player's diplomacy actions (audience proposals and screen buttons)

Status 2026-12-17 (issue #190, milestone M8). What the 1.31 original does when the player proposes, ends or declares
something in the audience scene or presses a button of the diplomacy screen, and how the remake does it as commands.
In own words with own names (`labels.csv`); no game texts: messages are given as numbers (an index into the player's own
diplomacy texts). The scene itself: [`diplomacy-audience.md`](diplomacy-audience.md); the screen:
[`diplomacy-screen.md`](diplomacy-screen.md); the rules the answers use: [`diplomacy.md`](diplomacy.md).

**Marks:** *verified* = the remake's command and the original (headless DOSBox Staging 0.83.1, English 1.31) give the same
player table byte for byte after the action, see "Verification"; *static* = read in the code only; *hypothesis* = a guess.

## Who is who

In every handler the empire that asks is the **human** (`h`), the other one the **AI** (`a`, the audience's partner). The
answer routine gets the AI first and the asker second; the handler's own routines get the human first. A human on the other
side (a network game) takes another path (not modelled: the command is refused as `unsupported`).

## The commands (`sim/commands.hpp`, `sim/src/commands_diplomacy.cpp`)

| Command | Text form | Original |
|---|---|---|
| `ProposeTreaty{other, kind, accept_counter}` | `propose P O K A` | the treaty submenu: trade 7, research 8, peace 3, pact 1, alliance 2 (the menu's order) |
| `BreakTreaty{other, which}` | `break P O W` | the break submenu: trade 7, research 8, tribute 9, pact 1, alliance 2 |
| `DeclareWar{other, at_once}` | `war P O N` | the audience entry (at once, ends the audience) / the screen's DECLARE WAR mode (the war starts at the turn change) |
| `Surrender{other}` | `surrender P O` | the audience entry after its question; ends the audience |
| `ToggleIgnore{other}` | `ignore P O` | the screen's IGNORE mode |
| `SetSpyMode{other, mode}` | `spy-mode P O M` | the three spy buttons of a panel (0 espionage, 1 sabotage, 2 hide) |

Every audience command needs: the empire met (`+0x584`), an AI partner, and a partner that talks (the worst of the four
relation components of the human about it is above -100 and the diplomacy mode is not 2 or 3, *verified*: the audience ends
with the "has to leave" reply as soon as a command brings a component to -100 or below, and then refuses). Refusals leave
the state and the generator unchanged (`no_contact`, `will_not_talk`, `not_possible`, `bad_proposal`, `unsupported`).
The commands draw from the game's generator (the answers do); the result is a function of state and generator, so the UI
previews on a copy and sends the same command afterwards.

## Treaty proposals (*verified*)

Usable only when `diplomacy_can_change` (kind) allows it (the submenu shows the other entries dim). Order in the handler:

1. The AI's answer (`Diplomacy::audience_answer`, [`diplomacy.md`](diplomacy.md) 6.9) gives a class 0 refuse, 3 accept, or 1 / 2
   with a **counter-offer**. A counter-offer is a question (agree / forget it); on agree the human pays the offer *before*
   anything else: BC (the treasury moves to the AI), a tribute (the human's word `+0x63F` about the AI is set to the offered
   value, without bonds), a technology (the AI gains it); a system (*static*: the star's hand-over marks) is not modelled
   and the command is refused with `unsupported` (nothing changes). The AI's offer is also written into both records
   (`+0x75F` treaty, `+0x767` technology, `+0x777` BC, `+0x7B7` system, each indexed by the other empire) whether or not
   the human agrees (*verified*, kind 1 BC).
2. The human's view of the AI loses 10 on all four relation components, and 20 more on one component by the kind: trade and
   research the second, peace the fourth, pact and alliance the first. (The AI's own view lost its share inside the answer.)
3. When the proposal was accepted (class 3, or a counter-offer the human agreed to): trade and research **sign a treaty**
   (below), peace calls the ported make-peace, pact and alliance the ported set-treaty.

The reply message: class 0 or 3 keep the answer's message; after a counter-offer 0xAA is shown with the question, then the
treaty's message when the human agreed (0x83 pact, 0x84 alliance, 0x87 peace, 0x85 trade, 0x86 research) and the plain refusal
0x8A when not. A reply equal to the message already on screen becomes 0x8A (the original compares with the last message:
the UI does it, `CommandResult::reply` 0 means "no new message").

**Signing a trade or research treaty** (*verified*, the whole player table equal): both empires' `bond` (+0x72F) grows by the
personality's unit, the flag (+0x62F trade, +0x637 research) is set on both sides, and the value words are written for
both: trade `+0x5A4[o]` = -(half the smaller colony counter `+0x5A2`), `+0x5B4[o]` = that half times (the government's factor
100 / 150 / 175 by government 0..3 / 4 / 5, +50 with the trade pick `+0x8B7`, + the best officer bonus of skills 50 / 51
(10 or 15 times level + 1)) / 100; research `+0x5C6[o]` = -(half the smaller research counter `+0x5C4`), `+0x5D6[o]` = that half
scaled by the government (0 half, 1 three quarters, 4 one and a half, 5 one and three quarters, else unchanged). Then both
empires' sums are recalculated (the economy port's player stats). The flux event halves the trade base once more
(*static*, not modelled: it needs the event's star).

## Ending a treaty (*verified* for trade, research, tribute, pact and alliance)

The ended treaty's routine runs first (`break_treaty` for pact and alliance, `end_trade`, `end_research`, `end_tribute`; all
ported and oracle-checked); the sums are **not** recalculated (the economy pass does it next turn). Then the AI reacts,
with two draws made before anything is tested (a value `rnd(200) - power_trend(a, h) - 50 x war_partners(a, h)` and a roll
`rnd(100)`, `rnd(150)` for the tribute) against the personality's break percent (`diplomacy.personality` column 5: 7 10 1 1
0 0 5 for the values 0..6; the roll is 1..100, so personalities with 0 still react in 1 case of 100):

| Ended | The AI, when roll <= percent and value above | Reply |
|---|---|---|
| pact, alliance | declares war on the human (value > 100); both empires get `+0x727` set about each other | 0x99 (+1 for personality 4) |
| trade, research | ends the pact it has with the human (value > 100, treaty 1 or 2), no war | 0x9C / 0x9E |
| tribute | declares war on the human (value > 75; roll `rnd(150)`) | 0xAB (+1 for personality 4) |

The original builds a "retaliation" message first and then always overwrites it with the plain one, so the reply never
tells (a bug kept, Classic "None"); the effects happen.

## Declare war and surrender

- **At once** (audience): only while the treaty byte is below 4; the reply message is chosen first (0x42 when the AI has
  personality 4, the human has not broken an agreement with it and it has a pact or alliance with the human, else 0xA0); then
  the ported declare-war and the same refusal penalty as a proposal (all four components of the human's view -10, so war
  (-200) ends at -210). The audience ends. *Verified*.
- **At the turn change** (screen): after the question (BILLTEX2 message 0x1A with the leader's name), only while the treaty
  byte is below 4, `war_pending` (+0x897 + o) is set to 0 (*verified*); `Diplomacy::pending_actions` declares the war then.
- **Surrender**: after its question, when the council-free test passes (the human votes for nobody, the AI does not vote
  for the human) the human's master byte (+0xE72) becomes the AI (the council port's surrender: everybody who served the
  human follows). The audience ends. *Verified*.

## Screen buttons

IGNORE flips bit `o` of the ignore mask (+0xE60; *verified*). The spy mode buttons set the top two bits of the spy byte
(+0xE57 + o; the original writes them back when the screen is left, *hypothesis*: the remake writes at once). DECLARE WAR
and IGNORE need the AUDIENCE-like mode and a click on the portrait; the spy buttons are the strip's pictures.

## UI (`ui/audience_screen`, `ui/races_screen`)

The audience menu sends commands through `AudienceHandlers` (the app: `issue_command`; a proposal first asks
`save::preview_command` on a copy). Levels: main, treaty submenu (JIMTEXT messages 40 heading, 41..45 entries, 46 cancel),
break submenu (47, 48..52, 46), the confirmations (JIMTEXT2 60 / 59 for war, 7 / 6 for surrender, then cancel), the counter-offer
question (74, 69 agree, 70 forget it). The treaty submenu looks like the original's capture (same positions, dim
entries); the submenus and dialogs were compared by eye only, not pixel for pixel. The restricted menu's peace entry (message 43) sends a
peace proposal directly (*hypothesis*).

## Not done

- **Demand** (11 entries: join a war, stop a treaty, tribute, a technology, a system ... , `0x18B79`), **offer gift** (5% / 10%
  tribute, technology, system, money, `0x194C5`; the AI's thanks `0x53723` is read: attitude and a value grow) and **exchange
  technology** (`0x1CB4D`): the entries stay without action. The answer routine of the demand (`0x539D9`) is not read yet.
- The hand-over of a system (counter-offer kind 2, gift, demand): the star's marks (`0xE4A09`, `0xE4AB3`) are not ported.
- The counter-offer question's heading draws one more number from the generator in the original (a coin for the wording):
  not drawn, so the generator state after a counter-offer differs by one step from the original's (and by the reply text's
  two draws after every answer, as in #110).
- The network audience (a human on the other side).

## Verification

`tests/sim/commands_diplomacy_test.cpp` (hand-made state: answers, penalties, values, refusals, determinism, text form) and
the data-gated `tests/sim/commands_diplomacy_parity_test.cpp` (`OPENMOO2_DIPLOMACY_ORDER_CASES`): per case the original's
player table is read over the REST API right before and right after the click on the entry, with the generator pinned
(`0x3CFE34`) and the reply message word (`0x3B0A40`); the remake starts from the saved game, the player table replaced by
the "before" bytes, applies the command and compares the whole table with the "after" bytes and the reply by the original's
rule. 2026-12-17, 18 cases of one edited start save (7 empires, the human, four AIs met), all **0 bytes differ** and the
same reply: pact refused / accepted, trade refused / accepted, research accepted, alliance accepted, counter-offer for a
pact (400 BC) agreed, counter-offer for an alliance forgotten, trade, research, alliance and tribute ended (reactions
without war), war at once, surrender, war at the turn change, ignore. Not covered by a case: the reaction with war, peace
proposals, the break of a pact (only the alliance), a counter-offer for a technology or tribute, the spy mode buttons,
the German and other languages' texts. The pokes into the live game (attitudes, relation components, treasury) only shaped
the situation; the comparison always uses the memory read right before the click.
