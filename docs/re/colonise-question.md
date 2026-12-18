# The colonise and outpost question (issue #204)

Status 2026-12-17. What the 1.31 original asks after a colony ship or outpost ship has arrived with a colonise order (planets
list SEND, [`planets-list.md`](planets-list.md)), and what the answers leave behind. Source: headless DOSBox captures and saves of
the English 1.31 install (colony ship from a real order; the outpost ship from the same save with the ship kind byte set to 4),
compared with the remake (`tests/sim/commands_parity_test.cpp`, `tests/ui/build_screen_data_test.cpp` case `colonise`).
*Verified* = seen in the running original; no game texts here, texts are numbers of the R string table (`RSTRING<language>.LBX`).

## When it appears (*verified*)

Not at the arrival itself: after the turn in which the ship arrives, at the refresh of the map, a question box opens over the galaxy
map. A ship that already sat at the star when the order was given never arrives and is never asked (three turns later it still had
the order). Condition in the remake (`sim::colonise_questions`): ship of the viewer in orbit (mode 0) at the star of the order's
planet, ship kind 1 (colony ship) or 4 (outpost ship), colonise flag (+0x24) = 1, and the star's arrival mask (+0x34) holds the
viewer's bit. The turn itself founds nothing (the remake used to count the question as YES).

## The box (*verified*, pixel equal over the galaxy map)

