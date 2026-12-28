# Founding colonies: the questions after a turn, the colony base, the fleet panel (issues #204, #255)

Status 2026-12-19. How an empire of a player founds colonies and outposts in the 1.31 original, and what the answers leave
behind. Sources: headless DOSBox captures and saves of the English 1.31 install, and the code of the question routine
(`colonisation_after_arrival` 0xfdb01), compared with the remake (`tests/sim/commands_parity_test.cpp`,
`tests/ui/build_screen_data_test.cpp` case `colonise`). *Verified* = seen in the running original, *static* = read in the code; no
game texts here, texts are numbers of the string tables (R = `RSTRING`, E = `ESTRINGS`, H = `HSTRINGS`).

## Which star asks, and when

Not at the arrival itself: after the turn, in the chain of reports (event reports, research, leader offers, **founding**, star
report of a star seen for the first time, officer, turn summary, messages). The routine walks the stars from the **highest number
down** and takes the first one for which all of this holds (*static*; order and conditions seen live in three games 2026-12-19):

| Condition | Byte |
|---|---|
| the empire may settle there: it alone controls the star's space | star +0x37 = empire (set by the turn's controller pass) |
| the star is not done in this turn | bit star of the 9 bytes at save 0x31FD1 (cleared each turn together with the reports byte 0x31FC8) |
| a **colony base** is finished at one of the empire's colonies there (outermost orbit first), or | colony +0x141 (building byte 11) |
| a **colony ship** (kind 1) or **outpost ship** (kind 4) waits there: own, at the star, mode 0..4, not completed in this turn, | ship +0x11, +0x63, +0x65, +0x64, +0x80 = 0 |
| ... and the player has not declined for this star | star +0x35, bit of the empire |

A base goes first, then an outpost ship, then a colony ship. The mark +0x35 is set by declining (below) and when a colony or
outpost ship is completed at the star; it is cleared for an empire when a ship of kind 1 or 4 of it **arrives** and when one of its colonies there finishes building 11. So the question
comes at every arrival, also at a star explored long ago, and not for a ship that was built there. The star's arrival mask +0x34
plays **no** role (it only calls for the star report); the remake used it until #255, so ships sent to an explored star never
asked (*verified*: the original asks at a star whose +0x34 bit is clear).

The byte 0x31FC8 (one bit per human empire) says that the reports of the turn are through. A loaded save with the bit set does
not ask although a base or a ship waits; it asks after the next turn (*verified* 2026-12-19 with a base pending). With the
bit clear, as in a save written before the reports (the automatic save), it asks right after loading (*verified* 2026-12-19, same
way); the remake does the same from the command line and from the load screen.

When nothing asks any more, the ships of the empire lose their "completed in this turn" mark (+0x80). Only when a ship had that mark are the
empire's sums computed again (0xfe793; *verified* 2026-12-24, routine oracle: otherwise the used command points still hold the ship that
founded, [`original-bugs.md`](original-bugs.md) R118).

An outpost ship may take a gas giant: the planet choice answers the click with the outpost at once, then the colony ship at the
same star asks (*verified* 2026-12-19 at a star explored before, saves equal byte for byte; asteroids only *static*).

**With or without a preselected planet:** a ship whose colonise order (+0x24 = 1, +0x1C = planet; planets list SEND) names a planet
that is still free asks for this planet ("The box" below). Everything else (no order, the ordered planet taken by now, every colony
base) opens the planet choice.

## The planet choice (*verified* 2026-12-19)

The star system popup centred on the screen as for the arrival's star report (top-left (147, 104)), with a title by the founder:
E 462 colony ship, 461 colony base, 459 outpost ship, the star's name as argument. The pointer over a body shows its facts as in the
star system popup.

