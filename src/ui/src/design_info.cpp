// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The information box on a ship design: its parts as a paragraph, squeezed into the box as in the original.
#include "openmoo2/ui/design_info.hpp"

#include <format>
#include <string_view>
#include <utility>

#include "openmoo2/core/game_format.hpp"

namespace openmoo2::ui {
namespace {

// E string numbers of the labels.
constexpr std::size_t kEInfoCost = 0x63;
constexpr std::size_t kEInfoShield = 0x77;
constexpr std::size_t kEInfoComputer = 0x62;
constexpr std::size_t kEInfoArmour = 0x5B;
constexpr std::size_t kEInfoDrive = 0x68;
constexpr std::size_t kEInfoWeapons = 0x82;
constexpr std::size_t kEInfoSpecials = 0x81;

// The weapons and specials: E formats of the first and the second one on a line, and the end of a line.
constexpr std::size_t kEWeaponFirst = 0x57, kEWeaponSecond = 0x58;
constexpr std::size_t kESpecialFirst = 0x59, kESpecialSecond = 0x5A;

// The paragraph's tab stops, and the widths that decide one or two columns.
constexpr std::int32_t kTabFirst = 5, kTabSecond = 124;
constexpr std::int32_t kNarrowWeapon = 111;  // a weapon text shorter than this shares its line
constexpr std::int32_t kNarrowSpecial = 116;
constexpr std::size_t kInfoFont = 1;

// Places of the parts in a saved design record.
constexpr int kDesignShield = 0x12;
constexpr int kDesignDrive = 0x13;
constexpr int kDesignComputer = 0x15;
constexpr int kDesignArmour = 0x16;
constexpr int kDesignSpecials = 0x17;  // 39 bits
constexpr int kDesignWeapons = 0x1C;   // 8 slots of 8 bytes: weapon id (u16), count
constexpr int kDesignCost = 0x5E;

// A name of the tech name list, empty when out of range.
std::string name_of(const BuildScreenTexts& t, std::size_t index) {
    return t.tech && index < t.tech->size() ? (*t.tech)[index] : std::string{};
}

// The text with every empty line taken out.
std::string without_blank_lines(const std::string& text) {
    std::string out;
    for (const char c : text) {
        if (c != '\n' || (!out.empty() && out.back() != '\n')) {
            out.push_back(c);
        }
    }
    return out;
}

}  // namespace

// Cost, shield, computer, armour, drive, weapons and specials, in the formats of the player's data (0xB0CF6). `whole`:
// see design_info_paragraph().
std::string design_info_text(const render::FontSet& fonts, const BuildScreenTexts& texts,
                             const std::array<std::uint8_t, 99>& d, const DesignInfoHeader* header, bool whole) {
    std::string out;
    // The first argument of every format sets the alignment, which is left already.
    const auto fact = [&](std::size_t format, FormatArg value) {
        out += format_game_text(texts.e_string(format),
                                std::array<FormatArg, 3>{std::string_view{}, std::string_view{"\t"}, value});
    };
    const auto heading = [&](std::size_t format) {
        out += format_game_text(texts.e_string(format), std::array<FormatArg, 1>{std::string_view{}});
    };
    if (header != nullptr) {
        out += header->text + "\n\n";
    }
    fact(kEInfoCost, std::int32_t{static_cast<std::int16_t>(d[kDesignCost] | (d[kDesignCost + 1] << 8))});
    for (const auto& [format, index] : {std::pair{kEInfoShield, kInfoNameShield + d[kDesignShield]},
                                        std::pair{kEInfoComputer, kInfoNameComputer + d[kDesignComputer]},
                                        std::pair{kEInfoArmour, kInfoNameArmour + d[kDesignArmour]},
                                        std::pair{kEInfoDrive, kInfoNameDrive + d[kDesignDrive]}}) {
        const std::string name = name_of(texts, index);
        fact(format, std::string_view{name});
    }
    // Two short texts share a line; the long ones follow, one on a line. `odd`: a line with one text is still open.
    const auto narrow = [&](const std::string& text, std::int32_t limit) {
        render::TextStyle ts;
        ts.font = kInfoFont;
        return render::text_width(fonts, ts, text) < limit;
    };
    bool odd = false;
    heading(kEInfoWeapons);
    std::vector<std::pair<std::int32_t, std::string>> wide_weapons;
    const auto weapon_line = [&](std::size_t format, std::int32_t count, const std::string& weapon) {
        out += format_game_text(texts.e_string(format),
                                std::array<FormatArg, 3>{std::string_view{}, count, std::string_view{weapon}});
    };
    for (int k = 0; k < 8; ++k) {
        const auto at = static_cast<std::size_t>(kDesignWeapons + 8 * k);
        const int id = d[at] | (d[at + 1] << 8);
        const std::int32_t count = d[at + 2];
        if (id == 0) {
            continue;
        }
        // The two modifications that go before the name; the count is not measured with it, as in the original.
        std::string weapon;
        const int mods = d[at + 5] | (d[at + 6] << 8);
        for (const int bit : {1, 2}) {
            if (((mods >> bit) & 1) != 0) {
                weapon += name_of(texts, kInfoNameMod + static_cast<std::size_t>(bit)) + " ";
            }
        }
        weapon += name_of(texts, (count < 2 ? kInfoNameWeapon : kInfoNameWeaponPlural) + static_cast<std::size_t>(id));
        // In the Remake the first one of a pair ends before the second column with its count, too.
        if (narrow(weapon, kNarrowWeapon) &&
            (!whole || narrow(std::format("{} {}", count, weapon), kTabSecond - kTabFirst))) {
            weapon_line(odd ? kEWeaponSecond : kEWeaponFirst, count, weapon);
            odd = !odd;
        } else {
            wide_weapons.emplace_back(count, std::move(weapon));
        }
    }
    if (odd && !wide_weapons.empty()) {
        out += "\n";
    }
    for (const auto& [count, weapon] : wide_weapons) {
        weapon_line(kEWeaponSecond, count, weapon);
    }
    if (odd) {
        out += "\n";  // the original ends the odd line a second time behind the long ones
    }
    odd = false;
    bool any = false;
    std::vector<std::string> wide_specials;
    const auto special_line = [&](std::size_t format, const std::string& name) {
        out += format_game_text(texts.e_string(format),
                                std::array<FormatArg, 2>{std::string_view{}, std::string_view{name}});
    };
    for (int bit = 0; bit < 39; ++bit) {
        if (((d[static_cast<std::size_t>(kDesignSpecials + bit / 8)] >> (bit % 8)) & 1) == 0) {
            continue;
        }
        if (!std::exchange(any, true)) {
            heading(kEInfoSpecials);
        }
        std::string name = name_of(texts, kInfoNameSpecial + static_cast<std::size_t>(bit));
        if (narrow(name, kNarrowSpecial)) {
            special_line(odd ? kESpecialSecond : kESpecialFirst, name);
            odd = !odd;
        } else {
            wide_specials.push_back(std::move(name));
        }
    }
    if (odd && !wide_specials.empty()) {
        out += "\n";
    }
    for (const std::string& name : wide_specials) {
        special_line(kESpecialSecond, name);
    }
    return out;
}

// See the header.
render::ParagraphLayout design_info_paragraph(const render::FontSet& fonts, const BuildScreenTexts& texts,
                                              const std::array<std::uint8_t, 99>& design,
                                              const DesignInfoHeader* header, render::Size room, bool whole) {
    render::ParagraphStyle style;
    style.font = kInfoFont;
    style.outline_colour = 0;
    style.tabs = {kTabFirst, kTabSecond};
    const std::string text = design_info_text(fonts, texts, design, header, whole);
    // Only the font gets smaller: this printer takes the blanks from the font, however narrow they were made
    // (0x103D53).
    render::ParagraphLayout out = render::squeeze_paragraph(fonts, style, text, room.w, room.h);
    if (whole && out.height() > room.h) {
        out = render::squeeze_paragraph(fonts, style, without_blank_lines(text), room.w, room.h);
    }
    return out;
}

// Draws the paragraph with an outline.
void draw_design_info(Surface& surface, const render::FontSet& fonts, const BuildScreenTexts& texts,
                      const std::array<std::uint8_t, 99>& design, const render::Rect& room,
                      const DesignInfoHeader* header, const std::array<std::uint8_t, 8>& colours, bool whole) {
    render::ParagraphLayout layout = design_info_paragraph(fonts, texts, design, header, {room.w, room.h}, whole);
    layout.style.colours.fill(colours);
    render::draw_paragraph(surface.pixels(), fonts, layout, {room.x, room.y}, nullptr);
}

}  // namespace openmoo2::ui
