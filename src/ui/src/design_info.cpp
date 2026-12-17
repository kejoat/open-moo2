// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/design_info.hpp"

#include <algorithm>
#include <format>

namespace openmoo2::ui {
namespace {

constexpr std::size_t kEInfoCost = 0x63;
constexpr std::size_t kEInfoShield = 0x77;
constexpr std::size_t kEInfoComputer = 0x62;
constexpr std::size_t kEInfoArmour = 0x5B;
constexpr std::size_t kEInfoDrive = 0x68;
constexpr std::size_t kEInfoWeapons = 0x82;
constexpr std::size_t kEInfoSpecials = 0x81;

constexpr std::int32_t kTabFirst = 5;  // tab stops of the paragraph: 5, 124, 243
constexpr std::int32_t kTabPitch = 119;
constexpr std::int32_t kNarrowWeapon = 111;  // a weapon text shorter than this shares its line
constexpr std::int32_t kNarrowSpecial = 116;
constexpr std::size_t kInfoFont = 1;

constexpr int kDesignShield = 0x12;
constexpr int kDesignDrive = 0x13;
constexpr int kDesignComputer = 0x15;
constexpr int kDesignArmour = 0x16;
constexpr int kDesignSpecials = 0x17;  // 39 bits
constexpr int kDesignWeapons = 0x1C;   // 8 slots of 8 bytes: weapon id (u16), count
constexpr int kDesignCost = 0x5E;

std::string name_of(const BuildScreenTexts& t, std::size_t index) {
    return t.tech && index < t.tech->size() ? (*t.tech)[index] : std::string{};
}

// The text between the control-code arguments of an E format: "%sLabel: %s%d" -> "Label:".
std::string label_of(const std::string& format) {
    std::string s = format;
    while (s.starts_with("\n")) {
        s.erase(0, 1);
    }
    if (s.starts_with("%s")) {
        s.erase(0, 2);
    }
    if (const auto at = s.find("%s"); at != std::string::npos) {
        s.erase(at);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\n')) {
        s.pop_back();
    }
    return s;
}

}  // namespace

std::vector<DesignInfoLine> design_info_lines(const BuildScreenTexts& texts, const std::array<std::uint8_t, 99>& d,
                                              const DesignInfoHeader* header) {
    std::vector<DesignInfoLine> lines;
    const auto blank = [&] { lines.emplace_back(); };
    const auto row = [&](std::size_t format, const std::string& value) {
        lines.push_back({{{0, label_of(texts.e_string(format))}, {kTabFirst + kTabPitch, value}}});
    };
    if (header != nullptr) {
        lines.push_back({{{0, header->text}}});
        blank();
    }
    const auto cost = static_cast<std::int16_t>(d[kDesignCost] | (d[kDesignCost + 1] << 8));
    row(kEInfoCost, std::to_string(cost));
    row(kEInfoShield, name_of(texts, kInfoNameShield + d[kDesignShield]));
    row(kEInfoComputer, name_of(texts, kInfoNameComputer + d[kDesignComputer]));
    row(kEInfoArmour, name_of(texts, kInfoNameArmour + d[kDesignArmour]));
    row(kEInfoDrive, name_of(texts, kInfoNameDrive + d[kDesignDrive]));
    // The weapons, one per line (the original puts two short ones on a line; not modelled).
    std::vector<std::string> weapons;
    for (int k = 0; k < 8; ++k) {
        const auto at = static_cast<std::size_t>(kDesignWeapons + 8 * k);
        const int id = d[at] | (d[at + 1] << 8);
        const int count = d[at + 2];
        if (id == 0) {
            continue;
        }
        const std::string weapon =
            name_of(texts, (count < 2 ? kInfoNameWeapon : kInfoNameWeaponPlural) + static_cast<std::size_t>(id));
        weapons.push_back(std::format("{} {}", count, weapon));
    }
    if (!weapons.empty()) {
        blank();
        lines.push_back({{{0, label_of(texts.e_string(kEInfoWeapons))}}});
        for (std::size_t i = 0; i < weapons.size(); ++i) {
            lines.push_back({{{kTabFirst, weapons[i]}}});
        }
    }
    std::vector<std::string> specials;
    for (int bit = 0; bit < 39; ++bit) {
        if ((d[static_cast<std::size_t>(kDesignSpecials + bit / 8)] >> (bit % 8)) & 1) {
            specials.push_back(name_of(texts, kInfoNameSpecial + static_cast<std::size_t>(bit)));
        }
    }
    if (!specials.empty()) {
        blank();
        lines.push_back({{{0, label_of(texts.e_string(kEInfoSpecials))}}});
        for (std::size_t i = 0; i < specials.size(); ++i) {
            lines.push_back({{{kTabFirst, specials[i]}}});
        }
    }
    static_cast<void>(kNarrowWeapon);
    static_cast<void>(kNarrowSpecial);
    return lines;
}

void draw_design_info(Surface& surface, const render::FontSet& fonts, const BuildScreenTexts& texts,
                      const std::array<std::uint8_t, 99>& design, render::Point at, const DesignInfoHeader* header,
                      const std::array<std::uint8_t, 8>& colours) {
    render::TextStyle ts;
    ts.font = kInfoFont;
    ts.colours = colours;
    ts.outline_style = 1;
    ts.outline_colour = 0;
    const std::int32_t pitch = fonts.faces[kInfoFont].height + fonts.faces[kInfoFont].vspace;
    std::int32_t y = at.y;
    for (const DesignInfoLine& line : design_info_lines(texts, design, header)) {
        for (const auto& [x, text] : line.pieces) {
            render::draw_text(surface.pixels(), fonts, ts, {at.x + x, y}, text, nullptr);
        }
        y += pitch;
    }
}

}  // namespace openmoo2::ui
