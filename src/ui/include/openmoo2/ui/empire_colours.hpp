// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The colours of the empires 9 to 13 (#434, #463, decision S71), our own choice by measured distance
// (docs/design/accessibility.md). Not used by any drawing yet: that is step 9 of docs/design/more-empires.md.
#include <array>
#include <cstdint>

namespace openmoo2::ui {

struct EmpireRgb {
    std::uint8_t r = 0, g = 0, b = 0;
};

// Cyan, lime, lilac, salmon, cream.
inline constexpr std::array<EmpireRgb, 5> kNewEmpireColours{
    {{0x68, 0xFF, 0xFF}, {0x98, 0xFF, 0x38}, {0xCC, 0x98, 0xFF}, {0xFF, 0x98, 0x98}, {0xFF, 0xFF, 0xCC}}};

}  // namespace openmoo2::ui
