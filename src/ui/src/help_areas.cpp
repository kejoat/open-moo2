// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The areas of the original's help texts: which record a right click shows at each place of each screen.
#include "openmoo2/ui/help_areas.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/map_layout.hpp"

namespace openmoo2::ui {

// The help record of a point; none on a field that keeps the click or outside every area.
std::optional<std::size_t> ScreenHelp::record_at(render::Point at) const noexcept {
    if (std::ranges::any_of(own, [&](const render::Rect& r) { return r.contains(at); })) {
        return std::nullopt;
    }
    const auto hit = std::ranges::find_if(areas, [&](const HelpArea& a) { return a.record >= 0 && a.contains(at); });
    return hit == areas.end() ? std::nullopt : std::optional{static_cast<std::size_t>(hit->record)};
}

namespace help {
namespace {

// The tables: record, then the corners x1, y1, x2, y2 (docs/re/help-areas.md).

// Main menu: the six buttons.
constexpr HelpArea kMainMenu[]{
    {645, 415, 172, 567, 193}, {646, 415, 195, 567, 215}, {647, 415, 217, 567, 238},
    {648, 415, 240, 567, 260}, {649, 415, 262, 567, 283}, {650, 415, 285, 567, 306},
};

// New game options: the first area is the technology level, its record depends on it.
constexpr HelpArea kNewGame[]{
    {551, 249, 227, 375, 371}, {544, 409, 83, 524, 225},  {546, 99, 84, 212, 226},   {547, 249, 85, 376, 225},
    {552, 99, 228, 212, 371},  {553, 380, 293, 524, 326}, {554, 380, 258, 524, 291}, {555, 380, 328, 524, 362},
    {557, 99, 383, 196, 409},  {556, 417, 385, 513, 410}, {545, 0, 0, 639, 479},
};

// Game menu: the screen around the panel, then the pages.
constexpr HelpArea kGameMenuEdge[]{
    {415, 145, 0, 639, 26},
    {415, 0, 0, 143, 479},
    {415, 145, 403, 420, 479},
    {415, 422, 28, 639, 479},
};

// The main page.
constexpr HelpArea kGameMenu[]{
    {416, 181, 69, 276, 97},   {417, 290, 69, 382, 97},   {418, 182, 112, 275, 143}, {419, 289, 113, 382, 144},
    {420, 196, 188, 370, 236}, {421, 196, 238, 369, 290}, {422, 181, 332, 276, 363}, {423, 293, 332, 385, 362},
};

// The load page.
constexpr HelpArea kGameLoad[]{
    {424, 163, 43, 401, 357},
    {426, 178, 360, 254, 389},
    {425, 310, 359, 385, 388},
};

// The save page.
constexpr HelpArea kGameSave[]{
    {427, 155, 37, 402, 357},
    {428, 178, 360, 252, 387},
    {425, 310, 359, 386, 388},
};

// The settings page: a row per switch, then the button.
constexpr HelpArea kGameSettings[]{
    {429, 169, 67, 398, 80},   {430, 169, 84, 397, 96},   {431, 170, 100, 396, 114}, {432, 170, 117, 396, 131},
    {433, 170, 134, 396, 148}, {434, 170, 151, 396, 165}, {435, 170, 168, 396, 182}, {436, 170, 185, 396, 199},
    {437, 170, 202, 395, 216}, {438, 170, 219, 395, 233}, {439, 170, 236, 395, 250}, {440, 170, 253, 395, 267},
    {441, 170, 270, 395, 284}, {442, 236, 358, 319, 387},
};

// Galaxy map: the stardate, the GAME button, the plates at the right, the buttons of the bar.
constexpr HelpArea kGalaxyMap[]{
    {284, 542, 24, 616, 41},   {285, 237, 0, 320, 20},    {286, 541, 45, 617, 119},  {288, 541, 121, 617, 193},
    {290, 541, 195, 617, 268}, {291, 541, 270, 617, 342}, {292, 541, 344, 617, 418}, {293, 13, 428, 79, 473},
    {294, 91, 428, 155, 473},  {295, 166, 428, 231, 473}, {300, 236, 425, 307, 479}, {297, 311, 428, 381, 475},
    {298, 385, 428, 454, 475}, {299, 461, 428, 527, 475}, {296, 542, 426, 618, 479},
};

// Planets list.
constexpr HelpArea kPlanets[]{
    {337, 17, 37, 415, 469},   {343, 441, 15, 623, 164},  {345, 423, 14, 434, 469},  {348, 442, 202, 498, 223},
    {349, 502, 202, 564, 223}, {350, 568, 202, 623, 223}, {351, 442, 267, 623, 287}, {352, 442, 291, 623, 310},
    {353, 442, 314, 623, 333}, {354, 442, 337, 623, 356}, {355, 442, 360, 623, 378}, {356, 468, 390, 605, 406},
    {357, 468, 418, 605, 436}, {358, 452, 440, 611, 464}, {338, 16, 12, 414, 32},
};

// Fleets without the ship grid.
constexpr HelpArea kFleets[]{
    {361, 605, 59, 619, 349},  {363, 66, 248, 267, 268},  {364, 19, 249, 50, 267},   {365, 283, 249, 313, 267},
    {366, 13, 280, 319, 465},  {368, 348, 380, 421, 407}, {369, 441, 380, 529, 407}, {370, 549, 380, 621, 407},
    {371, 342, 430, 414, 456}, {372, 425, 435, 485, 453}, {373, 487, 435, 546, 453}, {374, 456, 430, 628, 456},
};

// Leaders, colony page; areas 3 to 6 are the four leaders.
constexpr HelpArea kColonyLeaders[]{
    {313, 9, 11, 148, 31},     {314, 150, 11, 295, 31},   {315, 305, 16, 624, 196},  {316, 91, 34, 299, 140},
    {316, 91, 143, 299, 250},  {316, 91, 252, 299, 359},  {316, 91, 361, 300, 472},  {318, 364, 203, 566, 226},
    {319, 327, 204, 362, 225}, {320, 569, 204, 602, 225}, {321, 306, 234, 623, 403}, {322, 363, 410, 567, 434},
    {323, 306, 440, 378, 465}, {324, 388, 440, 460, 465}, {325, 469, 440, 541, 465}, {326, 554, 441, 623, 464},
};

// Leaders, ship page without the ship grid; areas 2 to 5 are the four leaders.
constexpr HelpArea kShipOfficers[]{
    {313, 9, 11, 148, 31},     {314, 150, 11, 295, 31},   {328, 91, 34, 299, 140},   {328, 91, 143, 299, 250},
    {328, 91, 252, 299, 359},  {328, 91, 361, 300, 472},  {329, 364, 203, 566, 226}, {330, 327, 204, 362, 225},
    {331, 569, 204, 602, 225}, {332, 306, 234, 623, 403}, {322, 363, 410, 567, 434}, {323, 306, 440, 378, 465},
    {324, 388, 440, 460, 465}, {325, 469, 440, 541, 465}, {334, 613, 21, 623, 41},   {335, 613, 45, 624, 167},
    {336, 613, 170, 623, 190}, {326, 554, 441, 623, 464},
};

// Colony screen.
constexpr HelpArea kColony[]{
    {484, 1, 1, 120, 14},      {485, 122, 1, 506, 15},    {486, 508, 1, 638, 15},    {487, 7, 24, 115, 151},
    {488, 526, 27, 632, 112},  {489, 124, 29, 304, 57},   {490, 307, 29, 512, 56},   {492, 125, 59, 305, 88},
    {493, 125, 88, 305, 118},  {494, 125, 118, 305, 148}, {495, 307, 59, 512, 148},  {496, 1, 443, 176, 478},
    {497, 520, 124, 578, 143}, {498, 591, 124, 625, 143}, {499, 552, 425, 638, 448}, {500, 551, 455, 638, 478},
    {483, 0, 0, 639, 50},
};

// The colony screen's box with the colonies; the garrison box has the same table.
constexpr HelpArea kColonySend[]{
    {514, 449, 53, 460, 72}, {522, 448, 244, 460, 263}, {537, 353, 286, 454, 309}, {521, 446, 75, 458, 242},
    {515, 15, 55, 144, 266}, {538, 148, 54, 441, 266},  {539, 1, 1, 471, 323},
};

// Colonies list.
constexpr HelpArea kColonies[]{
    {514, 619, 15, 627, 34},   {515, 8, 1, 95, 343},      {516, 97, 1, 235, 343},    {517, 237, 1, 375, 343},
    {518, 377, 1, 514, 343},   {519, 516, 1, 594, 343},   {520, 596, 1, 616, 343},   {521, 620, 39, 627, 312},
    {522, 620, 317, 629, 337}, {523, 9, 349, 91, 439},    {524, 101, 349, 371, 439}, {525, 381, 349, 510, 439},
    {526, 520, 349, 631, 439}, {500, 537, 447, 612, 469}, {527, 92, 450, 138, 466},  {528, 140, 450, 217, 466},
    {529, 219, 450, 260, 466}, {530, 262, 450, 324, 466}, {531, 326, 450, 392, 466}, {532, 394, 450, 479, 466},
    {533, 481, 450, 512, 466}, {513, 1, 1, 638, 478},
};

// Build screen.
constexpr HelpArea kBuild[]{
    {501, 13, 9, 184, 469},    {502, 203, 9, 285, 103},   {503, 302, 10, 462, 103},  {504, 482, 10, 626, 308},
    {505, 204, 114, 461, 302}, {506, 207, 332, 458, 465}, {507, 490, 342, 623, 363}, {508, 492, 379, 552, 397},
    {509, 561, 379, 621, 397}, {510, 503, 411, 615, 431}, {537, 493, 447, 554, 465}, {511, 560, 447, 623, 465},
    {512, 1, 1, 638, 478},
};

// The list of ships to refit.
constexpr HelpArea kRefit[]{
    {514, 468, 46, 478, 66},   {535, 159, 47, 460, 230},  {521, 467, 68, 479, 404}, {536, 159, 239, 459, 424},
    {522, 468, 406, 478, 424}, {537, 272, 436, 363, 465}, {534, 1, 1, 638, 478},
};

// Ship design; areas 6 and 7 are the lists of weapons and special systems.
constexpr HelpArea kDesign[]{
    {375, 17, 15, 227, 44},    {376, 231, 53, 427, 150},  {377, 432, 53, 623, 149},  {378, 118, 55, 226, 149},
    {379, 16, 55, 114, 118},   {382, 18, 120, 111, 147},  {383, 17, 154, 622, 282},  {385, 16, 304, 623, 429},
    {387, 371, 440, 443, 466}, {388, 459, 440, 531, 466}, {389, 545, 440, 617, 466}, {390, 18, 441, 140, 466},
    {391, 157, 441, 357, 464},
};

// Races.
constexpr HelpArea kRaces[]{
    {259, 320, 360, 639, 422}, {260, 429, 444, 515, 460}, {261, 429, 423, 515, 439}, {262, 334, 423, 421, 439},
    {572, 334, 444, 421, 460}, {258, 0, 0, 319, 479},     {258, 320, 0, 639, 479},
};

// Research box: the screen around it.
constexpr HelpArea kResearchAdvisor[]{
    {254, 0, 0, 163, 479},
    {254, 163, 0, 639, 25},
    {254, 163, 449, 639, 479},
};
constexpr HelpArea kResearch[]{
    {255, 0, 0, 80, 479},
    {255, 557, 0, 639, 479},
    {255, 80, 0, 557, 25},
};

// Ground combat.
constexpr HelpArea kGround[]{
    {541, 1, 40, 260, 185},
    {542, 378, 40, 639, 185},
    {540, 0, 0, 639, 479},
};

// Battle: the buttons of the panel, the ship, the map (area 8) and the target.
constexpr HelpArea kBattle[]{
    {617, 292, 446, 374, 472}, {623, 271, 362, 330, 386}, {624, 332, 362, 394, 386}, {625, 271, 389, 330, 414},
    {626, 333, 389, 394, 414}, {627, 271, 418, 330, 441}, {628, 333, 418, 394, 441}, {618, 10, 360, 106, 471},
    {620, 502, 360, 626, 471}, {622, 399, 360, 495, 471},
};

// An area from corners; a table as a screen's help; more areas added.
HelpArea area(std::int32_t record, std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2) {
    const auto s = [](std::int32_t v) { return static_cast<std::int16_t>(v); };
    return {s(record), s(x1), s(y1), s(x2), s(y2)};
}

ScreenHelp table(std::span<const HelpArea> areas, HelpLook look = HelpLook::plain) {
    return {{areas.begin(), areas.end()}, look};
}

void append(ScreenHelp& help, std::span<const HelpArea> areas) {
    help.areas.insert(help.areas.end(), areas.begin(), areas.end());
}

}  // namespace

// One record for the whole screen.
ScreenHelp whole_screen(std::int16_t record, HelpLook look) {
    return {{{record, 0, 0, 639, 479}}, look};
}

// One function per screen: its table, adjusted where the screen's state changes it.
ScreenHelp main_menu() {
    return table(kMainMenu, HelpLook::main_menu);
}

ScreenHelp new_game(int tech_level) {
    ScreenHelp help = table(kNewGame);
    help.areas[0].record = static_cast<std::int16_t>(550 - std::clamp(tech_level, 0, 2));
    return help;
}

// Two columns of seven races, then the rest of the screen.
ScreenHelp race_select() {
    ScreenHelp help;
    for (std::int32_t k = 0; k < 14; ++k) {
        const std::int32_t x = k < 7 ? 351 : 477;
        const std::int32_t y = 90 + 48 * (k % 7);
        help.areas.push_back(area(630 + k, x, y, x + 122, y + 44));
    }
    help.areas.push_back(area(644, 0, 0, 639, 479));
    return help;
}

// The custom race screen: the groups, one line per pick and the buttons.
ScreenHelp custom_race() {
    constexpr HelpArea kStats[]{{443, 54, 49, 209, 111},   {444, 54, 123, 209, 185},  {445, 54, 197, 208, 259},
                                {446, 54, 271, 208, 333},  {447, 54, 345, 208, 411},  {448, 229, 49, 395, 112},
                                {449, 229, 123, 395, 186}, {450, 229, 197, 395, 260}, {451, 229, 271, 395, 334}};
    constexpr HelpArea kRest[]{{479, 190, 442, 309, 464}, {480, 326, 442, 457, 465}, {478, 73, 446, 146, 471},
                               {481, 504, 447, 574, 470}, {474, 227, 371, 398, 382}, {475, 227, 384, 398, 395},
                               {476, 227, 397, 398, 408}, {477, 227, 410, 398, 421}};
    ScreenHelp help = table(kStats);
    for (std::int32_t k = 0; k < 22; ++k) {
        help.areas.push_back(area(452 + k, 422, 72 + 16 * k, 594, 81 + 16 * k));
    }
    append(help, kRest);
    return help;
}

// The panel's surroundings and the page's areas.
ScreenHelp game_menu(GameMenuPage page, bool over_main_menu) {
    ScreenHelp help = table(kGameMenuEdge, over_main_menu ? HelpLook::main_menu : HelpLook::plain);
    switch (page) {
        case GameMenuPage::main:
            append(help, kGameMenu);
            break;
        case GameMenuPage::load:
            append(help, kGameLoad);
            break;
        case GameMenuPage::save:
            append(help, kGameSave);
            break;
        case GameMenuPage::settings:
            append(help, kGameSettings);
            break;
    }
    return help;
}

// The galaxy map; on a larger canvas the areas move with the parts.
ScreenHelp galaxy_map(render::Size canvas, bool long_bar) {
    return map_popup(canvas, {0, 0}, {}, long_bar);
}

ScreenHelp map_popup(render::Size canvas, render::Point frame, const BoxScale& boxes, bool long_bar) {
    ScreenHelp help = table(kGalaxyMap, HelpLook::map);
    MapLayout layout = MapLayout::for_canvas(canvas);
    layout.long_bar = long_bar;
    for (HelpArea& a : help.areas) {
        const render::Rect r = boxes.to_box(layout.place({a.x1, a.y1, a.x2 - a.x1 + 1, a.y2 - a.y1 + 1}));
        a = area(a.record, r.x - frame.x, r.y - frame.y, r.x + r.w - 1 - frame.x, r.y + r.h - 1 - frame.y);
    }
    return help;
}

// A fleet box over the map adds its buttons.
ScreenHelp fleet_panel(const FleetPanelLayout& box, render::Size canvas, render::Point frame, const BoxScale& boxes,
                       bool long_bar) {
    constexpr std::array<std::int16_t, 6> kRecords{304, 309, 306, 307, 308, 305};  // by PanelButton
    ScreenHelp help = map_popup(canvas, frame, boxes, long_bar);
    for (std::size_t k = 0; k < box.buttons.size(); ++k) {
        const render::Rect b = box.button(k);
        if (k == 0) {
            help.areas.push_back(area(310, b.x, b.y - 35, b.x + b.w, b.y));  // the strip of the ALL button
        }
        help.areas.push_back(
            area(kRecords.at(static_cast<std::size_t>(box.buttons[k])), b.x, b.y, b.x + b.w, b.y + b.h));
    }
    return help;
}

// Screens with a fixed table.
ScreenHelp colony() {
    return table(kColony, HelpLook::colony);
}
ScreenHelp colony_send() {
    return table(kColonySend, HelpLook::colony);
}
ScreenHelp colonies() {
    return table(kColonies, HelpLook::colony);
}
ScreenHelp build() {
    return table(kBuild, HelpLook::colony);
}
ScreenHelp refit() {
    return table(kRefit, HelpLook::colony);
}
ScreenHelp planets() {
    return table(kPlanets);
}
ScreenHelp races() {
    return table(kRaces);
}
ScreenHelp ground_combat() {
    return table(kGround);
}

// Only the empty places of the grid have a text.
ScreenHelp fleets(std::size_t ships) {
    ScreenHelp help = table(kFleets);
    if (ships == 0) {
        help.areas.push_back(area(360, 344, 53, 591, 353));
    }
    for (auto k = static_cast<std::int32_t>(ships); ships != 0 && k < 20; ++k) {
        const std::int32_t x = 342 + 64 * (k % 4);
        const std::int32_t y = 52 + 64 * (k / 4);
        help.areas.push_back(area(360, x, y, x + 64, y + 62));
    }
    return help;
}

// The leaders screens: the lines of a leader's skills and empty ship places are left out or added.
ScreenHelp leaders(bool ship_page, std::span<const int> skill_lines, std::size_t ships) {
    ScreenHelp help = ship_page ? table(kShipOfficers) : table(kColonyLeaders);
    for (std::size_t k = 0; k < std::min<std::size_t>(skill_lines.size(), 4); ++k) {
        if (skill_lines[k] > 0) {
            HelpArea& leader = help.areas[(ship_page ? 2U : 3U) + k];
            leader.y1 = static_cast<std::int16_t>(leader.y1 + 17 * skill_lines[k] + 16);
        }
    }
    if (ship_page && ships == 0) {
        help.areas.push_back(area(333, 301, 16, 610, 198));
    }
    for (auto k = static_cast<std::int32_t>(ships); ship_page && ships != 0 && k < 15; ++k) {
        const std::int32_t x = 301 + 63 * (k % 5);
        const std::int32_t y = 16 + 62 * (k / 5);
        help.areas.push_back(area(333, x, y, x + 63, y + 62));
    }
    return help;
}

// The two lists answer only below their lines; a line has its own right click.
ScreenHelp ship_design(std::size_t weapons, std::size_t specials) {
    ScreenHelp help = table(kDesign);
    const auto cut = [](HelpArea& a, std::size_t lines) {
        if (lines > 0) {
            a.y1 = static_cast<std::int16_t>(
                std::min<std::int32_t>(a.y2, a.y1 + 15 + 14 * static_cast<std::int32_t>(lines)));
        }
    };
    cut(help.areas[6], weapons);
    cut(help.areas[7], specials);
    return help;
}

namespace {
// An area from a rectangle, and the record of everything beside a box.
HelpArea area_of(std::int16_t record, render::Rect r) {
    return area(record, r.x, r.y, r.x + r.w - 1, r.y + r.h - 1);
}
// Everything beside the box.
void add_outside(ScreenHelp& help, std::int16_t record, render::Rect box) {
    help.areas.push_back(area(record, 0, 0, 639, box.y - 1));
    help.areas.push_back(area(record, 0, box.y + box.h, 639, 479));
    help.areas.push_back(area(record, 0, box.y, box.x - 1, box.y + box.h - 1));
    help.areas.push_back(area(record, box.x + box.w, box.y, 639, box.y + box.h - 1));
}
}  // namespace

// The ship design's boxes.
ScreenHelp design_part_box(bool computer, render::Rect box, render::Rect cancel, render::Rect none,
                           render::Rect components) {
    const std::int16_t first = computer ? 684 : 681;  // the box, outside, CANCEL
    ScreenHelp help;
    help.areas.push_back(area_of(static_cast<std::int16_t>(first + 2), cancel));
    help.areas.push_back(area_of(computer ? 693 : 692, none));
    help.areas.push_back(area_of(first, box));
    add_outside(help, static_cast<std::int16_t>(first + 1), box);
    help.own.push_back(components);
    return help;
}

ScreenHelp design_special_box(render::Rect box, render::Rect cancel, std::optional<render::Rect> none) {
    ScreenHelp help;
    help.areas.push_back(area_of(687, cancel));
    if (none) {
        help.areas.push_back(area_of(691, *none));
    }
    add_outside(help, 689, box);
    return help;
}

ScreenHelp design_weapon_box(render::Rect box, std::int32_t low, bool racks, std::optional<render::Rect> none) {
    ScreenHelp help;
    const std::int32_t x = box.x;
    help.areas = {area(392, x + 101, low + 10, x + 197, low + 34),
                  area(393, x + 203, low + 10, x + 319, low + 34),
                  area(394, x + 326, low + 10, x + 422, low + 34),
                  area(395, x + 429, low + 10, x + 527, low + 34),
                  area(396, x + 538, low + 82, x + 611, low + 105),
                  area(397, x + 538, low + 130, x + 610, low + 153),
                  area(racks ? 399 : 398, x + 24, low + 69, x + 210, low + 170)};
    if (none) {
        help.areas.push_back(area_of(690, *none));
    }
    add_outside(help, 688, box);
    return help;
}

// The research box and its advisor.
ScreenHelp research() {
    return table(kResearch);
}

ScreenHelp research_advisor() {
    return table(kResearchAdvisor);
}

// The information screen: the pick lines of the shown empires, then the page.
ScreenHelp information(const InfoState& state, std::span<const StatisticsHelp> shown) {
    ScreenHelp help{{}, HelpLook::information};
    for (const StatisticsHelp& empire : shown) {
        std::int32_t y = empire.at.y;
        for (std::size_t k = 0; k < empire.picks.size(); ++k) {
            const int value = empire.picks[k];
            if (value == 0 && k != 0) {
                continue;
            }
            const int n = static_cast<int>(k);
            int record = k < 15 ? 442 + n : 443 + n;
            if (k == 0) {
                record = 474 + value / 2;  // one text for a government and its better form
            } else if (k == 15) {
                record = value < 0 ? 458 : 457;  // the home world: poor or rich
            }
            const std::int32_t below = std::min(9, empire.pitch - 1);  // closer lines have lower areas
            help.areas.push_back(area(record, empire.at.x, y, empire.at.x + 175, y + below));
            y += empire.pitch;
        }
    }
    int page = 0;
    switch (state.page) {
        case InfoPage::history:
            page = 250;
            break;
        case InfoPage::technology:
            page = 249;
            break;
        case InfoPage::races:
            page = 248;
            break;
        case InfoPage::summary:
            page = kTurnSummary;
            break;
        case InfoPage::reference:
            page = state.category >= 0 ? 245 : (state.topic >= 0 ? 246 : 244);
            break;
        case InfoPage::over_time:
        case InfoPage::game_wars:  // the original has no text about them
            break;
    }
    help.areas.push_back(area(242, 0, 40, 205, 197));
    help.areas.push_back(area(243, 0, 198, 205, 479));
    if (page != 0) {
        help.areas.push_back(area(page, 206, 0, 639, 479));
    }
    return help;
}

// The audience screen: one area per choice.
ScreenHelp audience(std::span<const std::int16_t> choices, std::int32_t top, std::int32_t pitch, std::int32_t height) {
    ScreenHelp help;
    for (const std::int16_t record : choices) {
        help.areas.push_back(area(record, 10, top, 255, top + height));
        top += pitch;
    }
    help.areas.push_back(area(kAudience, 0, 0, 639, 479));
    return help;
}

// The battle screen: panel, missile warning and the ship's system lines.
ScreenHelp battle(std::span<const std::int16_t> lines, bool missile_warning) {
    ScreenHelp help = table(kBattle);
    if (missile_warning) {
        help.areas[8].record = 621;
    }
    for (std::size_t k = 0; k < std::min<std::size_t>(lines.size(), 8); ++k) {
        const std::int32_t y = 379 + 11 * static_cast<std::int32_t>(k);
        help.areas.push_back(area(lines[k], 114, y, 264, y + (k == 7 ? 12 : 10)));
    }
    help.areas.push_back(area(629, 113, 360, 265, 471));
    return help;
}

}  // namespace help
}  // namespace openmoo2::ui
