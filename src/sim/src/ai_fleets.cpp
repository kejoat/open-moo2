// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleet pass and the per-empire fleet planner (docs/re/ai-fleet-planner.md; model original/tools/ai_fleets.py).
#include "openmoo2/sim/ai_fleets.hpp"

#include <algorithm>
#include <utility>

namespace openmoo2::sim {

namespace {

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

AiFleets::AiFleets(Ai& ai, MovementState& ms, const MovementRules& mr, const LeaderRules& lr, AiFleetData& fd,
                   const AiFleetEnv& env)
    : ai_(ai), ms_(ms), mr_(mr), lr_(lr), fd_(fd), env_(env) {
    auto& from = ai_.state().stars.bytes();
    auto& to = ms_.stars.bytes();
    std::fill(to.begin(), to.end(), std::uint8_t{0});
    std::copy(from.begin(), from.begin() + static_cast<std::ptrdiff_t>(std::min(from.size(), to.size())), to.begin());
    ms_.num_stars = env_.num_stars;
    ms_.num_players = ai_.state().num_players;
    ms_.num_ships = ai_.state().num_ships;
    ms_.num_colonies = ai_.state().num_colonies;
}

std::array<std::uint8_t, kTripSize> AiFleets::plan_trip(const std::vector<int>& ships, int dest) {
    MoveScope scope(ai_.state(), ms_);
    Movement mv(ms_, mr_, lr_);
    auto trip = mv.plan_trip(ships, dest);
    if (!trip) {
        // the original's trip loop would not end: no trip (an endless loop of the original, see original-bugs.md)
        std::array<std::uint8_t, kTripSize> none{};
        none[4] = 0xFF;
        return none;
    }
    return *trip;
}

void AiFleets::set_destination(const std::vector<int>& ships, int dest,
                               const std::array<std::uint8_t, kTripSize>& trip) {
    {
        MoveScope scope(ai_.state(), ms_);
        Movement mv(ms_, mr_, lr_);
        mv.set_destination(ships, dest, trip);
    }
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

void AiFleets::remove_ship(int slot) {
    MoveScope scope(ai_.state(), ms_);
    Movement mv(ms_, mr_, lr_);
    mv.remove_ship(slot);
}

void AiFleets::officer_to_pool(int leader) {
    MoveScope scope(ai_.state(), ms_);
    Movement mv(ms_, mr_, lr_);
    mv.leader_release(leader);
}

void AiFleets::officer_dismiss(int leader) {
    MoveScope scope(ai_.state(), ms_);
    Movement mv(ms_, mr_, lr_);
    mv.leader_dismiss(leader);
}

std::uint32_t AiFleets::rd32(const std::vector<std::uint8_t>& t, std::size_t off) {
    return static_cast<std::uint32_t>(t[off]) | static_cast<std::uint32_t>(t[off + 1]) << 8 |
           static_cast<std::uint32_t>(t[off + 2]) << 16 | static_cast<std::uint32_t>(t[off + 3]) << 24;
}

void AiFleets::wr32(std::vector<std::uint8_t>& t, std::size_t off, std::uint32_t v) {
    for (std::size_t k = 0; k < 4; ++k) {
        t[off + k] = static_cast<std::uint8_t>(v >> (8 * k));
    }
}

int AiFleets::rd16(const std::vector<std::uint8_t>& t, std::size_t off) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(t[off] | t[off + 1] << 8));
}

void AiFleets::wr16(std::vector<std::uint8_t>& t, std::size_t off, int v) {
    t[off] = static_cast<std::uint8_t>(v);
    t[off + 1] = static_cast<std::uint8_t>(v >> 8);
}

int AiFleets::fleet(int p, int star) const {
    return rd16(fd_.fleet, static_cast<std::size_t>(p * 0x92 + star * 2));
}

void AiFleets::set_fleet(int p, int star, int v) {
    wr16(fd_.fleet, static_cast<std::size_t>(p * 0x92 + star * 2), v);
}

int AiFleets::ship_at(int k) const {
    return rd16(fd_.ship_list, static_cast<std::size_t>(k * 2));
}

void AiFleets::planner(int p) {
    p_ = p;
    colonisable_planets();
    star_marks_.fill(0);
    mark_enemy_stars();
    monster_at_.fill(0);
    const auto& sh = st().ships;
    for (int i = st().num_ships - 1; i >= 0; --i) {
        const int owner = sh.i8(i, 0x63);
        if (owner > 7 && sh.u8(i, 0x64) == 0) {
            const int star = sh.i16(i, 0x65);
            if (star >= 0 && star < 72) {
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
    const auto& info = ai_.data().empire;
    const auto i16 = [&info](int off) {
        return static_cast<int>(static_cast<std::int16_t>(info[static_cast<std::size_t>(off)] |
                                                          info[static_cast<std::size_t>(off + 1)] << 8));
    };
    if (i16(p * kAiEmpireInfo + 0x18) == i16(p * kAiEmpireInfo + 0x0A) || env_.difficulty == 0) {
        gather_fleets();
    }
    colonisable_.clear();
}

void AiFleets::fleet_pass() {
    const auto& pl = st().players;
    for (int p = st().num_players - 1; p >= 0; --p) {
        if (pl.u8(p, 0x28) == kHuman || pl.u8(p, 0x5A0) == 0) {
            continue;
        }
        if (pl.u8(p, 0x8BC) == 0 && env_.event9_running) {
            continue;
        }
        planner(p);
    }
    monster_moves();
}

}  // namespace openmoo2::sim
