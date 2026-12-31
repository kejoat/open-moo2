// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the winner of a battle does to a beaten colony (docs/re/turn-sequence.md section 9, docs/re/combat.md 7h,
// issue #187): bombing, biological weapons, the planet-destroying weapon, invasion with the ground fight, mind control,
// surrender, and what a colony loses on the way (a building with the colony recalculation, the whole colony, its
// owner). Pure integer code in the original's order on the original's record layout (ADR 0005).
//
// ColonyLoss holds the colony-side routines that other parts of a battle call too (the removal of a defence building
// after an auto-resolve or tactical battle, the destruction of an emptied colony); ColonyAttack is the routine that
// runs after a won battle against a colony. Routines of other areas are functions of ColonyAttackEnv; screens,
// clips, popups and message entries are stand-ins whose calls the env receives.
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "openmoo2/sim/ai_rules.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/bomb_record.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ground.hpp"
#include "openmoo2/sim/leader_rules.hpp"

namespace openmoo2::sim {

// What an invasion leaves (the original's buffer part from +0x58): both ground side blocks as the invasion info built
// them, the generator state before the ground fight (the ground combat screen replays it) and the technologies an
// ownership change captured.
struct InvasionResult {
    ground::Block attacker{};
    ground::Block defender{};
    std::uint32_t seed = 0;         // generator state before the fight
    std::uint32_t screen_seed = 0;  // and after the invasion: the ground combat screen places its troops with it
    std::array<int, 4> techs{};
    int tech_count = 0;
    int planet = -1;
};

// Why a colony cannot be taken by mind control (the messages of 0xC613B).
enum class MindControlRefusal : std::uint8_t { none, no_mind_pick, no_cruiser, officer, owner_immune };

// The human attacker's choice over a beaten colony (the original's popups): -1 leave it, 1 destroy the planet, 2 bomb,
// 3 invade, 4 mind control. `stage` 1 = the first popup, 2 = the popup after a bombing.
struct ColonyChoice {
    int colony = -1;
    int attacker = -1;
    int stage = 1;
    int bombs = 0;           // bomb and biological hits of the fleet by a trial bombardment (an estimate)
    int troops = 0;          // troops in orbit (class-1 count of the attacker's ground block)
    bool converter = false;  // a ship with the planet-destroying weapon is in orbit
    // The troops on both sides as the ground blocks count them: tanks, infantry, militia, rebels.
    std::array<int, 4> attackers{};
    std::array<int, 4> defenders{};
    MindControlRefusal mind_control = MindControlRefusal::no_mind_pick;
};

// The hits of a bombing that a human watches and may stop (0xCAB21 with 0xCA85C): `drop` applies the next one and
// returns the hits that are left; 0 or -1 (nothing is left to be hit) = finished. Hits that are not dropped are lost.
struct ColonyBombing {
    std::function<int()> drop{};
    const BombRecord* record = nullptr;  // what the bombing has destroyed so far
    int hits = 0;  // all hits; the popup counts down from the estimate (ColonyChoice::bombs), which may differ
};

// Width of the colony picture in the bombing popup by planet size: every explosion the popup shows draws its place
// (two draws below twice the distance between half the picture and the 32 pixels of an explosion).
inline constexpr std::array<int, 5> kColonyPictureWidth{56, 80, 108, 134, 150};

// What the loss of a colony needs from the caller: recalculation and travel times.
struct ColonyAttackEnv {
    std::int64_t stardate = 35000;  // campaign treaty locks, in tenths
    // ---- other areas ----
    std::function<void(int colony)> colony_calculation = [](int) {};  // 0xE2A70
    std::function<void(int ship)> remove_ship = [](int) {};           // 0xA163A
    std::function<void(int leader)> officer_pool = [](int) {};        // 0x944A3
    std::function<void(int leader)> officer_remove = [](int) {};      // 0x941C6
    std::function<void(int amount, int a, int b, int kind, int star, int flag)> relations = [](int, int, int, int, int,
                                                                                               int) {};   // 0xF975C
    std::function<void(int a, int b)> make_peace = [](int, int) {};                                       // 0x524FB
    std::function<bool(int player, int app)> may_get_tech = [](int, int) { return false; };               // 0xE412B
    std::function<void(int player, int app)> gain_tech = [](int, int) {};                                 // 0xE4204
    std::function<bool(int star, int player, int range)> range_ok = [](int, int, int) { return false; };  // 0xFF5F8
    std::function<void(int skip_owner, bool jumps_too)> recompute_etas = [](int, bool) {};                // 0x10041C
    // The tactical bombardment (0x42781, Tactical Combat on: ten volleys of the tactical fire routine against the
    // planet; not ported): fills +2..+7 of the record.
    std::function<void(const std::vector<int>& fleet, int n, BombRecord& rec)> tactical_bombardment =
        [](const std::vector<int>&, int, BombRecord&) {};
    // The human attacker's choice (the original's popups); -1 = leave the colony alone.
    std::function<int(const ColonyChoice&)> human_choice = [](const ColonyChoice&) { return -1; };
    // The popup in which a human watches the bombing (0xCAB21); it returns the next choice as `human_choice` does.
    // Empty: all hits fall at once, without the popup's own draws, and `human_choice` asks again (stage 2).
    std::function<int(const ColonyChoice&, const ColonyBombing&)> human_bombing{};
    // ---- stand-ins (their calls are what the original's stand-in log holds) ----
    // message queue entry of a destroyed colony (kind 7): planet, cause, leader removed, outpost flag, owner
    std::function<void(int planet, int cause, int leader, int outpost, int owner)> message = [](int, int, int, int,
                                                                                                int) {};
    // A colony goes to another empire by force (invasion, mind control, rising); for the counts of a campaign.
    std::function<void(int before, int after, int planet)> taken = [](int, int, int) {};
    // a rising of conquered pops was fought (messages to the owner and to the rebels' empire)
    // `owner` held the colony before the fight, `lost` = rebels that fell
    std::function<void(int colony, int rebels, int fighters, bool won, int owner, int lost)> rising =
        [](int, int, int, bool, int, int) {};
    std::function<void(int side, int x, int other)> monster_update = [](int, int, int) {};  // 0xF9711
    std::function<void(int hull)> antaran_restock = [](int) {};                             // 0x6485F
    // screens and clips: "bombing" (0xB4D02), "ground" (0xB7491), "captured_tech" (0x10D0DA), "monster_clip"
    // (0xC64AB), "planet_destroyed_clip" (0xC6513; `b` = the human who sees it)
    std::function<void(const char* what, int a, int b)> screen = [](const char*, int, int) {};
    // Just before the "ground" screen: what it replays (both side blocks as they were before the fight and the
    // generator state then). The screen itself never changes the game (#229).
    std::function<void(const InvasionResult&)> ground_replay{};
    // A colony was taken by mind control. The original tells its former owner nothing; the Remake does (#1269).
    std::function<void(int colony, int before, int after)> mind_taken = [](int, int, int) {};
    // The leader of a star died because its owner's last colony there went to another empire. The original says
    // nothing; the Remake does (#2192). A destroyed colony names him in `message`.
    std::function<void(int leader, int owner, int planet)> leader_lost = [](int, int, int) {};
    // opt.combat.computer_destroys_planets: a computer player destroyed the planet of a colony, too (#1499).
    std::function<void(int planet, int owner, int attacker)> planet_destroyed = [](int, int, int) {};
    // Just before the "bombing" screen: the record the results box lists (#278).
    std::function<void(const BombRecord&)> bomb_replay{};
    // Just before the "captured_tech" screen: the technologies the human `attacker` got with `colony` (#1196).
    std::function<void(int colony, int attacker, const InvasionResult&)> techs_replay{};
};

// The rule tables of an attack.
struct ColonyAttackRules {
    const EconomyRules* economy = nullptr;
    const CombatRules* combat = nullptr;
    const DesignRules* design = nullptr;
    const AiRules* ai = nullptr;           // the enabling technology of each building
    const LeaderRules* leaders = nullptr;  // the skill masks (mind control)
};

// 0xED713: the side block of a colony's own troops, as the garrison box of the colony screen shows them.
[[nodiscard]] ground::Block garrison_block(const EconomyState& state, const Economy& economy, const CombatRules& rules,
                                           int colony);

// The colony routines a battle calls (see the file comment).
class ColonyLoss {
public:
    // The state, rules and callbacks must outlive the object.
    ColonyLoss(EconomyState& state, const ColonyAttackRules& rules, const ColonyAttackEnv& env);

