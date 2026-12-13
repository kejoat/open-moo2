# Community patches for Master of Orion II (research, 2026-12-13)

Status: **all statements here are community claims, read from public pages, and are hypotheses. We have not verified
any of them in the running original.** Text is in our own words; item names are short labels, not changelog copies.
No patch binaries were downloaded or run. Where a claim rests on one page only it is marked *single source*; a claim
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

## 4. Change catalogue for the remake

Legend: type **bug** = clearly unintended behaviour, **design** = deliberate change. Default suggestion: **Modern** =
on in Modern mode, **opt** = off, optional, **n/a** = not applicable (tooling, platform, DOS-specific). In Classic mode
nothing is on unless stated. Sources: [S2] changelogs unless stated; 1.40 items marked (1.40). Everything is a community claim.

### A. Crash and stability fixes (10 entries, grouped)

| # | Change | Type | Default |
|---|---|---|---|
| A1 | Crashes/lockups from memory overwrites in two redraw routines; save corruption (1.40) | bug | n/a (implementation bug of the DOS EXE) |
| A2 | Crash on viewing leaders with no ships; crash on mouse-over of scrapped Auto Factory; crash after random/last race screens (1.40, [S4]) | bug | n/a |
| A3 | Crashes in combat: tractor movement, Plasma Torpedo impact, Crystal capture with missiles, Stellar/BHG, bombs, absorber overflow, large fleets, retreat at map edge, monsters on retreat | bug | n/a (remake has no such crashes; the rules behind them are in B) |
| A4 | Crashes in menus/events: undeclared "serendipity" with no field, election rejection, treaty-break request, tech-leader click, Fleets screen without fleets | bug | n/a |
| A5 | Ship-design slot corruption near 500 ships; 99-ship fleet limit overflows | bug | n/a (keep limits as Classic constants) |
| A6 | Divide-by-zero and negative move points for ICS; scrap total overflow; relation change overflow; 16-bit research clamp | bug | Modern: widen; Classic: keep wrap (see RE hypotheses) |
| A7 | Memory corruption on new game; autosave before combat (single player autosaves each turn) | bug / QoL | Modern |
| A8 | Hang with tractored ship at combat end; stall on stasis ships; Z-mode explosion stall | bug | n/a |
| A9 | Localisation crashes (Italian text file, German treaty request) | bug | n/a |
| A10 | Startup problems in pure DOS or particular DOSBox settings; VESA false message (1.40) | bug | n/a |

### B. Rule bug fixes (32 entries)

