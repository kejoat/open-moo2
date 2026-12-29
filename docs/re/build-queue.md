# The build queue screen and BUY: what the production orders do

Status 2026-12-16 (issue #184). How the 1.31 original changes a colony's production queue and buys production, in own
words with own names (`labels.csv`). Sources: static reading of the 1.31 EXE in Ghidra (a private copy of the shared
project) and headless DOSBox Staging 0.83.1 runs of the English 1.31 install (instance 63), memory read over the REST
API and the saves before and after one turn compared with the remake. Neighbours: [`colony-screen.md`](colony-screen.md)
(the CHANGE and BUY buttons), [`colonies-list.md`](colonies-list.md) (queue text and BUY buttons of the rows),
[`economy.md`](economy.md) "Production" (what the turn does with the queue). The remake's command layer:
[`../design/commands.md`](../design/commands.md). No game texts here: items are named by their queue codes.

**Marks:** *verified* = seen in the running original (date, conditions); *static* = read in the code; *hypothesis*.

## The queue in the colony record

Seven s16 codes at colony +0x115..+0x122 (slot 0 is being built), then +0x123 the last completed item, +0x125 the
progress, +0x129 the automatic-build flag, +0x12C the production bought this turn (the carry). Codes: 1..48 building
ids, -1 empty, -2 trade goods, -3 housing, -4..-6 the special pops, -7 spy, -10 "repeat the item before me",
-15 freighters, -11/-12/-13/-16/-17 the automatic designs (colony ship, outpost ship, transport, ...), -50..-99 the
empire's design slots (only inside the build screen, see ships), <= -100 a ship under construction (-100 - ship slot).

## The build screen (screen 0x19)

Opened by CHANGE on the colony screen and by a click on a row's queue text in the colonies list (*verified*: the list
opens it). `build_screen_run` (0xb4041):

- copies the colony's seven codes into a **working copy** (`build_working_queue`, 7 x s16) and the automatic-build flag
  into a variable; every click edits only the copy (*verified*: the copy at data 0x17a8ac changed with each click while
  the colony record kept its old codes until OK);
- builds the two lists: the **building list** (`build_list_buildings`, 0xafefc) = trade goods, housing, then every
  building id 1..48 except 11 for which the build check (`econ_can_build`, `ai-colonies.md` section 6) answers 1
  ("yes"; 2 = "not now" is not listed), sorted; the **ship list** (`build_list_ships`, 0xaff9e) = building 11 (it settles
  another planet of the star) while fewer are queued than the star has free planets (kind "planet" without a colony or with an
  outpost), freighters (technology flag), the automatic designs by technology, the design slots whose names are set,
  separators, then the special pops and the spy when the build check allows them (*verified*: the start colony offers
  trade goods and housing on the left, building 11, freighters, three automatic designs, four design slots and the
  spy on the right);
- runs the input loop until OK, CANCEL (or a right click), or the next / previous colony arrows.

### Clicks (`colony_build_screen_input`, 0xb2542)

