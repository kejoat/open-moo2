// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tactical_boarding.hpp"

#include <algorithm>
#include <cstddef>
#include <string>

#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::ui {
namespace {

constexpr int kLines = 7;  // bonuses, start, killed, rule, left, empty, result
constexpr std::int32_t kPitch = 15;
constexpr std::int32_t kTextLeft = 150;   // the paragraph's left edge
constexpr std::int32_t kLineWidth = 346;  // the lines are first centred in this; the widest one then gives the width
constexpr std::int32_t kTextTop = 42;     // the first line's origin below the box top
constexpr std::int32_t kTitleTop = 11;
constexpr std::int32_t kTitleSpacing = 2;
constexpr std::int32_t kCentre = 320;
constexpr std::int32_t kBonusTab = 175;      // the second bonus, from the start of the centred line
constexpr std::int32_t kAttackerRight = 80;  // right edges of the columns, from the left edge
constexpr std::int32_t kDefenderRight = 255;
constexpr std::int32_t kRightExtra = 4;  // measured: a right aligned number ends this far behind its tab
constexpr std::int32_t kKilledTab = 82;  // the word behind the number
constexpr std::int32_t kRuleTabs[2] = {48, 223};
constexpr std::size_t kFont = 3, kTitleFont = 5;

// Entry numbers of the boarding and raid texts.
namespace tm_boarding {
constexpr int title = 0x30, self_destructed = 0x31, captured = 0x32, eliminated = 0x33, attacker = 0x5C,
              defender = 0x5D, killed = 0x64;
constexpr int raid_title = 0x2A, drive_damaged = 0x2B, shield = 0x2C, damaged = 0x2D, destroyed = 0x2E, nothing = 0x2F,
              raider_killed = 0x5E, raiders_killed = 0x5F, marine_killed = 0x60, marines_killed = 0x61;
constexpr int control = 0x4C;
}  // namespace tm_boarding

}  // namespace

// The last line of the boarding box, by what came of it.
std::string boarding_result_text(const TacticalTexts& texts, int result) {
    return texts.message(result == 2 ? tm_boarding::self_destructed
                                     : (result == 1 ? tm_boarding::captured : tm_boarding::eliminated));
}

// The text of the raid box: what was hit, then who died.
std::string raid_report_text(const TacticalTexts& texts, const sim::RaidReport& r) {
    std::string out;
    if (r.bonus_a) {
        out = texts.message(tm_boarding::attacker) + std::to_string(*r.bonus_a) + "\n";
    }
    out += texts.message(tm_boarding::defender) + std::to_string(r.bonus_b) + "\n\n";
    const auto state = [&](bool gone) { return texts.message(gone ? tm_boarding::destroyed : tm_boarding::damaged); };
    if (r.hits() < 1) {
        out += texts.message(tm_boarding::nothing);
    }
    if (r.drive > 0) {
        out += texts.message(tm_boarding::drive_damaged);
    }
    if (r.shield > 0) {
        out += texts.message(tm_boarding::shield) + state(r.shield_gone);
    }
    if (r.computer > 0) {
        out += texts.message(tm::computer) + " " + state(r.computer_gone);
    }
    const auto part = [&](const sim::RaidReport::Part& p, std::size_t name) {
        if (p.hits > 0) {
            out += std::to_string(p.hits) + " " + texts.name(name + static_cast<std::size_t>(p.id)) + " " + state(true);
        }
    };
    for (const sim::RaidReport::Part& p : r.weapons) {
        part(p, p.hits < 2 ? kDesignNameWeapon : kDesignNameWeaponPlural);
    }
    for (const sim::RaidReport::Part& p : r.specials) {
        part(p, kDesignNameSpecial);
    }
    const auto killed = [&](int n, int one, int many) {
        if (n > 0) {
            out += "\n" + std::to_string(n) + " " + texts.message(n < 2 ? one : many);
        }
    };
    killed(r.lost_a, tm_boarding::raider_killed, tm_boarding::raiders_killed);
    killed(r.lost_b, tm_boarding::marine_killed, tm_boarding::marines_killed);
    return out;
}

