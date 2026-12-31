// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/ship_window.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <initializer_list>
#include <utility>
#include <vector>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/picture_remap.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

namespace sf = sim::sf;

// The archive's entries, officer portraits, places of the box and limits.
constexpr std::string_view kArchive = "COMBAT.LBX";
constexpr std::size_t kEntryBox = 5, kEntryColours = 11;
constexpr std::size_t kShipsPerColour = 50;
constexpr std::size_t kOfficerOnMap = 0x15, kOfficerInBattle = 0x115;
constexpr std::int32_t kX = 159, kY = 46;  // the inner corner of the box, the origin of every position below
constexpr render::Point kNameAt{272, 50};
constexpr render::Rect kNameWindow{0x10C, 0x32, 0x74, 0x0F};  // a click here does not close the box
constexpr std::int32_t kNameMiddle = 166;                     // the middle of the name's window, from the box
constexpr std::int32_t kNameLeft = 109, kNameRight = 224;     // and its edges
// The Remake's window for the name stands so much further left: in the middle of the box, as the bonuses below (#2430).
constexpr std::int32_t kToMiddle = 4;
constexpr std::int32_t kCentredLeft = kNameLeft - kToMiddle, kCentredRight = kNameRight - kToMiddle;
constexpr render::Rect kCentredNameWindow{kNameWindow.x - kToMiddle, kNameWindow.y, kNameWindow.w, kNameWindow.h};
// Its field: as far left of the window as the original's, to the window's right edge.
constexpr render::Rect kCentredNameField{kShipNameField.x - kToMiddle, kShipNameField.y,
                                         kX + kCentredRight + 1 - (kShipNameField.x - kToMiddle), kShipNameField.h};
// The two dark fields for pictures, from the box: the ship's, and the officer's or emblem's. The Remake's right one
// mirrors the left one, so that all four gaps beside the three fields of that row are equal (#2593).
constexpr std::int32_t kBoxWidth = 326;
constexpr std::int32_t kPictureTop = 26, kPictureBottom = 105;
constexpr std::int32_t kShipLeft = 10, kShipRight = 95;
constexpr std::int32_t kSignLeft = 236, kSignRight = 308;
// The officer's portrait is higher than the field, over the map and in a battle; it hides the original's field.
constexpr std::int32_t kOfficerTop = 22, kOfficerTopInBattle = 25, kOfficerHeight = 88;
constexpr std::int32_t kEvenSignLeft = kBoxWidth - 1 - kShipRight, kEvenSignRight = kBoxWidth - 1 - kShipLeft;
constexpr std::size_t kTypedMax = 14;  // one character less than the ship record holds
constexpr int kNoMarines = 0xFF;
constexpr int kSpecialCount = 0x27;
constexpr std::size_t kNameBuilding = 295;  // + building number: the planetary shields are buildings
constexpr std::int32_t kRowHeight = 11;

// Messages of the language's message archives.
namespace msg {
constexpr int arc_first = 3, bonuses = 8, attack = 9, defence = 10, evasion = 11, marines = 12, departed = 13,
              drive = 14, parsecs = 15, planet_structure = 16, speed = 17, indestructible = 20, computer = 21,
              computer_attack = 22, computer_dead = 23, shield_blocks = 24, weapons = 25, ammo = 26, mods = 27,
              ready = 28, none = 29, specials = 30, crew = 31, monster_body = 87, monster_strength = 88,
              structure_of = 89, armour_of = 91;
constexpr std::array kAll{arc_first,
                          arc_first + 1,
                          arc_first + 2,
                          arc_first + 3,
                          bonuses,
                          attack,
                          defence,
                          evasion,
                          marines,
                          departed,
                          drive,
                          parsecs,
                          speed,
                          planet_structure,
                          indestructible,
                          computer,
                          computer_attack,
                          computer_dead,
                          shield_blocks,
                          weapons,
                          ammo,
                          mods,
                          ready,
                          none,
                          specials,
                          crew,
                          crew + 1,
                          crew + 2,
                          crew + 3,
                          crew + 4,
                          monster_body,
                          monster_strength,
                          structure_of,
                          armour_of};
}  // namespace msg

// The window's colours: those of a battle, or the closest ones of the screen it opens over.
struct Colours {
    std::array<std::uint8_t, 8> ramp{};  // 0x80 + 2 k, light to dark
    std::uint8_t window = 0xC7;          // every second row of the inner windows
    std::uint8_t damaged_dark = 0x48, damaged = 0x4A;
};

// What the window draws with; all positions are relative to the box.
struct Canvas {
    Surface& surface;
    const render::FontSet& fonts;
    const Colours& colours;