| # | Change | Type | Default |
|---|---|---|---|
| B1 | Trade goods plus a buildable item in one turn gave free cash; cancelling a bought repeat item turned money into production; buildings/spies gave free cash; same exploit via auto-build (1.40 / 1.50.3) | bug | Modern |
| B2 | Colony/outpost ships not consumed on landing (1.40) | bug | Modern |
| B3 | Stealth, cloaking, phasing ships visible on the galaxy map; phasing cloak reverting only for player 0 (1.40) | bug | Modern |
| B4 | Black Hole Generator did not destroy ships under ship initiative; simultaneous BHGs, continuous option | bug | Modern |
| B5 | Artifact planet research bonus lost in LAN; "arti" and system specials given to only one of two arrivals (1.40) | bug | Modern |
| B6 | Evolutionary Mutation allowed changing locked picks; Uncreative lost techs in grey fields | bug | Modern |
| B7 | Tech breakthrough now happens before combat (side effect of B1) | bug | opt |
| B8 | Population cap at 42 and "43rd android" bug; zero-population planets that cannot be invaded (annihilation); androids overpopulating | bug | Modern |
| B9 | Freighted colonists limits and info; zero colony lost while colonists are inbound (reverted to classic in 1.50.15) | bug | opt |
| B10 | Spy formula: threshold below 60, 63rd spy bonus, framing; spy placement exploit | bug | Modern (formula as option) |
| B11 | Feudal ship cost and refit cost discrepancies; refit possible without Cold Fusion | bug | Modern |
| B12 | Productivity not updated after selling a building; building bonuses missing for some workers ("soils") | bug | Modern |
| B13 | Plasma Torpedo dissipation on impact and at launch with initiative | bug | Modern |
| B14 | Lightning Field roll bias; Plasma Web dissipation step | bug | opt (affects balance) |
| B15 | Energy Absorber: overflow, miss chance, range, stored-damage cap | bug | Modern |
| B16 | Defensive Fire range/stale-state/retreat bugs; auto-fire of PD and anti-missile weapons | bug | Modern |
| B17 | Boarding: marines above capacity, boarding in stasis, boarding in black hole, raid destroying last system, captured ship states | bug | Modern |
| B18 | Time Warp Facilitator: ships re-cloak in the same round they fire and become untouchable (1.40 list); turn structure | bug | Modern |
| B19 | Stasis field interactions (jammers, tractors, BHG, recharge) | bug | Modern |
| B20 | Cloak interplay: different cloaks together, broken cloak, Stealth Field exclusive with other cloaks | bug | Modern |
| B21 | Tractor and BHG immobilise only at start of next round (1.40 list); tractors vs phasing cloak | bug | opt |
| B22 | Ghost colonies: bombed/captured/died with inbound colonists | bug | Modern |
| B23 | Orbital bombardment: symmetric hits, hit bonus for buildings (+1) removed, damage calculation, capitol destruction | bug / design | Modern for bug parts; capitol destruction opt |
| B24 | Satellites destroyed by bombing or earthquake; satellite size/space table; satellite repair | bug | Modern |
| B25 | Range penalty ignored when attack stats are very high; hit cap of 95 hides penalties | bug | opt (changes combat; the simplified formula is a design choice) |
| B26 | Hyper-Advanced level 1 cost; research clamp; research lost on breakthrough/find | bug | opt |
| B27 | Warlord combat level bugs (after refit, build turn, strategic combat) | bug | Modern |
| B28 | Optronics computer cannot be demanded/traded; stolen tech not applied until new colony | bug | Modern |
| B29 | Strategic (auto-resolved) combat: outposts destroyed though defender wins; hard-shield and weapon-damage mismatches; tech tree | bug | Modern |
| B30 | Artemis net and Subspace Teleporter/Warp Interdictor range mismatches vs descriptions | bug | Modern |
| B31 | Travel distance/ETA wrong in some cases; Jump Gate redirection speed; black-hole fleet loss through gates | bug | Modern |
| B32 | Score calculation with modded picks; graph smoothing flattening early population graphs; cheat warning lost | bug | Modern |

### C. AI changes (8 entries)

| # | Change | Type | Default |
|---|---|---|---|
| C1 | AI combat evaluation: Damper Field, Absorber, hard shields, ordnance, nebulae, bombs, MIRV, cloaks (1.50.8) | bug | Modern (AI quality) |
| C2 | AI stalls/freezes: blockaded planets with Fungi, captured missiles, no-shot ships, self-destruct vs BHG | bug | Modern |
| C3 | AI auto-retreat when out of ammo removed; AI leaders no longer retreat without ammo | design | opt |
| C4 | AI colony bases and better ship design tables, research order (improved mod) | design | opt |
| C5 | AI difficulty bonuses (growth, production, income, spy, troops) configurable; hard/impossible race variants 4 and 5 | design | opt |
| C6 | AI surrender delay configurable (default turn 150); map knowledge transferred on surrender | design | opt |
| C7 | Alternate diplomacy patience counters; erratic diplomacy via human tech trade ignoring AI decisions | design | opt |
| C8 | AI ion cannon vs planets knowledge; AI double Augmented Engines bonus bug | bug | Modern |

### D. Balance and design changes (16 entries)