// The box after a boarding, a raid or a monster taking over a ship.
void draw_tactical_boarding(Surface& surface, const TacticalPanelArt& art, const TacticalBoardingBox& box) {
    if (!art.notice || !art.fonts) {
        return;
    }
    if (const std::int32_t more = surface.height() - kScreenSize.h; more > 0) {  // the middle rows of a taller canvas
        Surface rows;
        rows.take_frame(surface, {0, more / 2}, {surface.width(), kScreenSize.h});
        draw_tactical_boarding(rows, art, box);
        rows.give_frame(surface, {0, more / 2});
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    const std::int32_t dx = (surface.width() - 640) / 2;  // a wide canvas: the box stays in the middle
    if (box.control) {
        draw_notice_box(surface, *art.notice, fonts, art.texts.message(tm_boarding::control) + box.name,
                        kNoticeTextBaseMap, {dx, 0});
        return;
    }
    if (box.raid) {
        draw_titled_box(surface, *art.notice, fonts, art.texts.message(tm_boarding::raid_title) + box.name,
                        raid_report_text(art.texts, *box.raid), kNoticeTextBaseMap, BoxPlace::screen, {}, dx);
        return;
    }
    const sim::BoardingReport& r = box.report;
    const NoticeLayout geo = draw_notice_frame(surface, *art.notice, kLines * kPitch - 1, 0, {dx, 0});
    render::TextStyle ts;
    ts.font = kFont;
    ts.colours = notice_text_ramp(*art.notice, surface, kNoticeTextBaseMap);
    ts.outline_style = 0;
    render::TextStyle title = ts;
    title.font = kTitleFont;
    title.hspace = kTitleSpacing;
    title.colours = notice_title_ramp(*art.notice, surface, kNoticeTextBaseMap);
    const std::string head = art.texts.message(tm_boarding::title) + box.name;
    render::draw_text(surface.pixels(), fonts, title,
                      {dx + kCentre - render::text_width(fonts, title, head) / 2, geo.at.y + kTitleTop}, head, nullptr);

    const std::int32_t top = geo.at.y + kTextTop;
    const auto put = [&](std::int32_t x, int line, const std::string& s) {
        render::draw_text(surface.pixels(), fonts, ts, {dx + x, top + line * kPitch}, s, nullptr);
    };
    const auto right = [&](std::int32_t edge, int line, int value) {
        const std::string s = std::to_string(value);
        put(kTextLeft + edge + kRightExtra - render::text_width(fonts, ts, s), line, s);
    };
    const std::string word = art.texts.message(tm_boarding::killed);
    // Line 0: both bonuses, centred as one line, the second at a tab from the line's start.
    const std::string a = art.texts.message(tm_boarding::attacker) + std::to_string(r.bonus_a);
    const std::string d = art.texts.message(tm_boarding::defender) + std::to_string(r.bonus_b);
    const std::int32_t bonuses = kBonusTab + render::text_width(fonts, ts, d);
    const std::int32_t width = (kLineWidth + bonuses) / 2;
    const std::int32_t start = kTextLeft + (width - bonuses) / 2;
    put(start, 0, a);
    put(start + kBonusTab, 0, d);
    right(kAttackerRight, 1, r.start_a);
    right(kDefenderRight, 1, r.start_b);
    right(kAttackerRight, 2, r.start_a - r.left_a);
    put(kTextLeft + kKilledTab, 2, " " + word);
    right(kDefenderRight, 2, r.start_b - r.left_b);
    put(kTextLeft + kKilledTab + (kDefenderRight - kAttackerRight), 2, " " + word);
    for (const std::int32_t tab : kRuleTabs) {
        put(kTextLeft + tab, 3, "-------");
    }
    right(kAttackerRight, 4, r.left_a);
    right(kDefenderRight, 4, r.left_b);
    const std::string result = boarding_result_text(art.texts, r.result);
    put(kTextLeft + (width - render::text_width(fonts, ts, result)) / 2, 6, result);
}

}  // namespace openmoo2::ui
