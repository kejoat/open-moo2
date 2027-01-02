// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The battles of turn step 25 (docs/re/turn-sequence.md section 9, issue #187): which sides meet at which star, the
// attacker's target (the computer player's choice by fleet strengths, the monsters' random pick, the human's choice
// as a hook), the battle itself (the auto-resolve battle of combat.hpp on the campaign tables, or a tactical battle
// through a hook) and the bookkeeping after it (retreats, lost transports, the presence marks the star discoveries
// read). Pure integer code in the original's order on the original's record layout, no I/O (ADR 0005).
//
// Routines of other areas are functions of BattleEnv: the AI's strength estimates, ship and officer removal, the
// attack on a beaten colony (colony_attack.hpp), the monster and Antaran bookkeeping; the turn loop wires them.
#include <array>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/combat_summary.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

inline constexpr SpecialOwner kPayingMonster = SpecialOwner::monster_3;  // asks for money at a human's colony (#262)
inline constexpr int kMonsterDemand = 500;                               // BC
inline constexpr int kBattlePresenceBytes = 11;                          // per star and empire

// Which sides are present at each star.
// The per-step tables of the battle search (the original's arrays of the step).
struct BattlePresence {
    // [star][empire * 11 + k]: k 0..4 = ships of kind k in orbit, 5 = a transport (kind 2) in orbit, 6 = ships in
    // orbit, 7 = colonies, 8..9 (u16) = transports arriving next turn, 10 = transports on the way.
    std::vector<std::array<std::uint8_t, kMostEmpires * kBattlePresenceBytes>> player{};
    std::vector<std::uint8_t> nonplayer{};  // [star] bit EmpireLayout::special_index: ships of this side in orbit
    std::vector<std::uint32_t> needs{};     // [star] bit EmpireLayout::side_index: this side has to attack there
    [[nodiscard]] std::uint8_t& at(int star, int empire, int k) {
        return player.at(static_cast<std::size_t>(star))
            .at(static_cast<std::size_t>(empire * kBattlePresenceBytes + k));
    }
};

// One battle as the combat routine gets it.
struct BattleFight {
    int attacker = 0;
    int defender = 0;
    int star = 0;
    int colony = -1;        // the colony that takes part (the attacker chose its planet), -1 none
    std::vector<int> fa{};  // campaign ships of the attacker in orbit
    std::vector<int> fd{};  // and of the defender
    int ai_retreat = 1;     // tactical battle: a computer side may retreat (it owns another colony)
    // Attacker, defender: an empire that owns another colony to go to, and no hyperspace flux destroys its ships on the
    // way (opt.combat.auto_may_retreat, #707, #1246).
    std::array<bool, 2> refuge{};
};

// A default that gives an object back is a named function, not a lambda: in a debug build of MSVC the lambda of such a
// default gave nothing back (seen 2026-12-25 with base_name; taken for a mix-up with a lambda of another file).
[[nodiscard]] inline std::array<int, 4> no_bombs(int /*ship*/) {
    return {};
}
// No battle chosen: side and colony -1.
[[nodiscard]] inline std::pair<int, int> no_target(int /*star*/, int /*human*/) {
    return {-1, -1};
}
// The fleet at the home of the invaders: one ship of hull class 4.
[[nodiscard]] inline std::array<int, 9> usual_home_ships() {
    return {0, 0, 0, 0, 1};
}