| Click | Effect on the working copy | Mark |
|---|---|---|
| an entry of the building list that is **not** in the queue | appended at the first empty slot (`build_queue_add`, 0xb1715); queue full = a notice | verified (housing appended after trade goods) |
| an entry of the building list that **is** in the queue | removed (toggle: buildings, trade goods and housing are never twice in a queue) | verified (housing removed again) |
| an entry of the ship list | appended (repeatable: several spies, freighters, ships); a ship design takes a free ship record at once (mode 6) | appended: verified (spy, freighters; ships and their records 2026-12-28, [`build-screen.md`](build-screen.md) "Ships in the queue") |
| a queue slot, then another slot | the first item is moved **before** the second (`build_queue_move_before`, 0xb230d); a repeat marker moves with its item, with side effects ([`build-screen.md`](build-screen.md) "Editing") | verified (slot 2 moved before slot 0) |
| a queue slot twice | the item is removed (`build_queue_delete_slot`, 0xb1e77); a following repeat marker goes with it; a ship under construction that is not in the colony's own queue (chosen on this visit) is released (mode 5, destination 0xFFFF; a confirmation when it is a refit, mode 4), one that stood there before only at OK | removal verified 2026-12-24 (the working copy read after each click), the release 2026-12-28 (saves) |
| REPEAT BUILD, then an item | the item followed by the repeat marker (-10) | verified 2026-12-24 (a ship: its record's code, then -10) |
| AUTO BUILD | toggles the automatic-build flag (written to +0x129 at OK); key `a` on the colony screen does the same | verified 2026-12-23 (#235: switched on for three colonies in two games, 15 turns each; 29 of 30 turns equal in the remake, the other one differs elsewhere) |
| BUY | commits the working copy (as OK, but not the switch AUTO BUILD: *read* 2026-12-28, 0xB2542) and runs the checked buy below; the new queue stays also after NO | verified 2026-12-24 (colony record read before and after) |
| OK | see below | verified |
| CANCEL, Escape | ships created in this visit and not in the colony's queue are released; the colony keeps its old queue. With REPEAT BUILD, DESIGN or a picked slot on they only end that ([`build-screen.md`](build-screen.md) "Editing"). A right click opens the help box of the place (*verified* 2026-12-24) | verified, the release 2026-12-28 (saves) |

After every change the copy's empty slots are closed up (`build_queue_close_gaps`, 0xb20bd) and the colony is
recalculated (`colony_recalc_one`): the colony step, its owner's food shipping and sums. The working copy is also what
the recalculation reads, so the readouts already show the effect of the edited queue (for example the BC income).

**Bought item:** while the colony has bought production this turn (+0x12C non-zero), slot 0 cannot be moved, removed
or have something moved before it (a notice) (*static*; 1.40b23 also protects a repeat marker in slot 1,
[`fixes-140b23.md`](fixes-140b23.md) item 4).

### OK (`build_queue_commit`, 0xb2501)

1. The automatic-build flag goes to +0x129.
2. While trade goods, housing or a repeat marker stand **before another item** (those never finish, the items behind
   them would never be built), a confirmation asks whether to delete them; yes deletes it and asks
   again while another one is left ([`build-screen.md`](build-screen.md) "Editing"), no keeps the queue as it is (*verified*: trade goods before two items, yes: the colony got the two items only).
3. Ships of the colony's old queue that are not in the copy are released (an officer on board goes back to the pool,
   mode 5, destination 0xFFFF; `build_queue_release_ships`, 0xb23fa).
4. The seven codes of the copy are written to +0x115.

*Verified 2026-12-16:* trade goods (start) + housing + spy + freighters, spy moved first, housing removed, OK + yes:
the colony record holds spy, freighters and five empty slots, everything else of the record unchanged.

### Leaving the colony screen

When the colony screen closes (or switches to another colony) its queue is compacted and an **empty slot 0 becomes
trade goods** (*verified 2026-12-16*: after a turn that completed the only item, the original opened the colony screen
by itself with an empty queue; RETURN turned -1 into -2). The colonies list and the build screen opened from it do not
do this. The remake (#199) applies it when the colony screen closes (RETURN, Enter, Escape) on the viewer's own colony: the queue
is compacted and an empty slot 0 becomes trade goods, through a `SetBuildQueue` command (so it is in the journal).

## BUY (`colony_buy_checked`, 0xbfc0b)

The same routine serves the colony screen's BUY, the BUY buttons of the colonies list and the build screen's BUY. In this
order (*static*, the results *verified* as marked):

1. Already bought this turn (+0x12C non-zero): a notice, nothing happens.
2. A blockade of the buyer's empire at the star (star +0x2A bit), the first item trade goods or housing, or a cost to buy
   of 0 or less (empty slot, a finished item, codes -37 / -38): a notice.
3. Cost to buy above the treasury (player s32 +0x32): a notice with the **missing BC** (*verified*: 400 to buy, 62 in the
   treasury, the notice said 338 short).
4. Otherwise a confirmation with the cost to buy and the production bought (cost - progress) (*verified*: 400 BC for 100
   production, the spy from zero progress); yes: the treasury pays the cost to buy and +0x12C = cost - progress
   (`colony_buy_outright`), then the colony is recalculated (*verified*: treasury 1000 -> 600, carry 0 -> 100).

**Cost to buy** (`colony_cost_to_buy_given`, rule table `economy.buy_rate` = 2 5 10): with cost `c` and progress `p`,
`c <= p` costs 0; `p >= c/2`: 2 (c - p); else 2 (c - c/2) plus 5 (c/2 - p) for `p >= c/10`, or 5 (c/2 - c/10) plus 10
(c/10 - p) below that. The AI's buying uses the same routine ([`ai-colonies.md`](ai-colonies.md) section 5).

A bought item that leaves the queue by itself (its yard, barracks or shield is sold or destroyed, another colony finishes the same single building) leaves the carry
behind (*static*, 0x145EA and 0xB1E19 do not touch +0x12C): the next item gets it, and with an empty queue, trade goods or housing it stays for later turns.
It also stays when the colony is conquered: the change of the owner (0xECBF7) clears the queue and the progress, not the carry (*verified*, routine oracle, 15 colonies of five saves, 2026-12-29), so the
conqueror's first item gets it. Repair in the Remake: `fix.colony.conquered_purchase` (#2266).

At the end of the turn the carry is added to the progress and cleared ([`economy.md`](economy.md) "Production")
(*verified*: the bought spy completed in the next turn with progress 0 + 100 + 6 industry - 100 = 6 left).

## Where the rest stands

The pictures, texts and layout of the build screen are in [`build-screen.md`](build-screen.md) (issue #193). So are
the refit and design buttons, the keys for the next and the previous colony, the repeat marker, the question for special pops
above the population limit and the ship items ("Ships in the queue", #195).

## Code labels (own names, `labels.csv`)

build_screen_run 0xb4041, colony_build_screen_input 0xb2542, build_screen_fields_add 0xb3e7a, build_list_buildings
0xafefc, build_list_ships 0xaff9e, star_free_planets_count 0xafe6e, build_working_count 0xafde9, build_queue_add 0xb1715,
build_working_find_slot 0xb1d57, build_queue_delete_slot 0xb1e77, build_working_squeeze 0xb2150, build_queue_close_gaps
0xb20bd, build_queue_move_before 0xb230d, build_queue_release_ships 0xb23fa, build_queue_commit 0xb2501,
colony_screen_switch_colony 0xc0257, colony_next_of_owner 0xc01fc, colony_buy_checked 0xbfc0b; data `build_working_queue`
0x17a8ac. DOSBox linear address = data VA + 0x21e000.