    // Text styles: three colours of the ramp and a shadow; headings, body, red and list rows.
    [[nodiscard]] render::TextStyle style(std::size_t font, std::uint8_t first, std::uint8_t second, std::uint8_t third,
                                          std::uint8_t rest) const {
        render::TextStyle s;
        s.font = font;
        s.colours.fill(rest);
        s.colours[0] = first;
        s.colours[1] = second;
        s.colours[2] = third;
        s.outline_style = 1;  // shadow to the lower right
        s.outline_colour = 0;
        s.outline_slot0 = std::uint8_t{1};
        return s;
    }
    [[nodiscard]] render::TextStyle heading(std::size_t font = 2) const {
        const auto& r = colours.ramp;
        return style(font, r[2], r[6], r[5], r[6]);
    }
    [[nodiscard]] render::TextStyle body() const {
        const auto& r = colours.ramp;
        return style(1, r[0], r[4], r[2], r[4]);
    }
    [[nodiscard]] render::TextStyle red(std::size_t font) const {
        return style(font, colours.damaged_dark, colours.damaged, colours.damaged, colours.damaged);
    }
    [[nodiscard]] static render::TextStyle row(render::TextStyle s) {
        s.hspace = 1;
        return s;
    }

    // Text at a place of the box, right-aligned or centred on it.
    void print(const render::TextStyle& s, std::int32_t x, std::int32_t y, std::string_view text) const {
        render::draw_text(surface.pixels(), fonts, s, {kX + x, kY + y}, text, nullptr);
    }
    void right(const render::TextStyle& s, std::int32_t x, std::int32_t y, std::string_view text) const {
        print(s, x + 1 - render::text_width(fonts, s, text), y, text);
    }
    void centred(const render::TextStyle& s, std::int32_t x, std::int32_t y, std::string_view text) const {
        print(s, x - render::text_width(fonts, s, text) / 2, y, text);
    }
    // A row of a list in `room` columns: a wider one is squeezed (Remake, #1871).
    void fitted(const render::TextStyle& s, std::int32_t x, std::int32_t y, std::string_view text,
                std::int32_t room) const {
        if (room > 0) {
            const render::ClipRect clip{kX + x, kY, kX + x + room - 1, kY + 387};
            render::draw_squeezed_text(surface.pixels(), fonts, s, {kX + x, kY + y}, text, room, &clip);
        }
    }
    // A dark window, corners included: black rows and rows of the window colour in turn.
    void window(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2) const {
        for (std::int32_t y = y1; y <= y2; ++y) {
            surface.pixels().fill_rect({kX + x1, kY + y, x2 - x1 + 1, 1},
                                       (y - y1) % 2 == 0 ? std::uint8_t{0} : colours.window);
        }
    }
};

// A message of the window with its numbers filled in.
std::string format(const TacticalTexts& texts, int message, std::initializer_list<FormatArg> args) {
    const std::string text = texts.message(message);
    return format_game_text(text, std::span<const FormatArg>{args.begin(), args.size()});
}

// Hit points as (now/full).
std::string hits(int now, int full) {
    return std::format("({}/{})", now, full);
}

// Bit n of a bit set in the record.
bool bit(const sim::RecordTable& t, int offset, int n) {
    return ((t.u8(0, offset + (n >> 3)) >> (n & 7)) & 1) != 0;
}

// The outlines of the shield round a ship, from the inside: the steps of the colour ramp by shield type 1..5.
std::vector<int> shield_steps(int type) {
    switch (type) {
        case 1:
            return {2, 4};
        case 2:
            return {1, 2, 3, 5};
        case 3:
            return {0, 1, 3, 4, 5, 6};
        case 4:
            return {0, 1, 2, 3, 4, 5, 6, 7};
        case 5:
            return {0, 1, 2, 2, 3, 4, 4, 5, 6, 7};
        default:
            return {};
    }
}

// The ship in its 98 x 98 picture: two or more outlines of colours that are taken away again leave a gap, then come
// those of the shield.
render::Sprite ship_picture(const render::Sprite& ship, int shield, const std::array<std::uint8_t, 8>& ramp) {
    constexpr std::int32_t kSize = kPortraitSize;
    constexpr render::Point kAt{16, 11};
    constexpr std::uint8_t kGapA = 1, kGapB = 2;
    std::vector<std::uint8_t> passes;
    if (shield != 0) {
        passes = {kGapA, kGapB};
        if (shield < 4) {
            passes.insert(passes.end(), {kGapA, kGapB});
        } else if (shield == 4) {
            passes.push_back(kGapA);
        }
        for (const int step : shield_steps(shield)) {
            passes.push_back(ramp[static_cast<std::size_t>(step)]);
        }
    }
    render::Sprite out = render::make_outlined_sprite(ship, kAt, {kSize, kSize}, 0);
    for (const std::uint8_t colour : passes) {
        out = render::make_outlined_sprite(out, {0, 0}, {kSize, kSize}, colour);
    }
    if (shield != 0) {
        for (std::uint8_t& value : out.bytes) {
            value = value == kGapA || value == kGapB ? std::uint8_t{0} : value;
        }
    }
    return out;
}

// Where a picture starts, from the box, whose seen columns stand in the middle of the Remake's right field (#2593).
std::int32_t even_sign_start(const render::Sprite& picture) {
    std::int32_t first = 0;
    std::int32_t last = picture.size.w - 1;
    if (picture.coding == render::Sprite::Coding::rle && !picture.runs.empty()) {
        first = picture.size.w;
        last = 0;
        for (const render::SpriteRun& run : picture.runs) {
            first = std::min(first, run.column);
            last = std::max(last, run.column + static_cast<std::int32_t>(run.count) - 1);
        }
    }
    return kEvenSignLeft + (kEvenSignRight + 1 - kEvenSignLeft - (last + 1 - first)) / 2 - first;
}

