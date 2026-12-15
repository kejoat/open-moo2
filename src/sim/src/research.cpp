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
