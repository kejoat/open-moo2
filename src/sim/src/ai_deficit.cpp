// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The treasury deficit sale of turn step 31 (0xEE0B0, docs/re/economy.md "Deficit sale"): before an empire's income is
// added, an empire whose treasury plus income is negative scraps ships, sells buildings, sends spies home and dismisses
// leaders until the sum is not negative, in a fixed order of passes. Every empire runs it, the human one too.
#include <array>
#include <cstdint>
#include <vector>

#include "ai_internal.hpp"
#include "leader_service.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/campaign_marks.hpp"

namespace openmoo2::sim {
using namespace aiu;

namespace {
// Offsets in the player, ship, star, leader and colony records.
constexpr int kPTreasury = 0x32, kPKind = 0x28, kPCommand = 0x3A, kPCommandUsed = 0x3C, kPGovernment = 0x89F,
              kPSpies = 0xE57;
constexpr int kShHull = 0x10, kShKind = 0x11, kShCost = 0x5E, kShOwner = 0x63, kShMode = 0x64, kShStar = 0x65,
              kShX = 0x67, kShY = 0x69, kShOfficer = 0x74, kShTask = 0x7F;
constexpr int kStX = 0x0F, kStY = 0x11, kStColonised = 0x38;
constexpr int kLdKind = 0x23, kLdLoc = 0x35, kLdTimer = 0x37, kLdState = 0x39, kLdEmployer = 0x3A;
constexpr int kCQueue = 0x115, kCBuildings = 0x136;
constexpr int kShipScrapped = 7, kHuman = 100;
constexpr int kNoValue = 0x7FFF;
// The buildings an empire with the research-fallback flag sells every turn (0xED904, read from the last).
constexpr std::array<int, 4> kResearchBuildings{35, 19, 30, 6};
// The passes over the ships: (only ships whose scrapping pays, only ships without a fleet task, ship kind).
struct ScrapPass {
    bool paying;
    bool idle;
    int kind;
};
constexpr std::array<ScrapPass, 8> kOverCommand{{{true, true, 4},
                                                 {true, false, 4},
                                                 {true, true, 2},
                                                 {true, true, 0},
                                                 {false, true, 4},
                                                 {false, false, 4},
                                                 {false, true, 2},
                                                 {false, true, 0}}};
constexpr std::array<ScrapPass, 8> kAfterFirstSale{{{true, true, 4},
                                                    {true, false, 4},
                                                    {false, true, 4},
                                                    {false, false, 4},
                                                    {true, true, 2},
                                                    {true, true, 0},
                                                    {false, true, 2},
                                                    {false, true, 0}}};
constexpr std::array<ScrapPass, 6> kAfterSecondSale{
    {{true, false, 2}, {false, false, 2}, {true, true, 1}, {false, true, 1}, {true, false, 1}, {false, false, 1}}};
constexpr std::array<ScrapPass, 2> kAfterSpies{{{true, false, 0}, {false, false, 0}}};

// 32-bit cut as the original's registers make it.
std::int32_t s32(std::int64_t v) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(v & 0xFFFFFFFF));
}
}  // namespace

