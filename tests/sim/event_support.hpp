// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The stand-ins for the routines of other subsystems that the event tests use on both sides (fixed functions of one
// parameter, as in original/tools/events_unit_cases.py FixedHooks).
#include <array>
#include <cstdint>
#include <vector>

#include "openmoo2/sim/events.hpp"

namespace openmoo2::sim::test {

// `hs` picks one set of answers of the stand-ins.
inline void set_fixed_event_hooks(EventWorld& s, int hs) {
    s.hooks.tech_choices = [hs](int p) {
        std::vector<int> out;
        for (int i = 0; i < (p + hs) % 3; ++i) {
            out.push_back((7 * p + 3 * hs + i * 11) % 200 + 1);
        }
        return out;
    };
    s.hooks.fleet_pick = [hs](int p) { return std::array<int, 3>{(p + hs) % 3, 10 + p, 20 + hs}; };
    s.hooks.max_pop = [hs](int col, int) { return (col * 5 + hs) % 40; };
    s.hooks.damage = [hs](const std::vector<std::uint8_t>& req) {
        std::vector<std::uint8_t> resp(kDamageRequestSize, 0);
        int sum = hs;
        for (const auto b : req) {
            sum += b;
        }
        resp[0x0C] = static_cast<std::uint8_t>(sum & 0xFF);
        resp[0x0D] = static_cast<std::uint8_t>((sum >> 8) & 0xFF);
        for (int i = 0; i < 0x31; ++i) {
            resp[static_cast<std::size_t>(0x0E + i)] = (i + req[1] + hs) % 3 == 0 ? 1 : 0;
        }
        return resp;
    };
}

}  // namespace openmoo2::sim::test