// A picture in the 32 greys every battle palette starts with, by the brightness of its colours on the screen.
render::Sprite grey_picture(const render::Sprite& picture, const formats::Vga6Palette& palette) {
    constexpr int kGreys = 32, kBrightest = 158;
    render::Sprite out = render::make_outlined_sprite(picture, {0, 0}, picture.size, 0);
    for (std::uint8_t& value : out.bytes) {
        const auto& c = palette[value];
        value = static_cast<std::uint8_t>((c.r + c.g + c.b / 2) * kGreys / kBrightest);
    }
    return out;
}

// The firing arc behind a weapon's name; nothing for arc value 1.
std::string arc_text(const TacticalTexts& texts, int arc) {
    switch (arc) {
        case 1:
            return {};
        case 2:
            return " (" + texts.message(msg::arc_first + 1) + ")";
        case 4:
            return " (" + texts.message(msg::arc_first + 3) + ")";
        case 8:
            return " (" + texts.message(msg::arc_first + 2) + ")";
        case 0xF:
            return " (360)";
        default:
            return " ()";
    }
}

// The weapon's modifications, or the word for none.
std::string mods_text(const TacticalTexts& texts, int mods) {
    if (mods == 0) {
        return texts.message(msg::none);
    }
    constexpr int kMods = 15;
    std::string out;
    for (int k = 0; k < kMods; ++k) {
        if (((mods >> k) & 1) != 0) {
            out += (out.empty() ? "" : ", ") + texts.name(kDesignNameMod + static_cast<std::size_t>(k));
        }
    }
    return out;
}

// The rounds a torpedo tube loads: one square each, red while it waits, with `signs` an
// empty frame then.
void draw_reload(const Canvas& c, int reload, int left, std::int32_t y) {
    for (int k = 0; k < reload; ++k) {
        const bool waits = k < left;
        const std::int32_t x = kX + 158 + 9 * k;
        c.surface.pixels().fill_rect({x, kY + y, 7, 7}, waits ? std::uint8_t{0x49} : std::uint8_t{0x51});
        c.surface.pixels().fill_rect({x + 1, kY + y + 1, 5, 5}, waits ? std::uint8_t{0x4B} : std::uint8_t{0x54});
        if (waits && access_signs()) {
            c.surface.pixels().fill_rect({x + 1, kY + y + 1, 5, 5}, 0);
        }
    }
}

// The weapons table: count and name, arc, ammunition or reload, modifications. `fit`: a name or a list of modifications
// wider than its column is squeezed (Remake, #1871); the original prints it over what stands behind it.
void draw_weapons(const Canvas& c, const ShipWindowArt& art, const sim::ShipWindowView& v, std::int32_t y, bool fit) {
    constexpr std::int32_t kWeaponAt = 8, kWeaponRoom = 147;  // the ammunition starts at 158
    constexpr std::int32_t kModsAt = 208, kModsRoom = 112;    // to the window's edge
    const sim::RecordTable& r = v.record;
    const render::TextStyle heading = c.heading();
    c.print(heading, 5, y, art.texts.message(msg::weapons));
    c.print(heading, 155, y, art.texts.message(msg::ammo));
    c.print(heading, 205, y, art.texts.message(msg::mods));
    y += 13;
    c.window(5, y, 320, y + 89);
    y += 3;
    const render::TextStyle row = Canvas::row(c.body());
    for (int k = 0; k < 8; ++k, y += kRowHeight) {
        const int id = r.i16(0, sf::weapon(k, sf::w_id));
        if (id <= 0) {
            continue;
        }
        const int count = r.u8(0, sf::weapon(k, sf::w_count));
        const int ammo = r.i16(0, sf::weapon(k, sf::w_ammo));
        const std::size_t names = count == 1 ? kDesignNameWeapon : kDesignNameWeaponPlural;
        const std::string weapon = std::format("{} {}{}", count, art.texts.name(names + static_cast<std::size_t>(id)),
                                               arc_text(art.texts, r.u8(0, sf::weapon(k, sf::w_arc))));
        const std::string mods = mods_text(art.texts, r.u16(0, sf::weapon(k, sf::w_mods)));
        if (fit) {
            c.fitted(row, kWeaponAt, y, weapon, kWeaponRoom);
            c.fitted(row, kModsAt, y, mods, kModsRoom);
        } else {
            c.print(row, kWeaponAt, y, weapon);
            c.print(row, kModsAt, y, mods);
        }
        const auto slot = static_cast<std::size_t>(k);
        switch (v.weapon_kind[slot]) {
            case 0:
                c.print(row, 158, y, "-");
                break;
            case 1:
            case 3:
            case 4:
                if (v.bays[slot].room > 0) {  // fix.combat.fighters_reload: the fighters that came home
                    c.print(row, 158, y, std::format("{}/{}", v.bays[slot].aboard, v.bays[slot].room));
                } else {
                    c.right(row, 166, y, std::to_string(ammo));
                }
                break;
            case 2:
                if (ammo != 0) {
                    draw_reload(c, v.weapon_reload[slot], ammo, y);
                } else if (v.weapon_reload[slot] > 0) {
                    c.print(row, 158, y, art.texts.message(msg::ready));
                }
                break;
            default:
                break;
        }
    }
}

