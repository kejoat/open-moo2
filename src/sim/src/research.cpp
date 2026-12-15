#include "openmoo2/sim/research.hpp"

#include <algorithm>

#include "economy_internal.hpp"

namespace openmoo2::sim {
namespace {

// Wraps to a signed 32-bit value like the original's registers.
constexpr std::int32_t s32(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(v)));
}

constexpr int kLastNormalField = 0x4A;

}  // namespace

int Research::field_cost(int player, int field) const {
    const int f = econ::s16(field);
    if (f <= 0 || f >= kResearchFields) {
        return 0;
    }
    std::int64_t c = r_.field_cost[static_cast<std::size_t>(f)];
    if (f >= kFirstRepeatField) {
        c += static_cast<std::int64_t>(u8(player, 0x1D1 + f)) * r_.hyper_step;
    }
    return s32(c);
}

int Research::breakthrough_chance(std::int64_t acc_in, std::int64_t cost_in) noexcept {
    const std::int64_t acc = s32(acc_in);
    const std::int64_t cost = s32(cost_in);
    if (cost > 0 && cost < acc) {
        const int v = static_cast<int>(econ::tdiv(s32((acc - cost) * 100), cost));
        if (v > 100) {
            return 100;
        }
        return v != 0 ? v : 1;
    }
    return 0;
}

std::optional<int> Research::turns_until(int player, std::int64_t limit) const {
    const int f = u8(player, 0x321);
    if (field_state(player, f) == 3) {
        return 0;
    }
    const int rp = research_total(player);
    const int cost = field_cost(player, f);
    std::int64_t acc = accumulated(player);
    if (rp == 0 && acc <= cost) {
        return -1;
    }
    int n = 0;
    std::int64_t steps = 0;
    while (acc <= cost) {
        ++n;
        acc = s32(acc + rp);
        if (++steps > limit) {
            return std::nullopt;
        }
    }
    std::int64_t total = 0;
    while (total < 100) {
        acc = s32(acc + rp);
        ++n;
        total += breakthrough_chance(acc, cost);
        if (++steps > limit) {
            return std::nullopt;
        }
    }
    return n;
}

int Research::known_cost(int player) const {
    std::int64_t total = 0;
    for (int f = kLastNormalField; f >= 0; --f) {
        int n = field_state(player, f) == 3 ? 1 : 0;
        int d = 1;
        for (int slot = 3; slot >= 0; --slot) {
            const int a = r_.field_apps[static_cast<std::size_t>(f)][static_cast<std::size_t>(slot)];
            if (a > 0) {
                ++d;
                if (app_state(player, a) == 3) {
                    ++n;
                }
            }
        }
        total += econ::tdiv(static_cast<std::int64_t>(r_.field_cost[static_cast<std::size_t>(f)]) * n, d);
    }
    for (int f = kFirstRepeatField; f < 0x53; ++f) {
        const int c = u8(player, 0x1D1 + f);
        if (c > 0) {
            total += r_.field_cost[static_cast<std::size_t>(f)] + static_cast<std::int64_t>(c - 1) * r_.hyper_step;
        }
    }
    return s32(total);
}

bool Research::may_get(int player, int a) const {
    if (a < 0 || a >= kResearchApps) {
        return false;
    }
    if (app_state(player, a) == 3) {
        return false;
    }
    const int gov = u8(player, 0x89F);
    if (a < 0x34) {
        if (a < 0x20) {
            if (a == 0) {
                return false;
            }
        } else if (a == 0x20) {
            return false;
        } else if (a == 0x2A) {
            return gov == 0;
        }
    } else if (a == 0x34) {
        return s_.options.invader_attacks != 0;
    } else if (a < 0x4D) {
        if (a == 0x41) {
            return gov == 4;
        }
    } else if (a == 0x4D) {
        return gov == 6;
    } else if (a == 0x5C) {
        return gov == 2;
    }
    const auto k = static_cast<std::size_t>(a);
    if (s_.options.tactical_combat_off != 0 && r_.app_flag[k] == 0) {
        return false;
    }
    return a < 0xCC && r_.app_field[k] != -1;
}

}  // namespace openmoo2::sim