| # | Change | Type | Default |
|---|---|---|---|
| D1 | Post-Warp tech age start (all techs up to 250 RP, no fighter bays by default) (1.40) | design | opt (start option) |
| D2 | Cluster galaxy size (denser star map) (1.40) | design | opt |
| D3 | Home systems with extra colonizable planets, food world within 6 parsecs, 3 planets minimum (1.40, 1.50.9) | design | opt |
| D4 | Race pick valuation changed (-12/+10 range) in improved mod; `/picks` 10-14 points | design | opt |
| D5 | Housing removed plus +150% growth (`/nohousing`) | design | opt |
| D6 | All androids available at start (`/droids`) | design | opt |
| D7 | No Orion/Guardian, wormholes, black holes, nebulae, unguarded splinters (switches) | design | opt |
| D8 | Stronger neighbour planet (`/minstart /hugestart /richstart /goodstart`) | design | opt |
| D9 | Ship initiative 2.0 on by default; defensive fire off with initiative | design | opt |
| D10 | Weapon retuning in improved mod: nuclear missile and Merculite damage lower, beam range penalties reduced, satellites +10 attack, defender bonus at starbase, tractor counts per size class | design | opt |
| D11 | Missile movement at end of combat turn; stacks from different turns not merged; missile space/cost separate | design | opt |
| D12 | Commando bonus on defence x2.5; ground defence armour multiplier; marine kill rules | design | opt |
| D13 | Research carry-over above double cost; fixed breakthrough costs | design | opt |
| D14 | Tactics leaders changed (Khunagg, Nimraaz, Rash-Iki) in improved mod | design | opt |
| D15 | Toxic worlds become barren via Recyclotron; artificial planets from gas giants always barren | design | opt |
| D16 | Scrap value 50% instead of 25%; refit cost alternative formula; freighter cash bonus (default 0 vs classic 5) | design | opt |

### E. Interface and quality of life (15 entries)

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

### F. Multiplayer (7 entries)