// The specials in two columns, damaged ones red.
void draw_specials(const Canvas& c, const ShipWindowArt& art, const sim::RecordTable& r, std::int32_t y, bool fit) {
    c.print(c.heading(), 5, y, art.texts.message(msg::specials));
    c.window(5, y + 13, 320, y + 59);
    y += 16;
    int n = 0;
    for (int id = 0; id < kSpecialCount; ++id) {
        if (!bit(r, sf::specials, id)) {
            continue;
        }
        const bool damaged = bit(r, sf::damaged_specials, id);
        render::TextStyle style = Canvas::row(damaged ? c.red(1) : c.body());
        std::int32_t x = n % 2 == 0 ? 8 : 168;
        const std::int32_t top = y + n / 2 * kRowHeight;
        if (damaged) {  // with the accessibility switches a cross before it, and orange
            access_battle_text(c.surface, style, false, false);
            draw_battle_mark(c.surface, {kX + x, kY + top + 1}, BattleMark::out, style.colours[1]);
            x += access_signs() ? kBattleMarkSize + 2 : 0;
        }
        const auto name = art.texts.name(kDesignNameSpecial + static_cast<std::size_t>(id));
        if (fit) {
            c.fitted(style, x, top, name, (n % 2 == 0 ? 168 : 321) - x);
        } else {
            c.print(style, x, top, name);
        }
        ++n;
    }
}

// The first column of a text in the middle of the box, where the Remake has the name and the headings below it. What is
// seen counts: the space before the first letter and behind the last one is left out.
std::int32_t centred_start(const render::FontSet& fonts, const render::TextStyle& style, std::string_view text) {
    std::int32_t before = 0;
    std::int32_t behind = 0;
    if (!text.empty()) {
        const auto& glyphs = fonts.faces[style.font].glyphs;
        const auto& first = glyphs[static_cast<unsigned char>(text.front())];
        const auto& last = glyphs[static_cast<unsigned char>(text.back())];
        if (!first.empty() && !last.empty()) {
            before = std::ranges::min(first, {}, &render::GlyphPixel::x).x;
            behind = render::text_width(fonts, style, text.substr(text.size() - 1)) - 1 -
                     std::ranges::max(last, {}, &render::GlyphPixel::x).x;
        }
    }
    const std::int32_t seen = render::text_width(fonts, style, text) - before - behind;
    return kCentredLeft + (kCentredRight + 1 - kCentredLeft - seen) / 2 - before;
}

// Attack, defence, evasion, crew level and marines. `centred`: the headings in the middle of the box (Remake, #2430).
void draw_bonuses(const Canvas& c, const ShipWindowArt& art, const sim::RecordTable& r, const sim::EmpireLayout& layout,
                  bool centred) {
    const TacticalTexts& t = art.texts;
    const render::TextStyle heading = c.heading();
    const render::TextStyle body = c.body();
    // A heading in the middle of the box, or around the original's column.
    const auto title = [&](std::int32_t original, std::int32_t y, std::string_view text) {
        if (centred) {
            c.print(heading, centred_start(c.fonts, heading, text), y, text);
        } else {
            c.centred(heading, original, y, text);
        }
    };
    const auto with_sign = [](int value) { return std::format("{}{}", value > 0 ? "+" : "", value); };
    title(167, 26, t.message(msg::bonuses));
    c.window(106, 38, 219, 74);
    c.print(body, 111, 41, t.message(msg::attack));
    c.right(body, 214, 41, with_sign(r.i16(0, sf::beam_attack)));
    c.print(body, 111, 53, t.message(msg::defence));
    c.right(body, 214, 53, with_sign(r.i16(0, sf::beam_defence)));
    c.print(body, 111, 65, t.message(msg::evasion));
    c.right(body, 214, 65, std::format("{}%", r.i16(0, sf::missile_defence)));
    // Without a crew line the marines stand in the small font, as the style of the line before is still set.
    const bool has_crew = !layout.from_guardian(r.u8(0, sf::owner));
    if (const int level = r.u8(0, sf::crew_level); has_crew && level < 5) {
        const std::string crew = t.message(msg::crew + level);
        std::string_view level_name = std::string_view{crew}.substr(0, crew.find('('));
        if (centred) {  // the blank before the bracket is not seen
            level_name = level_name.substr(0, level_name.find_last_not_of(' ') + 1);
        }
        title(166, 83, level_name);
    }
    if (r.u8(0, sf::marines) != kNoMarines) {
        const render::TextStyle& s = has_crew ? heading : body;
        c.print(s, 111, 97, t.message(msg::marines));
        c.right(s, 214, 97, std::to_string(r.u8(0, sf::marines)));
    }
}

