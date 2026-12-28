// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleet pass and the per-empire fleet planner (docs/re/ai-fleet-planner.md; model original/tools/ai_fleets.py).
#include "openmoo2/sim/ai_fleets.hpp"

#include <algorithm>
#include <utility>

#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

namespace {

// Player byte +0x28 of a human.
constexpr int kHuman = 100;

// Swaps the economy tables into the movement shell for the scope of one trip plan or move order (the movement port
// reads and writes the same records; the star table was copied into the shell once).
class MoveScope {
public:
    MoveScope(EconomyState& e, MovementState& m) : e_(e), m_(m) { swap(); }
    MoveScope(const MoveScope&) = delete;
    MoveScope& operator=(const MoveScope&) = delete;
    ~MoveScope() { swap(); }

private:
    void swap() {
        std::swap(e_.ships, m_.ships);
        std::swap(e_.players, m_.players);
        std::swap(e_.leaders, m_.leaders);
        std::swap(e_.colonies, m_.colonies);
        std::swap(e_.planets, m_.planets);
        std::swap(e_.rng, m_.rng);
        std::swap(e_.num_ships, m_.num_ships);
        std::swap(e_.num_colonies, m_.num_colonies);
    }
    EconomyState& e_;
    MovementState& m_;
};

}  // namespace

// Sizes the tables for a larger galaxy, more empires or more ships; does nothing for the sizes in use.
void AiFleetData::size_for(int star_slots, int planet_slots, int empire_slots, int ship_slots) {
    if (star_slots == stars && planet_slots == planets && empire_slots == rows.slots && ship_slots == ships) {
        return;
    }
    stars = star_slots;
    planets = planet_slots;
    ships = ship_slots;
    rows = AiRows{empire_slots};
    const auto s = static_cast<std::size_t>(star_slots);
    const auto e = static_cast<std::size_t>(empire_slots);
    const auto n = static_cast<std::size_t>(ship_slots);
    strength_neb.assign(2 * rows.at(ships, 0), 0);
    constexpr std::size_t kBombBytes = 4 * 2;  // against the shields 0 to 3, two bytes each
    bomb.assign(n * kBombBytes, 0);
    ship_list.assign(n * 2, 0);
    refit_gain.assign(n * 4, 0);
    colony_worth.assign(2 * rows.at(planets, 0), 0);
    star_value.assign(4 * rows.at(stars, 0), 0);
    star_threat.assign(4 * rows.at(stars, 0), 0);
    turns.assign(turns_at(stars, 0, 0), 0);
    stop_cache.assign(stop_at(stars, 0, 0), 0);
    ship_turns.assign(s * n, 0);
    ship_turns2.assign(s * n * 2, 0);
    reach.assign(4 * rows.foe_turn(stars, 0, 0, 0), 0);
    at_star.assign(4 * rows.foe_turn(stars, 0, 0, 0), 0);
    visible.assign(rows.at(stars, 0), 0);
    fleet.assign(static_cast<std::size_t>(fleet_row()) * e, 0);
    tech.assign(kRatingRecord * e, 0);
    refit_list.assign(refit_block(ships) * e, 0);
    base_worth.assign(static_cast<std::size_t>(worth_row()) * e, 0);
}

// Takes the economy tables, fills the movement shell's stars and clears the planner's marks.
namespace {
// What the original's colonies list leaves on the stack where the defence planner (0xD9A7E) reads one byte per star:
// the same in four different games and after any other screen, 2026-12-28 (#2049).
constexpr std::array<std::uint8_t, 72> kAfterColoniesList{
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 5, 5, 6, 5, 1, 4, 3, 2, 5, 2, 3, 2, 3, 4, 3, 4, 4,
    5, 4, 4, 4, 4, 4, 2, 2, 4, 4, 4, 4, 6, 5, 4, 5, 4, 4, 3, 5, 4, 2, 4, 5, 3, 5, 4, 5, 4, 5, 4, 4, 5, 4, 5, 7};
}  // namespace

std::span<const std::uint8_t> AiFleets::bytes_after_colonies_list() noexcept {
    return kAfterColoniesList;
}

