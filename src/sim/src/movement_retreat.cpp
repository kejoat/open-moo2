// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Fleet movement: leaders leaving with their ships, the retreat pass and the supply recall (docs/re/fleet-movement.md,
// sections "Retreat pass" and "Supply recall").
#include <array>
#include <map>
#include <utility>

#include "leader_service.hpp"
#include "movement_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/movement.hpp"

namespace openmoo2::sim {

using namespace mov;

namespace {
// Offsets and leader states.
constexpr int kNoShipLeader = 0xFFFF;
constexpr int kStateDead = 0xFE;
constexpr int kStateMarooned = 5;
// "No star has the jump bit" marker of the pick (the original uses 72, which is no star there; a larger Remake galaxy
// has a star 72, so the marker is a value that is never a star).
constexpr int kExtraPointTarget = -2;
}  // namespace

// A leader leaves its post and waits to be assigned again.
void Movement::leader_release(int lid) {
    auto& ld = s_.leaders;
    if (lr_.fix_gone_stays_gone && stays_gone(ld, s_.ships, lid)) {
        return;
    }
    const int loc = s16(ld.u16(lid, kLdLoc));
    if (loc != -1 && s8(ld.u8(lid, kLdState)) != kStateMarooned) {
        if (ld.u8(lid, kLdKind) == 0) {
            if (lid == s16(s_.ships.u16(loc, kShOfficer))) {
                s_.ships.w16(loc, kShOfficer, kNoShipLeader);
            }
        } else if (ld.u8(lid, kLdKind) == 1) {
            s_.stars.w8_of(loc, kStLeaderSlot, s8(ld.u8(lid, kLdEmployer)), 0xFF);
        }
    }
    ld.w8(lid, kLdState, 0);
    ld.w8(lid, kLdTimer, 0);
    ld.w16(lid, kLdLoc, 0xFFFF);
    if (ld.u8(lid, kLdKind) == 1) {
        s_.effects.push_back({MovementEffectKind::leader_post_cleared, {}});
    }
}

// A leader is gone for good.
void Movement::leader_dismiss(int lid) {
    auto& ld = s_.leaders;
    if (lr_.fix_gone_stays_gone && stays_gone(ld, s_.ships, lid)) {
        return;
    }
    const int loc = s16(ld.u16(lid, kLdLoc));
    if (loc >= 0) {
        if (ld.u8(lid, kLdKind) == 1) {
            const int slot = s8(ld.u8(lid, kLdEmployer));
            if (layout_of(s_.players).empire(slot)) {
                s_.stars.w8_of(loc, kStLeaderSlot, slot, 0xFF);
            }
        } else {
            s_.ships.w16(loc, kShOfficer, kNoShipLeader);
        }
    }
    ld.w8(lid, kLdState, kStateDead);
    ld.w8(lid, kLdTimer, 0);
    ld.w16(lid, kLdLoc, 0xFFFF);
    if (ld.u8(lid, kLdKind) == 1) {
        s_.effects.push_back({MovementEffectKind::leader_post_cleared, {}});
    }
}

// Takes a ship out of the game; an officer on the way leaves it first.
void Movement::remove_ship(int slot) {
    for (int lid = 0; lid < kLeaderSlotCount; ++lid) {
        if (s_.leaders.u8(lid, kLdKind) == 0 && s_.leaders.u16(lid, kLdLoc) == (slot & 0xFFFF) &&
            s8(s_.leaders.u8(lid, kLdTimer)) > 0 &&
            !(lr_.fix_gone_stays_gone && !leader_serves(s_.leaders, lid))) {  // the original asks for the post alone
            leader_release(lid);
            break;
        }
    }
    s_.ships.w16(slot, kShTrip, 0xFFFF);
    s_.ships.w8(slot, kShMode, kModeFree);
    s_.ships.set_mark(slot, 0);
}

// The officer of a lost ship: released if on the way, else killed and counted.
void Movement::lose_leader(int ship, std::array<int, 3>& stat, bool release_first) {
    const int lid = s16(s_.ships.u16(ship, kShOfficer));
    if (lid == -1) {
        return;
    }
    if (s8(s_.leaders.u8(lid, kLdTimer)) > 0) {
        leader_release(lid);
        return;
    }
    if (release_first) {  // the extra map point case clears the leader's post before the loss
        s_.leaders.w16(lid, kLdLoc, 0xFFFF);
        s_.ships.w16(ship, kShOfficer, kNoShipLeader);
    }
    leader_dismiss(lid);
    stat[2] = (stat[2] + 1) & 0xFF;
}

// Sends every retreating group to the nearest colony, or loses it.
bool Movement::retreat_pass(bool monsters_too) {
    const EmpireLayout& lay = layout_of(s_.players);
    auto& sh = s_.ships;
    PerEmpire<int> target{};
    target.fill(-1);
    std::map<std::pair<int, int>, std::array<int, 3>> stats;  // (owner, star) -> reason, ships lost, leaders lost
    const int star_count = s_.num_stars;
    for (int slot = s_.num_ships - 1; slot >= 0; --slot) {
        const int i = slot;
        const int star = s16(sh.u16(i, kShTrip));
        const int owner = s8(sh.u8(i, kShOwner));
        // Ships at the extra map point (number = star count) go to one drawn jump star per owner.
        if (star == star_count) {
            if (!lay.empire(owner)) {
                continue;  // outside the table of the pick (the model stops here)
            }
            auto& pick = target[static_cast<std::size_t>(owner)];
            if (pick == -1) {
                pick = kExtraPointTarget;
                int n = 0;
                for (int k = star_count - 1; k >= 0; --k) {
                    if (((static_cast<unsigned>(s_.stars.mask(k, kStJumpMask)) >>
                          (static_cast<unsigned>(owner) & 31U)) &
                         1U) != 0) {
                        ++n;
                        if (s_.rng.rnd(static_cast<std::uint32_t>(n)) == 1U) {
                            pick = k;
                        }
                    }
                }
            }
            if (pick != kExtraPointTarget) {
                const int k = pick;
                sh.w16(i, kShTrip, k);
                sh.w16(i, kShX, s_.stars.u16(k, kStX));
                sh.w16(i, kShY, s_.stars.u16(k, kStY));
                sh.w8(i, kShMode, 0);
            } else {
                auto& st = stats.try_emplace({owner, star_count}, std::array<int, 3>{0, 0, 0}).first->second;
                lose_leader(i, st, true);
                ++st[1];
                st[0] = 0;
                remove_ship(i);
            }
            continue;
        }
        // Monsters and other non-players that stopped may leave the map.
        if (sh.u8(i, kShMode) != kModeRetreat) {
            if (lay.special(owner) && sh.u8(i, kShMode) == 0 && ship_raids(sh, i)) {
                if (!ship_held(sh, i)) {  // a raid of the story leaves after its battles, without a draw and uncounted
                    OPENMOO2_LOG_DEBUG("sim", "retreat: ship {} of the raid at star {} leaves", i, star);
                    remove_ship(i);
                }
                continue;
            }
            if (!monsters_too && !lay.is(SpecialOwner::invaders, owner)) {
                continue;  // fix.events.monster_leaves_once: they had their roll after the battles
            }
            if (lay.is(SpecialOwner::invaders, owner) && sh.u8(i, kShMode) == 0) {
                s_.effects.push_back({MovementEffectKind::monster_left, {sh.u8(i, 0x10)}});
                remove_ship(i);
            } else if (lay.special(owner) && sh.u8(i, kShMode) == 0 && sh.u8(i, 0x14) != 0) {
                bool gone = false;
                if (lay.is(SpecialOwner::monster_1, owner)) {
                    gone = true;
                } else if (lay.monster(owner) && !lay.is(SpecialOwner::monster_4, owner)) {
                    gone = s_.rng.rnd(2U) == 1U;
                }
                if (gone) {
                    remove_ship(i);
                    s_.effects.push_back({MovementEffectKind::owner_left, {owner}});
                }
            }
            continue;
        }
        // All retreating ships of one owner at one star move together.
        std::vector<int> group{i};
        sh.w8(i, kShAiTask, 0);
        for (int j = i - 1; j >= 0; --j) {
            if (sh.u8(j, kShMode) == kModeRetreat && s16(sh.u16(j, kShTrip)) == star &&
                s8(sh.u8(j, kShOwner)) == owner) {
                group.push_back(j);
                sh.w8(j, kShAiTask, 0);
            }
        }
        int reason = kReasonNone;
        bool kill = false;
        const int dest = nearest_colony_star(owner, star);
        std::array<std::uint8_t, kTripSize> trip{};
        if (dest == -1) {
            kill = true;
            reason = kReasonLost;
        } else {
            const auto planned = plan_trip(group, dest);
            if (!planned) {
                return false;
            }
            trip = *planned;
            if (trip[kTrOk] == 0) {
                kill = true;
                reason = trip[kTrRefused] != 0 ? kReasonRefused : kReasonLost;
            }
        }
        OPENMOO2_LOG_DEBUG("sim", "retreat: {} ships of empire {} leave star {} for star {} (lost {}, reason {})",
                           group.size(), owner, star, dest, kill, reason);
        if (!kill) {
            set_destination(group, dest, trip);
            for (auto it = group.rbegin(); it != group.rend(); ++it) {
                sh.w8(*it, kShMode, 1);
                sh.w16(*it, kShTrip, sh.u16(*it, kShTrip) - 500);
            }
        } else {
            auto& st = stats.try_emplace({owner, star}, std::array<int, 3>{0, 0, 0}).first->second;
            for (auto it = group.rbegin(); it != group.rend(); ++it) {
                lose_leader(*it, st, false);
                ++st[1];
                st[0] = reason;
                remove_ship(*it);
            }
        }
    }
    // One message per empire and star with losses.
    for (int owner = s_.num_players - 1; owner >= 0; --owner) {
        for (int k = star_count; k >= 0; --k) {
            const auto it = stats.find({owner, k});
            if (it != stats.end() && it->second[1] != 0) {
                s_.effects.push_back(
                    {MovementEffectKind::message, {owner, k, it->second[0], it->second[1], it->second[2]}});
            }
        }
    }
    return true;
}

// Ships out of supply range get the retreat order, then the retreat pass runs, empire by empire.
bool Movement::recall_pass() {
    for (int p = s_.num_players - 1; p >= 0; --p) {
        const int range = s16(s_.players.u16(p, kPlRange));
        const int range15 = (range * 3 + 1) / 2;
        std::vector<bool> inside(static_cast<std::size_t>(s_.num_stars));
        std::vector<bool> inside15(static_cast<std::size_t>(s_.num_stars));
        for (int k = 0; k < s_.num_stars; ++k) {
            inside[static_cast<std::size_t>(k)] = range_ok(k, p, range);
            inside15[static_cast<std::size_t>(k)] = range_ok(k, p, range15);
        }
        for (int i = s_.num_ships - 1; i >= 0; --i) {
            if (s_.ships.u8(i, kShMode) == 0 && s8(s_.ships.u8(i, kShOwner)) == p) {
                const int st = s16(s_.ships.u16(i, kShTrip));
                if (st < 0 || st >= s_.num_stars) {
                    continue;  // outside the star list (the model stops here)
                }
                if (ship_held(s_.ships, i)) {
                    continue;  // a campaign holds it there, in supply or not
                }
                if (!inside15[static_cast<std::size_t>(st)] ||
                    (!inside[static_cast<std::size_t>(st)] && bit_test(s_.ships, i, kShSpecials, 11) == 0)) {
                    s_.ships.w8(i, kShMode, kModeRetreat);
                    OPENMOO2_LOG_DEBUG("sim", "retreat: supply recall of ship {} of empire {} at star {}", i, p, st);
                }
            }
        }
        if (!retreat_pass(!r_.fix_monster_leaves_once)) {
            return false;
        }
    }
    return true;
}

}  // namespace openmoo2::sim