// Drive, hull, computer and shield of everything but the monsters. `fit`: the names of armour and shield stay in their
// columns and end before the points (Remake, #2680, #2697); the original draws the French ones across.
void draw_systems(const Canvas& c, const ShipWindowArt& art, const sim::ShipWindowView& v, bool fit) {
    const TacticalTexts& t = art.texts;
    const sim::RecordTable& r = v.record;
    const render::TextStyle heading = c.heading();
    const render::TextStyle body = c.body();
    c.print(heading, 5, 118, t.message(msg::drive));
    if (!v.planet && r.u8(0, sf::drive) != 0) {
        c.right(body, 160, 121, hits(r.i16(0, sf::drive_hp), r.i16(0, sf::drive_max)));
    }
    const auto system_name = [&](int y, const std::string& name, std::string_view points) {
        if (fit) {
            constexpr std::int32_t kGap = 4;
            const std::int32_t room =
                321 - 165 - (points.empty() ? 0 : render::text_width(c.fonts, body, points) + kGap);
            // A name out of a mod can be too wide for the smallest letters, too.
            const render::TextStyle small = render::squeezed_style(c.fonts, heading, name, room);
            c.fitted(heading, 165, y, shortened_line(c.fonts, small, name, room), room);
        } else {
            c.print(heading, 165, y, name);
        }
        if (!points.empty()) {  // after the name, as the original: where the two meet in Classic the points are on top
            c.right(body, 320, y + 3, points);
        }
    };
    system_name(118, t.name(kDesignNameArmour + static_cast<std::size_t>(r.u8(0, sf::armour_type))), {});
    c.window(5, 130, 160, 153);
    c.window(165, 130, 320, 153);
    constexpr std::string_view kBullet = "^ ";
    const auto line = [&](int value, int message) { return std::format("{}{}{}", kBullet, value, t.message(message)); };
    c.print(body, 8, 132, line(v.drive_parsecs, msg::parsecs));
    c.print(body, 8, 144, line(r.i16(0, sf::speed), msg::speed));
    if (v.planet) {
        c.print(body, 168, 132,
                std::format("{}{} {}", kBullet, v.best_armour_structure, t.message(msg::planet_structure)));
        c.print(body, 168 + render::text_width(c.fonts, body, kBullet), 144, t.message(msg::indestructible));
    } else {
        const int structure = r.i16(0, sf::structure_max);
        c.print(body, 168, 132, format(t, msg::structure_of, {structure - r.i16(0, sf::structure_damage), structure}));
        c.print(body, 168, 144, format(t, msg::armour_of, {int{r.i16(0, sf::armour)}, v.full_armour}));
    }
    c.print(heading, 5, 160, t.message(msg::computer));
    c.right(body, 160, 163, hits(r.i16(0, sf::computer_hp), r.i16(0, sf::computer_max)));
    const int shield = r.u8(0, sf::shield_type);
    constexpr int kLastShipShield = 6;
    const auto name = (shield > kLastShipShield ? kNameBuilding : kDesignNameShield) + static_cast<std::size_t>(shield);
    system_name(160, t.name(name),
                shield != 0 && shield <= kLastShipShield ? hits(r.i16(0, sf::shield_hp), r.i16(0, sf::shield_hp_max))
                                                         : std::string{});
    c.window(5, 172, 160, 185);
    c.window(165, 172, 320, 185);
    c.print(body, 8, 175,
            r.i16(0, sf::computer_hp) > 0 ? format(t, msg::computer_attack, {v.computer_attack})
                                          : t.message(msg::computer_dead));
    c.print(body, 168, 175, format(t, msg::shield_blocks, {r.i16(0, sf::shield_max) + v.best_shield}));
}

// Monsters: their own two headings, structure and speed.
void draw_monster_systems(const Canvas& c, const ShipWindowArt& art, const sim::RecordTable& r) {
    const TacticalTexts& t = art.texts;
    const render::TextStyle heading = c.heading();
    const render::TextStyle body = c.body();
    c.print(heading, 5, 118, t.message(msg::monster_body));
    if (r.u8(0, sf::drive) != 0) {
        c.right(body, 160, 121, hits(r.i16(0, sf::drive_hp), r.i16(0, sf::drive_max)));
    }
    c.print(heading, 165, 118, t.message(msg::monster_strength));
    c.window(5, 130, 160, 140);
    c.window(165, 130, 320, 140);
    const int structure = r.i16(0, sf::structure_max);
    c.print(body, 168, 132, format(t, msg::structure_of, {structure - r.i16(0, sf::structure_damage), structure}));
    c.print(body, 8, 132, std::format("^ {}{}", r.i16(0, sf::speed), t.message(msg::speed)));
}

// The ship's name out of the record.
std::string name_of(const sim::RecordTable& record) {
    std::string out;
    for (int k = 0; k < sf::owner && record.u8(0, k) != 0; ++k) {
        out.push_back(static_cast<char>(record.u8(0, k)));
    }
    return out;
}

// The battle's colours, or the nearest ones of the screen underneath.
Colours colours_for(const ShipWindowArt& art, const sim::ShipWindowView& v, const Surface& surface,
                    PictureRemap& remap) {
    remap = make_picture_remap(v.battle ? std::nullopt : art.colours, surface.palette());
    Colours c;
    for (std::size_t k = 0; k < c.ramp.size(); ++k) {
        c.ramp[k] = remap[0x80 + 2 * k];
    }
    c.window = remap[c.window];
    c.damaged_dark = remap[c.damaged_dark];
    c.damaged = remap[c.damaged];
    return c;
}

}  // namespace