// Functions of other areas the battle search calls (the defaults do nothing or return "none").
struct BattleEnv {
    // the computer player's estimates (the AI port): strength of a ship against a side (low 16 bits), bomb
    // strengths against planetary shields 0..3, a colony's orbital base and ground defence against a side, the worth
    // of an enemy colony
    std::function<int(int ship, int foe)> strength = [](int, int) { return 0; };
    std::function<std::array<int, 4>(int ship)> bomb_strengths = no_bombs;
    std::function<int(int colony, int player)> orbital_base = [](int, int) { return 0; };
    std::function<int(int colony, int player)> ground_defence = [](int, int) { return 0; };
    std::function<int(int colony, int player)> colony_value = [](int, int) { return 0; };
    // campaign bookkeeping
    std::function<void(int ship)> remove_ship = [](int) {};
    std::function<void(int leader)> officer_pool = [](int) {};
    std::function<void(int leader)> officer_remove = [](int) {};
    std::function<bool()> flux_running = [] { return false; };
    // decisions of the human: the select-combat dialog of an attacking human -> (side, colony), (-1, -1) = none;
    // a monster's demand at a human colony -> -1 refuses
    std::function<std::pair<int, int>(int star, int human)> human_target = no_target;
    std::function<int(int defender, int star)> monster_popup = [](int, int) { return -1; };
    // the trip of a campaign ship to another star (the paid monster leaves)
    std::function<void(int ship, int star)> send_ship = [](int, int) {};
    // A battle is about to start in which the human is the defender (single player, a battle that really happens: the
    // original's "attacks" popup, shown before the fight whatever its kind): attacker, defender, colony slot (-1 none),
    // star.
    std::function<void(int attacker, int defender, int colony, int star)> attacked = [](int, int, int, int) {};
    // before it, when a computer empire attacks as planned: its leader says why; the wordings the scene draws with
    std::function<int(int attacker, int defender, int message)> speech = [](int, int, int) { return 0; };
    // Every battle that happens, whoever fights it and however: before anything of it, and after its effects. No effect
    // on the simulation.
    std::function<void(const BattleFight&)> begins = [](const BattleFight&) {};
    std::function<void(const BattleFight&)> fought = [](const BattleFight&) {};
    // After an auto-resolve battle with a human side: the report as the end-of-combat box shows it.
    std::function<void(const BattleFight&, int result)> auto_battle_done = [](const BattleFight&, int) {};
    // The human's ships without a warship are lost with a battle for a star or a colony that is gone (0xE6B44), told
    // before they go.
    std::function<void(int owner)> noncombat_lost = [](int) {};
    // A human battle that must be calculated even with Tactical Combat on.
    std::function<bool(const BattleFight&)> force_strategic{};
    // The battle: the auto-resolve routine and the tactical battle. Both
    // return the 16-bit result of the original's routine (> 0 the attacker won, < 0 the defender, 0 nobody)
    std::function<int(const BattleFight&)> strategic = [](const BattleFight&) { return 0; };
    // The tactical battle may reorder f.fa / f.fd: the original's combat routine sorts both arrays by hull class in
    // place (the defenders only when the battle goes past its no-battle shortcut), and what follows the battle reads
    // them.
    std::function<int(BattleFight&)> tactical = [](BattleFight&) { return 0; };
    // after the battle: the attacker's ships in orbit beat the colony (bombing, invasion, ...: ColonyAttack in
    // colony_attack.hpp); the presence tables of the step and the star are passed on
    std::function<void(const std::vector<int>& fleet, int colony, BattlePresence& presence, int star)> colony_beaten =
        [](const std::vector<int>&, int, BattlePresence&, int) {};
    std::function<void(int empire)> orion_leader = [](int) {};  // the guardian of the extra star was beaten
    std::function<void(int empire)> eliminate = [](int) {};     // an empire without colonies leaves the game
};

// Whether the guardian of the special star, as the attacker of a battle there, still stands at the star: then nobody
// has won, whatever the battle's result says (fix.combat.guardian_must_fall, #2589, #3045).
[[nodiscard]] bool guardian_holds_out(const EconomyState& tables, int attacker, int star);

// Finds and fights the battles of one turn.
class BattleSearch {
public:
    BattleSearch(EconomyState& state, int num_stars, int tactical_off, int game_mode, BattleEnv env);

    // Step 25 up to the retreat pass: the presence tables, the battle list and every battle (game modes 0 and 1).
    void run();
    // The end of the step, after the retreat pass and the star discoveries: empires without a colony are
    // eliminated, the "last attacker" byte of the others is reset.
    void eliminated_players();