    // 0x145EA: building `kind` of the colony is gone; queued items it allowed are removed and the colony is
    // recalculated for the kinds that change it.
    void remove_building(int colony, int kind);
    // 0xDCDAC: the colony is removed (`cause` -1: no message).
    void destroy_colony(int colony, int cause);
    // 0xECF41: the colony goes to `owner`; with `info` the new owner may capture technologies of its buildings and of
    // the old owner (draws) and the list is written to it.
    void change_owner(int colony, int owner, InvasionResult* info);
    // 0xEC97C: pops above the race limits of the planet leave (draws: the pops are shuffled first).
    void population_limits(int colony);
    // 0xE5296: the per-empire masks of a star (+0x38..+0x40 without +0x3A) from its colonies.
    void star_masks(int star);
    // 0xDCEBD / 0xDD13E / 0xDD2F2: one bomb hit (returns the hits it used, 0 = none left to use), one biological hit,
    // all hits of a record.
    int bomb_hit(int colony, BombRecord& rec, int budget);
    void biological_hit(int colony, BombRecord& rec);
    void apply_bomb_hits(BombRecord& rec);
    // 0xCA85C: one pass of the bombing popup: the next hit of the record (its hit counts are used up) and the draws of
    // the explosions the popup shows for it. Returns the hits that are left, -1 when nothing is left to be hit (the
    // popup then goes on showing the old number).
    int popup_bomb_hit(BombRecord& rec);
    // 0xEC831: the two ground side blocks of an invasion of `colony` by the fleet.
    void invasion_info(const std::vector<int>& fleet, int n, int colony, ground::Block& a, ground::Block& b) const;
    // 0xED260: the pops of a colony that were conquered and are not integrated yet (pop bit 10) may rise for their own
    // empire (draws: the empire, the chance, the fighters, the rounds); when they win, the colony goes to it.
    void rising(int colony);
    // 0xB1E19 / 0xB20A1: a queue slot is removed (a queued ship is released), the whole queue.
    void delete_queue_slot(int colony, int slot);
    void clear_queue(int colony);
    // 0x4B11E: the other computer empires dislike the use of biological weapons (relations, draws).
    void biological_penalty(int attacker, int star, int amount);