Expected<std::shared_ptr<const ShipWindowArt>, std::string> load_ship_window_art(
    Assets& assets, const sim::ShipWindowView& view, std::shared_ptr<const render::Sprite> battle_picture) {
    auto art = std::make_shared<ShipWindowArt>();
    std::string error;
    const auto keep = [&error](auto& to, auto&& from) {
        if (from) {
            to = std::move(*from);
        } else if (error.empty()) {
            error = std::format("ship window: {}", from.error());
        }
    };
    // Fonts, names, the window's messages, box and colours.
    keep(art->fonts, assets.fonts());
    keep(art->texts.names, assets.shown_tech_names());
    for (const int n : msg::kAll) {
        constexpr int kPerArchive = 0x50;  // the first archive holds 80 messages, the second the rest
        keep(art->texts.messages[n],
             assets.language_message(n < kPerArchive ? "KENTEXT.LBX" : "KENTEXT1.LBX",
                                     static_cast<std::size_t>(n < kPerArchive ? n : n - kPerArchive)));
    }
    keep(art->box, assets.sprite(kArchive, kEntryBox));
    std::shared_ptr<const formats::Picture> colours;
    keep(colours, assets.picture(kArchive, kEntryColours));
    if (colours) {
        art->colours = colours->palette;
    }
    // The ship's picture: the one of the battle, or the ship of this colour.
    if (view.battle) {
        art->ship = std::move(battle_picture);
        keep(art->battle, load_battle_portrait_art(assets));
    } else {
        keep(art->ship,
             assets.sprite("SHIPS.LBX", static_cast<std::size_t>(std::max(view.picture, 0)) +
                                            ship_block(static_cast<std::size_t>(view.colour)) * kShipsPerColour));
    }
    // The officer's portrait, else the fleet icon of the owning empire.
    const int owner = view.record.u8(0, sf::owner);
    if (view.officer_portrait >= 0 && (view.battle ? !view.layout.from_guardian(owner) : !view.layout.special(owner))) {
        keep(art->portrait, assets.sprite("OFFICER.LBX", (view.battle ? kOfficerInBattle : kOfficerOnMap) +
                                                             static_cast<std::size_t>(view.officer_portrait)));
    } else if (!view.layout.special(owner)) {
        keep(art->portrait, assets.sprite("FLTICONS.LBX", static_cast<std::size_t>(view.race_picture)));
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const ShipWindowArt>{std::move(art)};
}

namespace {

// The name's style in font 4, or (`centred`, the Remake) squeezed as much as the name needs to stay in its window: the
// original lets a wide one run over the edge (#1871). While it is typed, the line behind it has room, too.
render::TextStyle name_style(const render::FontSet& fonts, render::TextStyle style, std::string_view name, bool centred,
                             bool typing) {
    constexpr std::int32_t kNameRoom = kCentredRight - kCentredLeft;
    style.font = 4;
    return centred ? render::squeezed_style(fonts, style, std::string{name} + (typing ? "_" : ""), kNameRoom) : style;
}

// Where the name starts: at the original's place, or (`centred`, the Remake) in the middle of its window. While it is
// typed, the line behind it stays inside the window. `style` = its name_style().
render::Point name_at(const render::FontSet& fonts, const render::TextStyle& style, std::string_view name, bool centred,
                      bool typing) {
    if (!centred) {
        return kNameAt;
    }
    const TextWidth width = name_width(fonts, style);
    std::int32_t x = kX + centred_start(fonts, style, name);
    if (typing) {
        x = std::min(x, kX + kCentredRight - width(std::string{name} + "_"));
    }
    return {x, kNameAt.y + (fonts.faces[4].height - fonts.faces[style.font].height) / 2};
}

}  // namespace

void draw_ship_window(Surface& surface, const ShipWindowArt& art, const sim::ShipWindowView& view,
                      const std::optional<std::string>& typing, bool cursor, const TextEdit& edit, bool centred_name) {
    surface.clear_clip();
    const sim::RecordTable& r = view.record;
    const int owner = r.u8(0, sf::owner);
    PictureRemap remap;
    const Colours colours = colours_for(art, view, surface, remap);
    const Canvas c{surface, *art.fonts, colours};

    // Striped background, then the windows for the two pictures.
    for (std::int32_t y = 0; y <= 387; ++y) {  // two rows of colour, one black
        surface.pixels().fill_rect({kX, kY + y, kBoxWidth, 1},
                                   y % 3 == 2 ? std::uint8_t{0} : colours.ramp[view.battle ? 1 : 2]);
    }
    c.window(kShipLeft, kPictureTop, kShipRight, kPictureBottom);
    if (!view.layout.special(owner)) {
        if (!centred_name) {
            c.window(kSignLeft, kPictureTop, kSignRight, kPictureBottom);
        } else if (view.officer_portrait < 0) {
            c.window(kEvenSignLeft, kPictureTop, kEvenSignRight, kPictureBottom);
        } else {  // seen on both sides of the portrait, so it gets the portrait's rows
            const std::int32_t top = view.battle ? kOfficerTopInBattle : kOfficerTop;
            c.window(kEvenSignLeft, top, kEvenSignRight, top + kOfficerHeight - 1);
        }
    }
    // The ship: as drawn in battle, or with the outlines of its shield.
    constexpr render::Point kShipAt{kX + 10, kY + 24};
    if (art.ship && view.battle && art.battle) {
        draw_battle_portrait(surface, *art.battle, *art.ship, r, 0, view.planet ? &view.garrison : nullptr, kShipAt);
    } else if (art.ship) {
        surface.draw(ship_picture(*art.ship, r.u8(0, sf::shield_type), colours.ramp), kShipAt);
    }
    // Officer (grey in battle) or the empire's icon.
    if (art.portrait) {
        // The original's column, or (Remake) the one that puts the picture into the middle of its field.
        const auto column = [&](std::int32_t original) {
            return kX + (centred_name ? even_sign_start(*art.portrait) : original);
        };
        if (view.officer_portrait < 0) {
            surface.draw(remapped_sprite(*art.portrait, remap), {column(246), kY + 39});
        } else if (view.battle) {
            surface.draw(grey_picture(*art.portrait, surface.palette()), {column(235), kY + kOfficerTopInBattle});
        } else {
            surface.draw(*art.portrait, {column(236), kY + kOfficerTop});
        }
    }
    draw_bonuses(c, art, r, view.layout, centred_name);
    if (r.u8(0, sf::departed) == 1) {
        const std::string text = art.texts.message(msg::departed);
        c.print(c.red(4), 5, 3, text);
        c.right(c.red(4), 323, 3, text);
    }
    // The name window; a ship of the map is renamed by a click on it.
    c.window(centred_name ? kCentredLeft : kNameLeft, 3, centred_name ? kCentredRight : kNameRight, 19);
    if (view.battle && centred_name) {
        const render::TextStyle heading = name_style(*art.fonts, c.heading(4), name_of(r), true, false);
        const render::Point at = name_at(*art.fonts, heading, name_of(r), true, false);
        c.print(heading, at.x - kX, at.y - kY, name_of(r));
    } else if (view.battle) {
        c.centred(c.heading(4), kNameMiddle, 4, name_of(r));
    }
    if (!view.layout.from_monsters(owner)) {
        draw_systems(c, art, view, centred_name);
        draw_weapons(c, art, view, 193, centred_name);
        draw_specials(c, art, r, 304, centred_name);
    } else {
        draw_monster_systems(c, art, r);
        draw_weapons(c, art, view, 160, centred_name);
        draw_specials(c, art, r, 271, centred_name);
    }
    if (art.box) {
        surface.draw(*art.box, {kX - 9, kY - 9});
    }
    if (!view.battle) {
        const std::string name = typing ? *typing : name_of(r);
        render::TextStyle field = name_style(*art.fonts, c.heading(4), name, centred_name, typing.has_value());
        field.outline_style = 0;
        draw_edited_name(surface, *art.fonts, field, name_at(*art.fonts, field, name, centred_name, typing.has_value()),
                         name, typing ? edit : TextEdit{}, typing && cursor);
    }
}

// The window over a battle; index 0 is the planet.
Expected<std::unique_ptr<ShipWindowScreen>, std::string> battle_ship_window(Assets& assets,
                                                                            const sim::TacticalState& state,
                                                                            const sim::CombatRules& combat,
                                                                            const sim::DesignRules& design, int index,
                                                                            int fast_ships_bonus) {
    TacticalSetup setup = tactical_setup_from_state(state, tactical_human_side(state));
    std::erase_if(setup.ships, [index](const TacticalShip& s) { return s.slot != index; });
    setup.all_pictures = false;  // only as it flies now
    std::shared_ptr<const render::Sprite> picture;
    if (index == 0) {
        constexpr std::size_t kPerType = 6, kWithoutColony = 0x3D;  // each type's first picture is its smallest
        auto planet = assets.sprite("CMBTPLNT.LBX", setup.planet_type < 0 || state.combat.colony_slot < 0
                                                        ? kWithoutColony
                                                        : static_cast<std::size_t>(setup.planet_type) * kPerType);
        if (!planet) {
            return Unexpected<std::string>{planet.error()};
        }
        picture = std::move(*planet);
    } else {
        auto scene = load_tactical_art(assets, setup);
        if (!scene) {
            return Unexpected<std::string>{scene.error()};
        }
        // The only ship left: its pictures differ in the frame of the engine, the first is the resting one.
        const auto& ships = (*scene)->ships;
        picture = ships.empty() ? nullptr : ships.begin()->second;
    }
    sim::ShipWindowView view = sim::combat_ship_window(state, combat, design, index, fast_ships_bonus);
    auto art = load_ship_window_art(assets, view, std::move(picture));
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::make_unique<ShipWindowScreen>(std::move(view), std::move(*art));
}

ShipWindowScreen::ShipWindowScreen(sim::ShipWindowView view, std::shared_ptr<const ShipWindowArt> art, Rename rename)
    : view_(std::move(view)), art_(std::move(art)), rename_(std::move(rename)), name_(name_of(view_.record)) {
    OPENMOO2_LOG_DEBUG("ui", "ship window: opened, owner {}, in battle {}, picture {}",
                       static_cast<int>(view_.record.u8(0, sf::owner)), view_.battle, view_.picture);
}

render::Rect ShipWindowScreen::name_field() const noexcept {
    return centred_name_ ? kCentredNameField : kShipNameField;
}

void ShipWindowScreen::stop_typing(bool keep) {
    if (!typing_) {
        return;
    }
    const std::size_t first = typing_->find_first_not_of(' ');
    if (keep && first != std::string::npos) {
        const std::string name = typing_->substr(first, typing_->find_last_not_of(' ') - first + 1);
        for (int k = 0; k <= static_cast<int>(sim::kShipNameMax); ++k) {
            const auto at = static_cast<std::size_t>(k);
            view_.record.w8(0, k, at < name.size() ? static_cast<unsigned char>(name[at]) : 0);
        }
        OPENMOO2_LOG_DEBUG("ui", "ship window: name changed");
    }
    typing_.reset();
}

// Closes and hands a changed name on.
Transition ShipWindowScreen::close() {
    stop_typing(true);
    if (const std::string name = name_of(view_.record); rename_ && name != name_) {
        OPENMOO2_LOG_DEBUG("ui", "ship window: new name handed on");
        rename_(name);
    }
    OPENMOO2_LOG_DEBUG("ui", "ship window: closed");
    return Transition::pop();
}

// One key while the name is typed.
void ShipWindowScreen::type(const InputEvent& e) {
    char c = 0;
    switch (e.key) {
        case Key::enter:
            stop_typing(true);
            return;
        case Key::escape:
            OPENMOO2_LOG_DEBUG("ui", "ship window: typing given up");
            stop_typing(false);
            return;
        case Key::backspace:
            if (fresh_ || e.ctrl) {
                typing_->clear();
            } else if (!typing_->empty()) {
                typing_->pop_back();
            }
            fresh_ = false;
            return;
        case Key::space:
            c = ' ';
            break;
        case Key::character:
            c = e.shift && e.character >= 'a' && e.character <= 'z' ? static_cast<char>(e.character - 'a' + 'A')
                                                                    : e.character;
            break;
        default:
            return;
    }
    fresh_ = false;
    render::TextStyle field;
    field.font = 4;
    // The text so far must fit, the new character may stand out a little.
    if (c >= ' ' && c <= '~' && c != '_' && typing_->size() < kTypedMax &&
        render::text_width(*art_->fonts, field, *typing_) <= kShipNameField.w) {
        typing_->push_back(c);
    }
}

// Remake: a key or the mouse in the open name field.
bool ShipWindowScreen::edit_name(const InputEvent& e) {
    if (!typing_ || text_tools() == nullptr) {
        return false;
    }
    render::TextStyle field;
    field.font = 4;
    const TextWidth width = name_width(*art_->fonts, field);
    bool mine = false;
    if (e.type == InputEvent::Type::key_down) {
        const TextRule rule{.signs = text_tools()->names,
                            .room = [&width](const std::string& name, std::size_t, std::string_view) {
                                return name.size() < kTypedMax && width(name) <= kShipNameField.w;
                            }};
        mine = edit_.key(*typing_, e, rule, text_tools()) != TextEdit::Did::nothing;
    } else {
        // The letters under the mouse are those that are drawn, squeezed or not.
        const render::TextStyle drawn = name_style(*art_->fonts, field, *typing_, centred_name_, true);
        const std::int32_t start = name_at(*art_->fonts, drawn, *typing_, centred_name_, true).x;
        mine = edit_.mouse(e, name_field(), *typing_, [&](render::Point at) {
            return sign_at(*typing_, at.x - start, name_width(*art_->fonts, drawn));
        });
    }
    if (mine) {
        ticks_ = 0;  // the cursor is seen where it goes
    }
    return mine;
}

// Keys and clicks: typing, the name field, closing.
Transition ShipWindowScreen::handle(const InputEvent& event) {
    if (edit_name(event)) {
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down) {
        if (typing_) {
            type(event);
            return Transition::stay();
        }
        // The original's window has no keys; Escape closes every box of the remake.
        return event.key == Key::escape ? close() : Transition::stay();
    }
    if (event.type != InputEvent::Type::mouse_down || event.button != MouseButton::left) {
        return Transition::stay();
    }
    if (rename_ && name_field().contains(event.pos)) {
        if (!typing_) {
            typing_ = name_of(view_.record);
            fresh_ = true;
            edit_ = TextEdit{true};
            OPENMOO2_LOG_DEBUG("ui", "ship window: typing the name started");
            ticks_ = 0;
        }
        return Transition::stay();
    }
    if (!view_.battle && (centred_name_ ? kCentredNameWindow : kNameWindow).contains(event.pos)) {
        return Transition::stay();
    }
    return close();
}

Transition ShipWindowScreen::tick() {
    ++ticks_;
    return Transition::stay();
}

void ShipWindowScreen::draw(Surface& surface) {
    constexpr int kCursorTicks = 16;
    draw_ship_window(surface, *art_, view_, typing_, access_look().calm || (ticks_ / kCursorTicks) % 2 == 0, edit_,
                     centred_name_);
}

}  // namespace openmoo2::ui