| # | Change | Type | Default |
|---|---|---|---|
| F1 | Desync fixes: tech field, mutation, zero-marine raid, shuttle capture, monster rollback, dismissed leader, Artemis net | bug | Modern |
| F2 | Host broadcasts config and mods; clients need no switches | design | n/a (remake's own protocol) |
| F3 | Cluster galaxy in multiplayer; hotseat GNN reports for all players | bug / design | Modern |
| F4 | Large-fleet combat freeze/overflow over 99 ships | bug | Modern |
| F5 | Feudal cost fix makes feudal playable online | bug | Modern |
| F6 | Strict combat sequencing (turn order forced), end-of-turn wait kept in hotseat | design | opt |
| F7 | Removed TEN/modem buttons, "Last Race" button (1.40) | design | n/a |

### G. New features and mods (12 entries)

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
| G9 | Event frequency, Antaran pacing and strength, council timing | design | opt |
| G10 | Monsters: stay chance, eel spawn, Crystal keeps captures | design | opt |
| G11 | Starting conditions: no starting ships, extra outpost ship, starting population | design | opt |
| G12 | Cheat state not persisting across games; save editor ecosystem (Corion2, savegame editor) | n/a | n/a |

Counts: A 10, B 32, C 8, D 16, E 15, F 7, G 12 (total 100; several entries group many changelog lines).

## 5. RE hypotheses from the bug descriptions (to verify in the running 1.31)

Each line: what the original is claimed to do, where to look, and how to test. None are verified.

1. **Random numbers** are a 32-bit LCG: seed = seed * 1103515245 + 12345, Random(n) returns 1..n ([S3] formulas).
   Check the RNG routine and whether `/seed=` makes maps reproducible.
2. **Population growth**: base = trunc(sqrt(2000 * POPRACE * (POPMAX - POPAGG) / POPMAX)); multiplier = (100 + sum of
   bonuses)/100; housing bonus = 40 * production / POPAGG; cloning bonus uses 100 * POPRACE / POPAGG ([S3]).
   Test with a single colony over several turns.
3. **Beam hit chance**: auto-hit if roll over 95 or attack difference >= 99; else roll + BA + computer - AF - BD must
   reach a threshold min(40 + range penalty - PD bonus, 95). Range penalty per range band 0,0,10,20,30,40,55,70,85;
   one band = 3 squares. Claimed quirk: large attack advantage cancels range penalties; cap 95 hides penalties >55 ([S3]).
4. **Damage scaling** above threshold: min + (max-min+1) * (roll-threshold)/(100-threshold), capped at max.
5. **Missile/fighter defence**: missile beam defence = 5 * speed + bonus with speed 12 + 2*(FTL-1) + 4; fighter speeds
   Interceptor 10, Shuttle 6, Bomber 8, Heavy 8; anti-missile rocket hit chance Random(100) < 70 - (range term); jam chance
   = evasion - scanner bonus, halved by ECCM ([S3]).
6. **Spy rules**: success when attack roll minus defence roll exceeds threshold (steal 80, sabotage 70, plus framing
   +10); spy bonus +2 each for the first five, +1 for next five, then 1 per two; kill at +-80; assassination 2-18% per turn.
   63rd spy +1 and threshold below 60 were buggy ([S2], [S3]).
7. **Raiding**: attack exceeding defence by 20 gives 50 damage to up to two systems; by 50 also kills a defender; defence
   by 50 kills an attacker; one marine = 50 damage, 2 items. Raid could destroy the last ship system ([S3], [S2]).
8. **Orbital bombardment**: at most 320 bomb hits; planet hits come from buildings, stored production, population and units;
   classic +1 hit for buildings was an undocumented bonus; bombs had 5 ammo in simulation, fighters none ([S3], [S2]).
9. **Trade goods bug**: production and trade goods could both be applied in one turn; tech breakthrough then happened after
   combat, not before (1.40 changelog) - test ordering of turn phases ([S2]).
10. **Turn order / phases**: breakthrough after combat, strategic combat via a "10-turn simulation" for orbital bombardment,
    cloak revert after 10 rounds for phasing cloak (only player 0 originally) ([S2], [S3]).
11. **Population cap 42** in a colony field and a 43rd android bug (array size) ([S2]); 99 ships per fleet, 500 ships total,
    sixth design slot corruption at 500 ([S3], [S2]).
12. **Research**: points above double cost are lost; research clamped at 32,767 (1.2 changelog, [S2]); Menlo cheat gives 9,999
    (1.31) / 30,000 (b25) / 1,000,000 (1.50.3 note) ([S2]).
13. **Score**: start 100/120/140/160 by galaxy size minus 1 per turn, +1 per pop, +50 per eliminated player, +3 per field,
    +5 Hyper-Advanced I, +100 Guardian, +250 Antares, +100 Council; display wraps at 32,767 ([S3]).
14. **Roaming monsters** from turn 100: speed 30, ETA = ceil(dist/30), max 9 turns ([S3]).
15. **Lightning Field** classic bias toward 1/3 instead of 1/2 kills; Plasma Web -5 on all webs; Energy Absorber integer
    overflow ([S3], [S2]).
16. **Antaran appearance** about turn 130, around five strikes per 100 turns (Rocco.40, 2016, [S5], single source).
17. **Time Warp Facilitator** re-cloak same round; Tractor/BHG take effect only next round; initiative off BHG does not
    destroy ([S2], [S4]) - test in tactical combat.
18. **Annihilation** leaves zero-pop planets that cannot be invaded; androids/captured races overpopulate ([S4]).
19. **AI behaviours**: pirates seize negative money; surrender at turn 150 by default; AI auto-retreat when out of ammo
    ([S2], [S3]).
20. **Ship/space rules**: weapon and special hit points = space/10, minimum 1; satellite space compensation; ground defence
    armour multiplier ([S3], [S2]).
21. **Bug: "Last Race" duplicate pictures, evolutionary mutation changing locked picks, Optronics not tradable**: tech and
    race-pick tables to inspect ([S4]).

## 6. Licence and credit notes

- No licence or terms of use was found for 1.40 or 1.50/1.51; the patchers/tools are not under any stated free licence.
  Do not copy their text, parameter tables, changelogs, scripts or binaries into the repo. Facts about behaviour may be
  re-derived and tested by us.
- Credit (recommended for the remake's credits and docs): the **MOO2 1.50 Project team** (handles Rocco.40, alex.123 and
  named contributors in section 2.2), **Lord Brazen** (1.40 patch, https://lordbrazen.blogspot.com), the OCL/Workshop
  authors listed above.
- Open owner action: ask the project team (Discord/forum, see [S1]) whether they accept the remake offering their ideas as
  options and how they want to be credited; until answered we only reference public facts.