    // Helpers: a human player, a draw of 1..n and the colony's planet.
    [[nodiscard]] bool human(int p) const { return layout_of(s_.players).empire(p) && s_.players.u8(p, 0x28) == 0x64; }
    [[nodiscard]] int rnd(int n) { return static_cast<int>(s_.rng.rnd(static_cast<std::uint32_t>(n))); }

protected:
    [[nodiscard]] int col_planet(int c) const { return s_.colonies.i16(c, 2); }
    void new_home_planet(int owner, int colony);         // 0xECB65
    int leader_at_lost_colony(int colony);               // 0xDCCCC
    void clear_colony_events(int colony);                // 0x2401F
    void population_owner(int colony, int owner);        // 0xECBF7
    void delete_from_queue(int colony, int item);        // 0xB206F
    [[nodiscard]] int infantry_limit(int colony) const;  // 0xED59D
    // The defender's side of a ground fight (0xEC61E, 0xEC2AF) and both sides' strengths (0xEC3CE); the attacker's
    // block `a` must hold its troops.
    void defender_side(int colony, ground::Block& a, ground::Block& b) const;

    EconomyState& s_;
    ColonyAttackRules r_;
    const ColonyAttackEnv& env_;
    Economy econ_;
};

// 0xE87D2: the winner's fleet `fleet` (n ships in orbit) beat `colony`. `presence` / `star` = the per-step tables of
// the battle search and the star of the battle (the colony count bytes and the Antaran presence bit are kept there).
class ColonyAttack : public ColonyLoss {
public:
    // The state, rules and callbacks must outlive the object.
    ColonyAttack(EconomyState& state, const ColonyAttackRules& rules, const ColonyAttackEnv& env,
                 const CampaignCombatEnv& combat_env, int num_stars, int tactical_off);

    void run(const std::vector<int>& fleet, int n, int colony, BattlePresence& presence, int star);

    // ---- parts, public for tests ----
    // 0x4267B: the bombs and biological weapons of the fleet's warships in orbit against the colony (record +0 / +1
    // set by the caller): the auto-resolve volleys with Tactical Combat off, the tactical bombardment otherwise.
    void bombardment(BombRecord& rec);
    [[nodiscard]] MindControlRefusal mind_control_refusal(int attacker, int colony) const;  // 0xC622A
    [[nodiscard]] bool mind_control_possible(int attacker, int colony) const {
        return mind_control_refusal(attacker, colony) == MindControlRefusal::none;
    }
    [[nodiscard]] bool may_surrender(int star, int defender, int attacker);  // 0xE4A09
    [[nodiscard]] bool invasion_will_succeed(int attacker, const std::vector<int>& fleet, int n, int colony,
                                             const std::uint8_t* presence_row);  // 0xCF26E
    // 0xED48B: the ground fight of an invasion; the colony changes hands when the attacker wins.
    void invade(const std::vector<int>& fleet, int n, int colony, InvasionResult& out);

private:
    [[nodiscard]] bool converter_in_orbit(const std::vector<int>& fleet, int n) const;  // 0xE86A0
    [[nodiscard]] int enemy_stars_in_range(int attacker, int defender);                 // 0xE86E7
    [[nodiscard]] int stars_of(int player) const;                                       // 0xE8739
    [[nodiscard]] bool owns_transports(int player) const;                               // 0xE8776
    [[nodiscard]] bool leader_with_skill_at(int player, int skill, int star) const;     // 0xC6052
    void landing(const ground::Block& a, const std::vector<int>& fleet);                // 0xECE05
    void break_up(int planet);
    // The two kinds of attacker decide differently what happens to the colony.
    void human_attacker(const std::vector<int>& fleet, int n, int colony, std::uint8_t* row);
    void computer_attacker(const std::vector<int>& fleet, int n, int colony, std::uint8_t* row);

    const CampaignCombatEnv& cenv_;
    int num_stars_;
    int tactical_off_;
    BombRecord rec_{};
    InvasionResult inv_{};
};

}  // namespace openmoo2::sim