The question box of `CONFIRM.LBX` (the one of the colony screens' questions: box at (161,117), YES at (235,302), NO at (345,302)).
Text: R string **175** (colony ship) or **176** (outpost ship) with the planet's name (star name and place numeral, "I" shown as the
H string 0xA0 word, as the build screen does). Font 4, centred in the 224 pixel column, the block centred in 126 pixels from y 152
using height = lines x 17 - 1 (this changes the 3-line case by one pixel; the colony screens' questions have two lines). The text
colours are the ramp at palette index 0xE3 (the colony screens' ramp is 0xE6); over the galaxy map the original's text is the
darker orange (202,101,8). Keys as in the other question boxes (Y / N, Enter, Escape).

## The answers

* **YES, colony ship** (*verified*): the colony is founded on the planet in the empire's reserved colony slot; the landing scene
  opens (title with the planet name, the planet facts in the corner, a name prompt for the star with ACCEPT), then the colony screen
  of the new colony; RETURN leaves it for the map. The ship record is freed (mode 5, +0x1C = 0xFFFF, +0x24 = 0, star word 0xFFFF).
  The arrival's star report popup follows when the colony screen is left (*verified* 2026-12-17; an earlier note said none
  follows: it comes only after the colony screen). The remake founds the same colony record (checked field for field against the original's save,
  data-gated parity case `colony-yes`) and shows the landing scene and the name prompt (#205, below).
* **YES, outpost ship** (*verified* 2026-12-17): no landing scene. A bare colony record in the reserved slot: owner, reserved byte
  +1 = 0xFF, planet word +2, +4 = 0xFFFF, **outpost byte +6 = 1**, no colonists (+0x0A = 0), queue words +0x115..+0x124 = 0xFFFF,
  +0x12F = 4, everything else 0; planet colony word = the slot; star: owner mark +0x14 and controller +0x37 = the empire if they
  were 0xFF, colonised mask +0x38 gets the bit, visited +0x33 stays; ship freed as above. Then the star report popup of the arrival
  (the arrival mask is consumed). `Ai::found_outpost` writes exactly this record (parity case `outpost-yes`, equal to the save).
* **NO** (*verified* 2026-12-17): the box closes and the star report popup of the arrival follows; the ship stays in orbit (mode 0)
  and its colonise order is cleared (+0x1C = 0xFFFF, +0x24 = 0); nothing else changes (parity case `colony-no`, except the star's
  +0x35 "ships present" mask, which the original's refresh sets and the remake's turn leaves to a later step).

## In the remake

`ColoniseShip{ship, accept}` (text form `colonise P SHIP 1|0`, [`../design/commands.md`](../design/commands.md)): YES founds as above,
NO clears the order; both consume the star's arrival bit once no other ship of the empire waits there. The app opens the box after
a turn (before the research box), answers send the command and the map view is rebuilt; further questions follow on the next tick.
NO and an outpost YES now end with the star report (`Session::pending_star_report`, shown by the map's next prompt; further questions
or the research box follow when it is closed). A colony YES opens the landing scene, the star name prompt and the colony screen first (below), the report after it.

## The star report (*verified* 2026-12-17, pixel equal)

After NO or an outpost YES the star system popup of the arrival opens: the same box as a click on the star (frame, system display,
fleet strip, CLOSE), but **centred on the screen** (box top-left (147, 104), not at the star's quadrant) and with the title
`E string 456` (remake numbering; the original's text is "<ships> arrive at the <star> system") with the star's name instead of the
name line. Data-gated test: `star_system_popup_data_test` word `arrival` (save after the answer + capture; the NO case differs in one
pixel under the animated planets, the outpost case in none; the pointer rectangle is ignored).

## The landing scene (*verified* 2026-12-17, pixel equal, #205)

After YES for a colony ship the turn routine of the questions (`colonisation_after_arrival` 0xfdb01) sets the screen to the
landing screen (id 0x21, `landing_screen_run` 0xb9802) with the star and orbit of the planet as the screen arguments, when the
options screen's **animations** switch (settings block +0x06, `opt_animations`, default on) is on. With the switch off there is no
scene: the star name prompt opens at once (when no body of the star had a colony before) and the map goes on (*static*).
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
  climate word; the original takes a fixed two-word format for language 4), E 0x1F (the owner's maximum population of the
  planet, the economy routine 0xe0b4f), E 0x176 (mineral word), the gravity word, and for a planet special E 0x46 with the
  special's word (y 140). The word numbers are those of `ui/planet_words.hpp`.
* **Sounds:** `SOUND.LBX` 58 when the following frame number is 1 and 2 (the two landers' descent), 57 at 57 and 62 (touchdown;
  the matching descent voice is faded out first). On leaving all four voices fade (*static*).
* **End:** one hidden field over the screen: any **left click** ends the scene, also in the middle of the animation, and so does a **right click** (*verified* 2026-12-18, #224: a right click on the finished scene opened the star name prompt); a key does nothing (*verified* 2026-12-18, #219: keys sent to the scene changed nothing, after a click the first key edited the default name: it is appended, not replaced; the prompt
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
founded = the notice box (`TEXTBOX.LBX`, ramp 0xA6) with E 0x40 and the planet name; -40 / -41 are the conquered / liberated
variants (E 0x41 / 0x42), an item number the "item done" notice (E 0x39). RETURN leaves for the map, where the arrival's star
report opens (as after NO).

## In the remake (#205)

`ui::LandingScreen` (`src/ui/src/landing_screen.cpp`) draws the scene with the colony screen's pictures, the 73 frames at the
original's rate (`landing_frame_at`: screen ticks x 18.2 / 60), the facts from frame 70 and the sounds (`audio::Effect::
colony_landing` 58, `colony_touchdown` 57; the fades are not modelled); `ui::landing_texts` formats the texts. The app
(`landing_scene`) opens it after a colony YES (`Session::pending_landing`), then the star name prompt as an overlay of the still
scene (`ui::HomeStarPromptScreen` at `kLandingPromptPlace`, remapped colours) when the star has one colonised body; ACCEPT sends
the command **`NameStar{star, name}`** (text form `name-star P STAR NAME`, refused unless the star's only colonised body is the
empire's colony, the trimmed name 1..14 printable characters). Then the colony screen replaces the scene and opens the notice of
the new colony on its first tick (the ColoniseShip command has already cleared the code, as the original's screen does); after
RETURN the star report of the arrival follows (`Session::pending_star_report`, set for every answer). The animations switch is not modelled (the remake always shows the scene, the original's default).
Tests: `tests/ui/landing_screen_test.cpp` (clock, sounds, prompt overlay), `tests/sim/commands_test.cpp` (`NameStar`), data-gated
`tests/ui/landing_data_test.cpp` (`OPENMOO2_LANDING_CASES`: the still scene, the prompt and frames of the animation, four landings).