AiFleets::AiFleets(Ai& ai, MovementState& ms, const MovementRules& mr, const LeaderRules& lr, AiFleetData& fd,
                   const AiFleetEnv& env)
    : ai_(ai), ms_(ms), mr_(mr), lr_(lr), fd_(fd), env_(env) {
    ms_.take_stars(ai_.state().stars, true);
    const int star_slots = ai_.state().stars.count();
    const int planet_slots = ai_.state().planets.count();
    const int empire_slots = layout_of(ai_.state().players).slots;
    fd_.size_for(star_slots, planet_slots, empire_slots, ai_.state().ships.count());
    // Changes nothing after the data pass.
    ai_.data().size_for(star_slots, planet_slots, empire_slots, ai_.state().colonies.count());
    star_marks_.assign(static_cast<std::size_t>(star_slots) * 10, 0);
    monster_at_.assign(static_cast<std::size_t>(star_slots), 0);
    defence_stale_.assign(static_cast<std::size_t>(star_slots), 0xFF);
    if (env_.colonies_list_seen) {
        set_defence_stale_bytes(bytes_after_colonies_list());
    }
    ms_.num_stars = env_.num_stars;
    ms_.num_players = ai_.state().num_players;
    ms_.num_ships = ai_.state().num_ships;
    ms_.num_colonies = ai_.state().num_colonies;
}

// The movement port's trip plan for the ships; turns 0xFF and ok 0 when the original's loop would not end.
std::array<std::uint8_t, kTripSize> AiFleets::plan_trip(const std::vector<int>& ships, int dest) {
    MoveScope scope(ai_.state(), ms_);
    Movement mv(ms_, mr_, lr_);
    auto trip = mv.plan_trip(ships, dest);
    if (!trip) {
        OPENMOO2_LOG_TRACE("sim", "ai fleet: no trip of ships [{}] to star {} (the original's loop does not end)",
                           joined(ships), dest);
        // the original's trip loop would not end: no trip (an endless loop of the original, see original-bugs.md)
        std::array<std::uint8_t, kTripSize> none{};
        none[4] = 0xFF;
        return none;
    }
    return *trip;
}

// The movement port's order: the ships start their trip to `dest`.
void AiFleets::set_destination(const std::vector<int>& ships, int dest,
                               const std::array<std::uint8_t, kTripSize>& trip) {
    {
        MoveScope scope(ai_.state(), ms_);
        Movement mv(ms_, mr_, lr_);
        mv.set_destination(ships, dest, trip);
    }
    OPENMOO2_LOG_TRACE("sim", "ai fleet: order for ships [{}] to star {} (turns {}, ok {})", joined(ships), dest,
                       static_cast<int>(trip[4]), static_cast<int>(trip[5]));
    // The original's move order then calls 0xA1C0D when the list holds a colony or outpost ship (kind 1 / 4; the
    // movement port only records the effect `ship_refresh`): their target planet (+0x1C) becomes -1 and +0x24 0.
    auto& sh = st().ships;
    for (const int i : ships) {
        if (sh.u8(i, 0x11) == 1 || sh.u8(i, 0x11) == 4) {
            sh.w16(i, 0x1C, 0xFFFF);
            sh.w16(i, 0x24, 0);
        }
    }
}

// Removes a ship from the game (movement port).
void AiFleets::remove_ship(int slot) {
    MoveScope scope(ai_.state(), ms_);
    Movement mv(ms_, mr_, lr_);
    OPENMOO2_LOG_TRACE("sim", "ai fleet: ship {} is removed", slot);
    mv.remove_ship(slot);
}

// Takes a leader off his ship or post into the pool.
void AiFleets::officer_to_pool(int leader) {
    const int star = post_star(leader);
    {
        MoveScope scope(ai_.state(), ms_);
        Movement mv(ms_, mr_, lr_);
        mv.leader_release(leader);
    }
    governor_left(leader, star);
    OPENMOO2_LOG_TRACE("sim", "ai fleet: leader {} goes to the pool (governed star {})", leader, star);
}

// The leader leaves the game.
void AiFleets::officer_dismiss(int leader) {
    const int star = post_star(leader);
    {
        MoveScope scope(ai_.state(), ms_);
        Movement mv(ms_, mr_, lr_);
        mv.leader_dismiss(leader);
    }
    governor_left(leader, star);
    OPENMOO2_LOG_TRACE("sim", "ai fleet: leader {} is dismissed (governed star {})", leader, star);
}

namespace {
constexpr int kLeaderKind = 0x23, kLeaderPlace = 0x35, kLeaderEmployer = 0x3A, kKindGovernor = 1;
}

// The star a governor is posted at, -1 for others.
int AiFleets::post_star(int leader) const {
    const auto& leaders = ai_.state().leaders;
    return leaders.u8(leader, kLeaderKind) == kKindGovernor ? leaders.i16(leader, kLeaderPlace) : -1;
}

