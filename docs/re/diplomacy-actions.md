# The player's diplomacy actions (audience proposals and screen buttons)

Status 2026-12-17 (issue #190, milestone M8; part 4 added the technology exchange, the hand-over of a system and the recalculation after a gained technology). What the 1.31 original does when the player proposes, ends or declares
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
| `SendSpies{from, to, count}` | `spies P FROM TO N` | spies carried from one row of icons to another; the player's own number means at home. Refused as `bad_spies`: none, more than there are, more than fit (63 at one place), or to where they are; `no_contact` and `unknown_player` as for the others |
| `Demand{other, kind, target}` | `demand P O K T` | the audience's demand, kinds in the menu's order, see "Demand" |
| `OfferGift{other, kind, amount}` | `gift P O K A` | the audience's gift: 0 tribute 5%, 1 tribute 10%, 2 technology, 3 system, 4 money, see "Gift" |
| `ExchangeTech{other, give, take}` | `exchange P O G T` | the audience's exchange of technology after the player agreed: `take` is the empire's technology the player gets, `give` the one the empire wants for it (0: it is not interested), see "Exchange technology" |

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
   value, without bonds), a technology (the AI gains it); a system (the star's hand-over marks, see "Hand-over of a system") is marked for the turn change. The AI's offer is also written into both records
   (`+0x75F` treaty, `+0x767` technology, `+0x777` BC, `+0x7B7` system, each indexed by the other empire) whether or not
   the human agrees (*verified*, kind 1 BC).
2. The human's view of the AI loses 10 on all four relation components, and 20 more on one component by the kind: trade and
   research the second, peace the fourth, pact and alliance the first. The peace treaty of the restricted menu (race pick +0x8B2 at either empire, 0x17485) costs only the
   10 on all four (*verified* 2026-12-28, a recorded game, #1973). (The AI's own view lost its share inside the answer.)
3. When the proposal was accepted (class 3, or a counter-offer the human agreed to): trade and research **sign a treaty**
   (below), peace calls the ported make-peace, pact and alliance the ported set-treaty.

The reply message: class 0 or 3 keep the answer's message; after a counter-offer 0xAA is shown with the question, then the
treaty's message when the human agreed (0x83 pact, 0x84 alliance, 0x87 peace, 0x85 trade, 0x86 research) and the plain refusal
0x8A when not. A reply equal to the message already on screen becomes 0x8A (the original compares with the last message:
the UI does it, `CommandResult::reply` 0 means "no new message"). Classic keeps this comparison. The Remake shows
the acceptance again when the second treaty was signed too, for example when an ally answers both trade and research with 0x88 (#2660).

**Signing a trade or research treaty** (*verified*, the whole player table equal): both empires' `bond` (+0x72F) grows by the
personality's unit, the flag (+0x62F trade, +0x637 research) is set on both sides, and the value words are written for
both: trade `+0x5A4[o]` = -(half the smaller colony counter `+0x5A2`), `+0x5B4[o]` = that half times (the government's factor
100 / 150 / 175 by government 0..3 / 4 / 5, +50 with the trade pick `+0x8B7`, + the best officer bonus of skills 50 / 51
(10 or 15 times level + 1)) / 100; research `+0x5C6[o]` = -(half the smaller research counter `+0x5C4`), `+0x5D6[o]` = that half
scaled by the government (0 half, 1 three quarters, 4 one and a half, 5 one and three quarters, else unchanged). Then both
empires' sums are recalculated (the economy port's player stats).

**Pirates halve the trade** (*verified* oracle 2026-12-24, 0x101B3C with 0x2346E): while the pirates' event (slot 14, [`events.md`](events.md)) is in state 2, 4 or 6 and one of the two
empires has a colony at its star (star +0x38), the base of a **trade** treaty is halved once more, at the signing and in every turn (step 19): 20 becomes 10 for both
partners, all trade treaties of the empire at that star are hit, a treaty between two others is not, and no other event slot does it. Research treaties are not touched. The amount drops at
once and grows back by a fifth a turn when the pirates are gone. (Until 2026-12-24 this line said the flux event. Our program does not do it: #921, faults.)

## Ending a treaty (*verified* for trade, research, tribute, pact and alliance)

The ended treaty's routine runs first (`break_treaty` for pact and alliance, `end_trade`, `end_research`, `end_tribute`; all
ported and oracle-checked); the sums are **not** recalculated (the economy pass does it next turn). Then the AI reacts,
with two draws made before anything is tested (a value `rnd(200) - power_trend(a, h) - 50 x war_partners(a, h)` and a roll
`rnd(100)`, `rnd(150)` for the tribute) against the percent of its personality byte +0x27 for this (`diplomacy.personality`, last column; table 0x178DB8): **100, 50, 50, 100, 50, 20** for the values 0..5
(*verified (oracle)* 2026-12-25; until then this line, and our program, had the table 0x179070, 7 10 1 1 0 0 5, which only the request of a computer empire to a person reads: #1067):

| Ended | The AI, when roll <= percent and value above | Reply |
|---|---|---|
| pact, alliance | declares war on the human (value > 100); both empires get `+0x727` set about each other | 0x99 (+1 for personality 4) |
| trade, research | ends the pact it has with the human (value > 100, treaty 1 or 2), no war | 0x9C / 0x9E |
| tribute | declares war on the human (value > 75; roll `rnd(150)`) | 0xAB (+1 for personality 4) |

`power_trend(a, h)` is 100 or more as soon as the fleet of the empire is at least as strong as the human's, -1 when it has between half and all of it, -9 at a tenth and -100 with nothing. So only a **weaker** empire reacts, about half as often as
the table says, and nearly as often as the table says when it has next to no fleet; for a tribute a third less. Counted (*verified (oracle)* 2026-12-25, 57 states of recorded games with all wars taken out, 27,360 draws), by the personality values 0..5, fleet weaker:
pact or alliance, war in 57 25 27 55 26 10 of 100; trade or research, the pact ends in 54 27 29 54 25 11; tribute, war in 41 22 24 44 24 11. Fleet as strong or stronger: never (tribute: 1 of 100).

Every other empire it fights lowers the value by 50 (a human by 100): one war halves the chance, with two only an empire with next to no fleet reacts at all.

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
is 53), **7** gives a system (the stars the empire may hand over, picked on the map), **8** removes its fleets from the human's systems (usable while a
ship of the partner is in orbit at a star of the human that the partner does not share). Pickers show eleven items a page,
"previous page" first after the first page and "next page" last, then cancel. Only the list of an empire that offers an exchange (message 0x65)
shows eight a page (0x19F26, the last word on the stack; *verified* 2026-12-28 with ten technologies, #2041).

Order of effects: the answer routine (below) with five refusal penalties of the human's view at its start (-50 on every
component), then **one more** refusal penalty by the handler (so -60 even when accepted), then the effect when accepted:

| Kind | Effect |
|---|---|
| 0, 1, 2 | the partner's pending-war byte (+0x897 + the empire) is set to 0, 1 or 2 (what the turn change does with it: [`diplomacy.md`](diplomacy.md)) |
| 3, 4 | `set_tribute(partner, human, 1 or 2)`: the partner pays the human (the human's screen reads "receiving") |
| 5 | none in the handler; the answer itself writes a counter `10 + rnd(50) + rnd(50)` into `+0x806` of the partner, indexed by empire **0** (the handler passes 0, not the asker: kept) |
| 6 | the human gains the technology (`gain_tech`) |
| 8 | the partner's counter for the human (+0x80E + human) = `10 + rnd(50) + rnd(50)` |

The original keeps only the last promise for each pair. With `fix.diplomacy.promised_war` (#2663, on in new Remake games)
an accepted demand of kind 2 leaves a pending 0 in place. Declaring war also ends the alliance. The lists only show
current treaties, so nobody learns what another player has already asked for.

**The answer** (`Diplomacy::demand_answer`): `score = rnd(200) + (power_trend + pop_gap + tech_gap) / 3 + worst_relation +
2 x bias` (`bias` = the temper table at the partner's personality, 6 while the partner is personality 4 and the **human** has the
provoked flag +0x727 about it; the draws come in this order: the population gap's draw, then `rnd(200)`). Per kind: 0 minus
(75 when the partner has a pact with the target, 150 for an alliance, else 25) minus half the partner's **attitude** (+0x617) about the target minus a quarter of
the power trend (partner against target) minus 25 more when the target is no human; 1 minus (the temper table of the target + 80) (the whole sum becomes 0 when the target is human); 2
minus twice the partner's **attitude** (+0x617) about the target; 3, 5, 8 minus 50; 4 minus 150; 6 minus 100 x the value of the technology for the
human / its best finished field cost; 7 minus the share of the partner's population at the star in 1000ths (at most 300). The
`tech_gap` is the percent by which the other's best finished field (`best_field_cost`, the dearest finished field's cost / 25) is above one's own.
**The score is cut to 16 bits before the ladder** (*verified*, oracle 2026-12-26, #1226): a technology price above 32768 turns it
round, so a demand for a very valuable technology can be accepted by an empire that answers a cheaper one with war
(original-bugs Q24, `fix.diplomacy.demand_dear_tech`).
(Until 2026-12-27 kinds 0 and 2 said "reputation" here, #1558. The answer never reads the reputation +0x6D7: read in 0x539D9; a demand of kind 2 recorded in the running
original with attitude 24 and reputation 0 was disliked, sum -33; with the reputation it would be 15 and accepted.)
Then the ladder, by the human's treaty with the partner:

| | pact or alliance | other |
|---|---|---|
| score below -100 / -150, or the partner is provoked (temper 6) | declare war on the human (0xA5) | same |
| below -50 / -75 | refusal counters +1 both, pact and trade and research ended (0xA6) | bad mood: counters +1, the human's attitude target -10 (mirrored, floor -100), 0xA7 |
| below -25 / 0 | bad mood (0xA7) | dislike (0xA8) when below 0 |
| below 0 | dislike (0xA8) | (score exactly 0: nothing is written) |
| 0 and above | accepted (0xA9) | accepted (0xA9) when above 0 |

(first number: pact or alliance, second: no pact). 29 live cases (below) match the whole player table. **Verified:** kinds 0..6, every reply class, both ladders, and kind 8
refused twice (an AI ship put in orbit at a star of the human), the war ladder reached from a demand for a technology (oracle,
2026-12-26); **not covered:** 7 live (see "Hand-over of a system"), 8 accepted.

**Technology gain (kinds 6 of the demand, the gift, the exchange and the counter-offer for a technology, *verified*):** the original's
`player_gain_tech` (0xE4204) recalculates at once what a new technology changes: the empire's ship design lists and the empires' drive and
range bytes (0x57112, 0x10038C), the star marks of an empire that gained a technology that shows on every system (0xE5296 per star) and
all colonies and the sums of the empire (0xE2D72: the colony step of each colony, food shipping, growth and specialty, the empire sums).
`Research::gain_app` lists these as effects in the order the original runs them; the diplomacy commands apply them with
`apply_tech_gain_effects` right after the gain (`DiplomacyLoan::gained`), so the AI empire that gains a technology designs its ships
(draws) before the next step of the command. The five technology cases that earlier ignored 50 offsets now match byte for byte
without an ignore list (the design names come from the player's own data: the sixth hull class name is the one of slot 5).

## Gift (*verified*, except the system)

Five entries (JIMTEXT 64..68, heading 63): **0 / 1** a tribute of 5% / 10% (usable while no tribute runs in either direction):
`set_tribute(human, partner, 1 or 2)`; **2** a technology (list: what the human knows and the partner may get, valued by the partner,
best first): the partner gains it; **3** a system (marked for the hand-over, *verified* in part 7); **4** money: the treasury must be above 100 BC and five amounts
are offered, `s = min(treasury, 32000) / 20 x 20`: below 100 the multiples of 20 up to `s`; else `s / 100 x 20`, then `s x 2/5`, `x 3/5`,
`x 4/5` (each cut to a multiple of 20) and `s` itself. The amount moves from the human to the partner. Then the **thanks**
(`gift_thanks`): the pair's counters +0x817 (turns in contact, the pressure of the partner's wishes) are divided by the gift's weight; the human's
**attitude** (+0x617) about the partner grows by the weight x (`rnd(4)` + 4) and the value it drifts to (+0x61F) by the weight alone, each at most 100, and both
are copied into the partner's record. The reputation (+0x6D7) does not change (corrected 2026-12-27, #1558: read in 0x53723, and nine recorded gifts, seven of them of the running original). Weight: money
`amount / max(upkeep, 10) / 10` (at most 8), tribute 2, technology `tier x 5 / best own tier` (the tiers of the research fields),
system half the population + 1. The gift memory counter (+0x827, `remember_gift`) rises (for money only when the amount reaches
`(stardate x 10 - 35000) x 5`). A technology gift rebuilds the exchange lists in the original (one `rnd(150)` draw: made).
The reply is 0xA3 (money), 0xA2 (tribute), 0xA1 (technology), 0xA4 (system).

## Screen buttons

IGNORE flips bit `o` of the ignore mask (+0xE60; *verified*). The spy mode buttons set the top two bits of the spy byte
(+0xE57 + o; the original writes them back when the screen is left, *verified* 2026-12-17, "Verification"; the remake writes at once). DECLARE WAR
and IGNORE need the AUDIENCE-like mode and a click on the portrait; the spy buttons are the strip's pictures.

## UI (`ui/audience_screen`, `ui/races_screen`)

The audience menu sends commands through `AudienceHandlers` (the app: `issue_command`; a proposal first asks
`save::preview_command` on a copy). Levels: main, treaty submenu (JIMTEXT messages 40 heading, 41..45 entries, 46 cancel),
break submenu (47, 48..52, 46), the confirmations (JIMTEXT2 60 / 59 for war, 7 / 6 for surrender, then cancel), the counter-offer
question (74, 69 agree, 70 forget it). The treaty submenu looks like the original's capture (same positions, dim
entries); the submenus and dialogs were compared by eye only, not pixel for pixel. The restricted menu's peace entry (message 43) sends a
peace proposal directly, without the page of treaties (*verified* DOSBox 2026-12-24: one click, message 0x8A).

## Exchange technology (*verified*, part 4)

The menu entry is usable while the exchange lists are not empty (0x17847). The lists (`Diplomacy::swap_lists`, 0x26D19, labels
`diplomacy_swap_list_build`, `diplomacy_swap_ratio`) are built when the audience opens (with one `rnd(150)` draw between the two of the
greeting, [`diplomacy-audience.md`](diplomacy-audience.md) "Draws of an audience"), and again after every accepted exchange or technology gift, which is the single
`rnd(150)` draw the earlier commands already made. One line = a technology of the empire the player gets (`take`) and the technology the
empire gets for it (`give`):

1. the ratio `w` (percent): `20 x gift memory + attitude + reputation + best officer bonus - 50 x difficulty + 150 (+ 50 race pick, + 50
   when the human knows technology #200) + the personality bias + relation component 2 + draw - 1`; this sum + 100 when it is not negative,
   else `10000 / (100 - sum)`;
   the lists stay empty when `w <= 0`;
2. list A: the techs the player knows that the empire may get, valued by the empire (the research value routine), times `w` / 100, sorted
   ascending (the C library sort); `top` = the largest;
3. list B: the techs the empire knows that the player may get, valued by the player, kept while the value is at most `top`, sorted descending;
4. each B line gets the first A line whose value is not below its own (search from the middle of A when its value is at least the middle's);
   `give` = that line's technology, 1 when none, 0 when the B value is above `top` (cannot happen by construction).

The command `ExchangeTech{other, take, give}` checks that `take` is on the empire's list and `give` one of the player's (it cannot
recompute the lists: they hang on a draw of the audience's opening); the lines the menu offers come from
`audience_offers(...).exchange` (it takes the draw from a copy of the generator, after two skipped draws). `give = 0` answers "not
interested": reply 0xAE, or 0xAF when the empire's gift memory about the player is below -3 (0x2755F, the memory is redrawn by personality;
`diplomacy_grumpy_reply`), nothing else changes. Agreed: `relation_event(12, player, empire)` first (the empire's view of the player
improves), the player gains `take`, the empire gains `give` (each with its recalculation, see above), the rebuild draw, the refusal penalty
of the player's view of the empire and `-20` on its component 2. Four live cases of one edited start save (the empire knows 184 techs, the player 19;
lists of 2, 5, 6 and 8 lines) match the whole player table byte for byte including the design lists of the empire that gained a technology and the sums,
and the lists equal the original's memory (`0x1922DC`, `0x1923B0`) for the same generator seed. Not seen live: a line with `give` 0 (by the rule of list B it
cannot occur), a second exchange in the same audience.

**After an accepted demand for a technology the lists stay as they are** (*verified*, oracle 2026-12-26, #1227): a line whose
technology the player got that way can still be agreed to, the empire gains the other one and the player nothing.
A line that is worth nothing to him by now (he has a better technology of its kind) is carried out like any other: both gain.
`ExchangeTech` does the same without `fix.diplomacy.exchange_demanded_tech`.

## Hand-over of a system (*verified* in part 6 and 7: demand 7, gift 3, counter-offer)

`0xE4A09` (`diplomacy_system_offer_ok`) and `0xE4AB3` (`ai_hand_over_star`, also used by the AI's surrender) are ported for the player's
commands: the giver may hand a star over when it is not its home system, the star's mark `+0x67 + taker` does not name the giver, its own mark
`+0x67 + giver` is empty, the star is in the taker's supply range (the ship range `+0x324`) and the giver has a colony at another star;
`hand_over` then writes the marks (the turn change moves the colonies). `Demand` kind 7 (the empire gives the player a star, the answer's share is the
empire's population at the star in thousandths of its total, at most 300), `OfferGift` kind 3 (thanks weight = half the player's population at
the star + 1) and an agreed counter-offer for a system (kind 2, the player gives the star) use it; `systems_to_hand_over` lists the candidates. **Verified live in part 6** (demand 7: see "The map picker"); the case
files have the lines `setstar`, `setcolony`, `setship`, `expectstar` for such cases. The AI's own choice of a system for a counter-offer (two lookups in the
offer assembly, `star_offer` hooks) is still not ported: an AI never asks for a system in the remake.

## Menus of the exchange and the system pickers (part 5, 2026-12-17)

- **Exchange technology** (*verified* by captures of the picker, the question and the answer, three cases pixel-equal in the menu and message areas): the main
  menu's entry (message 35) opens a picker "what tech interests you?" (JIMTEXT2 message 3) that lists the technologies the empire gives (`take` of every line,
  the lists above) with "cancel"; picking a line the empire wants something for asks "is it a trade?" (JIMTEXT2 5, entries Agree / Forget It as the counter-offer's) and
  shows at the bottom the offer (JIMTEXT2 47: leader of the empire, the technology it gives, the one it gets; codes 0x80, 0x85, 0x83 as in this message);
  Agree sends `ExchangeTech` and shows "the exchange is agreed upon" (JIMTEXT2 49); Forget It sends nothing (*verified*: the player table is unchanged) and returns to
  the main menu with an empty message line; a line with `give` 0 sends the command at once (the reply 0xAE / 0xAF). Every submenu click clears the greeting
  at the bottom (captures of the demand menu and the pickers show none); picker items start with two blanks like the menu texts.
- **System pickers:** see "The map picker" below (part 6); the part 5 star list is only the fallback when the view has no star positions.

## The map picker (part 6, 2026-12-17, *verified live* except where marked)

The earlier "dim entry / clicks do nothing" findings were wrong on two counts: the entry shows in the menu's enabled colour (the dim colour is the darker green; compare pixel
values, not looks), and a headless click on the map needs `mouse X Y left --exact` after a pointer move. Shaped state (live pokes, d1 save): every empire's supply range word
(+0x324) set to 255, and a second colony bit (star byte +0x38) for the partner at three more stars; the original's menu then enables the entry (`diplomacy_system_offer_ok`
and the caller read the star bytes only, no colony records).
- **Look:** the menu area shows the heading (JIMTEXT2 message 2) and the entry "cancel" (one entry, first line); the bottom message is the prompt (JIMTEXT2 63 for the demand, 55 for
  the gift; codes 0x84 / 0x80 name the empire's leader); a box with a one pixel outline (screen colour with the 6-bit value 0 / 27 / 0) at x 9..190, y 170..281 whose inside (x 10..189,
  y 171..280) is the scene dimmed to half (blend class 0: every captured pixel is about half its value without the box); the stars as crosses (centre pixel and four neighbours, the
  neighbours darker) at `x = 9 + star x * 180 / galaxy width`, `y = 170 + star y * 110 / galaxy height` (integer division; all 36 stars of a 759 x 600 galaxy equal within the pixel). Every star
  is drawn, not only the candidates: white (6-bit 41 41 43) when no empire holds it, else in the empire's colour (colour numbers 0 red, 1 yellow, 2 green, 5 tan, 7 orange seen at
  stars the empires hold; the readings of numbers 3, 4 and 6 are single and uncertain; the arms' exact colours are not matched, *not pixel-compared*).
- **Click:** a click within 3 pixels (the remake takes 4) of a candidate star's dot picks it; a click on a star that is no candidate does nothing and the picker stays; the
  outcome is the demand's answer. **Verified live:** demand 7 accepted (reply "suggestion acceptable", the partner's claim byte at the star (+0x67 + the partner) became the human's number, the other
  claim bytes unchanged: equal to `hand_over`), and a second demand (refused with the harsh ladder step) from a star 3 pixels off the dot.
