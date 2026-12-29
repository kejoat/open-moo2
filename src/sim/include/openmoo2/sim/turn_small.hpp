// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The small turn steps (docs/re/turn-sequence.md section 8, issue #141 part 4b): crew training (step 27), the
// blockade marks (32), pops on their way (33), drives and repairs (39), hold marks (43), the star controller pass with
// the colony slot reservation (step 40) and the one-shot star discoveries (end of step 25). Pure integer code on the
// TurnState tables; the amounts are in turn.rules.
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/invaders.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/turn_message.hpp"

namespace openmoo2::sim {

struct TurnState;
struct LeaderRules;
class Movement;
struct MovementState;
enum class NativesJoin : std::uint8_t;  // ai.hpp

// The rule values of the small turn steps.
struct TurnSmallRules {
    // Crew experience needed for crew level 0..4 (level k >= 1 is reached at column k), and the cap of the daily gain.
    std::array<std::int32_t, 5> crew_level_start{};
    std::int32_t crew_xp_cap = 0;
    // Building id whose flag at a colony below the ship adds one more point per turn.
    std::int32_t crew_training_building = 0;
    // The two skill numbers of the colony leaders that raise the crew training (plain, improved).
    std::array<std::int32_t, 2> crew_training_skills{};
    // Cash of the star specials 2 and 3 (BC).
    std::array<std::int32_t, 2> discovery_cash{};
    // Marker base of a claimed special: specials 2, 3, 7, 8 and 10 become base + empire.
    std::array<std::int32_t, 5> discovery_marker{};
    // Step 19: percent of the base treaty value by the government 0..5, 100 for 6 and 7 (trade, research), the trade
    // percent added by the famous byte, and the percent per leader level (leader flag 8, flag 4).
    std::array<std::int32_t, 6> treaty_trade_pct{};
    std::array<std::int32_t, 6> treaty_research_pct{};
    std::int32_t treaty_trade_famous_pct = 0;
    std::array<std::int32_t, 2> treaty_leader_pct{};
    // Step 35: the owner byte of a free ship slot kept for the invaders, and the cap of the slots reserved, and the
    // extra slots of a count within the cap.
    std::int32_t ship_slot_reserved_owner = 0;
    std::int32_t ship_slot_cap = 0;
    std::int32_t ship_slot_invader_extra = 0;
    InvaderRules invaders{};  // step 3
    // fix.specials.claimed_system_keeps_planets (set per game, not read from files): the reset of a claimed marker
    // leaves the planet specials of the star alone.
    bool fix_claimed_system_keeps_planets = false;
    // fix.colony.repeat_cancel_after_purchase: a build queue order may not drop the repeat marker of slot 1 while
    // slot 0 was bought this turn (the order is refused as bought_item_locked).
    bool fix_repeat_cancel_after_purchase = false;
    // fix.ui.relocate_unexplored: all relocations at once go only where a single one may go.
    bool fix_relocate_all = false;
    // fix.turn.economy_step_first: the turn runs the player economy step (31) right before the colony step (22), as
    // 1.40b23 does; the ten steps in between keep their order. A completed building, freighter fleet or spy then pays
    // no money back (EconomyState::completion_pays_back); here the remake differs from 1.40b23 on purpose (#495).
    // What step 31 counts and warns of, and no booking needs, stays at its old place (#2006, #2007).
    bool fix_economy_step_first = false;
    // opt.turn.beaten_at_once: who loses the last colony after the battles, to an exploding star or a rising, leaves
    // the game in the same turn, unless a colony ship can settle at once; 1.31 looks after the next battles (#2004).
    bool beaten_at_once = false;
    // fix.economy.job_memory: the colony calculation does not remember the job values per race of the last colony it
    // calculated (original-bugs Q12); every calculation starts from the current values.
    bool fix_job_memory = false;
    // fix.invaders.bomb_arc: the bombs of the invaders' two largest ships fall in every direction, as those of the
    // others.
    bool fix_invader_bomb_arc = false;
    // fix.colony.refit_taken_back: a refit ordered and taken out again on the same visit of the build screen leaves the
    // ship as it was; the original refits it and then loses it (#996).
    bool fix_refit_taken_back = false;
    // fix.colony.bought_item_locked: a build queue order may put nothing before the item bought this turn (#719), as
    // long as that item is in the queue (Economy::first_item_bought, #1180).
    bool fix_bought_item_locked = false;
    // fix.fleets.settlers_together: every waiting settler ship and base counts for the right to settle, and one
    // that finds no place does not hold up the others (#767).
    bool fix_settlers_together = false;
    // fix.fleets.captured_not_relocated: a ship built by somebody else does not leave along the relocation of the
    // empire that took it in the turn it was built (#2265).
    bool fix_captured_not_relocated = false;
    // fix.ui.settlers_lost: the summary says so when a closed star or a lost colony cost the settlers their lives
    // (#1301)
    bool fix_settlers_lost = false;
    // fix.colony.base_needs_place: a settlement base needs a planet that is free for it, a base without one is
    // reported, one given up gives back one (#768, #769, #770).
    bool fix_base_needs_place = false;
    // fix.colony.foreign_outpost_safe: neither a base nor a colony ship settles on another empire's outpost (#897,
    // #1062).
    bool fix_foreign_outpost_safe = false;
    // fix.colony.settler_job_check: colonists sent as farmers need fields where they go, not where they
    // leave (#771).
    bool fix_settler_job_check = false;
    // fix.ui.points_after_landing: the empire's sums are made again without the ship that founded (#774).
    bool fix_points_after_landing = false;
    // opt.ui.refit_price_shown: the choice of a design for a refit names its price (#776).
    bool refit_price_shown = false;
    // fix.design.refit_condition: REFIT needs what a small warship needs, not a second field (#782).
    bool fix_refit_condition = false;
    // fix.design.refit_value: a finished refit is valued with the technologies of the ship's owner. The original asks
    // for the person at the computer, who can be somebody else when several people play (#999).
    bool fix_refit_value = false;
    // fix.ui.lone_repeat: NO to a special colonist with REPEAT BUILD on adds no marker to the queue
    // (#878).
    bool fix_lone_repeat = false;
    // fix.ui.guardian_technologies: the window after the victory over the guardian also names what its leader brings
    // (#828).
    bool fix_guardian_technologies = false;
    // fix.ui.artifact_technologies: a find of two technologies of which only one was left is reported, too (#2279).
    bool fix_artifact_technologies = false;