* **It takes the place of the arrival's star report** (0xC8D56; *read* 2026-12-27, *verified* the same day in two games, #1753): as it opens it clears the empire's bit in the
  star's arrival mask +0x34, so no report of that star follows, whatever the answer is. What the ship found there is told here instead: the box of the find lies over the
  choice (*verified* 2026-12-27 with a star's own special; the arrival mark set in memory). A click anywhere closes it and does nothing else, also one on CLOSE; so does Escape, for that is the
  letter of the button below; other keys do nothing. A leader who waits there joins or leaves with his notice (*read*, not seen). The question about an ordered planet leaves the mask: there the
  report follows.
* Click on a body. For a colony it must be a planet (kind 3) without a colony; an **own outpost** there is allowed and becomes the
  colony. For an outpost any body where nothing stands. Any other body: notice box E 0x236 over the choice, which stays open;
  it stands in the middle of the map window, (-46, -19) from the place it has over a whole screen (*verified* 2026-12-27, #1774).
* **The facts and the corners stay** when the pointer goes on to an empty place, until it is on another body (0xC8981; *verified* 2026-12-27, #1775). A click there picks nothing. The
  target window of a battle does the same (0xC93B5, *verified* in a recorded game); the arrival report (0xC8508) and the star box on the map while the pointer is inside it (0x86188) are
  *read* only. Classic does it in the first two; the Remake lets the facts go with the pointer.
* A good planet for a **colony** opens the question with the figures: the confirmation box over the choice. First line E 0xD1 with
  the planet's name, centred; then one line each: food per farmer E 0x65 (whole) or 0x64 (with the half), industry per worker E 0x6B,
  research per scientist E 0x73, maintenance E 0x6C and worker penalty E 0x78 (always, also with 0: *verified* 2026-12-28 with "+0%"; until then this said otherwise), maximum population
  E 0x6E. The name stands at the left and the value at the right edge of the column (the strings carry the alignment marks as
  arguments). The text is squeezed when it is higher than the box (smaller line distance, then a smaller font). YES founds, NO goes
  back to the choice. An **outpost** is founded at once without a question.
* **Everything counts when the button is let go** (*verified* 2026-12-28, 1.31 English, headless): CLOSE is a button (410, 340, 67 x 23) and looks pressed while it is held, off it
  not; a planet pressed and let go beside it is not picked, one reached with the button held is.
* CLOSE: with a finished base the question R 174 with the amount 100 (half the cost of a colony base) over the bare map: YES gives the
  base up for 100 BC, NO opens the choice again. Without a base the box closes at once; the answer counts as NO (below).

The figures are estimates of the question routine, not of the economy (0xE5430, *static*, one question compared): food = the
planet's food value (a planet without food counts 1 when the player byte +0x134 is 3 = known), plus the race's half step trait, for aquatic races
tundra and swamp counted as terran, ocean and terran as gaia, at least one half; industry = the mineral value + 1 with player byte
+0x183 = 3 + the race's trait, at least 1; research = 3 + the race's trait + 1 with player byte +0x16B = 3, + 2 or 5 for the two planet specials;
maintenance = the climate's percent (0 for tolerant races); worker penalty -25 or -50 percent by the planet's and the race's
gravity; maximum population from the economy routine. Unlike the colony screen it leaves out governments, leaders and buildings.

## The box for an ordered planet (*verified*, pixel equal over the galaxy map)

The question box of `CONFIRM.LBX` (the one of the colony screens' questions: box at (161,117), YES at (235,302), NO at (345,302)).
Text: R string **175** (colony ship) or **176** (outpost ship) with the planet's name (star name and place numeral, "I" shown as the
H string 0xA0 word, as the build screen does). Font 4, centred in the 224 pixel column, the block centred in 126 pixels from y 152
using height = lines x 17 - 1 (this changes the 3-line case by one pixel; the colony screens' questions have two lines). The text
colours are the ramp at palette index 0xE3 (the colony screens' ramp is 0xE6); over the galaxy map the original's text is the
darker orange (202,101,8). Keys as in the other question boxes: Y and N, Enter with the pointer on an answer; Escape does nothing ([`input-fields.md`](input-fields.md) "Boxes").

## The answers

* **YES, colony ship** (*verified*): the colony is founded on the planet in the empire's reserved colony slot; the landing scene
  opens (title with the planet name, the planet facts in the corner, a name prompt for the star with ACCEPT), then the colony screen
  of the new colony; RETURN leaves it for the map. The ship record is freed (mode 5, +0x1C = 0xFFFF, +0x24 = 0, star word 0xFFFF).
  After the question about an ordered planet the arrival's star report follows when the colony screen is left (*verified* 2026-12-17), after the planet
  choice none does (above). The remake founds the same colony record (checked field for field against the original's save,
  data-gated parity case `colony-yes`) and shows the landing scene and the name prompt (#205, below).
* **YES, outpost ship** (*verified* 2026-12-17): no landing scene. A bare colony record in the reserved slot: owner, reserved byte
  +1 = 0xFF, planet word +2, +4 = 0xFFFF, **outpost byte +6 = 1**, no colonists (+0x0A = 0), queue words +0x115..+0x124 = 0xFFFF,
  +0x12F = 4, everything else 0; planet colony word = the slot; star: owner mark +0x14 and controller +0x37 = the empire if they
  were 0xFF, colonised mask +0x38 gets the bit, visited +0x33 stays; ship freed as above. Then, for an ordered planet, the star report popup of the
  arrival (the arrival mask is consumed). `Ai::found_outpost` writes exactly this record (parity case `outpost-yes`, equal to the save).
* **YES without a reserved record** (*static*, 2026-12-27, 0xE5EB3): the original does not ask whether the empire has one. It walks from the first record on
  until a reserved byte +1 names the empire, without an end at the 250th, so it founds in whatever memory behind the table has that byte there. The remake founds nothing:
  the settlers wait until the next turn and the other windows follow; the Remake says why, Classic says nothing (#1610).
* **NO**, or CLOSE in the planet choice (*verified* 2026-12-17 and 2026-12-19): the ship stays in orbit (mode 0), the colonise
  orders of both waiting ships are cleared (+0x1C = 0xFFFF, +0x24 = 0), every finished base of the empire at the star is given back
  for 100 BC each, the star gets the empire's bit in +0x35 and its done bit; then, after a NO about an ordered planet, the star report
  of a first arrival (parity cases `colony-no`, `base-giveup`).
* **YES with a base** (*verified* 2026-12-19): as with a colony ship (landing scene, colony screen); the builder's building byte goes
  back to 0. Afterwards the screen of the **base's builder colony** opened by itself when its queue was empty (seen once; the
  general "idle colony" step of the map, not part of the question).
* **Several founders at one star:** after a YES of a base or a colony ship the star is looked at again (0xE60C8). When it has no free
  planet (or own outpost) left, the remaining bases are paid back and the star is done; otherwise the next founder asks. After an
  **outpost** nobody looks: a colony ship that waits asks although only belts are left, and refuses each of them (*verified* 2026-12-28,
  English 1.31, prepared save: three belts, both ships; code 0xFDB01). `fix.fleets.settlers_together` does not let it ask.
* **Every answer forgets the planets of both ships** (0xFDB01 calls 0xA1BF4 for the outpost ship and the colony ship that wait before it looks at the
  answer; *verified* 2026-12-28, two prepared saves, either ship with the higher record): sent to two planets of one star, the outpost ship asks for its planet,
  and after YES the colony ship asks with the free choice. The same after a base (*read*, not played). Classic without the switch
  `fix.fleets.settlers_together` opens the free choice, as the original; with the switch, which the recommended bug fixes have on in Classic and in the Remake, only the ship that
  founds or a NO loses the order (#2070).

No answer draws a random number (*verified*: the generator's state is the same before and after a YES, a give-up and a founding from
the fleet panel).

## The fleet panel's buttons (*verified* 2026-12-19)

The colonise and outpost buttons ([`fleet-panel.md`](fleet-panel.md)) open the same planet choice and question for the first
ship of the kind in the panel (the marks do not matter), at any time of the turn. An outpost is founded without a question or a scene (with the animations off the star name prompt can follow, see "The landing scene"). Differences: the landing scene ends on the **galaxy map** with the panel of the ships that
stay (no colony screen), so the new colony keeps its empty queue (+0x115 = 0xFFFF) and its notice (+0x123 = -39) until it is
visited; the ship is only freed (mode 5; star word, done bits and +0x35 stay). Parity cases `panel-colony`, `panel-outpost` and
`panel-own-outpost` (a colony on an own outpost keeps the record's slot and sets the building byte +0x14C): colony, planet, star and
ship records equal byte for byte. The founding also
raises the colony count (save 0x25B) to the new colony's slot + 1: the turn's loops run up to this count, so a colony beyond it
would get no turn at all. Checked by one more turn in both programs: equal except the colony's "screen opened" byte
(2026-12-19, #255).

## In the remake

The simulation (`src/sim/src/commands_colonise.cpp`) finds the question with `next_colonise_question` and answers it with three
commands ([`../design/commands.md`](../design/commands.md)): `ColoniseShip{ship, accept}` for an ordered planet, `SettleStar{star,
planet}` for the planet choice (planet -1 = close) and `FoundByShip{ship, planet}` for the fleet panel. `colony_outlook` gives the
figures. The done bits are part of the turn state; the save keeps them for the stars 0 to 71 only (#928). The app opens the boxes after a turn (before the research box):
`colonise_question`, `star_choice` and `settle_from_panel` in `app.cpp`, `ui::PlanetChoiceScreen` for the choice. A colony opens the
landing scene, the star name prompt and the colony screen (below); the star report of a first arrival comes last
(`arrival_window`), unless the planet choice opened for that star: that one reads the arrival itself (`read_arrival_at`, in both modes). With `fix.leaders.discovery_first` only the reports
about a leader come before everything else. In the Remake a save made while the choice is open goes back behind it, so that a find is told again after loading. Computer players do not use any of this: their ships found colonies in the turn itself
([`ai-fleet-planner.md`](ai-fleet-planner.md)). The troop choice (E 463) and the choice of a place for a built planet (E 460), which the original builds with the same
popup, are not part of it.

## The star report (*verified* 2026-12-17, pixel equal)

After NO or an outpost YES about an ordered planet the star system popup of the arrival opens: the same box as a click on the star (frame, system display,
fleet strip, CLOSE), but **centred on the screen** (box top-left (147, 104), not at the star's quadrant) and with the title
`E string 456` (remake numbering; the original's text is "<ships> arrive at the <star> system") with the star's name instead of the
name line. Data-gated test: `star_system_popup_data_test` word `arrival` (save after the answer + capture; the NO case differs in one
pixel under the animated planets, the outpost case in none; the pointer rectangle is ignored).

**What was found there** (*verified* 2026-12-28: a ship reaches an unknown star with every value from 0 to 12 and with what another or the own empire had taken there, 18 saves after the turn and all
windows equal but for the turning planets, #1934; find 8 only without a leader who waits; 0xFD95A, kind of the find 0xFD875): the star's special
byte (+0x28) decides. 4, 5, 6, 10 and 11 are specials that stay and are only shown. From 50 on it is `10 x find + empire`: the
empire that came first took something; only this empire sees it, and reading the report clears the byte. A find opens a box over
the popup first; a click closes the box, then the popup stays. Find 8 is a **leader** who waits at the star (leader status 5): with room among the
officers or governors he joins for free when the report opens, otherwise he leaves. An empire that sees the whole galaxy (+0x8BA)
gets no plain arrival reports, only its finds.
The stars are reported from the highest number down.
*Difference:* the remake tells about the leader in a plain notice box; the original draws a box with his portrait (0xC8209).

## The landing scene (*verified* 2026-12-17, pixel equal, #205)

After YES for a colony ship the turn routine of the questions (`colonisation_after_arrival` 0xfdb01) sets the screen to the
landing screen (id 0x21, `landing_screen_run` 0xb9802) with the star and orbit of the planet as the screen arguments, when the
options screen's **animations** switch (settings block +0x06, `opt_animations`, default on) is on. With the switch off there is no
scene, and **how the colony was founded decides what follows** (*verified* 2026-12-27, 1.31 English, headless, #1544):

| Animations off | after the question that follows TURN | after the button of the fleet panel |
|---|---|---|
| colony ship | star name prompt, then the **colony screen** with its notice | star name prompt, then the map |
| outpost ship | star name prompt, then the map | star name prompt, then the map |

The prompt comes when no body of the star had a colony before (a colony by the button at the home star: no prompt). With the animations on an outpost founded after TURN brings no prompt; by the button: not tried.
Classic asks after an outpost, too, when the animations are off (#1640); the Remake asks after a colony alone.
Facts from the code (Ghidra, 1.31) checked against captures of four landings (headless DOSBox, English 1.31, one save with the
target planet edited to four climate / scenery / size / gravity / mineral / special combinations):

* **Picture:** the colony screen's backdrop, nothing generated: black, the stars picture `COLONY2.LBX` 49 (640 x 480, its palette
  part is colour 0 only) and the landscape `PLANETS.LBX` climate x 3 + scenery (the colony's climate byte +0xE2, the planet's
  scenery byte +9; the sky rows of the landscape are transparent, the stars show through). The palette is the colony screen's
  (`FONTS.LBX` palette 1 with the landscape's colours 0..79). No random numbers are drawn: the scene is a pure function of the
  colony, so Classic parity is not touched. (An earlier note called the sky "generated at run time": it is the stars picture,
  which has no palette of its own and was missed by a search over pictures with a palette.)
* **Title:** E string 0xE5 with the planet's name (star name and place, "I" as the H 0xA0 word), font 4, centred on x 319
  (left = 319 - width / 2), y 10. Text style: the colony screens' (`colony_font_style_set` 0xbb04e): shadow below in colour 0x50,
  colour slots 0xF5, 0xFD, 0xFC.
* **Landers:** `COLONY.LBX` 6, 73 complete frames of 640 x 480 (flags 0x0C: every frame stands alone, pixels 0xF0.. are the
  translucent shadows through the blend tables), loop frame 72. One frame per pass, one pass per timer tick (the BIOS tick,
  18.2 a second: 24 frames in 24 ticks measured), so the landers settle after about four seconds; then the last frame stays.
* **Facts** (`landing_planet_facts_print` 0xb953e), drawn from the pass whose following frame number is at least frame count - 2,
  i.e. with the frames 70, 71 and 72: at x 20, y 40 + 20 k, same style: E 0x28 (planet name, owner race), E 0x2D (size word,
  climate word; the original takes a fixed format for language 4, with a comma between the two words), E 0x1F (the owner's maximum population of the
  planet, the economy routine 0xe0b4f), E 0x176 (mineral word), the gravity word, and for a planet special E 0x46 with the
  special's word (y 140). The word numbers are those of `ui/planet_words.hpp`.
  A capture of the running original can show two frames at once (one had rows of frame 17 above and the shadow of frame 18 below): the frame
  was caught while it was drawn, each part equals its frame (#235).
* **Sounds:** `SOUND.LBX` 58 when the following frame number is 1 and 2 (the two landers' descent), 57 at 57 and 62 (touchdown;
  the matching descent voice is faded out first). On leaving all four voices fade (*static*).
* **End:** one hidden field over the screen: any **left click** ends the scene, also in the middle of the animation, and so does a **right click** (*verified* 2026-12-18, #224: a right click on the finished scene opened the star name prompt); Enter and F1 to F10 end it too (*verified* 2026-12-27, 1.31 English, headless: Enter and F3), Space, letters, arrows and Escape do nothing (*verified* 2026-12-18, #219, and 2026-12-27: keys sent to the scene changed nothing, after a click the first key edited the default name: it is appended, not replaced; the prompt
  then shows over that frame).

## The star name prompt (*verified* 2026-12-17, pixel equal)

When the landing ends and the new colony is the **only colonised body of the star** (`star_colonised_body_count` = 1; a colony or
outpost already there means no prompt) and the animations switch is on, `star_name_prompt` 0x92281 opens the input box of the
home star prompt (`INBOX.LBX` 0 and 1) with H string 0x100 as its title, the box's corner at **(177, 125)** (the home star prompt:
(131, 146); every other position follows from the corner, see `ui::StarPromptPlace`), the star's name in the field. Over the
landing scene the box runs in its *remapped* mode: the pictures and the text colours (dialog colours 12 / 24 / 19 of the ramp)
go through the picture's remap list, i.e. the colour search over the colony palette. ACCEPT or Enter stores the trimmed name
(an empty name keeps the old one), Escape keeps the old one. The cursor blinks as in the home star prompt (both phases equal).

## After the prompt: the colony screen (*verified*)

The screen switches to the colony screen of the new colony (no fade: it comes from the landing screen). On entry
(`colony_entry_notices` 0xc035e) the colony's notice code in queue slot 7 (+0x123) is shown and cleared: -39 for a colony just
founded = the notice box (`TEXTBOX.LBX`, ramp 0xA6) with E 0x40 and the planet name, already with the name the player has just
typed at the prompt, like the title of the screen (*verified* 2026-12-26, English 1.31, #1444); -40 / -41 are the conquered / liberated
variants (E 0x41 / 0x42), an item number the "item done" notice (E 0x39). RETURN leaves for the map, where the arrival's star
report opens (as after NO).

## In the remake (#205)

`ui::LandingScreen` (`src/ui/src/landing_screen.cpp`) draws the scene with the colony screen's pictures, the 73 frames at the
original's rate (`landing_frame_at`: screen ticks x 18.2 / 60), the facts from frame 70 and the sounds (`audio::Effect::
colony_landing` 58, `colony_touchdown` 57, with their fades since #1912); `ui::landing_texts` formats the texts. The app
(`landing_scene`) opens it after a colony YES (`Session::pending_landing`), then the star name prompt as an overlay of the still
scene (in the Remake a save made meanwhile brings both back, #1145; the original cannot be left there, and Classic writes nothing of it)
(`ui::HomeStarPromptScreen` at `kLandingPromptPlace`, remapped colours) when the star has one colonised body; ACCEPT sends
the command **`NameStar{star, name}`** (text form `name-star P STAR NAME`, refused unless the star's only colonised body is the
empire's colony, the trimmed name 1..14 printable characters). Then the colony screen replaces the scene and opens the notice of
the new colony on its first tick (the ColoniseShip command has already cleared the code, as the original's screen does); after
RETURN the star report of the arrival follows when the planet was an ordered one.
Without animations the Remake goes on to the colony after Escape and an empty name as well (#1542); Classic opens the colony after ACCEPT only, while the original,
as read above, goes on with the map (hypothesis, #1544).
Tests: `tests/ui/landing_screen_test.cpp` (clock, sounds, prompt overlay), `tests/sim/commands_test.cpp` (`NameStar`), data-gated
`tests/ui/landing_data_test.cpp` (`OPENMOO2_LANDING_CASES`: the still scene, the prompt and frames of the animation, four landings).
