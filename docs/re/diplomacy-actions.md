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
| `Demand{other, kind, target}` | `demand P O K T` | the audience's demand, kinds in the menu's order, see "Demand" |
| `OfferGift{other, kind, amount}` | `gift P O K A` | the audience's gift: 0 tribute 5%, 1 tribute 10%, 2 technology, 3 system, 4 money, see "Gift" |
| `ExchangeTech{other, give, take}` | `exchange P O G T` | declared, refused as `unsupported` (not ported) |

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

## Demand (*verified*, except the system)

The entry is usable while no war runs between the pair. Nine entries (JIMTEXT messages 54..62, heading 53), in the order of the
command's `kind`: **0** the partner declares war on an empire (list: empires that both parties have met and that are not at war
with the partner), **1** makes peace with one (list: at war with the partner), **2** breaks its alliance with one (list: allied
with the partner), **3 / 4** pays a tribute of 5% / 10% (usable only while no tribute runs in either direction), **5** stops spying,
**6** gives a technology (list: what the partner knows and the human may get, valued by the human, best first, the heading
is 53), **7** gives a system (list from the map, *not ported*), **8** removes its fleets from the human's systems (usable while a
ship of the partner is in orbit at a star of the human that the partner does not share). Pickers show eleven items a page,
"previous page" first after the first page and "next page" last, then cancel.

Order of effects: the answer routine (below) with five refusal penalties of the human's view at its start (-50 on every
component), then **one more** refusal penalty by the handler (so -60 even when accepted), then the effect when accepted:

| Kind | Effect |
|---|---|
| 0, 1, 2 | the partner's pending-war byte (+0x897 + the empire) is set to 0, 1 or 2 (what the turn change does with it: [`diplomacy.md`](diplomacy.md)) |
| 3, 4 | `set_tribute(partner, human, 1 or 2)`: the partner pays the human (the human's screen reads "receiving") |
| 5 | none in the handler; the answer itself writes a counter `10 + rnd(50) + rnd(50)` into `+0x806` of the partner, indexed by empire **0** (the handler passes 0, not the asker: kept) |
| 6 | the human gains the technology (`gain_tech`) |
| 8 | the partner's counter for the human (+0x80E + human) = `10 + rnd(50) + rnd(50)` |

**The answer** (`Diplomacy::demand_answer`): `score = rnd(200) + (power_trend + pop_gap + tech_gap) / 3 + worst_relation +
2 x bias` (`bias` = the temper table at the partner's personality, 6 while the partner is personality 4 and the **human** has the
provoked flag +0x727 about it; the draws come in this order: the population gap's draw, then `rnd(200)`). Per kind: 0 minus
(75 when the partner has a pact with the target, 150 for an alliance, else 25) minus half the partner's reputation of the target minus a quarter of
the power trend (partner against target) minus 25 more when the target is no human; 1 minus (the temper table of the target + 80) (0 when the target is human); 2
minus twice the partner's reputation of the target; 3, 5, 8 minus 50; 4 minus 150; 6 minus 100 x the value of the technology for the
human / its best finished field cost; 7 minus the share of the partner's population at the star in 1000ths (at most 300). The
`tech_gap` is the percent by which the other's best finished field (`best_field_cost`, the dearest finished field's cost / 25) is above one's own.
Then the ladder, by the human's treaty with the partner:

| | pact or alliance | other |
|---|---|---|
| score below -100 / -150, or the partner is provoked (temper 6) | declare war on the human (0xA5) | same |
| below -50 / -75 | refusal counters +1 both, pact and trade and research ended (0xA6) | bad mood: counters +1, the human's attitude target -10 (mirrored, floor -100), 0xA7 |
| below -25 / 0 | bad mood (0xA7) | dislike (0xA8) when below 0 |
| below 0 | dislike (0xA8) | (score exactly 0: nothing is written) |
| 0 and above | accepted (0xA9) | accepted (0xA9) when above 0 |

(first number: pact or alliance, second: no pact). 29 live cases (below) match the whole player table. **Verified:** kinds 0..6 (6 with
the recalculation gap below), every reply class, both ladders; **not covered:** 7, 8 (the fleet condition needs a ship in orbit),
the war ladder reached from a demand for a technology.

**Gap (kind 6, technology gifts and exchanges):** the original's `player_gain_tech` recalculates the empire's colonies, sums and
ship design lists at once (the table differs by about 50 bytes: `+0xA6..+0xC0`, the design records from `+0x324`); `gain_tech`
only sets the state, the government byte and the flags (the effects are listed in `ResearchState::effects` for the turn change).
The cases of these routines ignore the offsets that the recalculation changes.

## Gift (*verified*, except the system)

Five entries (JIMTEXT 64..68, heading 63): **0 / 1** a tribute of 5% / 10% (usable while no tribute runs in either direction):
`set_tribute(human, partner, 1 or 2)`; **2** a technology (list: what the human knows and the partner may get, valued by the partner,
best first): the partner gains it; **3** a system (*not ported*); **4** money: the treasury must be above 100 BC and five amounts
are offered, `s = min(treasury, 32000) / 20 x 20`: below 100 the multiples of 20 up to `s`; else `s / 100 x 20`, then `s x 2/5`, `x 3/5`,
`x 4/5` (each cut to a multiple of 20) and `s` itself. The amount moves from the human to the partner. Then the **thanks**
(`gift_thanks`): the pair's grudge counters (+0x817) are divided by the gift's weight, the human's reputation and attitude
target about the partner grow (the weight x (`rnd(4)` + 4), capped 100) and are copied into the partner's record; weight: money
`amount / max(upkeep, 10) / 10` (at most 8), tribute 2, technology `tier x 5 / best own tier` (the tiers of the research fields),
system half the population + 1. The gift memory counter (+0x827, `remember_gift`) rises (for money only when the amount reaches
`(stardate x 10 - 35000) x 5`). A technology gift rebuilds the exchange lists in the original (one `rnd(150)` draw: made).
The reply is 0xA3 (money), 0xA2 (tribute), 0xA1 (technology), 0xA4 (system).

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

- **Exchange technology** (`0x1CB4D`): the entry stays without action. The original builds the two lists (what the human gives,
  what the partner gives for each) with `0x26D19` (starts with one `rnd(150)` draw, uses `0x26BBD`, the research values and a sort);
  after choosing, the partner answers "not interested" when it has nothing for the pick, otherwise the human picks (agree / forget it),
  both gain the technology, the lists are rebuilt, the human's view of the partner gets the refusal penalty and one component -20.
  Not ported, not verified (the audience flag of the menu stays the earlier hypothesis).
- The hand-over of a system (counter-offer kind 2, gift, demand): the star's marks (`0xE4A09` may-hand-over test, `0xE4AB3` writes
  the marks) are not ported; the entries are dim in the remake's menu.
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
without war), war at once, surrender, war at the turn change, ignore. Added 2026-12-17 (issue #190, the second session; 56 more cases, all 0 bytes differ): 29 demands, 5 gifts (both tributes, two money
amounts, a technology), 17 peace proposals (the refusal, an agreed counter-offer for a 10% tribute, counter-offers for a technology
agreed twice, an accepted peace), 2 breaks of a **pact** (one with the AI's reaction going to war: reply 0x99 and the war records), and the
three spy buttons (*verified*: the original writes the mode into `+0xE57 + o` (top two bits) only when the screen is left with RETURN; the
remake writes at once, the table after RETURN is equal). Not covered by a case: a counter-offer for BC (the live search found a tribute and
a technology), a system, the German and other languages' texts. Counter-offer cases that end with the audience leaving
(reply 0x82 afterwards) skip the reply check: the UI decides that from the relations.

The demand and gift cases come from three shaped situations: a tribute and stop-spying run (kinds 3, 4, 5: accepted, bad mood 0xA7, war 0xA5),
a pact with the partner (the ladder's pact column: break 0xA6, dislike 0xA8, bad mood 0xA7, accept 0xA9), and a
state with a third and a fourth empire in contact and at war / allied (kinds 0, 1, 2 with their lists). The pokes into the live game (attitudes, relation components, treasury) only shaped
the situation; the comparison always uses the memory read right before the click.