    BattlePresence presence{};
    int battles = 0;  // battles fought (for reports)
    // Globals the step writes besides the tables: the "something happened to empire k" flags (both sides of a
    // battle, an attacking human) and the current player (the human whose select-combat dialog is shown).
    PerEmpire<std::uint8_t>* interesting = nullptr;
    int* current_player = nullptr;
    // A human who attacks the extra star, which needs no question, becomes the current player too, so his ships stand
    // on the left like in every other attack (TurnState::people_equal). The original leaves the one who sat there last.
    bool attacker_in_front = false;
    // fix.combat.lost_colony_retreat: a colony that a battle destroyed counts no more for its side's retreat.
    bool fix_lost_colony_retreat = false;
    // fix.combat.guardian_must_fall: no prize while the guardian is still at its star (the limit of 50 rounds, #2111).
    bool fix_guardian_must_fall = false;
    // fix.ai.plan_owner: a fleet whose planet was lost in an earlier battle of this turn has no secret plan (#2668).
    bool fix_plan_owner = false;
    // fix.ai.strong_ships: the worth of a colony as a target is not cut at 32 bits (#2586).
    bool fix_strong_ships = false;

    // ---- the parts, public for tests ----
    void build_presence();
    [[nodiscard]] bool may_attack(int a, int b);
    void collect_targets(int star, int attacker);
    [[nodiscard]] int pick_attacker(int star);
    [[nodiscard]] std::pair<int, int> pick_star_and_attacker();
    // (side, colony, flag)
    [[nodiscard]] std::array<int, 3> ai_target(int star, int player);
    [[nodiscard]] std::pair<int, int> npc_target(int star, int side);
    int one_battle(int star, int attacker, int side, int planet, int flag);

private:
    // Rows of the presence tables: the stars, the extra star and spare ones.
    [[nodiscard]] int presence_rows() const;
    // What the computer player compares when it picks a target.
    struct Strengths {                                  // places: EmpireLayout::side_index
        std::array<std::uint32_t, kMostSides> enemy{};  // the sides' strengths against the player
        std::array<std::uint32_t, kMostSides> own{};    // the player's strength against each side
        std::array<std::uint32_t, 4> bombs{};           // the player's bombs against planetary shield 0..3
    };
    [[nodiscard]] Strengths strength_info(int star, int player);
    // (value, colony)
    [[nodiscard]] std::pair<std::uint32_t, int> best_colony_target(const Strengths& s, int star, int player, int prev);
    void collect_ships(int star, int attacker, int defender, std::vector<int>& fa, std::vector<int>& fd) const;
    int dispatch(int attacker, std::vector<int>& fa, int defender, std::vector<int>& fd, int star, int colony,
                 int flag);
    void determine_retreat(int star, int side, int colony);
    // The side keeps a colony at the star when it loses the battle for `colony` (-1 none): its ships stay.
    [[nodiscard]] bool keeps_colony(int star, int side, int colony);
    [[nodiscard]] bool takes_money(int star) const;
    // A hyperspace flux runs and takes the ships of this side that withdraw.
    [[nodiscard]] bool flux_takes(int side) const;
    void kill_noncombat(const std::vector<int>& fleet);
    void speech(int attacker, int defender);
    void reset_presence(int star, int side);
    // The empire has beaten the guardian: its mark and the prize.
    void guardian_beaten(int star, int guardian, int empire);
    void pay_monster(int player, int from, int to);
    void update_needs(int star, int a, int b);
    [[nodiscard]] bool human(int p) const;
    [[nodiscard]] bool ai_can_retreat(int p, int colony) const;
    [[nodiscard]] bool anomaly_at(int star) const;
    // A random number 1..n from the game's generator.
    [[nodiscard]] int rnd(int n) { return static_cast<int>(s_.rng.rnd(static_cast<std::uint32_t>(n))); }

    EconomyState& s_;
    int num_stars_;
    int tactical_off_;
    int game_mode_;
    BattleEnv env_;
    std::vector<std::uint8_t> list_{};    // the battle stars
    std::vector<int> target_colonies_{};  // targets of the current attacker
    std::vector<int> target_sides_{};
    int current_ = -1;  // star of the battle that runs
};