    // Reads them from the rule file.
    [[nodiscard]] static Expected<TurnSmallRules, std::string> from_rule_file(const RuleFile& file);
};

// Who has a ship in orbit where, as the end of step 25's search saw it (it is built before the battles and read after
// them): per star and empire a presence flag, per star the bits of the other sides (EmpireLayout::special_index).
struct StarPresence {
    std::vector<PerEmpire<std::uint8_t>> ship{};  // [star][empire]
    std::vector<std::uint8_t> monsters{};         // [star]
};

// Presence of the ships in orbit (mode 0) of every star.
[[nodiscard]] StarPresence star_presence(const TurnState& state);

// What specials 7 and 10 do beyond the marker (they need the colony and research ports, which live in the turn loop):
// `join(star, empire)` founds the joining colony (without a planet of the planet special 7 a note is made; without a
// free colony slot the find stays where it is, and somebody may find it again in a later turn, #1474), `artifacts(star,
// empire)` gives the artifact technologies. Empty functions leave the marker only.
struct DiscoveryEffects {
    std::function<NativesJoin(int star, int empire)> join{};
    std::function<void(int star, int empire)> artifacts{};
};

// Step 25, after the battles: for every star, last first, a claimed marker of the last turn is cleared (with the
// planet specials), then the one-shot special of a star with ships of an empire (and no monster) goes to one of the
// empires drawn by weight (one draw per star): cash finds are paid, the marker becomes base + empire. Specials 7 and
// 10 (a joining colony, ancient artifacts) call `effects`.
void star_discoveries(TurnState& state, const TurnSmallRules& rules, const StarPresence& presence,
                      const DiscoveryEffects& effects = {});

// Step 27: the best crew-training skill of the colony leaders of each empire raises the crew experience of every ship
// of the empire by one plus that value per turn (and a point more for a colony building below it), capped, and the
// crew level follows.
void crew_training(TurnState& state, const TurnSmallRules& rules, const LeaderRules& leaders);

// Step 40: the controller byte of every star (the empire that holds it alone for settling) and the contested marks
// (colony bases refunded), the reservation of the free colony slots for the empires by their free planets, in
// turn order of `state.stardate` modulo the number of empires. `base_refund` = half the cost of building 11.
// `settlers_together`: fix.fleets.settlers_together. `end_base_repeats`: opt.colony.repeat_settlement_base.
void star_controller_pass(TurnState& state, int base_refund, bool settlers_together = false,
                          bool end_base_repeats = false);

// The two halves of step 40 for a turn that looks for beaten empires in between (opt.turn.beaten_at_once): who holds
// which star with the free colony slots, and the refund of the bases (building 11) without a place.
void star_holders_pass(TurnState& state, bool settlers_together);
void scrap_bases(TurnState& state, int base_refund, bool end_base_repeats);

// The empires (one bit each) with a colony ship at a star where a planet is free, whoever else is there: they may
// settle once a rival is gone (#2219).
[[nodiscard]] int empires_with_settlers(const TurnState& state);

// Half the smaller of two empires' citizens (counter +0x5A2): what a trade treaty between them is worth before the
// percentages (0x101B3C). Half of that again while pirates (event slot 14, state 2, 4 or 6) are at a star where one of
// the two has a colony (0x2346E, #944). For the growth of the treaties and for a treaty that is signed.
[[nodiscard]] int trade_treaty_base(const TurnState& state, int a, int b);

// Step 19: the treaty values grow toward their targets (trade BC +0x5A4, research RP +0x5C6, targets +0x5B4 and
// +0x5D6; empires and partners descending, one draw rnd(5) when the value is below the target and the target is not a
// multiple of 5), then the per-empire counters +0x5A2 (own citizens) and +0x5C4 (those plus the captured ones) are
// recounted from the colonies. `officer_level(leader)` = the leader's level, at most 5. *Verified* on turns of the
// original with treaties and pirates (#271, #944); the recount on the turn pairs.
void treaty_values_step(TurnState& state, const TurnSmallRules& rules, const std::function<int(int)>& officer_level);

// Step 32: the blockade marks of every star, from the warships in orbit: star +0x2A = the empires whose colonies there
// are blockaded, star +0x2B + q = by which empires the empire q is blockaded. A warship (kind 0) of an empire blocks
// the colonies of every empire it is hostile to (treaty values 4..6); one of owner 8 and above blocks all of them. Then
// every blockade by an empire without a colony at the star costs attitude: `relation(amount, blocker, blocked, star)`
// with amount = -rnd(5), stars, blocked empires and blockers from the highest down.
void star_blockade_pass(TurnState& state,
                        const std::function<void(int amount, int blocker, int blocked, int star)>& relation);

// Takes back the marks of step 32 that name an empire which has left the game since, as blocker or as blocked. Whom a
// living empire or a monster in orbit blocks as well stays blockaded. Costs no attitude and draws nothing.
void lift_blockades_of_beaten(TurnState& state);

// One colonist (the bits 16-19 race and 24-25 job of a transport word) joins colony `colony` when it has room for the
// race; false = it is lost. A farmer becomes a scientist when the planet grows no food.
bool pop_joins_colony(TurnState& state, int colony, std::uint32_t pop,
                      const std::function<int(int colony, int race)>& race_limit);

// Step 33: the pops on their way between the empire's colonies (player +0x40 count, +0x42 entries: bits 8-15 planet,
// 16-19 race, 20-23 turns left, 24-25 job) come one turn closer. One that arrives joins the colony when it has room
// (`race_limit(colony, race)`: the most pops of a race the colony can hold); without room, at a blockaded or closed
// star, or when the empire has no colony there any more, it is lost.
//
// `report(empire, planet, arrived, killed, blockaded, lost)` is called per empire for every planet pops arrived at
// (highest planet first): `killed` counts those the colony had no room for, `blockaded` is the star's blockade bit for
// the empire (the settlers' message of docs/re/turn-reports.md section 4), `lost` says why all of them are gone without
// a blockade, which the original does not tell (#1301). Empty = no report.
void pop_transports_step(TurnState& state, const std::function<int(int colony, int race)>& race_limit,
                         const std::function<void(int empire, int planet, int arrived, int killed, bool blockaded,
                                                  SettlersLost lost)>& report = {});

// Step 39: every ship in orbit of an empire takes the best drive the empire knows (`drive[empire]`, the combat speed
// follows `speed(drive, hull class)`), and every warship at a star where its empire has a colony is repaired and
// rearmed.
void ships_refresh(TurnState& state, const PerEmpire<int>& drive, const std::function<int(int, int)>& speed);

// Technology #62 lets an empire change its race picks once (docs/re/turn-sequence.md section 8, issue #172). Player
// record: the picks in use at +0x89F (31 bytes), the changed ones at +0x8BE, +0x8DD = changed, +0x8DE = in use.
// Step 4: the picks an empire changed in the last turn come into use, all but the first byte (the government).
void changed_picks_step(TurnState& state);
// Inside step 16, after the computer empire's research choice: an AI that knows the technology takes its changed picks
// at once (the new-game code prepared them) and is marked as done.
void ai_changes_picks(RecordTable& players, int empire);

// Step 43: an empire's hold mark of a star (+0x36) goes when nobody else has a ship or a colony there.
void star_hold_marks(TurnState& state);

// Step 35: hands the free ship slots (mode 5, or beyond the ship count) to the empires as owner bytes, in the order the
// original reserves them: the first as many as the invaders have built (the nine counters of
// `TurnState::invaders.built`, plus two while within the cap) get the reserved owner, then the viewer (the current
// player, single player only) up to its queued builds (cap), then round robin from stardate mod empires up to each
// empire's queued builds, the rest to the human-controlled empires. `viewer` = the current player global.
// In a table with more slots than the original's all living empires are asked in turn and nobody comes first
// (opt.newgame.room_for_ships, #1382).
void ship_slots_reserve(TurnState& state, const TurnSmallRules& rules, int viewer);
// The same with the order named: `all_in_turn` false = the original's.
void hand_out_ship_slots(TurnState& state, const TurnSmallRules& rules, int viewer, bool all_in_turn);

// Step 41, first half: the contact table of every empire (+0x584) and its range marks (+0x595) are rebuilt from the
// colonies: two empires are in contact when a colony of one lies within 1.5 times the supply range of the other, a
// range mark when it lies within the plain range. A new contact sets the empire's new-contact bit (+0x58C) and counter
// (+0x58D + k) and every changed row flags the empire in `state.moved` (the "interesting" flags). `mv` works on
// `state`.
void contact_recalc(MovementState& state, const Movement& mv);

}  // namespace openmoo2::sim