// Sells until treasury plus income is not negative; the hooks reach into the turn loop.
void Ai::cover_deficit(int p, const DeficitHooks& hooks) {
    auto& pl = s_.players;
    auto& col = s_.colonies;
    auto& sh = s_.ships;
    const bool human = pl.u8(p, kPKind) == kHuman;
    // Money to the treasury; the test for a deficit; a message for the summary.
    const auto treasury_add = [&](std::int64_t v) {
        pl.w32(p, kPTreasury, static_cast<std::int64_t>(pl.u32(p, kPTreasury)) + v);
        if (!human) {  // a computer empire gets the difficulty level on top of every sale
            pl.w32(p, kPTreasury, static_cast<std::int64_t>(pl.u32(p, kPTreasury)) + s_.difficulty);
        }
    };
    const auto in_deficit = [&] {
        return s32(static_cast<std::int64_t>(static_cast<std::int32_t>(pl.u32(p, kPTreasury))) + pl.i16(p, pBcNet)) < 0;
    };
    const auto message = [&](int kind, int a, int b, int c) {
        if (hooks.message) {
            hooks.message(p, {kind, a, b, c});
        }
    };

    // Removes a building, by the turn loop's routine when there is one.
    const auto remove_building = [&](int c, int id) {
        if (hooks.remove_building) {
            hooks.remove_building(c, id);
        } else if (econ_.remove_building(c, id)) {
            colony_calculation(c);
        }
    };

    // An empire with nothing useful left to research sells its research buildings (0xED908); a queue head of one of
    // them becomes trade goods.
    if (pl.u8(p, pResearchFallback) != 0) {
        bool sold = false;
        for (int c = s_.num_colonies - 1; c >= 0; --c) {
            if (col.i8(c, 0) != p) {
                continue;
            }
            for (const int id : kResearchBuildings) {
                if (col.u8(c, kCBuildings + id) != 0) {
                    const int refund = td(er_.building_cost[static_cast<std::size_t>(id)], 2);
                    remove_building(c, id);
                    treasury_add(refund);
                    sold = true;
                }
                if (col.i16(c, kCQueue) == id) {
                    col.w16(c, kCQueue, 0xFFFE);
                }
            }
        }
        if (sold) {
            player_calculations(p);
        }
    }
    if (!in_deficit()) {
        return;
    }

    OPENMOO2_LOG_DEBUG("sim", "deficit: empire {} is short (treasury {}, income {}), covering it", p,
                       static_cast<std::int32_t>(pl.u32(p, kPTreasury)), pl.i16(p, pBcNet));
    // The order of the ships: the strength of each warship against the empires it is in contact with, else against
    // the human empires, else against every living empire, per foe and hull size; the weakest goes first.
    const int np = s_.num_players;
    std::vector<bool> foe(static_cast<std::size_t>(np), false);
    int foes = 0;
    const auto pick_foes = [&](auto ok) {
        for (int k = np - 1; k >= 0; --k) {
            if (k != p && ok(k)) {
                foe[static_cast<std::size_t>(k)] = true;
                ++foes;
            }
        }
    };
    pick_foes([&](int k) { return pl.u8_of(p, pContact, k) != 0; });
    if (foes == 0) {
        pick_foes([&](int k) { return pl.u8(k, pAlive) == 0 && pl.u8(k, kPKind) == kHuman; });
    }
    if (foes == 0) {
        pick_foes([&](int k) { return pl.u8(k, pAlive) == 0; });
    }
    std::vector<std::int32_t> value(static_cast<std::size_t>(sh.count()), 0);
    if (foes != 0) {
        for (int s = s_.num_ships - 1; s >= 0; --s) {
            if (sh.i8(s, kShOwner) != p || sh.i8(s, kShMode) >= 5 || sh.u8(s, kShKind) != 0) {
                continue;
            }
            auto& v = value[static_cast<std::size_t>(s)];
            for (int k = np - 1; k >= 0; --k) {
                if (foe[static_cast<std::size_t>(k)]) {
                    v += strength_now(s, k, false) & 0xFFFF;
                }
            }
            v = static_cast<std::int32_t>(tdiv(v, static_cast<std::int64_t>(foes) * (sh.u8(s, kShHull) + 1)));
        }
    }

    // 0xEDD73: a ship in orbit (mode 0 or 4) or parked at a map point (mode 2) at a star where the empire has a colony
    // is worth a quarter of its cost when scrapped; elsewhere nothing.
    // Whether scrapping a ship pays anything.
    const auto pays = [&](int s) {
        const int mode = sh.u8(s, kShMode);
        int star = -1;
        if (mode == 0 || mode == 4) {
            star = sh.i16(s, kShStar);
        } else if (mode == 2) {
            for (int k = 0; k < num_stars_; ++k) {  // 0x7A3E3 (the free map point is never colonised)
                if (s_.stars.u16(k, kStX) == sh.u16(s, kShX) && s_.stars.u16(k, kStY) == sh.u16(s, kShY)) {
                    star = k;
                    break;
                }
            }
        }
        return star >= 0 && ((s_.stars.mask(star, kStColonised) >> (sh.i8(s, kShOwner) & 31)) & 1) != 0;
    };
    // 0xEDDF7: scraps the lowest-valued ship of a kind (ties: the highest slot) until the deficit is gone.
    const auto scrap = [&](const ScrapPass& pass) {
        while (in_deficit()) {
            int pick = -1;
            int best = kNoValue;
            for (int s = s_.num_ships - 1; s >= 0; --s) {
                if (sh.i8(s, kShOwner) != p || sh.u8(s, kShKind) != pass.kind || sh.i8(s, kShMode) >= 3 ||
                    ship_held(sh, s)) {
                    continue;
                }
                if (pass.paying && !pays(s)) {
                    continue;
                }
                const int task = sh.u8(s, kShTask);
                if (pass.idle && task != 0 && task != 3 && task != 7) {
                    continue;
                }
                const int v = s16(value[static_cast<std::size_t>(s)]);
                if (v < best) {
                    best = v;
                    pick = s;
                }
            }
            if (pick == -1) {
                return;
            }
            const int refund = pays(pick) ? td(sh.i16(pick, kShCost), 4) : 0;
            treasury_add(refund);
            OPENMOO2_LOG_DEBUG("sim", "deficit: empire {} scraps ship {} (kind {}) for {}", p, pick, pass.kind, refund);
            // 1.31 makes the sums while the ship still counts, so its upkeep is missed until the next one is gone.
            if (er_.fix_scrap_count) {
                sh.w8(pick, kShMode, kShipScrapped);
            }
            post_production(p);
            message(6, sh.i16(pick, kShStar), refund, pick);
            sh.w8(pick, kShMode, kShipScrapped);
            const int officer = sh.i16(pick, kShOfficer);
            // 0x944A3: the officer stays employed, idle and without a post
            if (officer != -1 && !(er_.fix_gone_stays_gone && stays_gone(s_.leaders, sh, officer))) {
                auto& ld = s_.leaders;
                const int loc = ld.i16(officer, kLdLoc);
                if (loc != -1 && ld.u8(officer, kLdState) != 5 && ld.u8(officer, kLdKind) == 0 &&
                    sh.i16(loc, kShOfficer) == officer) {
                    sh.w16(loc, kShOfficer, 0xFFFF);
                }
                ld.w8(officer, kLdState, 0);
                ld.w8(officer, kLdTimer, 0);
                ld.w16(officer, kLdLoc, 0xFFFF);
                sh.w16(pick, kShOfficer, 0xFFFF);
            }
        }
    };
    // 0xED9EC: what a building is worth to the empire when the sale order is decided (the cheapest goes first).
    const auto worth = [&](int c, int id) -> std::int64_t {
        const std::int64_t cost = er_.building_cost[static_cast<std::size_t>(id)];
        const int gov = td(pl.i8(col.i8(c, 0), kPGovernment), 2);
        switch (id) {
            case 2:
            case 22:  // the ground force buildings count eight times without the other one, unless democratic
                if (gov >= 0 && gov <= 1 && col.u8(c, kCBuildings + (id == 22 ? 2 : 22)) == 0) {
                    return cost * 8;
                }
                return cost;
            case 7:
            case 15:
                return cost * 8;
            case 12:
                return cost * 7;
            case 20:
            case 31:
                return gov == 3 ? cost : cost * 7;
            case 21:
                return cost * 6;
            case 25:
                return cost * 4;
            default:
                return cost;
        }
    };
    // 0xEDB35: sells the least worth building that `allowed` accepts (ties drawn) until the deficit is gone.
    const auto sell = [&](auto allowed) {
        while (in_deficit()) {
            int pick_c = -1;
            int pick_id = 0;
            std::int64_t best = kNoValue;
            std::uint32_t ties = 0;
            for (int c = s_.num_colonies - 1; c >= 0; --c) {
                if (col.i8(c, 0) != p) {
                    continue;
                }
                for (int id = 48; id >= 0; --id) {
                    if (col.u8(c, kCBuildings + id) == 0 || !allowed(id)) {
                        continue;
                    }
                    const std::int64_t v = s32(worth(c, id));
                    if (v < best) {
                        ties = 1;
                        best = v;
                    } else if (v != best || s_.rng.rnd(++ties) != 1) {
                        continue;
                    }
                    pick_c = c;
                    pick_id = id;
                }
            }
            if (pick_c == -1) {
                return;
            }
            const int refund = td(er_.building_cost[static_cast<std::size_t>(pick_id)], 2);
            remove_building(pick_c, pick_id);
            treasury_add(refund);
            OPENMOO2_LOG_DEBUG("sim", "deficit: empire {} sells building {} of colony {} for {}", p, pick_id, pick_c,
                               refund);
            colony_calculation(pick_c);
            message(0, col.i16(pick_c, 2), pick_id, refund);
        }
    };
    // The passes follow: warships above the command limit first.
    const auto upkeep_of = [&](int id) { return er_.building_upkeep[static_cast<std::size_t>(id)]; };

    if (td(pl.i16(p, kPCommand) * 4, 3) < pl.i16(p, kPCommandUsed)) {
        for (const ScrapPass& pass : kOverCommand) {
            scrap(pass);
        }
    }
    // First the buildings with upkeep that no technology kind 1 or 3 enables, never the capital.
    sell([&](int id) {
        if (upkeep_of(id) <= 0 || id == 9) {
            return false;
        }
        const int kind = hooks.app_kind ? hooks.app_kind(r_.building_tech[static_cast<std::size_t>(id)]) : 0;
        return kind != 3 && kind != 1;
    });
    for (const ScrapPass& pass : kAfterFirstSale) {
        scrap(pass);
    }
    sell([&](int id) { return upkeep_of(id) > 0; });
    for (const ScrapPass& pass : kAfterSecondSale) {
        scrap(pass);
    }
    // 0xEDCBF: spies are dismissed (those at home, too), one for each BC that is missing.
    if (in_deficit()) {
        std::int64_t left = -static_cast<std::int64_t>(
            s32(static_cast<std::int64_t>(static_cast<std::int32_t>(pl.u32(p, kPTreasury))) + pl.i16(p, pBcNet)));
        int gone = 0;
        for (int k = 0; k < np && left != 0; ++k) {
            if (pl.u8(k, pAlive) != 0) {
                continue;
            }
            const int spies = pl.u8_of(p, kPSpies, k);
            const int n = spies & 0x3F;
            if (n == 0) {
                continue;
            }
            const int keep = left < n ? static_cast<int>(n - left) : 0;
            left = left < n ? 0 : left - n;
            gone += n - keep;
            pl.w8_of(p, kPSpies, k, (spies & 0xC0) | (keep & 0x3F));
            OPENMOO2_LOG_DEBUG("sim", "deficit: empire {} dismisses spies at empire {}: {} left of {}", p, k, keep, n);
        }
        if (gone > 0 && hooks.spies_left) {
            hooks.spies_left(p, gone);
        }
        post_production(p);
    }
    for (const ScrapPass& pass : kAfterSpies) {
        scrap(pass);
    }
    // 0xEDFE0: leaders with upkeep are dismissed, the last record first, one at a time.
    for (bool again = true; again && in_deficit();) {
        again = false;
        for (int lid = kLeaderSlotCount - 1; lid >= 0; --lid) {
            if (s_.leaders.i8(lid, kLdEmployer) != p || s16(econ_.officer_upkeep(p, lid)) <= 0) {
                continue;
            }
            if (er_.fix_only_serving && !leader_serves(s_.leaders, lid)) {
                continue;  // the original never asks: a dead one comes back, one on offer is sent away
            }
            if (hooks.release_leader) {
                hooks.release_leader(lid);
                OPENMOO2_LOG_DEBUG("sim", "deficit: empire {} dismisses leader {}", p, lid);
            }
            player_calculations(p);
            message(0x16, lid, 0, 0);
            again = true;
            break;
        }
    }
    // Last resort: any building but the capital.
    sell([](int id) { return id != 9; });
}

}  // namespace openmoo2::sim