- The remake: `AudienceView::star_dots` (the save layer's `add_system_offers`), `AudienceState::map_pick`, the box is drawn by `draw_audience`; hover has no effect (the original shows none).

## What an audience draws and forgets (#249, 2026-12-19, *verified* by replayed audiences)

`tests/app/audience_play_data_test.cpp` makes the original's clicks on the original's save and compares the pictures, the generator's
steps, the saved game right after the audience and the saved game after the next turn. Rules found that way:

- **Every message draws one number** for its wording (the counter-offer's question heading too). The remake hands the state in front of
  each draw to the scene: `CommandResult::reply_wording`, `offer_wording`, `farewell_wording`.
- **A refused proposal can become the grumpy answer:** the proposal handler (0x19997) sends every reply through
  `diplomacy_grumpy_reply` (0x2755F), as the exchange does: a refusal (0x8A..0x98) of an empire whose gift memory about the player is below
  -3 becomes 0xAF and the memory is drawn anew.
- **A demand can stay without an answer.** Without a pact or alliance a score of exactly 0 can leave the message word
  unchanged. This happens for a demand to make peace with a human unless the empire reacts with war. Classic repeats
  the last message in a newly drawn wording, even a previous acceptance. The Remake uses the same draw for the refusal
  0xA8 (#2659). Both keep the demand on the list and apply all six penalties.
- **Last words:** when a proposal, a break, a demand, a gift or an exchange leaves the pair with a relation component below -99, the
  empire ends the audience with message 0x82 (one more draw).
- **Wars and peaces agreed for the next turn** (+0x897) stay in memory until that turn, but a *load* clears them: save, load and TURN gives no
  war, TURN without a load does. The remake does the same for original saves (`save::apply_load_fixups`, called when a save is opened);
  its own save format keeps them.
- **Surrender:** no message; the galaxy map presses TURN by itself and the turn ends the game with the losing film
  ([`diplomacy-audience.md`](diplomacy-audience.md)).

| Path | Replayed |
|---|---|
| propose pact, trade | refused (0x8A), grumpy refusal (0xAF), not chosen (message 0); counter-offer for a technology agreed and forgotten, for BC agreed |
| propose alliance, trade, research | accepted |
| propose peace | refused; an accepted one only as a record case (below) |
| break trade, research, tribute, pact, alliance | all five; the pact's and the alliance's end close the audience |
| demand | a technology, a system, tribute, stop spying, war and peace with a third empire; the answers accepted (0xA9), dislike (0xA8), bad mood (0xA7), break (0xA6), war with last words, none (score 0) |
| gift | a technology, a system, BC, tribute |
| exchange of technology | two exchanges in different saves, Forget It |
| declare war, surrender | yes |
| not replayed | counter-offers for a system and for a tribute, demand 8 (all three in the routine cases below), the network audience |

## Requests of other empires (#270, 2026-12-19, *verified* unless marked)

The scene is described in [`diplomacy-audience.md`](diplomacy-audience.md) "An empire asks"; the end of 0x1A5A0 holds the effects. Command:
`AnswerEmpire{empire, accept, take}`. "Goods" = what the pair's records have queued (tribute +0x75F, else technology +0x767, else money +0x777,
else a system +0x7B7; handed over by 0x1AEB5), "third" = the empire in +0x787.

| Message | Asks for | Yes | No | Reply yes / no |
|---|---|---|---|---|
| 0x1C..0x24 | goods, or the treaties end | pays, "pleased" | trade, research, tribute and the treaty end | 0x26 / 0x25 |
| 0x53 | peace | peace | - | - |
| 0x54 | peace for the player's goods | pays, peace, "pleased" | - | - |
| 0x55 | peace, the empire gives goods | gets them, peace | - | - |
| 0x56 | an ally's war against the third | the player declares war on the third | the alliance ends (the original names the player as the one who ends it) | 0x58 / 0x57 |
| 0x61, 0x62 | pact, alliance | signed | - | - |
| 0x63, 0x64 | trade, research treaty | signed as by the player's own proposal | - | - |
| 0x65 | an exchange: it wants technology +0x7AF | the player gains the chosen one, then the empire its own | - | - |
| 0x66, 0x67 | war against the third; 0x67 pays for it | (goods,) war | - | - |
| 0x68 | an end of the treaty with the third | it ends | the treaty with the asking empire ends | - |
| 0x69 | goods | pays, "pleased" | nothing (a relation event the original sends to the human changes nothing) | 0x26 / 0x25 |
| 0x6A | goods, or war | pays, "pleased" | **the empire declares war at once**; when it had picked a planet (+0x837), that becomes the goal of its next war (+0x7C7, reason +0x7C9), there is no war yet and no reply comes (*verified* with the recorded game of 2026-12-19 in which two empires demand and are refused, one without and one with a pick: war and reply 0xB3 for the first, the plan and silence for the second; the remake's save is equal byte for byte. Played games get there: the asking routine 0x53EDB on recorded games as they are gave 7 such demands with a pick in 1,362 calls, oracle 2026-12-25) | 0x26 / 0xB3 |
| 0x7D | nothing | - | - | - |

- Every answer first moves the gift memory (+0x827, `remember_gift`): yes +1, no -1 (0x276E6). **Quirk of the exchange:** the routine looks at the
  number of the chosen line, so only the first technology of the list counts as a yes; every other line exchanges and is remembered as a no.
  Repair in the Remake: `fix.diplomacy.exchange_is_yes` (#2278).
- "Pleased" (0x1ABBE): a relation event of `rnd(13) + 11` and the counter of refusals (+0x71F) of both becomes 0.
- 0x7C (war talk, `diplomacy.md`) is no request: one text and a click, no effect (*verified (oracle)* 2026-12-25).
- **Statements with an effect when they are heard:** 0x30 to 0x33 end all treaties and the tribute, 0x39 and 0x3A start the war, 0x60 and 0x6B hand over what is queued. The routine names the **player** as the one who does it, so his standing takes the
  loss (*verified (oracle)* 2026-12-25, 36 cases; the statements 0x13, 0x46, 0x50, 0x59, 0x5E, 0x6C and 0x7C change nothing, 40 cases).
- **All of this table is *verified (oracle)*, 2026-12-25:** 985 answers (every message above but the numbers between 0x1C and 0x24, of which three were taken; yes and no, with a tribute, a technology, money or a system queued) on changed states of recorded games; our program gives the same tables for players, stars, planets,
  colonies and ships in every one (`local/refs/diplomacy-orders`, `pending-1038.txt`).
- The message byte is cleared in any case.
- **Nothing asks whether the request still fits or the goods are there** (*verified (oracle)* 2026-12-27, 300 answers, `audience_ref.py --outdated`): 0x61 / 0x62 make a pact or an
  alliance out of a war, 0x63 / 0x64 sign trade and research in a war, 0x53 to 0x55 turn a pact or an alliance into a peace; a technology changes hands although the giver does not
  know it, and money comes in full although the giver's treasury holds less (it stops at 0). The Remake looks again before each window (`settle_requests`): switches
  `fix.diplomacy.outdated_requests` (#1715) and `fix.diplomacy.only_own_goods` (#1714). With the second one (#2040) the terms are also
  settled before the audience is shown (also for a save older than the treasury), a technology changes hands only when the taker can
  get it (`Research::may_get`) and a system only while the giver has a colony there. A demand for a
  tribute is dropped when it is no higher than the one that runs or when the taker pays the giver; a peace offer with such a tribute becomes plain peace (#2661).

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
remake writes at once, the table after RETURN is equal). The German and other languages' texts are not covered by a case. Counter-offer cases that end with the audience leaving
(reply 0x82 afterwards) skip the reply check: the UI decides that from the relations.

The demand and gift cases come from three shaped situations: a tribute and stop-spying run (kinds 3, 4, 5: accepted, bad mood 0xA7, war 0xA5),
a pact with the partner (the ladder's pact column: break 0xA6, dislike 0xA8, bad mood 0xA7, accept 0xA9), and a
state with a third and a fourth empire in contact and at war / allied (kinds 0, 1, 2 with their lists). The pokes into the live game (attitudes, relation components, treasury) only shaped
the situation; the comparison always uses the memory read right before the click.

Part 4 (2026-12-17, issue #190): the 117 earlier cases run **without any ignore list** now (the recalculation after a gained technology is ported and
matches: sums, colony counters, design lists with their names), plus six new cases: four exchanges (lists of 8, 2, 6 and 5 lines; table and the lists
checked against the original's memory) and two refusals of demand 8 (an AI ship moved into orbit at a star of the human before the audience opened).
All 123 cases: 0 bytes differ. The case files (`tests/sim/commands_diplomacy_parity_test.cpp`) take the lines `swaplists SEED COUNT TAKE,.. GIVE,.. [EXTRA]`, `setstar`,
`setcolony`, `setship` (the pokes made in the live game) and `expectstar` (star bytes after the order); `MOO2_LBX_DIR` supplies the design names.

## Part 7 (2026-12-17, WIP, branch feat-diplomacy-7)
- **Counter-offer text:** reply 0xAA carries code 0x90, the offered item (decoder routine 0x1D565; BC and system live): a tribute treaty (JIMTEXT2 72, code 0x82 = percent: 5 for the arrangement 1, 10 for every other, read in the code 2026-12-25), a technology name, "<n> BC" (live: "800 BC"), or JIMTEXT2 58 with the star name (live: "<star> Star System"). The UI fills it (`AudienceScreen::offer_item`).
- **The AI's system counter-offer is ported** (`offer_star_candidates`, hook `star_candidates`): the giver's colonised stars within the taker's supply or its allies', no colony with flag +0x13F, a giver with one colonised star offers nothing, sorted by the giver's population there (byte sum, C library sort), then index `n - rnd((n+1)/2)` for level above 6 else `rnd((n+1)/2) - 1`. Only a peace proposal with answer class 2 (level 8) can reach it. **Verified live**: counter-offer agreed / forgotten, demand 7 and gift 3 accepted, demand 8 accepted: whole player, star, planet, colony (and ship) tables 0 bytes differ (parity cases `table KIND BEFORE AFTER`).
- **Map picker box:** the box dimming needs the font archive's blend colours (the audience art lacked them: fixed); heading one pixel higher (y 117), "cancel" at y 141, both with a lower-right shadow in colour 0xF8, not highlighted; unused star slots are not drawn. Dot colours (2026-12-18): the crosses use palette entries of the scene palette, centre / arm: white (no holder) 227 / 225, empire colour 0 242 / 243, 1 239 / 240, 2 238 / 252, 4 233 / 245, 6 231 / 244 (all *verified*: pixel-equal in two captures); 5 and 7 follow the ramp and were not seen. Solved 2026-12-19 (#190, #235): the cross colours are the star marks the game derives from the colonies, the same owners the galaxy map names in colour (an empire the viewer has not met leaves the star white; pokes of the star's held byte +0x38 change nothing, which is why the poked capture showed only some stars coloured). A star of kind 6 has a cross of its own (centre 234, arm 233, verified in the capture), kind 5 is always white; colour 3 is the bold white pair (centre 229, arm 227, verified), not the plain white (227 / 225). The picker is the galaxy map box routine (180 x 110, mode 4) called from the diplomacy screen's system display; the remake's `save::picker_dot_colour` and `AudienceView::star_dots` follow it.