// The best known components of an empire as the auto-resolve loader reads them (0x56B26 .. 0x5EB39, 0x56D3A;
// docs/re/combat.md 7g); sides 8 and above have fixed answers.
class TechLookups {
public:
    TechLookups(const RecordTable& players, const DesignRules& design, const CombatRules& combat)
        : pl_(players), d_(design), c_(combat) {}
    // The best component of each kind the empire knows.
    [[nodiscard]] int missile(int p) const;
    [[nodiscard]] int beam(int p) const;
    [[nodiscard]] int bomb(int p) const;
    [[nodiscard]] int shield(int p) const;
    [[nodiscard]] int drive(int p) const;
    [[nodiscard]] int computer(int p) const;
    [[nodiscard]] int armour(int p) const;
    [[nodiscard]] int attack(int p) const;
    [[nodiscard]] int hull_special(int p, int hull) const;

private:
    // The technology is known; the best known weapon of one of two kinds.
    [[nodiscard]] bool known(int p, int tech) const;
    [[nodiscard]] int best_weapon(int p, int kind_a, int kind_b, int fallback) const;
    const RecordTable& pl_;
    const DesignRules& d_;
    const CombatRules& c_;
};

// What the auto-resolve battle of the campaign calls outside the combat rules: ship and officer bookkeeping on the
// campaign tables (they are lent back while it runs), the relations change, and the parts that are not ported.
struct CampaignCombatEnv {
    std::function<void(int ship)> remove_ship = [](int) {};
    std::function<void(int leader)> officer_pool = [](int) {};
    std::function<void(int leader)> officer_remove = [](int) {};
    std::function<void(int amount, int a, int b, int kind, int star, int flag)> relations = [](int, int, int, int, int,
                                                                                               int) {};
    std::function<void(int ship)> refresh_ship = [](int) {};                // the strategic equipment update (0x5794B)
    std::function<int(int ship)> design_structure = [](int) { return 0; };  // structure of an empire's ship
    std::function<int(int leader)> officer_level = [](int) { return 0; };
    // a lost defence building (0x145EA after the byte: ColonyLoss::remove_building) and colony destruction (0xDCDAC:
    // ColonyLoss::destroy_colony) on the campaign tables; the end-of-combat message, the monster state, the
    // Antaran counters
    std::function<void(int colony, int kind)> building_lost = [](int, int) {};
    std::function<void(int a, int b, int star, int flags, int result)> message = [](int, int, int, int, int) {};
    // The counts of the end-of-combat report (combat.hpp CombatSummary), from the same place as `message`.
    std::function<void(const CombatSummary&)> summary = [](const CombatSummary&) {};
    std::function<void(int colony)> destroy_colony = [](int) {};
    std::function<void(int side, int x, int other)> monster = [](int, int, int) {};
    std::function<void(int hull, bool defence)> antaran = [](int, bool) {};
    // the defender's minefield has struck: ships it destroyed, of so many of the attacker (the forecast counts them)
    std::function<void(int lost, int ships)> minefield = [](int, int) {};
    // the extra star's ships by hull class; the loader writes the largest one it adds into the counter
    std::function<std::array<int, 9>()> home_ships = usual_home_ships;
};

// The auto-resolve battle (0x40148) on the campaign tables of `state`: the tables move into a CombatState for the
// battle and back afterwards; the generator is the state's. `rounds` gets how many it took.
int campaign_strategic_combat(EconomyState& state, const BattleFight& fight, int num_stars, int tactical_off,
                              const CombatRules& combat, const DesignRules& design, const CampaignCombatEnv& env,
                              int* rounds = nullptr);

// The bombardment of a beaten colony with Tactical Combat off (0x4257E): the auto-resolve records of the fleet's
// warships and of the colony, then three volleys (missiles, beams, bombs) of every record against the planet. Returns
// the planet's damage / 40, the number of bomb hits.
int campaign_bombardment(EconomyState& state, const std::vector<int>& fleet, int n, int colony, int num_stars,
                         int tactical_off, const CombatRules& combat, const DesignRules& design,
                         const CampaignCombatEnv& env);

}  // namespace openmoo2::sim
