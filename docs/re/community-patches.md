# Community patches for Master of Orion II (research, 2026-12-13)

Status: **the statements here are community claims, read from public pages.** What our own documents have found out about the rules of 1.31 since then stands in section 5.0; everything
else is unchecked. Text is in our own words; item names are short labels, not changelog copies.

**Neutral names (#81):** game names are not written out in this repository. `tech #N` is the index N in the per-language
tech name table (`TECHNAME.LBX`; the first index when a name appears twice there: tech and application), `hull class K`
and `race K` are the game's own ids, `leader record N` the HERODATA record. Config parameters of the community patch that
contain a game name are written with `tech_N` instead of the name (`tech_426_can_scramble`); look the original key up in
the patch's parameter reference by that index. `BHG` is written `tech #113` (the black-hole device). Run
`original/tools/check_game_texts.py` on your own data to read any id.
Second pass (same day): the full 1.50 changelog (1.50.0 to 1.51), the full patch manual (263 kB text), the full parameter reference (620 kB text), the improved-mod readme and the 1.40 FAQ were read completely; the manual, the parameter page and the changelog are the work of the MOO2 1.50 Project team, the 1.40 FAQ of Lord Brazen. No patch binaries were downloaded or run. Where a claim rests on one page only it is marked *single source*; a claim
seen on 2+ independent pages is marked *confirmed (2+ sources)*.

Sources (the authors' own pages):

- [S1] MOO2 1.50 Project, https://moo2mod.com/ (start page, credits, download list)
- [S2] 1.31/1.40/1.50 changelogs: https://www.moo2mod.com/patch/CHANGELOG_131.TXT , `CHANGELOG_140.TXT`, `CHANGELOG_150.TXT` (same folder)
- [S3] 1.51 patch manual, https://www.moo2mod.com/manual/MANUAL_150.html ; config parameters https://www.moo2mod.com/doc/150/parameters.html ; installation https://www.moo2mod.com/doc/dist/installation.html ; improved-mod readme https://www.moo2mod.com/mod/README_150i.TXT
- [S4] Lord Brazen's 1.40 patch blog, http://lordbrazen.blogspot.com/ , FAQ http://lordbrazen.blogspot.com/2005/01/moo2v140-patch-faq.html , archive http://lordbrazen.blogspot.com/2005_01_01_archive.html
- [S5] Forum thread "Master of Orion 2 Unofficial 1.50 Patch" on the GOG forum (…/master_of_orion_series/master_of_orion_2_unofficial_150_patch) and on CivFanatics (https://forums.civfanatics.com/threads/master-of-orion-2-unofficial-patch.562652/)
- [S6] Forum threads on versions: https://www.gog.com/forum/master_of_orion_series/moo2_already_1_40/page1 and https://www.gog.com/forum/master_of_orion_series/3_questions_about_versions_of_moo2

## 1. Summary

- There are two community patch lines for the **DOS** game. **1.40** (Lord Brazen, 2005-2006, builds b19 to b23, b24 in 2010,
  b25 series 2020-2022) is a small fixer plus map switches. **1.50/1.51** (the "MOO2 1.50 Project", 2015/2016 to 2026) is a
  large rewrite of the patch approach: roughly 12 critical crash fixes, 9 multiplayer fixes, about 30 interface fixes,
  100+ rule fixes (project's own count, [S1]), a config system, mods, integrated map generator, Lua scripting and a GUI
  launcher. 1.50 contains the 1.40 fixes (credits Lord Brazen, [S3]).
- Latest version on the project site: **1.51, dated 2026-10-31**, called "last and final" ([S1], [S2]; single source
  chain, one project). The last 1.50.x before that: 1.50.26 (2026-05-30).
- The two current digital re-releases ship the **1.40b23** build (the project site says so, [S1]; forum posts agree,
  [S6]) not 1.50. No page gives a reason. Section 3 lists the evidence.
- For the remake: the fixes are best offered as individually switchable options on top of official 1.31 rules. 1.50 itself
  models them that way (config parameters that switch between "classic" and "fixed"), which makes its parameter list a
  ready checklist.

## 2. Organisation of the patches

### 2.1 1.40 (Lord Brazen)

- Author: Lord Brazen (Shawn Meunier per the blog footer, [S4]); thanks the Kali/MOO2 community (INver, Cybersaber,
  Siron and others).
- Applies only to **English DOS 1.31**; creates its own EXE; not for the Windows build or other languages ([S4], single
  source; the 1.50 site repeats that it needs 1.31 [S1]).
- Builds: b23 (2006-05-22) is the one in use; b24 (2010-05-22) equals b23 except for a fixed patcher (runs under
  DOSBox); b25 (2020-11-09) and b25f (2022-09-12) are listed in [S2] with small changes (v-sync off, faster fades,
  tactical combat default on, missile rack default, Menlo cheat gives 30,000 RP, build-queue warnings).
  Authorship of b25 is not stated on the changelog page (single source).
- Optional behaviour through **command-line switches**, all off by default: `/nowh /nobh /nonebula /noorion /nosplint`
  (map content), `/minstart /hugestart /richstart /goodstart` (stronger neighbour planet of each home), `/picks=` (10-14
  race points), `/planets=` (2-5 home-system planets), `/droids`, `/nohousing` (and +150% growth), `/noreport`,
  `/noscan`. In multiplayer only the host's switches count (except `/picks`) ([S4], [S2], confirmed 2+).
- Not optional (always on after patching): the crash and exploit fixes, the **Post-Warp tech age** and the **Cluster**
  galaxy size (new start options in the game setup), at least one extra colonizable planet in each home system.
- Source: only the b24 **patcher** source is published ([S4]); no licence is stated.

### 2.2 1.50/1.51 (MOO2 1.50 Project)

- Team: "the MOO2 1.50 Project team". Forum handles seen: **Rocco.40** (announcements, support) and **alex.123**
  (technical answers) [S5]; credits thank Darza, Lord Brazen, Andrey Tyukov (fixes), Dmitry Yulmukhametov (original OCL),
  Nirran (OCL Improved offsets), TF8 (mapgen), Grig De Griz (MoO2 Workshop), Epirasque (Lua, spiral and tech-tree mods) [S3].
  Alex.123 says the work uses disassembled code, small assembler and C routines packed by a script; most patch code lives
  in an external file `ORION2.BIN`, started as `orion150.exe` [S5, S3].
- First published 2016-02-06 (1.50.0). Many releases since (1.50.1 to 1.50.26, 1.51). Config files are not compatible
  across major versions; multiplayer needs the same major version [S3].
- Add-on: original files stay untouched; patch runs as `ORION150.EXE` next to `ORION2.EXE`; whole game directory must be
  present [S1, S3]. Needs DOSBox; **MOO2 Launcher** (GUI installer, mod chooser, DOSBox settings) detects the digital
  installs; manual install is possible; macOS launcher is poorly maintained [S3, S5].
- Languages: English, German, French, Spanish, Italian [S1].
- **Config system**: plain-text files (`ORION2.CFG`, `USER.CFG`, `ENABLE.CFG` listing enabled mods, `BUILD*.CFG` queue
  lists). A parameter list of several hundred entries (rules, AI, combat, economy, events, race picks) with defaults equal
  to "classic" behaviour for most; parameters are stored in saves and sent by the host in multiplayer [S3].
  Command line: `/c=file` (extra config), `/extract=file` (dump all effective settings), `/skipintro /date /seed= /monsters=`
  plus the 1.40 switches (a few moved into config) [S3].
- **Mods** (bundles of config files; selected in the launcher):
  - *1.50 standard*: fixes only, classic numbers. The project says "as 1.50 is a patch and not a mod, we have not made
    balance changes" (Rocco.40, 2016-03-03, [S5]). Combat rebalancing was optional via a bundled setting from the start
    [S5]. In 2017 (1.50.10) the "standard" mod was renamed.
  - *1.50/1.51 improved* (default recommendation): modest balance and AI changes (section 4.D, 4.C). Some players dislike
    them and revert to 1.40 [S5, single source].
  - *1.50 multiplayer* (improved plus no Orion, no unguarded splinters, tuned race picks), *ICE / ICE-X* (harder AI,
    modified tech tree, race picks), *VDC* (1v1 multiplayer set), *Version 1.2* (approximate original 1.2 rules), *Melee*
    (ship-only 30-command-point duels), map mods (mirrored maps, spiral galaxy, "GoodMap" sets), tech tree mods [S1, S3].
  - Lua scripts in `150\scripts\main\` (reports such as a miniaturisation report and an AI advisor) [S1, S3].
- What is **on by default**: all bug fixes of the patch itself; interface improvements; ship initiative and tactical
  combat as defaults in new games (changed from the original defaults, [S3, S2 1.50.2]); the improved mod if the launcher
  selects it. What is **optional**: nearly every rule change is a config parameter; 1.40 map switches stay switches.
- Release history and links: [S1], changelog [S2].

### 2.3 Terms of use, credit, source

- **No licence or terms of use** appear on any page read (start page, manual, installation guide, parameter list, 1.40
  blog, forum threads) [S1, S3, S4, S5]. The 1.50 manual says only "unofficial, use at your own risk". Default copyright
  law therefore applies: the texts and tools are not free for copying. Facts about game behaviour are not copyrightable,
  but we should **not copy their text, tables or code**; reimplement from our own RE and verify against the original.
- **Credit**: no stated wish. The manual signs as "The MOO2 1.50 Project team" with a named acknowledgements list [S3].
  Recommendation: credit the project and Lord Brazen in the remake's credits and in this doc, and ask the team before
  copying anything more than facts (open owner action).
- **Source**: no source of 1.50/1.51 found; only the 1.40 patcher source (b24) [S4]. A parameter reference, manual and
  changelogs are public.

## 3. Why the current digital re-releases ship 1.40b23

- Fact: the project site states that the 1.40b23 patch "has even been included" in the digital distributions [S1];
  forum posts name the DOS English build as 1.40b23 and the Windows build as 1.3 [S6] (confirmed 2+ sources). One thread
  from 2010 asks why a fan patch was applied at all, which is unusual for that shop; no staff reply is in it
  [S6, single source].
- **No statement of a reason** by any store, by the patch authors or in the forums was found. Only reasoning from
  timing (hypothesis):
  - 1.40b23 (2006) was the established online-multiplayer standard long before the digital releases (2010 onwards);
    1.50 appeared in 2016, after the English DOS package was already set.
  - 1.40 is a small patch with a stable file set; 1.50 is a moving target (26+ releases, config incompatibility across
    major versions, launcher with a separate installer, an unfinished macOS path, unclear licence).
  - A store cannot ship an unlicensed third-party add-on with a launcher without permission (general reasoning; no
    source).
  - The 1.50 team installs on top of the digital installs and says no 1.31 patch is needed for them [S3], so players
    can add it themselves.
- Community view: the 1.50 patch is widely recommended for new players and multiplayer ("many quality-of-life
  features, does not change the base game much" [S6, S5]); some prefer 1.40 because of the improved-mod balance and
  combat changes [S5]. Neither is official. Nobody on the pages read calls either "the accepted best version"; 1.31 is
  the last official version, 1.40b23 the most common one, 1.50/1.51 the most capable (our reading, hypothesis).
- Implication: **tests of our RE must name the build**: official 1.31 baseline versus 1.40b23 (what the digital
  installs run). Hash the EXEs.

## 3a. Official patch history (1.1 to 1.31)

Source: the official-version changelog `CHANGELOG_131.TXT` of the MOO2 1.50 Project [S2], read completely 2026-12-13; it
compiles the original readmes (the authors of the compilation are the project team). **Community-documented, hypothesis**:
we have not compared the versions in the running game. Own words; "(unlisted)" = the changelog says the readme omitted
it. Relevance: our builds are 1.1, 1.30 and 1.31, so rule differences below are candidates for RE tests and for the
remake's version fidelity (Classic = 1.31).

| Version | Rules | AI and diplomacy | UI | Bugs and crashes |
|---|---|---|---|---|
| **1.1** (North American release, 1996-11-22) | Custom race: food penalty -1 becomes -0.5 and costs -3; ship-defence bonuses +20/+40 become +25/+50 at the same price; new "Poor home" pick (-1, mineral-poor home) | - | Star renaming after first colonisation (15 chars); Z in tactical combat vs the computer = super-fast mode; Alt-C resets the Hall of Fame | - |
| **1.2** (patch 1996-11-25, EU CD Dec 1996) | tech #145 gives exactly 4 points (was random), cannot turn Free-research into Random-research (unlisted), can pick War-leader (unlisted) | Demand-a-system sends the right message; gifts no longer hurt relations | Shield strength shown right in Ship Design (incl. Multi-Phased, unlisted); F9 distance between stars (unlisted); better destination lines and planetary shield graphics; greyscale leader portraits in combat info (unlisted); readable leader names in Colony screen (unlisted); Hall of Fame records scores and longer names | Crashes: opening menus, long home-system name, race 13 ship capture in combat, long emperor name on leader victory; null-modem play more reliable; music cut-off in hot-seat tech trade; black hand icon before combat; black bombing explosions |
| **1.3** (English 1997-03-03, German CD Mar 1997) | Tutor easier; Custom Race on all difficulties; **Free-research costs 8 picks** (so base race 9 loses Relic home, gains Big home); **attacker moves first in combat** (Race 13, Guardian, monsters always first); no system special if a monster survives combat; tie vs Guardian also awards leader record 65's special; leader record 65 grants 2 extra random techs (none if owned, unlisted); human players in single player get fixed ship slots; tech #163 75 space, 50 BC, 1-4 damage per size class; tech #180 30 space, 2-10 damage, no Heavy mount; tech #220 25 space; fighters 50% to survive self-destruct/warp-core explosions; tech #100 one-shot (marines land, no return); yellowed/reddened tractor slot disables on the opponent's next turn (unlisted); tech #282 no longer stacks with jammer evasion (unlisted); tech #128 blocks marine casualties of tech #198 and tech #130; tech #268 extra turns after the opponent's turn; tech #321 tech #476 at once without space (unlisted); satellite missiles tech #476, ARM and FAST at level 1 without space (unlisted), satellites get tech #381 (unlisted); Guardian 2 tech #509; race 13 Raider carries a tech #201, Intruder 2 Compressors, jammers on higher difficulties (unlisted); tech #123 upkeep 5 BC becomes 0 (unlisted) | AI mounts tech #534 on hull class 5 ships (unlisted); race 13/Guardian loadouts as left | "Last Race" button; custom race naming; rename single ships; refit offers an existing design of the same size; T ends turn in combat; click marines for ground stats; queue lists planet names; < > skip outposts; relocation hotkey F5, Alt-F5 cancels; Trade Goods/Housing highlighted (unlisted); asteroid icon; leader record 35 renamed; German language | Modem sync and battle-result sync; Tiny planetary shield crash; animated tractors removed (crash); lockup with all ships in stasis; stasis ships immune to explosions; Elite crews reachable; negative tribute income gives 0; Freighters window crash (unlisted); **research and income above 32,767 clamp instead of overflow**; stolen/captured current target reassigns research; high shield tech no longer grants lower ones (unlisted); humans can trade race 13 tech; leaders start at their level threshold 60/150/300 (unlisted); special leaders hireable and give their tech even later; Galactic Lore works; Assassin kills a reported spy; 5-turn ETA bypass via leader pool closed; captured officer ships not refittable from popup; scrapping captured ships can teach improved fuel cells |
| **1.31** (EN/DE/FR/ES 1997-04-11) | **Optional tactical ship initiative** (Game/Settings): order by beam attack / 10 plus combat speed, small ships tend to go first; demanding "leave system" removes all of that race's ships in the fleet, not only armed ones | Fewer "too powerful" messages; less erratic AI diplomacy (e.g. war for expansion) | Same-system planet labels coloured as in the Windows 95 build; colony colours changed (toxic gold, radiated red; tiny-planet colour bug not fully fixed); Alt-CRUNCH cheat warning in multiplayer; Hall of Fame records scores | Ships caught in a tech #113 die after two turns with initiative (before: stayed immobile) |
| 1.31 ES+IT (CD, 1997-05) / multilingual / BP | language selection in Game Settings (Italian, five languages, Brazilian Portuguese redraw) | - | wording when printf templates are missing | colony-ship count in System window; scrollbar in officers fleet grid (BP) |

Counts: roughly 70 distinct items over 1.1 to 1.31 (3 + 22 + ~55 + 8 + 4).

Notes for RE and remake fidelity (all hypothesis):

- The big rule jump is **1.2 to 1.3** (free-research cost 8, attacker first, weapon numbers, shuttles, 16-bit clamp). Tests on a
  1.1 build will differ from 1.30 in weapon space/damage values and in custom-race prices; tests on 1.30 vs 1.31 differ
  only where ship initiative or the tech #113 rule apply (initiative defaults to off, so most 1.30 and 1.31 combat should match).
- The research/income **clamp at 32,767** exists since 1.3, so the later "16-bit research clamp" lines (A6, B26) concern
  other counters.
- 1.40 and 1.50 apply to 1.31 only; they inherit all the changes above.

## 4. Change catalogue for the remake

Legend: type **bug** = clearly unintended behaviour, **design** = deliberate change. Default suggestion: **Modern** =
on in Modern mode, **opt** = off, optional, **n/a** = not applicable (tooling, platform, DOS-specific). In Classic mode
nothing is on unless stated. Sources: [S2] changelogs unless stated; 1.40 items marked (1.40). Everything is a community claim.

Mapping of the complete 1.40 changelog (`CHANGELOG_140.TXT`, read completely 2026-12-13; it lists builds b23 to b25f,
nothing for b19 to b22 and no AI items). Items marked **(1.40)** below came with 1.40b23 and are therefore in the
1.40b23 build that the GOG and Steam DOS versions ship; the 1.40 executable adds about 28K code and 4K data. Item to
entry: Post-Warp age D1; Cluster galaxy D2 (single player only; F3 is the 1.50 multiplayer extension); improved home
systems D3; `/nonebula /nowh /nobh /noorion /nosplint` D7; `/minstart ... /goodstart` D8 (the four switches modify the
same planet and stack); `/picks` D4; `/planets` D3 (2 to 5, default 2); `/droids` D6; `/nohousing` D5; `/noreport` and
`/noscan` D41 (new; the 's' hotkey still allows detailed scans, a known bug); Last Race / modem / TEN buttons F7;
VESA message A10; redraw fixes A1; ESC on Custom Race E23 (new); leaders crash A2; credit cheat and its side effects
B1, B7; repeat-item cancel B1; artifact LAN B5; colony/outpost consumption B2; Stealth/Cloak/Phasing scan B3, B20;
phasing revert B3; tractor move crash A3; tech #113 with initiative B4; RKERNEL.COM patch A11 (new). b24 changes nothing
functional (fixed patcher, A10). b25: faster fades E3, tactical combat default E5, missile rack default E24 (new), Menlo
30,000 RP E11; b25f: v-sync off E3, queue warnings E7/E24.

What the 1.50/1.51 EXE really changes against 1.40b23 (issue #66, own RE: static plus live checks) and which entries
below it gives evidence for (B7/B12, B20, B24, B26, B29, B35, B38, the configuration switches, half-food units):
[`patch-150.md`](patch-150.md) section 8.12. Most 1.50 rules are configuration values that the patch writes into the
rule tables and into instruction operands at every start (section 8.4 there).

### A. Crash and stability fixes (11 entries, grouped)

| # | Change | Type | Default |
|---|---|---|---|
| A1 | Crashes/lockups from memory overwrites in two redraw routines; save corruption (1.40) | bug | n/a (implementation bug of the DOS EXE) |
| A2 | Crash on viewing leaders with no ships; crash on mouse-over of scrapped Auto Factory; crash after random/last race screens (1.40, [S4]) | bug | n/a |
| A3 | Crashes in combat: tractor movement, tech #417 impact, Crystal capture with missiles, Stellar/tech #113, bombs, absorber overflow, large fleets, retreat at map edge, monsters on retreat | bug | n/a (remake has no such crashes; the rules behind them are in B) |
| A4 | Crashes in menus/events: undeclared "serendipity" with no field, election rejection, treaty-break request, tech-leader click, Fleets screen without fleets | bug | n/a |
| A5 | Ship-design slot corruption near 500 ships; 99-ship fleet limit overflows | bug | n/a (keep limits as Classic constants) |
| A6 | Divide-by-zero and negative move points for ICS; scrap total overflow; relation change overflow; 16-bit research clamp | bug | Modern: widen; Classic: keep wrap (see RE hypotheses) |
| A7 | Memory corruption on new game; autosave before combat (single player autosaves each turn) | bug / QoL | Modern |
| A8 | Hang with tractored ship at combat end; stall on stasis ships; Z-mode explosion stall | bug | n/a |
| A9 | Localisation crashes (Italian text file, German treaty request) | bug | n/a |
| A10 | Startup problems in pure DOS or particular DOSBox settings; VESA false message (1.40); b24 patcher fixed to run under DOSBox | bug | n/a |
| A11 | LAN lockups/crashes on Windows XP through the network driver file `RKERNEL.COM` (a two-spot byte patch, needless in DOSBox) (1.40) | bug | n/a |

### B. Rule bug fixes (55 entries)

| # | Change | Type | Default |
|---|---|---|---|
| B1 | Trade goods plus a buildable item in one turn gave free cash; cancelling a bought repeat item turned money into production; buildings/spies gave free cash; same exploit via auto-build (1.40 / 1.50.3) | bug | Modern |
| B2 | Colony/outpost ships not consumed on landing (1.40) | bug | Modern |
| B3 | Stealth, cloaking, phasing ships visible on the galaxy map; tech #209 reverting only for player 0 (1.40) | bug | Modern |
| B4 | tech #113 did not destroy ships under ship initiative; simultaneous tech #113 units, continuous option | bug | Modern |
| B5 | Artifact planet research bonus lost in LAN; "arti" and system specials given to only one of two arrivals (1.40) | bug | Modern |
| B6 | tech #145 allowed changing locked picks; Random-research lost techs in grey fields | bug | Modern |
| B7 | Tech breakthrough now happens before combat (side effect of B1) | bug | opt |
| B8 | Population cap at 42 and "43rd android" bug; zero-population planets that cannot be invaded (annihilation); androids overpopulating | bug | Modern |
| B9 | Freighted colonists limits and info; zero colony lost while colonists are inbound (reverted to classic in 1.50.15) | bug | opt |
| B10 | Spy formula: threshold below 60, 63rd spy bonus, framing; spy placement exploit | bug | Modern (formula as option) |
| B11 | Feudal ship cost and refit cost discrepancies; refit possible without tech #23 | bug | Modern |
| B12 | Productivity not updated after selling a building; building bonuses missing for some workers ("soils") | bug | Modern |
| B13 | tech #417 dissipation on impact and at launch with initiative | bug | Modern |
| B14 | tech #185 roll bias; tech #223 dissipation step | bug | opt (affects balance) |
| B15 | tech #143: overflow, miss chance, range, stored-damage cap | bug | Modern |
| B16 | Defensive Fire range/stale-state/retreat bugs; auto-fire of PD and anti-missile weapons | bug | Modern |
| B17 | Boarding: marines above capacity, boarding in stasis, boarding in black hole, raid destroying last system, captured ship states | bug | Modern |
| B18 | tech #268: ships re-cloak in the same round they fire and become untouchable (1.40 list); turn structure | bug | Modern |
| B19 | tech #254 interactions (jammers, tractors, tech #113, recharge) | bug | Modern |
| B20 | Cloak interplay: different cloaks together, broken cloak, tech #255 exclusive with other cloaks | bug | Modern |
| B21 | Tractor and tech #113 immobilise only at start of next round (1.40 list); tractors vs tech #209 | bug | opt |
| B22 | Ghost colonies: bombed/captured/died with inbound colonists | bug | Modern |
| B23 | Orbital bombardment: symmetric hits, hit bonus for buildings (+1) removed, damage calculation, capitol destruction | bug / design | Modern for bug parts; capitol destruction opt |
| B24 | Satellites destroyed by bombing or earthquake; satellite size/space table; satellite repair | bug | Modern |
| B25 | Range penalty ignored when attack stats are very high; hit cap of 95 hides penalties | bug | opt (changes combat; the simplified formula is a design choice) |
| B26 | Hyper-Advanced level 1 cost; research clamp; research lost on breakthrough/find | bug | opt |
| B27 | War-leader combat level bugs (after refit, build turn, strategic combat) | bug | Modern |
| B28 | tech #56 computer cannot be demanded/traded; stolen tech not applied until new colony | bug | Modern |
| B29 | Strategic (auto-resolved) combat: outposts destroyed though defender wins; hard-shield and weapon-damage mismatches; tech tree | bug | Modern |
| B30 | tech #98 and Subspace Teleporter/tech #280 range mismatches vs descriptions | bug | Modern |
| B31 | Travel distance/ETA wrong in some cases; tech #182 redirection speed; black-hole fleet loss through gates | bug | Modern |
| B32 | Score calculation with modded picks; graph smoothing flattening early population graphs; cheat warning lost | bug | Modern |
| B33 | Fighters: strike point-blank first, chase unrelated friendly ships, lose bays when a partial squadron docks, wrong counts after docking, tech #525 keep ammo vs missiles, vanish in the seeking phase; helmsman and ordnance now apply; the +1 beam-fighter damage clip. Switches: `fighter_beam_no_plus_one`, `fighter_uses_pd`, `tech_426_can_scramble`, `fighter_shots` | bug | Modern (switches opt) |
| B34 | Retreat bugs: ships vanish, tractored/immobile ship retreats, retreat order (all after weapon recharge), tech #381 vs retreat ordered the turn before | bug | Modern |
| B35 | Missile handling: facing away from target, lingering alerts, alerts from in-place rotation, nullifier pulls missiles, stack merge rule (`missile_glue_old`, `missiles_initiative`), stacks up to 99 (was 30), spread over slots | bug / design | Modern; merge rule opt |
| B36 | Destroyed weapon: shot lost at once, shots capped to working weapons; combat repair restores weapons and recharges the shield; special at exactly 0 HP became unbreakable; repaired specials resume | bug | Modern |
| B37 | Leader skills: Telepath level bonus, ordinary Assassin did nothing, Navigator display; Telepath (not Assassin) protects colonies from mind control; telepath re-capture (`mind_reader_multiple_capture`) | bug | Modern |
| B38 | Bomb and A-M Rocket hit points taken wrongly from the missile table; Spherical vs flyers; Interceptor tactical values (`flyer_hit_points`) | bug | Modern |
| B39 | Weapon arcs of Avenger/race 13 bombs (forward instead of 360); race 13 hull class 4 8th slot; race 13 fighters on defensive hull class 2/hull class 4; offensive hull class 4 gets fighters; race 13 costs/limits lost on reload | bug | Modern |
| B40 | Monster bugs: no rollback vs identical monsters, Amoeba leaves when target dies / ignores AI colonies, hyperspace flux check, missing GNN reports, cloned-monster desync | bug | Modern |
| B41 | Planet bugs: terraform vs arrivals, tech #343 damaged the planetary array, wrong food on Water-dweller/generated planets, gas-giant tech #343 shown barren, Food Replicator negative production | bug | Modern |
| B42 | Pirates seized negative money; Orion tech list incomplete; techs from surrender stop at #83; blank scrap popups; tech listed twice; shield tech from scrapped ships; leader record 65 granting "no tech" | bug | Modern; `loknar_gives_no_tech` opt |
| B43 | Build requirements: human needs tech #249 to build spies; Capitol needs its tech; heavy mod on beams without it in autodesign; tech #123 button trigger | bug | Modern |
| B44 | Build queue: buying on blockaded colony, prepend pushing a bought item, instant refit with full queue, multiple repeats, repeat+android freeze, auto-scrap scrapping too much, autobuild recalculation, undo buy | bug | Modern |
| B45 | Diplomacy events dead (blunder, marriage); relation overflow; human-human tech trade ignored AI decisions; tech #56 (B28) | bug | Modern |
| B46 | Display errors: pollution-proof maintenance, race money/food bonus, ship defense -20 shown as -19, Ship Defense trait ignored in combat, heavy-G light-G production text, planet icons for tiny toxic/radiated/barren swapped, shield table cost/space labels swapped | bug | Modern |
| B47 | Marines/troops: equal marine and armor limits with/without Barracks; last unit of Underground colony died at max; marines above ship capacity (killed at capture vs kept, `kill_excess_marines_after_capture`); transport disband rule | bug | Modern |
| B48 | End of combat: ends if losing side has no missiles/planet or the rest is on AUTO/AI; ships without shots no longer auto-done; comet destroyed at 100%; strategic quick-win check | design / bug | Modern |
| B49 | tech #182: lost in black hole, redirect speed, nebulae (`tech_182_pass_nebula`), a tech #135 portal once per system, other player's portal use forbidden | bug | Modern |
| B50 | Orbiting fleets wake up on tech #98 built/removed, Fighter Garrison built, satellite/defense destroyed or sold (not on planetary shield) | bug | Modern |
| B51 | Galactic Lore revealed planet defenses; "no enemy presence" filter; artifact status display; fleet-tooltip detection giveaways | bug | Modern |
| B52 | tech #257 fires whole slot at once (classic restored); multiple tech #113/Stellar in one slot fire one by one; Stellar/tech #113 self-destruct vs AI | bug | Modern |
| B53 | Design bugs: designs too large to build allowed; 6th slot corruption at 500 ships; physics (Laser) auto-updating designs (`no_designs_update_for_laser`); design/clear buttons (`design_button_*`, `clear_button_*`) | bug / QoL | Modern; buttons opt |
| B54 | tech #164 in strategic combat (patched then removed again); multi-phased shield strength lost with destruction; strategic damage columns and weapon pick by strategic damage; hull class 5 strategic cost | bug | Modern |
| B55 | Scanner: modded missile evasion ignored by strategic combat/AI; contact fuel range vs colony visits; tech #87 for cyborgs removed from tree | bug | Modern |

### C. AI changes (14 entries)

| # | Change | Type | Default |
|---|---|---|---|
| C1 | AI combat evaluation: tech #128, Absorber, tech #164, ordnance, nebulae, bombs, tech #475, cloaks (1.50.8) | bug | Modern (AI quality) |
| C2 | AI stalls/freezes: blockaded planets with Fungi, captured missiles, no-shot ships, self-destruct vs tech #113 | bug | Modern |
| C3 | AI auto-retreat when out of ammo removed; AI leaders no longer retreat without ammo | design | opt |
| C4 | AI colony bases and better ship design tables, research order (improved mod) | design | opt |
| C5 | AI difficulty bonuses (growth, production, income, spy, troops) configurable; hard/impossible race variants 4 and 5 | design | opt |
| C6 | AI surrender delay configurable (default turn 150); map knowledge transferred on surrender | design | opt |
| C7 | Alternate diplomacy patience counters; erratic diplomacy via human tech trade ignoring AI decisions | design | opt |
| C8 | AI ion cannon vs planets knowledge; AI double tech #103 bonus bug | bug | Modern |
| C9 | AI research steering: `ai_hypertech_threshold`, `ai_tech_prio` (2 fields and 2 techs researched earlier) | design | opt |
| C10 | AI ship design: chances of tech #113/Stellar ships (`ai_ship_design_tech_113_chance`, `ai_ship_design_stellar_chance`), colony bases before drive tech (`ai_builds_colony_bases_prewarp`), planet valuation (`ai_planet_value`), build scores (`building_score`) | design | opt |
| C11 | AI personality chances (`race_personality`), race variants (`ai_race_variants`), race 13 offensive crews elite (`elite_offensive_ants`) | design | opt |
| C12 | AI difficulty tables for growth, food, production, research, money (`ai_productivity_bonus`, `ai_income_bonus`, and per-stat tables) | design | opt |
| C13 | AI boarding illegal targets, extra boarding with initiative 2.0, AI/AUTO colony scoring, Absorber damage estimate | bug | Modern |
| C14 | AI strength estimates for modded satellites, missile bases, fighter garrisons (tech #114 count) and tech #164; AI vs tech #113 ships | bug | Modern |

### D. Balance, design and parameter groups (41 entries)

| # | Change | Type | Default |
|---|---|---|---|
| D1 | Post-Warp tech age start (all techs up to 250 RP, no tech #149 by default) (1.40) | design | opt (start option) |
| D2 | Cluster galaxy size (denser star map) (1.40) | design | opt |
| D3 | Home systems with extra colonizable planets, food world within 6 parsecs, 3 planets minimum (1.40, 1.50.9) | design | opt |
| D4 | Race pick valuation changed (-12/+10 range) in improved mod; `/picks` 10-14 points | design | opt |
| D5 | Housing removed plus +150% growth (`/nohousing`) | design | opt |
| D6 | All androids available at start (`/droids`) | design | opt |
| D7 | No Orion/Guardian, wormholes, black holes, nebulae, unguarded splinters (switches) | design | opt |
| D8 | Stronger neighbour planet (`/minstart /hugestart /richstart /goodstart`) | design | opt |
| D9 | Ship initiative 2.0 on by default; defensive fire off with initiative | design | opt |
| D10 | Weapon retuning in improved mod: tech #204 and Merculite damage lower, beam range penalties reduced, satellites +10 attack, defender bonus at starbase, tractor counts per size class | design | opt |
| D11 | Missile movement at end of combat turn; stacks from different turns not merged; missile space/cost separate | design | opt |
| D12 | Commando bonus on defence x2.5; ground defence armour multiplier; marine kill rules | design | opt |
| D13 | Research carry-over above double cost; fixed breakthrough costs | design | opt |
| D14 | Tactics leaders changed (leader record 24, leader record 36, leader record 25) in improved mod | design | opt |
| D15 | Toxic worlds become barren via tech #235; artificial planets from gas giants always barren | design | opt |
| D16 | Scrap value 50% instead of 25%; refit cost alternative formula; freighter cash bonus (default 0 vs classic 5) | design | opt |
| D17 | Satellite/defense rework: satellite space +40% (compensation later 33.3%), tech #216 +50% (`battery_hv_space` 225 to 338, `battery_pd_space` 75 to 112), mods cost space, arc costs, `satellite_space_allocation`, `defenses_allowed_mods`, satellite missile distribution | design | opt |
| D18 | Satellite class and powers: `satellite_size_class_plus_one`, `satellite_ship_class`, `satellite_capture`, `satellite_uses_torpedoes`, `satellite_racial_defense_bonus`, `satellite_war_leader_bonus`, `defensive_range_bonus`, `tech_139_multiplier` | design | opt |
| D19 | Planet combat techs: `planet_damper`, `planet_hef`, `planet_analyzer`, `planet_achilles`, `planet_rangemaster`, `all_planet_shields_block_bioweapons`, `ground_defense_armor_multiplier`, `civilian_armor`, `bombardment_use_armor_for_buildings` | design | opt |
| D20 | Beam formula switches: `simplified_beam_formula`, `hit_threshold_fixed_value`, `ranged_to_hit_penalty`, `ranged_damage_penalty`, `2x_range_accuracy_penalty`, `2x_range_damage_penalty`, `tech_417_dissipation`, `tech_223_dissipation_step` | design | opt |
| D21 | Weapon geometry and speed: `weapon_range`, `spherical_range_to_ship`, `spherical_range_to_missile`, `speed_base`, `speed_fast_bonus`, `tech_416_apply_speed_base`, `tech_103_speed_bonus`, `td_ftl_bonus`, `td_combat_speed_bonus`, `minimum_combat_speed`, `tech_108_speed_bonus` | design | opt |
| D22 | Missile volleys and bases: `missile_ammo_x2`, `missile_space_and_cost`, `missile_x3_shot`, `tech_321_space`, `tech_321_ammo`, `garrison_slots`, `garrison_*`, ammo bases | design | opt |
| D23 | Specials tuning: `tech_128_ratio`, `absorber_damage_reduction`, `absorber_keep_charge`, `tech_185_ratio`, `tech_185_mode`, `megafluxers_*`, `analyzer_bonus`, `esd_bonus`, `mount_dmg`, `tech_236_strength`, `compressor_per_size_class_damage`, `tech_260_range`, `round_teleporter`, `tech_280_range`, `repair_rate`, `systems_repair_percent`, `tech_164_damage_reduction`, `shield_recharge_rate`, `tech_195_bonus` | design | opt |
| D24 | Cloaks and stealth: `recloak_next_turn`, `rephase_cloak_next_turn`, `non_ics_tech_209_mode`, `tech_121_missile_defense`, `tech_255_beam_defense`, `stealth_no_size_penalty`, `stealth_bonus`, `lander_ship_uses_stealth` | design | opt |
| D25 | Initiative and tactics: `ship_initiative` (replaces strict sequencing), `interactive_combat_stats`, `wait_movement_cost`, `defensive_fire`, `defensive_fire_max_range`, `alternate_defensive_fire`, `non_ics_tractor_and_tech_113`, `continuous_tech_113`, `tractors_to_stop`, `max_combat_turns`, `broken_engine_explodes`; monster moves first on ties | design | opt |
| D26 | Boarding and ground: `board_range`, `board_in_black_hole`, `raid_damage_per_marine`, `raid_items_per_marine`, `marine_kill_damage`, `marine_kill_damage_blocker`, `damper_kill_ratio`, `troop_type`, `troop_bonus`, `rifle_bonus`, `ground_commando_attacker_x2`, `ground_commando_defender_x5`, `tech_233_explode_chance`, `mind_control_ship_class` | design | opt |
| D27 | Crew and leaders: `crew_data`, `crew_no_turn_xp`, `strategic_xp_bonus`, `leader_data`, `skill_cost`, `skill_cost_commando`, `megawealth_no_double_cost`, `leaders_no_limit`, `leader_war_leader_bonus`, `hire_chance_delay`, `leader_dies_with_no` | design | opt |
| D28 | Spy rules: `n_spies_bonus`, `spy_random_bonus`, `spy_roll_random_success`, `spy_roll_success_threshold`, `spy_govt_bonus`, `spy_tech_bonus`, `spy_mind_reader_bonus`, `tech_283`, `steal_mode`, `spies_can_frame_anyone`; improved formula optional | design | opt |
| D29 | Growth and population: `growth_formula_factor`, `housing_formula_factor`, `housing_no_popagg`, `cloners_growth_bonus`, `growth_rate_bonus`, `microbiotics_and_antidote_cumulative`, `pop_max`, `pop_climate`, `pop_bonus_*`, `send_native`, `send_last_pop`, `max_pop_freighted`, `zero_colony_lost`, `planet_extinction`, `first_pop_to_production`, `new_farmer_food_threshold`, `housing_creates_no_farmers` | design | opt |
| D30 | Economy tables: `food_farmer_base/bonus`, `food_colony_bonus`, `production_*`, `research_*`, `bc_*`, `trade_goods_ratio`, `planet_maintenance`, `morale_bonus`, `android_morale`, `replicator_food_pp/bc`, pollution ratios, `planet_no_pollution_prod` | design | opt |
| D31 | Government tables: `govt_bonus`, `govt_morale_penalty`, `barracks_morale_bonus`, `no_capitol_morale_penalty`, `democracy_gets_psionics_morale`, `federation_no_mixed_races_penalty`, `govt_assimilation_points`, `feudal_affects_freighters` | design | opt |
| D32 | Research rules: `keep_research_on_breakthrough`, `keep_research_on_finds`, `fixed_research_cost`, `no_future_tech_peek`, tech-field costs, `hyper_advanced_tech_field_cost_increment_value`, `tech_mini`, `invasion_tech_chance`, `defeat_orion_reward_tech`, `postwarp_tech_*`, `prewarp_techfield` | design | opt |
| D33 | Costs and command: `misc_costs`, `lander_ship_cost`, `building`, `alternative_refit`, `double_ship_scrap_value`, `freighters_cash_bonus`, hull/armor/shield/computer tables, `command_points`, `ship_command_points_usage`, `landers_size_class`, `transport_ship_extended_range` | design | opt |
| D34 | Starting setup: `starting_condition`, `no_starting_ships`, `starting_outpost_ship`, `initial_building`, `number_of_race_picks`, `race_pick`, `stock_race`, `maximum_Positive_Picks`, `/droids`, `/nohousing` | design | opt |
| D35 | Map generation: `map_generation`, `stars_in_galaxy`, `star_class_chance`, `class_to_*`, `planet_*_chance`, `star_special_chance`, `mapgen` switches (also `-mterraform`, `-mgrav`, `-mmonst`, `-sarti`, `-smarooned`), `wormhole_color` | design | opt |
| D36 | Events: `event_roll`, `event_delay`, `all_events_delay`, `between_events_delay`, `event_duration`, `first_council_delay`, `council_frequency`, `dragon_bribe_bc`, `computer_virus`, `donation_bc`, `pirate_raid`, `nova_minimum_research_per_turn`, `bc_system_discovery`, `force_event_type` | design | opt |
| D37 | Monsters: `monsters_stay_chance`, `monsters_stay`, `eel_spawn_frequency`, `max_eels`, `crystal_keep`, `monster_hit_points`, `monster_drive`, `amoeba_regeneration`; target search range +10% | design | opt |
| D38 | Race 13: `race_13_fleet` table, `race_13_attack_chance_event_luck_divisor`, `impossible_human_attack_chance_multiplier`, `lab_and_lore_against_race_13s`, `ion_affects_race_13s`, `race_13_hull_class_8_space`; tech #280 range back to 3 parsecs | design | opt |
| D39 | Ship systems: `fuel_cells`, `drive`, `ship_communication_range`, `scan_bonus`, `tech_241_research_bonus`, `tech_182_speed_bonus`, `tech_98`, `starbase_special` | design | opt |
| D41 | `/noreport` (diplomacy report button off, tech demands and trades greyed) and `/noscan` (combat scan button off, quick scans stay) (1.40) | design | opt |
| D40 | Improved-mod deltas (README_150i, [S3]): tractors per size 1,2,4,6,8,10; race pick prices (e.g. Feudal -6, Democracy 7, Unification 8, Mind-reader 8); outpost ship 200; missile x2 12 space; tech #476 +50%; tech #208 enabled; Iridium range 8; tech #282 fleet +50; computer prices; tech #241 2,5,10,20,50,100; tech #182 +4; eel cap 6 | design | opt (mod preset) |

### E. Interface and quality of life (24 entries)

| # | Change | Type | Default |
|---|---|---|---|
| E1 | Sixth ship design slot, ALT-AD AI designs | design | Modern |
| E2 | Build queue lists (11 configurable), revert buy, buy 75/50/10% | design | Modern |
| E3 | Faster screen fades, no v-sync, PageUp/Down animation speed | QoL | Modern |
| E4 | Colonies screen: freighted population, extra pop/production info, shortcut for all colonies | QoL | Modern |
| E5 | Tactical combat and ship initiative on by default (1.40b25, 1.50.2) | design | Modern |
| E6 | Combat: wait-all hotkey, no auto-centre option, interactive combat stats, scan button options | QoL | Modern |
| E7 | Food shortage warning, build-queue blocker warnings, outpost prompt option | QoL | Modern |
| E8 | Star distance across black holes, leader XP and tech display, officer in refit popup | QoL | Modern |
| E9 | Enemy Moves option works; popups expire; boarding confirm auto-close | QoL | Modern |
| E10 | History graph includes eliminated empires and freighted pop | QoL | Modern |
| E11 | Turn-0 research not lost; Menlo cheat grants more RP | bug | opt |
| E12 | Tech Review reordered; tractors in weapons category; help text fixes | QoL | Modern |
| E13 | Race screen shows more than 11 traits; labels for non-English text | QoL | Modern |
| E14 | Hyperspace beast and portal icons shown on main screen | QoL | Modern |
| E15 | Separate SFX/music volume; detection-giveaway fixes (fleet tooltip, summary) | QoL / bug | Modern |
| E16 | Build list display: `prod_format`, `font_color_group`, trade goods/housing junk text removed, bought production shown, repeat info | QoL | Modern |
| E17 | Interface parameters: `disable_vsync`, `screen_fade_speed`, `scroll_interval`, `no_graph_smoothing`, `no_center_on_next_ship`, `confirm_battle_message_timeout`, `auto_close_board_result_popup`, `anim_speed_cloak`, `print_research_value`, `rebel_display`, `tech_422_list_damage`, `tech_111_list_damage`, `warn_blockers`, `no_outpost_prompt`, `no_initial_tech_prompt`, `loaded_config_prompt` | QoL | Modern |
| E18 | Fleets/Leaders/Colonies screen fixes: filters, colors, scrolling crashes, leader XP display, freighted pop info, SHIFT-key meaning, scrollbar | QoL / bug | Modern |
| E19 | Hotkeys and shortcuts: PageUp/Down animation speed, Alt+x on all colonies, `h` wait-all, undo buy | QoL | Modern |
| E20 | Start-of-turn report order, GNN news fixes, popup timeouts (about 1 hour), "nooo" shout rules (`leader_dies_with_no`) | QoL | Modern |
| E21 | Language support: five languages, label templates, custom LBX paths per language | n/a | n/a (remake localisation concept) |
| E22 | Sound: sound off in super-fast combat, separate SFX volume | QoL | Modern |
| E23 | Escape on the Custom Race screen no longer leaves "Last Race" shown instead of "Custom" in race selection (1.40) | bug | n/a |
| E24 | Design dock missile default is the x2 rack instead of x5 (1.40b25); build-queue warnings for housing/trade goods/repeat above a product are off when auto-delete is off (b25f) | QoL | Modern |

### F. Multiplayer (10 entries)

| # | Change | Type | Default |
|---|---|---|---|
| F1 | Desync fixes: tech field, mutation, zero-marine raid, shuttle capture, monster rollback, dismissed leader, tech #98 | bug | Modern |
| F2 | Host broadcasts config and mods; clients need no switches | design | n/a (remake's own protocol) |
| F3 | Cluster galaxy in multiplayer; hotseat GNN reports for all players | bug / design | Modern |
| F4 | Large-fleet combat freeze/overflow over 99 ships | bug | Modern |
| F5 | Feudal cost fix makes feudal playable online | bug | Modern |
| F6 | Strict combat sequencing (turn order forced), end-of-turn wait kept in hotseat | design | opt |
| F7 | Removed TEN/modem buttons, "Last Race" button (1.40) | design | n/a |
| F8 | Config stored in saves and restored on load; interface parameters synced; hotseat allows config reload and Alt+x | design | Modern |
| F9 | Network combat: AI-vs-AI combat during human combat crash, ship captured while rotating desync, tech apps sync on startup, race pick cost sync, dismissed-leader +1 level | bug | Modern |
| F10 | tech #98 desync, tractor crash in big battles, over 127 ships overflow (see F4) | bug | Modern |

### G. New features and mods (16 entries)

| # | Change | Type | Default |
|---|---|---|---|
| G1 | Config files for most rules, per-save config | design | Modern (as game options) |
| G2 | Integrated map generator with mirror, spiral and "good start" maps | design | Modern |
| G3 | Lua scripting and reports (miniaturisation, advisor) | design | opt (later, scripting design) |
| G4 | Mod selection (improved, ICE, VDC, melee, v1.2, techtree mods) | design | opt |
| G5 | Random number of opponents (1-7 single, 0-6 multi) | design | Modern |
| G6 | Custom names for weapons, armour, techs; more LBX paths | design | opt |
| G7 | Spy options: steal mode, frame anyone | design | opt |
| G8 | Boarding/raid parameters, boarding forbid, Stealth as cloak | design | opt |
| G9 | Event frequency, race 13 pacing and strength, council timing | design | opt |
| G10 | Monsters: stay chance, eel spawn, Crystal keeps captures | design | opt |
| G11 | Starting conditions: no starting ships, extra outpost ship, starting population | design | opt |
| G12 | Cheat state not persisting across games; save editor ecosystem (Corion2, savegame editor) | n/a | n/a |
| G13 | Lua scripting API (reports for pop in transit, spying, exploration, tech differential, ship damage; map generation scripts; pre-game scripts to randomise picks/techs) | design | opt (scripting design) |
| G14 | Config tooling: include/stop commands, relative paths, string and accumulative parameters, JSON parameter description, `/extract`, in-game reload | design | Modern (options file) |
| G15 | Cheat codes of 1.40 FAQ (research all, add 1000 BC, finish research or production, show score, unlock buildings, omni picks); `menlo_research_points`; cheats disabled in multiplayer | design | opt |
| G16 | Mods and maps released as separate bundles: ICE versions 16 to 35, VDC series, Melee, Version 1.2, GoodMap sets, mirror and spiral maps, Randomize Tech mod, PICKS.CFG | design | opt |

Counts (third pass, 2026-12-13): A 11, B 55, C 14, D 41, E 24, F 10, G 16 (total 171; second pass: 167; first pass: A 10, B 32, C 8, D 16, E 15, F 7, G 12 = 100). Each entry groups several changelog lines. In group D every entry that names `parameters` is a switch family; the remake offers these as options on top of 1.31 rules. Switch names for older entries: B7 `keep_research_on_breakthrough`; B9 `max_pop_freighted`, `zero_colony_lost`; B10/G7 `n_spies_bonus` and related spy keys (D28); B14 `tech_185_mode`, `tech_223_dissipation_step`; B18/B21 `recloak_next_turn`, `non_ics_tractor_and_tech_113`; B23 `capitol_can_be_bombed`; B25 `simplified_beam_formula`; B26 `keep_research_on_finds`; B4 `continuous_tech_113`; B17 `board_in_black_hole`, `kill_excess_marines_after_capture`; C3 `combat_ships_without_ammo_stay`, `human_player_fleet_auto_retreat`; C6 `ai_surrender_delay`; C7 `alternate_diplomacy`; D1 `postwarp_tech_*`; D4 `number_of_race_picks`; D5/D6/D7 `/nohousing /droids /noorion /nowh /nobh /nonebula /nosplint`; D8 `/minstart /hugestart /richstart /goodstart`; D9 `ship_initiative`, `defensive_fire`; D12 `ground_commando_*`; D13 `fixed_research_cost`; D15 `terraform_toxic_building`; D16 `double_ship_scrap_value`, `alternative_refit`, `freighters_cash_bonus`; E5 `ship_initiative`; E11 `menlo_research_points`; G5 random AI count (new-game option); G9 events (D36); G10 monsters (D37); G11 `no_starting_ships`, `starting_outpost_ship`, `starting_condition`.

## 5. RE hypotheses from the manual and changelogs (to verify in the running 1.31)

The lines from 5.1 on are **community claims** from the MOO2 1.50 Project manual and reference [S3], the changelogs [S2] and
the 1.40 FAQ [S4]; they describe the classic rules as the patch authors reverse engineered them. Numbers and order of
operations are kept, wording is ours. "Verify" says how to test in 1.31 (DOSBox REST API memory scan, saves, a staged
combat or a fixed seed). Where the manual mentions that 1.50 changes a rule, the classic value is the one we want.

### 5.0 What our own checks say (2026-12-24)

*Confirmed* = the rule stands in the named document and is verified there (routine oracle, recorded turns or the running game); the claim was compared with it by reading. No look at the patches was taken for it.

| # | Result | Where |
|---|---|---|
| H1 | confirmed, but n = 0 does not give 1: it stops the program with a division by zero | [`rng.md`](rng.md) |
| H2, H3 | confirmed; the leader gives (level + 1) x 10 or x 15 | [`economy.md`](economy.md) "Growth" |
| H4 | the share by race is confirmed; the cap of 127 and what becomes of a forfeited share were not looked at | the same |
| H5 | 42 places confirmed; the 25 in transit were not looked at | [`economy.md`](economy.md) "Inputs" |
| H6 | confirmed, rounded to the nearest, never above 100 % | [`economy.md`](economy.md) "Growth" |
| H7, H8, H9 | confirmed | [`economy.md`](economy.md) "Colony step", "Job output" |
| H10, H11 | confirmed | [`economy.md`](economy.md) 12, 4 and 6; finds: [`fixes-140b23.md`](fixes-140b23.md) 5 |
| H12 | partly: at a breakthrough **all** points are gone, not only those above twice the cost; at most four techs a field is right | [`research.md`](research.md) |
| H13 | confirmed: spies act (step 21) before colonies build (22) and before research (31) | [`turn-sequence.md`](turn-sequence.md) |
| H14 | the 10 % per building and turn is confirmed; the mean lives follow from it and were not counted | [`economy.md`](economy.md) "Empty colony" |
| H15 | not compared | [`advanced-start.md`](advanced-start.md) |
| H16 | confirmed; scrapping brings a quarter | [`ship-design.md`](ship-design.md) 11, [`economy.md`](economy.md) "Deficit sale" |
| H17 | cost and group 1 confirmed; group 2 is 50 %, not 60 %, at level 4 | [`ship-design.md`](ship-design.md) 2 |
| H18 to H30, H32, H34 | see | [`combat.md`](combat.md) 11 |
| H31, H38 | not compared value by value | [`tactical-ai.md`](tactical-ai.md) 13, [`combat.md`](combat.md) 7a |
| H33 | confirmed for the points and the use of the ships; the ranges of scanners and of contact were not compared | [`economy.md`](economy.md) "Empire sums" |
| H35 | ten rounds confirmed; hits = damage / 100 with Tactical Combat, / 40 without; one hit kills one thing, no extra one for buildings was found | [`combat.md`](combat.md) 7h |
| H36 | confirmed, also the 2.5 times of an attacking commando (*verified* oracle 2026-12-24) | [`combat.md`](combat.md) 7c, [`leaders.md`](leaders.md) 9 |
| H37 | 500 ships and 63 spies confirmed; the 99 were not looked at | [`espionage.md`](espionage.md), [`combat.md`](combat.md) 7h |
| H39 | confirmed, but the 63rd spy adds nothing: 62 and 63 both count 41 | [`espionage.md`](espionage.md) 4, 5 |
| H40, H41 | confirmed; the plain hunting skill never works, the better one gives 3 % a level; the free blame of the event-luck pick was not looked at | [`espionage.md`](espionage.md) 3, 5, 9 |
| H42 | confirmed (growth, output per head, money, command points, spies, troops) | [`economy.md`](economy.md), [`espionage.md`](espionage.md) 5, [`combat.md`](combat.md) 7c |
| H43, H45, H49 (weights) | not compared value by value | [`rule-tables.md`](rule-tables.md) 2.1i, [`events.md`](events.md), [`galaxy-generator.md`](galaxy-generator.md) |
| H44 | confirmed for 512, 1000, turn 50, five turns between two events, first council in turn 25 and giving up after turn 150 | [`events.md`](events.md), [`council.md`](council.md), [`diplomacy.md`](diplomacy.md) 6.8 |
| H46 | confirmed for experience, chance, pool and hire price; ship officers earn half the sum of (hull class + 1) only in tactical battles | [`leaders.md`](leaders.md) 3 to 5, [`tactical-ai.md`](tactical-ai.md) 13 |
| H47 | confirmed; the counters wrap at 16 bits | [`council.md`](council.md) 9a |
| H48 | confirmed | [`turn-sequence.md`](turn-sequence.md) "Turn number, history block" |
| H49 (stars) | 20, 36, 54 and **71**: 1.31 does make 71, the fault with 54 is not in it | [`galaxy-generator.md`](galaxy-generator.md) |
| H50 | confirmed; a ship gets no more than 500 points from the yearly growth | [`turn-sequence.md`](turn-sequence.md) 8 |
| H51 | the faults we met stand in [`original-bugs.md`](original-bugs.md); a list line by line was not made | |
| H52 | 30 units a parsec and two command points a colony confirmed; the others were not looked at | [`fleet-movement.md`](fleet-movement.md), [`economy.md`](economy.md) |
| H53 | trait values, governments and the price of freighters (half of the used ones, rounded down) confirmed; the rest was not looked at | [`economy.md`](economy.md) |

### 5.1 Random numbers

| # | Claim | Where | Verify |
|---|---|---|---|
| H1 | Random(n) returns 1..n; n = 0 returns 1. Step = 2^32 / n (integer division). Loop: seed = 1103515245 * seed + 12345 (32-bit); accept when seed < step * n, result = seed / step + 1, else draw again (rejection, no modulo bias). Seed comes from the clock at new game unless `/seed=` is given | RNG routine | find the multiplier 0x41C64E6D in code, log seed over a draw, check same `/seed` gives the same galaxy |

### 5.2 Population, food, production, research, money

| # | Claim | Where | Verify |
|---|---|---|---|
| H2 | Base growth per race a = trunc(sqrt(2000 * POPRACE * (POPMAX - POPAGG) / POPMAX)), POPRACE = that race's pop on the planet (thousands), POPAGG = all pop, POPMAX = planet max | colony turn | single colony, read pop (units of 1000) over turns |
| H3 | Multiplier b = (100 + g + r + i + t + l + e + h) / 100: g general (0), r race (-50, +100), i AI difficulty (0..4), t tech (tech #190 +25, tech #276 +50, not cumulative), l leader (best medicine only), e event (Boom +100, Plague -200), h housing = 40 * PROD / POPAGG. Result = trunc(a * b), then the cloner bonus is added | growth | compare with and without each factor |
| H4 | tech #122 adds up to 100 (cap 127) in thousands, split by race share c = 100 * POPRACE / POPAGG; a race that cannot grow forfeits its share. Plague at max pop loses nothing because growth is zero there | growth | colony with two races |
| H5 | Population cap 42 per planet (array limit); freighted pop at most 25 in transit; fractional pop is in hundreds-of-thousands steps | colony struct | 43rd pop test on a huge Gaia planet with all bonuses |
| H6 | Max pop = size base 5/10/15/20/25 (tiny..huge) times climate percent (toxic, radiated, barren, desert, tundra, ocean 25%; swamp 40, arid 60, terran 80, gaia 100), plus Biosphere +2, tech #86 +5, Underground 2/4/6/8/10 by size, Pollution-proof +25% | planet info | read max pop on staged planets |
| H7 | Food per farmer in half-food units: base by climate 0 (toxic/radiated/barren), 2 (desert/tundra/arid), 4 (ocean/swamp/terran), 6 (gaia); bonuses tech #245 2, Fungi 2, tech #341 4, tech #101 2, natives 4, android farmer 6; colony-wide Hydroponic 2, the underground-farming building 4. Race pick food values -1/+2/+4 mean -1/2, +1, +2 | food calc | colony food report |
| H8 | Output per worker by mineral class 1/2/3/5/8 (ultra poor..ultra rich); worker bonuses tech #302 +1, Robo Miner +2, Deep Core +3, tech #235 +1, Astro Univ +1, Android +3, Microlite +1; colony-wide factory bonuses 5/10/15 and variants | production | staged colony |
| H9 | Scientist base 3 plus Artifacts 2, Orion 5, Research Lab 1, tech #325 2, tech #159 3, Astro Univ 1, android 3, tech #167 1; colony-wide Lab 5, tech #325 10, Cybernet 15, tech #104 30 | research calc | colony report |
| H10 | Money: Gold 5 and Gems 10 per pop, Spaceport +50%, tech #324 +100%, tech #313 +50%, trade goods convert 50% of production (100% Trade-master), discovery BC: space debris 50, pirate cache 100 | money calc | treasury delta |
| H11 | Government and race multipliers in the data are x5 percent (research 10 = +50%); morale: Holo +4, tech #224 +6, Psionics +2, VR +4 (x5%); pollution left after Processor 50%, tech #102 25% | data tables | check units in tables |
| H12 | Research: points above twice the tech cost are lost (classic); RP are zeroed if the tech comes from another source; breakthrough cost is random; research counters clamp at 32,767 and a field cost above 65,535 misbehaves; each field holds at most 4 techs | research | save-edit and staged field |
| H13 | Turn order: new spies and spy tech do not count the turn they appear; spy resolution comes before breakthroughs and building; building and spy maintenance start the turn after completion (trade-goods and buildings gave free cash before) | turn processing | log phases in one turn |
| H14 | Ghost colony (zero pop): 10% chance per building per turn that a building is destroyed; no buildings and no inbound colonists = lost at once; expected life 10 turns with 1 building, 14.7 with 2, 17.9 with 3, 20.3 with 4, 22.2 with 5, 42.8 with 48 | colony turn | Monte Carlo against the game |
| H15 | Buildings allowed at start of a new colony: 3/5/9 by tech age; building count limited to 2/3 of pop rounded up (Capitol excluded) | colony init | new colony |
| H16 | Refit cost = max(2 * cost delta, quarter of hull cost) rounded down; scrap value is 25% of cost (50% with the option); freighter cash on build 5 BC | cost code | refit screen vs formula |
| H17 | Miniaturization cost percent L0..L5 = 100/75/55/40/30/25; size percent group 1: 1000/800/650/500/350/250; group 2: 1000/800/700/600/600/400; group 3 never shrinks (tech #275, tech #103, Bays, tech #139, tech #165) | tech/miniaturization | design screen |

### 5.3 Combat: hit chance and damage

| # | Claim | Where | Verify |
|---|---|---|---|
| H18 | Beam hit (classic): hit with maximum damage if Random(100) > 95, or if BA + computer - attack-factor mods - BD >= 99; otherwise hit if Random(100) + BA + computer - AF - BD >= threshold, threshold = min(40 + range penalty - PD bonus, 95). Mauler, tech #143 and tech #257 always hit (tech #136 blocks the first two). 1.50 simplified variant subtracts the range penalty from the sum and uses 40 | combat to-hit | stage duels, count hit rates vs predicted |
| H19 | Range penalty by range band 0..8 = 0, 0, 10, 20, 30, 40, 55, 70, 85, one band = 3 squares (band 1 = 1-3, 2 = 4-6 ... 8 = 22-24); PD counts doubled distance; Heavy mount halves distance first (bands of 6 squares starting 0-3); tech #220 keeps a built-in doubled penalty; the 2x mod doubles it | to-hit | measure at fixed ranges |
| H20 | Damage dissipation by band (percent of base): 100, 90, 80, 70, 60, 50, 40, 35 for bands 0-7 (band 8 not listed); rounds to nearest, minimum 1; non-dissipating weapons (tech #187, Gauss, Disrupter) are unaffected | damage code | tech #130 50-100 should show 45-90 at 1-3 squares |
| H21 | Variable damage: min + (max - min + 1) * A / B, capped at max, with A = min(Random(100) + BA + CO - AF - BD, 100) - threshold, B = 100 - threshold; Heavy, PD, HEF, Ordnance are additive percent of base: base * (100 + Hv + HEF - PD - range penalty)% ; ship-beam Ordnance rounds to nearest, fighter/missile beams truncate | damage code | histogram |
| H22 | Beam attack = computer + tech #109 + crew + leaders + race; fleet-wide defender bonus hull class 7 +10, hull class 8 +20; PD mount +25, Co mod +25, AF mod -20; beam defense = 5 * combat speed + systems + crew + leaders + race, immobile and bases -20; Stabilizer +50, Nullifier +100, Cloak and Phasing +80 while cloaked, tech #209 lasts 10 rounds | combat stats | combat info screen |
| H23 | Missile defense = 5 * speed + bonus, speed = 12 + 2*(FTL-1) + 4 (fast mod); bonus Nuclear -10, Merculite +15, Pulson +40, Zeon +70; fighter defense = 5 * speed + racial + pilot, base speeds Interceptor 10, Shuttle 6, Bomber 8, Heavy 8 | missile calc | stage missile |
| H24 | Missile jam check per warhead: chance = target evasion - best scanner of the attacker (Space 0, Tachyon 20, Neutron 40, Sensors 70 subtracted), halved if the missile has tech #476; evasion sources ECM 70, Multi-Wave 100, Wide Area 130 (not cumulative), Stabilizer 25, Nullifier 50, Ship Defense trait -20/+25/+50, crew Regular 7, Veteran 15, Elite 25, Ultra 37, helmsman half his level. Example in manual: ((70+25-20+7+5)-20)/2 = 33% | missile resolve | many launches |
| H25 | tech #430: hits when Random(100) < 70 - (floor((range + 2) * 10 / 3) - 1) with ranges in 3-square units; quoted table 64, 60, 57, 54, 50, 47, 44 % for 0..6; max range 15 squares; each rocket kills one missile of a stack | AMR code | counts at ranges |
| H26 | Spherical weapons (Pulsar 2-24, tech #441, tech #248 4-32, engine explosion): radius 6/6/4/6 squares measured to target edge; ships take size class + 1 extra rolls (summed, 1s rerolled); flyers destroyed if summed damage * 25 / HP >= Random(100); fighters evade 50%; explosion damage = 5 * max engine HP (x3 with tech #233, detonation chance 6) | special weapon code | staged battle |
| H27 | Defenses: tech #185 kills 50% of missiles/fighters (classic distribution is skewed toward 1/3, uniform fixes it) before tech #475 split; tech #128 leaves 25% damage and 1/3 of transporters survive; tech #136 30% miss (classic 29% vs missiles, 70% vs absorber shots); tech #121 missile miss 50% (classic 49%); tech #143 cuts damage by 25% before shields/damper, stores up to 32,767 (overflow bug near 30k), range 21 (24 in 1.50); tech #164 subtract 3; shields regenerate 30%, Capacitor 100%, Multi-Phased +50%; systems repair at 50% of structure rate | specials | each in a duel |
| H28 | Armor/shield special rules: AP ignores regular armor, SP regular shields, Ion ignores armor and structure (useless vs monsters, race 13, planets), ESD adds structure damage after shields, Emission Guidance hits drive first, Achilles ignores armor, Gyro/Compressor ignore shields and armor, Tractor/tech #113/Stasis ignore all; tech #236 always hits and keeps ESD/ION/MAR | damage routing | per weapon |
| H29 | Initiative: classic = trunc(beam attack / 10) + speed; ties by crew presence, crew level, combat-only class, ship id, XP, overmap id (planets last). 1.50 initiative = beam attack + speed * 10. Defender's fleet gets +10 BA and initiative from a hull class 6 | combat sequence | stage two fleets |
| H30 | Tractors needed to stop a ship by size class 1..6; tech #113 holds a ship for two turns and destroys it at the end of turn 2; tech #98 damage ranges 160-560 classic with hit chance by class 20/30/40/50/80/100% | specials | staged |
| H31 | Satellites: hull class 6 400 space split 26/13/12/49 percent (Hv / normal / PD / missiles), missile slot cap 30, computer 5 HP, shield 6 HP, 3 nukes at start, 360 arc +25% (ground +0%); satellite attack +10 | defense setup | planet defense screen |
| H32 | Weapon/special hit points = space / 10 (min 1); weapon HP is pooled per slot; specials +1 | damage assignment | raid result |
| H33 | Command points: start 5, hull class 6 1, hull class 7 2, Fortress 3, Tachyon 1, Subspace 2, Hyperspace 3; per ship class 1..6; Scanner base ranges Space 2, Tachyon 4, Neutron 6, Sensors 9; communications Tachyon 3, Subspace 6, Hyperspace unlimited | empire calc | check values |

### 5.4 Ground combat, raids, bombardment, ships

| # | Claim | Where | Verify |
|---|---|---|---|
| H34 | Raiding: both sides' ground bonus plus Random(100); attacker minus defender: >= +20 gives 50 damage to up to two internal systems (marines each); >= +50 also kills a defender; a defender winning by 50 kills an attacker; defender count irrelevant | boarding | staged raid |
| H35 | Orbital bombardment simulation: remaining ships fire 10 times (ammo for 10 turns), at most 320 bomb hits, beams/torpedoes halved, planet evasion 7%; planet hits: each building 1, stored production 1, each full pop 1, each 100k fraction 1, marine 1, tank 2; bombs 10 attacks (classic 5), fighters 1 (classic 0); a +1 hit for buildings was an undocumented classic bonus; planet sizes 3-4-6-7-8 in the bomb area | bombard code | many bombardments |
| H36 | Troop bonuses in the data: tank +10, militia -10, rebel -20, light-G -10, Underground +10, tech #242 +20, Grav Harness +10, tech #207 +20, tech #227 +10, tech #107 +10; rifles 0/5/10/20/30; commando bonus: resolved in the third pass from the manual: **classic gives attacking commandos 2.5 times their bonus; a defending commando gets plain 1x; 1.50 optionally gives defenders 2.5x as well** (`ground_commando_*` switches; the earlier "x5/x2" reading from switch names is dropped). Manual also says the AI troop bonus is now included in the displayed invasion sum | ground combat | staged invasion |
| H37 | Hard limits: 99 ships per player in tactical combat (smallest class barred), 500 ships total (not counted: starbases, planet defenses, freighters, defensive race 13), 63 spies/agents per opponent | ship arrays | fill the arrays |
| H38 | Engine explosion at ship death, planetary shields: radiation 134/0/5, flux 130/0/10, barrier 129/0/20 table (three columns); tech field combat tech affects damage | planetary shields | read table in code |

### 5.5 Spying, diplomacy, AI

| # | Claim | Where | Verify |
|---|---|---|---|
| H39 | Spy bonus per count: first 5 spies +2 each, next 5 +1 each, then +1 per two spies (spy 11 = 15, 12 = 16, max 41 at 62-63); 63rd got an extra +1 by bug; threshold T: steal 80, steal+frame 90, sabotage 70, sabotage+frame 90; E = T + defense bonus - attack bonus, success if attack roll is 100 or attack roll - defense roll > E; closed form for success chance given in the manual | spy code | statistic over many missions |
| H40 | Spy bonus tables: government (Dictatorship +10, Imperium +15, Democracy/Federation -10, Unification +15), race (Spy -3/+3/+6 picks = -10/+10/+20, Mind-reader +10), tech (tech #197 +10, tech #265 +5, Cyber Security +10, tech #256 +10, Psionics +10, tech #283 0), leaders 2-18; Assassins add 2-18% kill chance per turn before other spy actions; the spy-vs-spy kill roll gives the defender +20 and the attacker +20 on Hide, a spy dies at +-80 | spy | read tables |
| H41 | Spying details: stealing/sabotage needs at least one spy; defense works with 0 agents; framing needs the framed race to lack the tech (unless option); event-luck roll 100 also frames | spy | |
| H42 | AI difficulty bonuses (Tutor/Easy/Average/Hard/Impossible): growth 0/1/2/3/4; food -1/4, 0, 1/4, 1/2, 1; production and research -1/2, 0, 1/2, 1, 2; money 0/0/1/4/1/2/3/4; command deficit BC 12/11/10/9/8; spy -2..+2; troops -2..+2; race 13 marines -4..+4; productivity per pop = value/20, income = value/4 BC per pop | AI bonus code | read bonuses per difficulty |
| H43 | Race 13 attack when 2^coefficient * A >= A + D + Ra + Rd (A offense fleet cost, D defense fleet cost built, Ra/Rd offense/defense resources); timing = tech-age delay + resource update interval; an attack happens when a roll is below turns since the last one; first strike roughly turn 130 (Rocco.40, 2016); difficulty divisor for victim choice /10, /5, 0, x1.5, x3 | Race 13 code | log attacks in long games |
| H44 | Events: all events roll against 512 (event-luck races 1000); no events before turn 50; at least 5 turns between events; anomaly, beast and flux last at least 4 turns plus base 2 with 20% stop chance per turn; council first at turn 25, every 25 turns; AI surrender allowed after turn 150; pirates seize BC; Dragon bribe 500 BC; Computer Virus loses 50 + random 50 percent of research; donation = 20 / 100 / 100 (turn divisor, multiplier, base); Pirate Raid 29 + random 21 percent | event code | long runs |
| H45 | Roaming monsters (Amoeba, Eel, Crystal, Hydra, Dragon) from turn 100: offset starts 30 on both axes plus Random(5) stages each adding Random(30) to X and Y; speed 30 units (1 parsec) per turn; ETA = ceil(distance/30), max 9; stay chance after battle (N-1)/N^2, default N=2 (1/4); Eels breed every ~30 turns, max 4; target search 20 parsecs | monster code | log |
| H46 | Leaders: XP needed 60/150/300/500/1000 for levels 2..6 (6 needs War-leader); colony leaders +1 XP per turn; ship officers earn half the sum of killed ship classes; hire chance Random(0-99) < (turns since last offer + 5 diplomacy-bonus - 10 diplomacy-malus + famous leaders' skills) / (1 + pool size), first 5 turns none; pool = 10 + players + turn/5 (+10 diplomacy-bonus, halved diplomacy-malus); skill cost base 10 (colony) / 30 (ship), Megawealth doubles; tech brought: <1000 RP 10 BC, 1000-4999 RP 30, >=5000 RP 40; tech from invasion chance 125/115/65/55 | leader code | |
| H47 | Score: starting value turns per player (100/120/140/160 by galaxy size) times players, -1 per turn; +1 per pop; +50 per eliminated player; captured colonists 2/1/2-3rds/1-half by size; +3 per tech field (average start 21); Hyper-Advanced I +5; Guardian +100, Antares +250, Council +100; display is 16-bit and wraps at 32,767 | score code | |
| H48 | History graph values: pop 1 each; buildings = cost; fleet hull class 0 20, hull class 1 40, hull class 2 80, hull class 3 160, hull class 4 320, hull class 5 640; tech own research 2 * field cost / (1 + apps), other means 1 * cost / (1 + apps) | graph code | |
| H49 | Galaxy: stars 20/36/54/71 by size (cluster bug gave 54 instead of 71 in classic); map pixel sizes small 506x400 ... huge 1518x1200; one star table weight list for star class, satellites, orbits, minerals, gravity, climate, specials (64/5/3/2/3/2/9/4/3/0/5/0) | map generator | read tables in memory |
| H50 | Crew levels: experience 0/50/150/500/1000 for Green..Ultra Elite; ships gain 1 XP per global turn (classic); strategic combat does not use crew bonus classically | combat | |
| H51 | Bug-level hypotheses kept from the first pass: trade-goods double use, breakthrough after combat, cloak revert for player 0 only, 43rd android, tech #56 not tradable, "Last Race" crashes, annihilation leaves zero-pop planets, tech #185 skew, tech #223 -5 on all webs, Absorber overflow, Time Warp re-cloak, tech #113 vs ship initiative | various | each has a staged test in the changelog entry |
| H53 | Third-pass manual details (pages 100k-200k of the manual read; the economy and diplomacy chapters are not formula-rich): farming trait values -1/2/4 mean -1/2, +1, +2 food; Fungi +1 half-unit; government food/production/research/money values are x5 percent (Unification +10 = +50%, tech #160 +20 = +100%, Democracy research 10 = +50%, Federation 15 = +75%, Feudal -10 = -50%, Confederation -5 = -25%); classic freighter cost 0-3 BC (0.5 BC each, rounded down) plus a fixed 5 BC refund, 1.50 default refund 0; classic auto-scrap scrapped one ship too many; Food Replicator classic could give negative production; at least one food world within 6 parsecs for non-RockEaters (1.50 rule); AI objective thresholds classic SD+25, SD+50, SA+20; Diplomatic Blunder and Marriage events had no effect in classic. No numeric diplomacy formulas (treaty acceptance, tribute, war declaration) exist in the manual, only `alternate_diplomacy` (separate patience counters); those must come from our own RE | manual | |
| H52 | Miscellaneous numbers: timer tick = 1/18 s; 30 map units = 1 parsec; Menlo cheat 9,999 RP (1.31); War-leader +2 command points per colony; Dimension-shift +2 FTL and +4 combat speed; Mind Control needs a hull class 2-class ship | misc | |


## 6. Licence and credit notes

- No licence or terms of use was found for 1.40 or 1.50/1.51; the patchers/tools are not under any stated free licence.
  Do not copy their text, parameter tables, changelogs, scripts or binaries into the repo. Facts about behaviour may be
  re-derived and tested by us.
- Credit (recommended for the remake's credits and docs): the **MOO2 1.50 Project team** (handles Rocco.40, alex.123 and
  named contributors in section 2.2), **Lord Brazen** (1.40 patch, https://lordbrazen.blogspot.com), the OCL/Workshop
  authors listed above.
- Open owner action: ask the project team (Discord/forum, see [S1]) whether they accept the remake offering their ideas as
  options and how they want to be credited; until answered we only reference public facts.

## 7. Parameter overview (1.50 configuration reference [S3], community claims)

The reference lists several hundred parameters, nearly all defaulting to the classic value (the page says its listed
values are the classic defaults; only some entries name 1.31 explicitly). This is the checklist of optional rules for the
remake, grouped by subsystem; "fixed" means the value the improved/fixed setting uses where it differs. Names are the
authors' parameter names; wording is ours.

| Group | Parameters | Controls | Classic default -> fixed value |
|---|---|---|---|
| Mod and interface | `mod_name mod_id mod_class mod_order mod_desc scan_mods build.cfg main.lua`, LBX path overrides | launcher metadata, file overrides | unset |
| Display | `disable_vsync screen_fade_speed wormhole_color no_graph_smoothing scroll_interval anim_speed_cloak no_center_on_next_ship confirm_battle_message_timeout auto_close_board_result_popup print_research_value rebel_display info_lbx_menu prod_format font_color_group` | UI behaviour | vsync on, fade 10 -> 25, graph smoothing on |
| Prompts | `no_initial_tech_prompt no_outpost_prompt warn_blockers loaded_config_prompt keep_eotw_setting` | confirmations | classic prompts |
| Design screen | `design_button_shield design_button_computer clear_button_shield clear_button_computer missile_ammo_x2 tech_422_list_damage tech_111_list_damage` | design buttons | update / classic |
| Scripting | `pregame_script newgame_postprocessor_script` | Lua hooks | none |
| Game rules | `/droids /nohousing /noreport /noscan no_future_tech_peek no_starting_ships starting_outpost_ship starting_condition` | start options | all off; start pop 8, marines 3, BC 50 (values as listed) |
| Research | `keep_research_on_breakthrough keep_research_on_finds fixed_research_cost menlo_research_points defeat_orion_reward_tech loknar_gives_no_tech no_designs_update_for_laser hi_score` | research and scoring | classic losses; menlo 1,000,000 (1.31: 9,999); Orion reward tech 47; score 100/250/100 |
| Economy costs | `alternative_refit double_ship_scrap_value freighters_cash_bonus transport_ship_extended_range first_pop_to_production new_farmer_food_threshold housing_creates_no_farmers multibuild` | refit, scrap, colony setup | 25% scrap -> 50% if on; freighter bonus 5 -> 0 |
| Events and race 13 | `first_council_delay council_frequency ai_surrender_delay all_events_delay between_events_delay event_delay event_roll event_duration monsters_stay_chance monsters_stay eel_spawn_frequency max_eels crystal_keep dragon_bribe_bc computer_virus donation_bc pirate_raid nova_minimum_research_per_turn force_event_type race_13_attack_chance_event_luck_divisor race_13_fleet` | event cadence, monster behaviour, race 13 strikes | council 25/25, surrender 150, events from 50, gap 5, roll 512/1000, stay 1/4, eels 4 |
| Races | `number_of_race_picks race_pick stock_race ai_race_variants ai_race_variant_table race_personality` | pick prices, AI races | max positive 10 and negative -10; 3 variants |
| Population | `pop_max pop_climate pop_bonus_biospheres pop_bonus_tech_86 pop_bonus_underground pop_bonus_pollution_proof growth_rate_bonus microbiotics_and_antidote_cumulative cloners_growth_bonus growth_formula_factor housing_formula_factor housing_no_popagg send_native send_last_pop planet_extinction zero_colony_lost max_pop_freighted` | growth, caps, freight | factors 2000/40, cloners 100, freighted 25, rest off |
| Planets and food | `food_farmer_base food_farmer_bonus food_colony_bonus water_dweller_treats_tundra_as_swamp rock_eater_has_fungi_in_tech_tree terraform_toxic_building weather_control_climate fungi_climate replicator_food_pp replicator_food_bc` | farming rules | toxic stays toxic -> option; replicator 2 PP + 1 BC per food |
| Production, research, money | `production_worker_base production_worker_bonus production_colony_bonus tech_225_ratio tech_102_ratio planet_no_pollution_prod tech_196_coeff research_scientist_bonus research_colony_bonus bc_system_discovery bc_planet_bonus bc_bonus trade_goods_ratio planet_maintenance morale_bonus android_morale` | yield tables | worker base 1/2/3/5/8, pollution 50/25 |
| Government | `govt_bonus feudal_affects_freighters govt_morale_penalty barracks_morale_bonus no_capitol_morale_penalty democracy_gets_psionics_morale federation_no_mixed_races_penalty govt_assimilation_points` | government modifiers | as listed, options off |
| Spies | `spy_govt_bonus spy_mind_reader_bonus spy_tech_bonus tech_283 n_spies_bonus spy_random_bonus spy_roll_random_success spy_roll_success_threshold steal_mode spies_can_frame_anyone` | spy formula | steal 80, sabotage 70, random 100, spies +2x5 +1x5 |
| Buildings and costs | `building lander_ship_cost misc_costs initial_building` | cost tables | colony ship 500, outpost 100, transport 100 |
| Command and ranges | `command_points ship_command_points_usage landers_size_class ship_communication_range scan_bonus stealth_bonus stealth_no_size_penalty lander_ship_uses_stealth` | command, scan, stealth | start 5; scan 2/4/6/9; stealth 500 |
| Combat flow | `max_combat_turns ship_initiative wait_movement_cost interactive_combat_stats defensive_fire defensive_fire_max_range alternate_defensive_fire combat_ships_without_ammo_stay human_player_fleet_auto_retreat capitol_can_be_bombed` | sequencing, retreat | max 50 rounds; initiative follows game setting; DF off with initiative |
| Defenses and hulls | `tech_321_* garrison_* battery_hv_space battery_pd_space ground_defense_armor_multiplier civilian_armor planetary_shield planet_* hull satellite_* defensive_range_bonus tech_139_multiplier tech_98 tech_280_range tech_182_speed_bonus tech_182_pass_nebula` | planet and starbase defense | batteries 225/75 -> 338/112; multiplier 100; interdictor 3 parsecs |
| Ship core | `fuel_cells drive td_ftl_bonus td_combat_speed_bonus tech_103_speed_bonus tech_108_speed_bonus minimum_combat_speed broken_engine_explodes exploding_ship_damage_* armor shield shield_hull_multiplier shield_recharge_rate tech_195_bonus tech_164_damage_reduction computer` | engines, armor, shields | augmented +5; hard shield 3; recharge 3/10 |
| Weapons | `weapon weapon_mod mods_available defenses_allowed_mods missile_space_and_cost missile_x3_shot arc_cost_and_space 2x_range_* esd_bonus planet_non_enveloping ion_affects_race_13s simplified_beam_formula hit_threshold_fixed_value ranged_to_hit_penalty ranged_damage_penalty speed_base speed_fast_bonus tech_416_apply_speed_base flyer_combat_modifier flyer_hit_points missile_initiative missile_glue_old fighter_uses_pd fighter_beam_no_plus_one tech_426_can_scramble fighter_shots weapon_range spherical_range_* tech_417_dissipation tech_223_dissipation_step compressor_per_size_class_damage continuous_tech_113 non_ics_tractor_and_tech_113_mode tech_430_chance_to_hit tractors_to_stop` | weapon stats and formulas | threshold 40; penalties 0,0,10,20,30,40,55,70,85; torpedo decay 5; web minus 5; AMR 70/10/3 |
| Specials | `special combat bonus tables (beam/missile defense) tech_128_ratio absorber_* tech_185_* megafluxers_* recloak_next_turn rephase_cloak_next_turn non_ics_tech_209_mode analyzer_bonus tech_260_range round_teleporter repair_rate systems_repair_percent mount_dmg tech_241_research_bonus lab_and_lore_against_race_13s` | special devices | damper 25, absorber 25, lightning 50 |
| Troops and boarding | `crew_data crew_no_turn_xp strategic_xp_bonus troop_type troop_bonus rifle_bonus board_range board_in_black_hole marine_kill_damage marine_kill_damage_blocker damper_kill_ratio raid_damage_per_marine raid_items_per_marine tech_233_explode_chance mind_reader_multiple_capture kill_excess_marines_after_capture satellite_ship_class mind_control_ship_class invasion_tech_chance ground_commando_*` | crew, ground, raids | raid 50 damage, 2 items; damper 3 |
| Leaders | `leader_war_leader_bonus leaders_no_limit leader_data skill_cost skill_cost_commando megawealth_no_double_cost hire_chance_delay leader_dies_with_no` | leaders | XP 60/150/300/500/1000, 4 per kind |
| Technology | `starting_techfield prewarp_techfield tech_field tech hyper_advanced_tech_field_cost_increment_value ai_hypertech_threshold ai_tech_prio postwarp_tech_* tech_mini` miniaturization | tech tree | hyper advanced step 10000, miniaturization 100/75/55/40/30/25 |
| AI | `ai_ship_design* ai_productivity_bonus ai_income_bonus ai_builds_colony_bases_prewarp ai_planet_value alternate_diplomacy building_score` and AI food/production/research/BC tables | AI tuning | productivity -10..40, income 0..3, design chances 3 (75%) |
| Map generation | `map_generation stars_in_galaxy star_class_chance class_to_num_satellites satellite_orbit_chance orbit_to_satellite_type planet_size_chance class_to_mineral planet_size_to_gravity orbit_to_climate_group climate_chance_* star_special_chance planet_special_chance mapgen` | universe generator | stars 20/36/54/71; map size 506x400 .. 1518x1200 |
| AI ship design tables (defaults, third pass) | `ai_ship_design_*` | 8 design tables (beam+missile x2, hybrid beam/carrier, hybrid beam/missile x5, missile x10, carrier, special device, special weapon 1 and 2), each with 6 hull rows (hull class 0 to hull class 5) and 12 allocation columns (theme/beam/missile/defence special, special weapon, special device, fighters, missiles, heavy beams, beams, point defence, bombs; -1 = unused; units not stated). Emphasis: beam design beams 85 on hull class 0 ships down to 20 on hull class 4/hull class 5 with missiles from hull class 2 up; carrier fighters 45/85 on hull class 0 ships, 30/40 on hull class 5 ships; missile x10 missiles 85 to 40; device and weapon designs 50-20 and 60-30. Defence special 15 on hull class 0 ships, 0 on hull class 2 ships, 15 on hull class 5 ships. `ai_ship_design_tech_113_chance` and `..._stellar_chance` default 3 on a 0-4 scale (0/25/50/75/100%): with the tech a hull class 4/hull class 5 (tech #113) or hull class 5 (Stellar) design may switch to special weapon 1; theme and special lists in tables 1a-1g, 2-6 | scale 0-4, default 3 |
| Race 13 ship designs (defaults, third pass) | `race_13_*`, `elite_offensive_ants` | Defensive and offensive version of hull class 0, hull class 1, hull class 2, hull class 3, hull class 4: hull 0-4, drive 5, armor 6, shield 0, computer 5; defensive ones have ammo -1, offensive 0; weapon slots hull class 0 2+1, hull class 2 5, hull class 3 6, hull class 4 8 with stacks 2-30, two heavy-mount slots and one point-defence slot; the last special slot has average/hard/impossible variants (e.g. 9/21/38 on hull class 2 and hull class 3). Offensive crews veteran by default, elite with `elite_offensive_ants` 1 (defensive always elite). hull class 8 weapon space 1500 (classic 1200 x 1.25, offsets a corrected arc cost), 6 slots, arc 15 mostly, 8 specials. Orion's Guardian: hull 4, no drive, armor 6, shield 3, computer 5, 5 weapon slots (2 heavy), 8 specials. leader record 65's Avenger: hull 3, armor 6, no shield, 6 weapon slots (one with 10 ammo/15 units), 3 specials. Numeric weapon/special codes are not explained on the page; the last ~20k characters of the page (after the Avenger) were not readable | defaults as listed |
| Race 13 and monsters data | `race_13_* guardian avenger event_/system_ amoeba eel crystal hydra dragon monster_hit_points monster_drive amoeba_regeneration race_13_hull_class_8_space system_and_event_amoeba_special` | designs of non-player ships | monster HP 300..2500, drive 2/4/6, fortress space 1500 |

Note: the page documents these as defaults of the classic ruleset; the improved mod (1.50 improved) overrides a subset
(see D40). A machine-readable description of the parameters ships with the pack (JSON, per 1.50.15); do not copy it
into this repo.