namespace openmoo2::sim {
namespace {

constexpr int kOffPending = 0x30, kOffFieldState = 0xC4, kOffAppState = 0x117, kOffHyper = 0x1D1, kOffAcc = 0x1EB,
              kOffTarget = 0x321, kOffTargetApp = 0x322, kOffGainFlag = 0x323, kOffGovernment = 0x89F,
              kOffUncreative = 0x8B4, kOffCreative = 0x8B5;

}  // namespace

bool Research::is_special_field(int f) const {
    return f == 0x16 || f == 0x17 || f == 0x1C || f == 0x1D || f == 0x37 || f == 0x39;
}

bool Research::advance_chain(int player, int field, int keep) {
    int f = field;
    int local = 0;
    int selectable = 0;
    for (;;) {
        if (local > kResearchFields) {
            return false;  // the original would loop for ever (only the self-loop field 0x4A can do that)
        }
        if (keep == 0 || local != 0) {
            set_u8(player, kOffFieldState + f, 3);
            f = econ::s16(r_.field_next[static_cast<std::size_t>(f)]);
            set_u8(player, kOffFieldState + f, 2);
        }
        for (int slot = 3; slot >= 0; --slot) {
            const int a = r_.field_apps[static_cast<std::size_t>(f)][static_cast<std::size_t>(slot)];
            if (a > 0 && app_state(player, a) == 1) {
                ++selectable;
            }
        }
        ++local;
        if (selectable != 0 || f >= kFirstRepeatField) {
            return true;
        }
    }
}

void Research::reveal_app(int player, int f) {
    if (f < 0 || f >= kResearchFields) {
        return;
    }
    int pick = -1;
    int avail = 0;
    int cand = 0;
    for (int slot = 3; slot >= 0; --slot) {
        const int a = r_.field_apps[static_cast<std::size_t>(f)][static_cast<std::size_t>(slot)];
        if (a <= 0) {
            continue;
        }
        const int state = app_state(player, a);
        if (state == 1) {
            ++avail;
        } else if (state == 0 && (s_.options.invader_attacks != 0 || a != 0x34) && f != 6 &&
                   (s_.options.tactical_combat_off == 0 || r_.app_flag[static_cast<std::size_t>(a)] != 0)) {
            ++cand;
            if (s_.rng.rnd(static_cast<std::uint32_t>(cand)) == 1) {
                pick = a;
            }
        }
    }
    if (avail == 0 && cand > 0) {
        set_u8(player, kOffAppState + pick, 1);
    }
}

bool Research::gain_app(int player, int a) {
    if (a < 0 || a >= kResearchApps) {
        return true;
    }
    set_u8(player, kOffAppState + a, 3);
    set_u8(player, kOffGainFlag, 1);
    if (a == 0x5C) {
        set_u8(player, kOffGovernment, 3);
    } else if (a < 0x5C) {
        if (a == 0x2A) {
            set_u8(player, kOffGovernment, 1);
        } else if (a == 0x41) {
            set_u8(player, kOffGovernment, 5);
        } else if (a == 0x4D) {
            set_u8(player, kOffGovernment, 7);
        } else if (a == 0x18) {
            if (may_get(player, 0xE) && !gain_app(player, 0xE)) {
                return false;
            }
        } else {
            effect(ResearchEffectKind::recalc_design_lists, player, a);
        }
    } else if (a == 0x63 || a == 0xAA || a == 0xB0 || a == 0xB4) {
        effect(ResearchEffectKind::all_colonies_update, player, a);
    } else {
        effect(ResearchEffectKind::recalc_design_lists, player, a);
    }
    effect(ResearchEffectKind::recalc_colonies, player, 0);
    const int tf = u8(player, kOffTarget);
    const int ta = u8(player, kOffTargetApp);
    if (a == ta && field_state(player, tf) == 2) {
        bool found = true;
        if (u8(player, kOffCreative) != 0 || is_special_field(tf)) {
            for (int slot = 0; slot < 4 && tf < kResearchFields; ++slot) {
                const int b = r_.field_apps[static_cast<std::size_t>(tf)][static_cast<std::size_t>(slot)];
                if (b != a && app_state(player, b) == 1) {
                    set_u8(player, kOffTargetApp, b & 0xFF);
                    found = false;
                }
            }
        }
        if (found) {
            if (!advance_chain(player, tf, 1)) {
                return false;
            }
            set_u8(player, kOffTarget, 0);
            s_.players.w32(player, kOffAcc, 0);
        }
        return true;
    }
    const int f = r_.app_field[static_cast<std::size_t>(a)];
    if (u8(player, kOffUncreative) != 0) {
        reveal_app(player, f);
    }
    if (f >= 0 && field_state(player, f) == 2) {
        return advance_chain(player, f, 1);
    }
    return true;
}

bool Research::complete_field(int player, int f, int every_in) {
    if (f >= kFirstRepeatField) {
        set_u8(player, kOffHyper + f, (u8(player, kOffHyper + f) + 1) & 0xFF);
        return true;
    }
    if (!advance_chain(player, f, 0)) {
        return false;
    }
    bool every = u8(player, kOffCreative) != 0 || every_in != 0;
    bool extra = false;
    if (is_special_field(f)) {
        every = true;
        extra = f == 0x16 || f == 0x37 || f == 0x39;
    }
    if (every) {
        for (int slot = 0; slot < 4; ++slot) {
            const int a = r_.field_apps[static_cast<std::size_t>(f)][static_cast<std::size_t>(slot)];
            if (a > 0 && app_state(player, a) == 1 && !gain_app(player, a)) {
                return false;
            }
        }
        if (extra) {
            effect(ResearchEffectKind::extra_recalc, player, f);
        }
        return true;
    }
    return gain_app(player, u8(player, kOffTargetApp));
}

std::optional<bool> Research::check_breakthrough(int player) {
    const int tgt = u8(player, kOffTarget);
    if (tgt == 0) {
        return false;
    }
    const std::int64_t acc_new = s32(static_cast<std::int64_t>(accumulated(player)) + research_total(player));
    const int chance = breakthrough_chance(acc_new, field_cost(player, tgt));
    set_u8(player, kOffPending, 0);
    s_.players.w32(player, kOffAcc, acc_new);
    if (static_cast<int>(s_.rng.rnd(100)) <= chance) {
        set_u8(player, kOffPending, 1);
        s_.players.w32(player, kOffAcc, 0);
        if (!complete_field(player, tgt, 0)) {
            return std::nullopt;
        }
        return true;
    }
    return false;
}

}  // namespace openmoo2::sim