// A governor's star and his empire lose him.
void AiFleets::governor_left(int leader, int star) {
    constexpr int kStarGovernors = 0x42;
    const auto& leaders = st().leaders;
    const int employer = leaders.i8(leader, kLeaderEmployer);
    if (leaders.u8(leader, kLeaderKind) != kKindGovernor || employer < 0) {
        return;
    }
    if (star >= 0) {  // the movement port works on a copy of the stars
        st().stars.w8_of(star, kStarGovernors, employer, 0xFF);
    }
    if (env_.recalculate) {
        ai_.player_calculations(employer);  // 0xE2D72
    }
}

// Little endian access to the byte tables of AiFleetData; fleet() and ship_at() read them.
std::uint32_t AiFleets::rd32(const ByteTable& t, std::size_t off) {
    const std::uint8_t* b = t.run(off, 4);
    return b == nullptr ? 0U
                        : static_cast<std::uint32_t>(b[0]) | static_cast<std::uint32_t>(b[1]) << 8 |
                              static_cast<std::uint32_t>(b[2]) << 16 | static_cast<std::uint32_t>(b[3]) << 24;
}

void AiFleets::wr32(ByteTable& t, std::size_t off, std::uint32_t v) {
    if (std::uint8_t* b = t.run(off, 4); b != nullptr) {
        for (std::size_t k = 0; k < 4; ++k) {
            b[k] = static_cast<std::uint8_t>(v >> (8 * k));
        }
    }
}

int AiFleets::rd16(const ByteTable& t, std::size_t off) {
    const std::uint8_t* b = t.run(off, 2);
    return b == nullptr ? 0 : static_cast<std::int16_t>(static_cast<std::uint16_t>(b[0] | b[1] << 8));
}

void AiFleets::wr16(ByteTable& t, std::size_t off, int v) {
    if (std::uint8_t* b = t.run(off, 2); b != nullptr) {
        b[0] = static_cast<std::uint8_t>(v);
        b[1] = static_cast<std::uint8_t>(v >> 8);
    }
}

int AiFleets::fleet(int p, int star) const {
    return rd16(fd_.fleet, static_cast<std::size_t>(p * fd_.fleet_row() + star * 2));
}

void AiFleets::set_fleet(int p, int star, int v) {
    wr16(fd_.fleet, static_cast<std::size_t>(p * fd_.fleet_row() + star * 2), v);
}

int AiFleets::ship_at(int k) const {
    return rd16(fd_.ship_list, static_cast<std::size_t>(k * 2));
}

// One empire's turn: marks, then its missions in the original's order (attack_fleets(kind, x) runs 3 kinds twice).
void AiFleets::planner(int p) {
    p_ = p;
    OPENMOO2_LOG_TRACE("sim", "ai fleet: planner of empire {}", p);
    colonisable_planets();
    std::ranges::fill(star_marks_, std::uint8_t{0});
    mark_enemy_stars();
    std::ranges::fill(monster_at_, std::uint8_t{0});
    // Which monster is in orbit of which star.
    const auto& sh = st().ships;
    for (int i = st().num_ships - 1; i >= 0; --i) {
        const int owner = sh.i8(i, 0x63);
        if (layout_of(st().players).special(owner) && sh.u8(i, 0x64) == 0) {
            const int star = sh.i16(i, 0x65);
            if (star >= 0 && star < fd_.stars) {
                monster_at_[static_cast<std::size_t>(star)] = static_cast<std::uint8_t>(owner);
            }
        }
    }
    drop_assigned_planets();
    invasion_plan();
    attack_fleets(6, 2);
    defence();
    attack_fleets(1, 2);
    colony_ships();
    attack_fleets(2, 2);
    attack_fleets(6, 0);
    attack_fleets(1, 0);
    attack_fleets(2, 0);
    transports();
    idle_fleets();
    // Gathering only with every fleet accounted for, or on the easiest level.
    if (ai_.data().empire_s16(p, 0x18) == ai_.data().empire_s16(p, 0x0A) || env_.difficulty == 0) {
        gather_fleets();
    }
    colonisable_.clear();
}

// Every computer empire with drives, from the last to the first; then the monsters move.
void AiFleets::fleet_pass() {
    const auto& pl = st().players;
    for (int p = st().num_players - 1; p >= 0; --p) {
        if (pl.u8(p, 0x28) == kHuman || pl.u8(p, 0x5A0) == 0) {
            continue;
        }
        if (pl.u8(p, 0x8BC) == 0 && env_.event9_running) {
            OPENMOO2_LOG_DEBUG("sim", "ai fleet pass: empire {} skipped while the event of slot 9 runs", p);
            continue;
        }
        planner(p);
    }
    monster_moves();
}

}  // namespace openmoo2::sim
