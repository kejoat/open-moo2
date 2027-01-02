// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tiles of a battle's bottom panel (ui/battle_tiles_view.hpp): frames, tabs, contents, help.
#include "openmoo2/ui/battle_tiles_view.hpp"

#include <algorithm>
#include <limits>
#include <span>
#include <utility>

#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_letters.hpp"
#include "openmoo2/ui/battle_windows.hpp"
#include "openmoo2/ui/wide_tactical.hpp"
#include "tactical_text.hpp"

namespace openmoo2::ui {
namespace {

using Look = TacticalPanelLine::Look;
using Place = BattleTilePlace;

// Rows of a tile, as the windows of the original's panel have them.
constexpr std::int32_t kTop = 360, kBottom = 469, kInsideTop = 379, kInsideBottom = 467;
constexpr std::int32_t kStripTop = 361, kStripBottom = 374, kTabTop = 362, kTabRows = 12, kLetterY = 364;
constexpr std::int32_t kTitleY = 0x16A, kHeadingY = 0x16D, kLineY = 0x17C, kEmptyY = 0x1A2, kSpeedY = 446;
constexpr std::int32_t kWindowFrom = 398, kWindowTo = 493;  // the original's window whose frame the tiles have
constexpr std::int32_t kStripSide = kTileTabsBeside / 2;
constexpr std::int32_t kTextEdge = 7;                     // of the texts from the frame's edge
constexpr std::int32_t kCountRight = 16, kNameLeft = 20;  // of a weapon's line
constexpr std::int32_t kSpecialLeft = 10, kMarkLeft = 4, kWaitingLeft = 8;
constexpr std::int32_t kHitsRight = 9, kVolleyStep = 40, kEachStep = 58;  // the columns of the numbers, from the right
constexpr std::int32_t kEachRoom = 33, kVolleyRoom = 54;

constexpr Bilingual kEach{"Each", "Schuss"}, kVolley{"Volley", "Salve"}, kHits{"Hits", "Treffer"};
constexpr Bilingual kShut{"off", "aus"};  // a weapon switched off in every way
constexpr Bilingual kNoTarget{"No target", "Kein Ziel"}, kNobody{"None", "Keine"}, kNothing{"None", "Nichts"};
constexpr Bilingual kCloaked{"Cloaked", "Getarnt"};
constexpr Bilingual kMore{"+{} more", "+{} weitere"}, kAbove{"+{} above", "+{} darüber"};
constexpr Bilingual kSpeed{"Speed", "Tempo"};

std::string font_text(std::string_view utf8) {
    return render::utf8_to_font_text(utf8);
}
// One of the texts above with a number in it.
std::string with_number(std::string_view text, std::size_t number) {
    std::string out{text};
    if (const auto at = out.find("{}"); at != std::string::npos) {
        out.replace(at, 2, std::to_string(number));
    }
    return font_text(out);
}
bool known(const sim::TacticalState& state, int ship) {
    return ship >= 0 && ship < state.combat.count && ship < state.combat.ships.count();
}

// The colours of the tabs: the nearest ones of the original's two painted tabs and of its blue letters, which never
// move in the palette.
struct Colours {
    std::uint8_t strip = 0, strip_edge = 0, open = 0, closed = 0;
    std::array<std::uint8_t, 7> bars{};  // the lit edge of the open tab, from outside
    TabLetterColours lit{}, dim{};
    render::TextStyle head{};  // over the numbers
    render::TextStyle name{};  // of a ship

    Colours(Surface bare, const TacticalPanelArt& art) {
        std::vector<std::uint8_t> known_ones{0};
        for (std::uint8_t c = 0x80; c < 0x90; ++c) {
            known_ones.push_back(c);
        }
        constexpr render::ClipRect kTabs = {kTacticalTabFields[0].x1, kTacticalTabFields[0].y1,
                                            kTacticalTabFields[1].x2, kTacticalTabFields[1].y2};
        for (const std::size_t lit_one : {std::size_t{0}, std::size_t{1}}) {
            for (std::size_t k = 0; k < art.tabs.size(); ++k) {
                if (const auto& picture = art.tabs[k][k == lit_one ? 1 : 0]; picture) {
                    bare.draw(*picture, kTacticalTabs[k]);
                }
            }
            for (std::int32_t y = kTabs.y1; y <= kTabs.y2; ++y) {
                const auto row = std::as_const(bare).pixels().row(y);
                known_ones.insert(known_ones.end(), row.begin() + kTabs.x1, row.begin() + kTabs.x2);
            }
            std::ranges::sort(known_ones);
            known_ones.erase(std::ranges::unique(known_ones).begin(), known_ones.end());
        }
        const auto near = [&](int r, int g, int b) {
            std::uint8_t best = 0;
            int least = std::numeric_limits<int>::max();
            for (const std::uint8_t c : known_ones) {
                const formats::Vga6& p = bare.palette()[c];
                const int dr = p.r * 255 / 63 - r, dg = p.g * 255 / 63 - g, db = p.b * 255 / 63 - b;
                if (const int far = dr * dr + dg * dg + db * db; far < least) {
                    least = far;
                    best = c;
                }
            }
            return best;
        };
        strip = near(8, 8, 81);
        strip_edge = near(12, 20, 40);
        open = strip;
        closed = near(16, 28, 53);
        bars = {near(0, 0, 109),   near(12, 8, 138), near(0, 0, 223), near(24, 12, 255),
                near(24, 12, 255), near(0, 0, 182),  near(12, 8, 138)};
        lit = {near(206, 206, 215), near(182, 182, 190), 0};
        dim = {near(117, 117, 125), near(97, 97, 105), 0};
        head = style_of(kListFont, near(36, 44, 92), near(150, 168, 206));
        head.hspace = 1;
        name = style_of(kTitleFont, near(36, 44, 92), near(206, 206, 215));
        name.hspace = 1;
    }
};

// The pieces of the original's panel the tiles are made of, and the picture they are drawn on.
class Painter {
public:
    Painter(Surface& surface, const BattleTilesScene& scene)
        : surface_(surface), scene_(scene), fonts_(*scene.art.fonts), bare_(bare_panel()), colours_(bare_, scene.art) {}

    void draw(const TacticalPortrait& portrait) {
        const bool own =
            known(scene_.state, scene_.shown) && !battle_ship_cloaked(scene_.state, scene_.shown, scene_.viewer);
        // A cloaked ship is only a target while the player lets the pointer find it: then its picture and name are
        // told, as in the original, and nothing more.
        const int target =
            known(scene_.state, scene_.target.ship) && scene_.target.ship != scene_.shown ? scene_.target.ship : -1;
        for (const Place& p : scene_.plan.tiles) {
            surface_.clear_clip();
            if (p.has(BattleContent::ship)) {
                p.own ? own_ship(p, portrait) : target_ship(p, target, portrait);
                continue;
            }
            plain(p);
            const BattleContent open = scene_.tabs.open(p);
            heading(p, open);
            if (p.own) {
                own_tile(p, open, own);
            } else {
                target_tile(p, open, target);
            }
        }
        surface_.clear_clip();
    }

private:
    [[nodiscard]] Surface bare_panel() const {
        Surface out;
        out.take_frame(surface_, 0);  // its colours only
        draw_tactical_panel_frame(out, scene_.map);
        return out;
    }
    [[nodiscard]] std::string text(const Bilingual& words) const { return font_text(words.in(scene_.language)); }
    [[nodiscard]] static render::TextStyle blue(std::size_t font) {
        render::TextStyle s = title_style(font);
        s.hspace = 1;
        return s;
    }
    [[nodiscard]] std::int32_t columns(const render::TextStyle& s, std::string_view t) const {
        return render::text_width(fonts_, s, t);
    }
    void clip(const Place& p, std::int32_t top = kInsideTop) {
        surface_.set_clip({p.from + kStripSide, top, p.to - kStripSide - 1, kInsideBottom});
    }

    // The original's window with one of its columns repeated.
    void plain(const Place& p) {
        constexpr std::int32_t kEdge = 6;
        for (std::int32_t y = kTop; y <= kBottom; ++y) {
            const auto from = std::as_const(bare_).pixels().row(y);
            const auto to = surface_.pixels().row(y);
            for (std::int32_t x = p.from; x < p.to; ++x) {
                const std::int32_t at = x - p.from < kEdge  ? kWindowFrom + x - p.from
                                        : x >= p.to - kEdge ? kWindowTo - (p.to - x)
                                                            : kWindowFrom + kEdge;
                to[static_cast<std::size_t>(x)] = from[static_cast<std::size_t>(at)];
            }
        }
    }
    void box(std::int32_t from, std::int32_t to, std::int32_t y1, std::int32_t y2, std::uint8_t colour) {
        for (std::int32_t y = y1; y <= y2; ++y) {
            const auto row = surface_.pixels().row(y);
            std::fill(row.begin() + from, row.begin() + to, colour);
        }
    }

    // ---- headings --------------------------------------------------------------------------------------------------

    void strip(const Place& p) {
        const std::int32_t from = p.from + kStripSide, to = p.to - kStripSide;
        box(from, to, kStripTop, kStripBottom, colours_.strip);
        box(from, to, kStripTop, kStripTop, colours_.strip_edge);
        box(from, to, kStripBottom, kStripBottom, colours_.strip_edge);
    }
    // The strip with its tabs: the open one between two bright bars, the others dim.
    void heading(const Place& p, BattleContent open) {
        strip(p);
        for (const BattleTab& t : battle_tabs(p, open, scene_.language)) {
            const std::int32_t bottom = kTabTop + kTabRows - 1;
            box(t.from, t.to, kTabTop, bottom, t.open ? colours_.open : colours_.closed);
            for (std::size_t k = 0; t.open && k < colours_.bars.size(); ++k) {
                const auto x = static_cast<std::int32_t>(k);
                box(t.from + x, t.from + x + 1, kTabTop, bottom, colours_.bars[k]);
                box(t.to - 1 - x, t.to - x, kTabTop, bottom, colours_.bars[k]);
            }
            draw_tab_word(surface_, {t.from + (t.open ? kTabOpenPad : kTabClosedPad), kLetterY},
                          tab_word(t.what, t.brief, scene_.language), t.open ? colours_.lit : colours_.dim);
        }
    }
    // The name of a ship: squeezed, then in the small letters, then shortened (#1020).
    void ship_heading(const Place& p, std::string_view name) {
        strip(p);
        const std::int32_t room = p.width() - 2 * kStripSide - 2;
        render::TextStyle s = colours_.name;
        for (int space = 1; columns(s, name) > room && space >= 0; --space) {
            s.hspace = space;
        }
        std::int32_t y = kTitleY;
        std::string shown{name};
        if (columns(s, name) > room) {
            s = colours_.name;
            s.font = kListFont;
            y = kHeadingY;
            shown = shortened_line(fonts_, s, name, room);
        }
        clip(p, kTop);
        print_centred(surface_, fonts_, s, (p.from + p.to) / 2, y, shown);
        surface_.clear_clip();
    }

    // ---- the pictures of the ships
    // -----------------------------------------------------------------------------------

    // The original's window of the ship under the pointer, drawn in its place and copied without its heading, whose
    // letters may reach over the frame.
    template <class Draw>
    void window(const Place& p, const Draw& draw) {
        plain(p);
        Surface panel = bare_;
        draw(panel);
        for (std::int32_t y = kStripBottom + 1; y <= kBottom; ++y) {
            const auto from = std::as_const(panel).pixels().row(y);
            std::copy(from.begin() + kWindowFrom, from.begin() + kWindowFrom + p.width(),
                      surface_.pixels().row(y).begin() + p.from);
        }
    }

    void own_ship(const Place& p, const TacticalPortrait& portrait) {
        if (scene_.panel.left.ship < 0) {  // none, or a hidden one: then a word says so
            plain(p);
            scene_.panel.instead.empty() ? strip(p) : ship_heading(p, scene_.panel.instead);
            return;
        }
        window(p, [&](Surface& on) {
            draw_tactical_target(on, scene_.art, scene_.panel.left, scene_.in_portrait, scene_.rules, portrait);
        });
        ship_heading(p, scene_.panel.left.name);
        speed(p);
    }
    // The speed left in the lower corners of the picture, seen whatever tab is open (battle_speed_text). The word
    // stands only where it covers nothing of the ship and its shields. With `signs` the right corner has the sign of
    // the empire, so the speed stands in the left one.
    void speed(const Place& p) {
        const std::string numbers = battle_speed_text(scene_.panel, scene_.art.texts);
        if (numbers.empty()) {
            return;
        }
        constexpr std::int32_t kCorner = 5, kRows = 8;
        const render::TextStyle s = colours_.head;
        if (access_look().signs) {
            clip(p);
            print(surface_, fonts_, s, p.from + kCorner, kSpeedY, numbers);
            surface_.clear_clip();
            return;
        }
        const std::string word = text(kSpeed);
        Surface empty = bare_;
        draw_tactical_target(empty, scene_.art, scene_.panel.left, scene_.in_portrait, scene_.rules, nullptr);
        const std::int32_t from = p.from + kCorner, to = from + columns(s, word);
        bool free = true;
        for (std::int32_t y = kSpeedY; y < kSpeedY + kRows; ++y) {
            const auto now = std::as_const(surface_).pixels().row(y);
            const auto sky = std::as_const(empty).pixels().row(y);
            free =
                free && std::equal(now.begin() + from, now.begin() + to, sky.begin() + (from - p.from + kWindowFrom));
        }
        clip(p);
        if (free) {
            print(surface_, fonts_, s, from, kSpeedY, word);
        }
        print_right(surface_, fonts_, s, p.to - 1 - kCorner, kSpeedY, numbers);
        surface_.clear_clip();
    }

    void target_ship(const Place& p, int target, const TacticalPortrait& portrait) {
        if (target >= 0) {
            const TacticalPanelShip ship = tactical_panel_ship(scene_.state, target, scene_.design, &scene_.rules);
            window(p, [&](Surface& on) {
                draw_tactical_target(on, scene_.art, ship, scene_.state, scene_.rules, portrait);
            });
            ship_heading(p, ship.name);
            return;
        }
        if (scene_.panel.stack.stack >= 0) {  // missiles, torpedoes, fighters
            window(p, [&](Surface& on) {
                draw_tactical_stack(on, scene_.art, scene_.panel.stack, scene_.state, scene_.rules, scene_.tick);
            });
            strip(p);
            return;
        }
        plain(p);
        strip(p);
    }

    // ---- what stands in the tiles
    // ------------------------------------------------------------------------------------

    void own_tile(const Place& p, BattleContent open, bool filled) {
        // The turn of a hidden enemy ship: nothing of it is told, the list of its weapons neither (#470).
        if (!filled && known(scene_.state, scene_.shown) && open != BattleContent::initiative) {
            message(p, text(kCloaked));
            return;
        }
        if (open == BattleContent::weapons) {
            weapons(p, filled);
        } else if (open == BattleContent::initiative) {
            ships_to_move(p);
        } else if (filled && open == BattleContent::crew) {
            rows(p, battle_crew_rows(scene_.state, scene_.shown, scene_.language));
        } else if (filled && open == BattleContent::systems) {
            own_systems(p);
        } else if (filled && open == BattleContent::specials) {
            specials(p);
        }
    }

    void target_tile(const Place& p, BattleContent open, int target) {
        if (target < 0) {
            const bool stack = scene_.panel.stack.stack >= 0;
            if (stack && open == BattleContent::systems) {
                clip(p);
                print(surface_, fonts_, blue(kListFont), p.from + kTextEdge, kLineY, scene_.panel.stack.title);
                print(surface_, fonts_, blue(kListFont), p.from + kTextEdge, kLineY + kTacticalRowH,
                      scene_.panel.stack.count);
                return;
            }
            message(p, text(stack ? kNothing : kNoTarget));
            return;
        }
        if (battle_ship_cloaked(scene_.state, target, scene_.viewer)) {
            message(p, text(kCloaked));
            return;
        }
        if (open == BattleContent::systems) {
            rows(p,
                 battle_system_rows(scene_.state, scene_.battle, scene_.rules, scene_.design, target, scene_.language));
        } else if (open == BattleContent::crew) {
            rows(p, battle_crew_rows(scene_.state, target, scene_.language));
        } else if (open == BattleContent::weapons) {
            target_weapons(p, target);
        }
    }

    // One line in the middle of a tile that has nothing to show.
    void message(const Place& p, std::string_view t) {
        clip(p);
        render::TextStyle s = blue(kTitleFont);
        if (columns(s, t) > p.width() - 10) {
            s = blue(kListFont);
        }
        print_centred(surface_, fonts_, s, (p.from + p.to) / 2, kEmptyY, t);
    }

    // Labels at the left, values at the right; short forms where the long ones do not fit.
    void rows(const Place& p, const std::vector<BattleRow>& list) {
        constexpr std::int32_t kApart = 4;
        clip(p);
        const render::TextStyle s = blue(kListFont);
        const std::int32_t room = p.width() - 2 * kTextEdge - kApart;
        std::int32_t y = kLineY;
        for (const BattleRow& r : list) {
            std::string label = font_text(r.label), value = font_text(r.value);
            const auto fits = [&] { return columns(s, label) + columns(s, value) <= room; };
            if (!fits()) {
                label = font_text(r.brief_label);
            }
            if (!fits()) {
                value = font_text(r.brief_value);
            }
            print(surface_, fonts_, s, p.from + kTextEdge, y, label);
            print_right(surface_, fonts_, s, p.to - 1 - kTextEdge, y, value);
            y += kTacticalRowH;
        }
    }

    // The list of the original's panel, one line below the other.
    void own_systems(const Place& p) {
        clip(p);
        const render::TextStyle s = blue(kListFont);
        std::int32_t y = kLineY;
        for (const TacticalPanel::System& system : scene_.panel.systems) {
            const std::int32_t room = p.width() - 2 * kTextEdge - 4 - columns(s, system.value);
            print(surface_, fonts_, s, p.from + kTextEdge, y, shortened_line(fonts_, s, system.label, room));
            print_right(surface_, fonts_, s, p.to - 1 - kTextEdge, y, system.value);
            y += kTacticalRowH;
        }
    }

    // A range of damage as it fits: exact, else in thousands.
    [[nodiscard]] std::string fitted(const render::TextStyle& s, const std::string& t, std::int32_t room) const {
        if (columns(s, t) <= room) {
            return t;
        }
        const auto dash = t.find('-');
        const auto low = std::stoll(t.substr(0, dash));
        const auto high = dash == std::string::npos ? low : std::stoll(t.substr(dash + 1));
        return battle_range_text(low, high, true);
    }

    // The weapon list, and with room the damage of a shot, of all shots and the chance to hit beside it.
    void weapons(const Place& p, bool filled) {
        const std::int32_t chance = p.to - kHitsRight, volley = chance - kVolleyStep, each = volley - kEachStep;
        if (p.numbers) {
            clip(p, kTop);
            for (const auto& [x, words] :
                 {std::pair{chance, kHits}, std::pair{volley, kVolley}, std::pair{each, kEach}}) {
                print_right(surface_, fonts_, colours_.head, x, kHeadingY, text(words));
            }
        }
        clip(p);
        const std::int32_t end = p.numbers ? each - kEachRoom : p.to - kStripSide - 2;
        for (const TacticalPanelLine& l : scene_.panel.lines) {
            const std::int32_t y = kLineY + l.row * kTacticalRowH;
            const render::TextStyle s = shown_style(surface_, l.look);
            if (!l.count.empty()) {
                print_right(surface_, fonts_, shown_style(surface_, l.count_look), p.from + kCountRight, y, l.count);
            }
            const std::string name = shortened_line(fonts_, s, l.text, end - (p.from + kNameLeft));
            print(surface_, fonts_, s, p.from + kNameLeft, y, name);
            if (l.shut) {
                strike(surface_, s, p.from + kCountRight + 1 - columns(s, l.count),
                       p.from + kNameLeft + columns(s, name), y);
            }
            const Look told = l.count_look == Look::off ? Look::off : l.look;
            draw_battle_mark(surface_, {p.from + kMarkLeft, y + 1}, tactical_line_mark(l),
                             shown_style(surface_, told).colours[1]);
        }
        if (!p.numbers || !filled || scene_.battle == nullptr) {
            return;
        }
        const TacticalTarget at =
            battle_ship_cloaked(scene_.state, scene_.target.ship, scene_.viewer) ? TacticalTarget{} : scene_.target;
        for (const BattleNumbers& n : battle_numbers(scene_.state, *scene_.battle, scene_.rules, scene_.shown, at)) {
            const auto line = std::ranges::find(scene_.panel.lines, n.row, &TacticalPanelLine::row);
            const render::TextStyle s =
                shown_style(surface_, line == scene_.panel.lines.end() ? Look::normal : line->look);
            const std::int32_t y = kLineY + kTacticalRowH * n.row;
            if (line != scene_.panel.lines.end() && line->shut) {  // no numbers for what fires at nothing
                print_right(surface_, fonts_, s, volley, y, text(kShut));
                continue;
            }
            print_right(surface_, fonts_, s, chance, y, n.chance);
            print_right(surface_, fonts_, s, volley, y, fitted(s, n.volley, kVolleyRoom));
            print_right(surface_, fonts_, s, each, y, fitted(s, n.each, kEachRoom));
        }
    }

    void specials(const Place& p) {
        const auto lines = tactical_special_lines(scene_.state, scene_.art.texts, scene_.shown);
        if (lines.empty()) {
            message(p, scene_.art.texts.message(tm::no_specials));
            return;
        }
        clip(p);
        long_list(p, kSpecialLeft, lines.size(), scene_.first_special, [&](std::size_t k, std::int32_t y) {
            const TacticalPanelLine& l = lines[k];
            const render::TextStyle s = shown_style(surface_, l.look);
            print(surface_, fonts_, s, p.from + kSpecialLeft, y,
                  shortened_line(fonts_, s, l.text, p.width() - kSpecialLeft - kStripSide - 2));
            const BattleMark mark = l.look == Look::off    ? BattleMark::out
                                    : l.look == Look::used ? BattleMark::used
                                                           : BattleMark::none;
            draw_battle_mark(surface_, {p.from + kMarkLeft, y + 1}, mark, s.colours[1]);
        });
    }

    void ships_to_move(const Place& p) {
        const auto ships = battle_ships_to_move(scene_.state, scene_.viewer);
        if (ships.empty()) {
            message(p, text(kNobody));
            return;
        }
        clip(p);
        const render::TextStyle s = shown_style(surface_, Look::normal);
        long_list(p, kWaitingLeft, ships.size(), scene_.first_waiting, [&](std::size_t k, std::int32_t y) {
            const std::string name = tactical_panel_ship(scene_.state, ships[k], scene_.design, &scene_.rules).name;
            print(surface_, fonts_, s, p.from + kWaitingLeft, y,
                  shortened_line(fonts_, s, name, p.width() - kWaitingLeft - kStripSide - 2));
        });
    }
    // The entries of a list that are seen, each drawn by `draw(entry, y)`, and how many stand above and below them.
    template <class Draw>
    void long_list(const Place& p, std::int32_t left, std::size_t entries, std::size_t from, const Draw& draw) {
        const std::size_t first = battle_list_scrolled(entries, from, 0);
        for (std::size_t row = 0; row < kBattleWindowRows && first + row < entries; ++row) {
            const std::int32_t y = kLineY + kTacticalRowH * static_cast<std::int32_t>(row);
            if (const auto entry = battle_list_entry(entries, first, row)) {
                draw(*entry, y);
                continue;
            }
            print(surface_, fonts_, blue(kListFont), p.from + left, y,
                  row == 0 ? with_number(kAbove.in(scene_.language), first + 1)
                           : with_number(kMore.in(scene_.language), entries - first - row));
        }
    }

    void target_weapons(const Place& p, int target) {
        clip(p);
        const render::TextStyle s = blue(kListFont);
        for (const TacticalPanelLine& l :
             tactical_weapon_lines(scene_.state, nullptr, scene_.rules, scene_.art.texts, target, {}, true)) {
            const std::int32_t y = kLineY + kTacticalRowH * l.row;
            print_right(surface_, fonts_, s, p.from + kCountRight, y, l.count);
            print(surface_, fonts_, s, p.from + kNameLeft, y,
                  shortened_line(fonts_, s, l.text, p.width() - kNameLeft - kStripSide - 2));
        }
    }

    Surface& surface_;
    const BattleTilesScene& scene_;
    const render::FontSet& fonts_;
    Surface bare_;
    Colours colours_;
};

// Where the part of a line begins that must not be cut: "x10", "5/12", "(360)", or two of them, behind the name.
std::size_t kept_part(std::string_view text) {
    std::size_t from = text.size();
    while (from > 0) {
        const std::size_t blank = text.rfind(' ', from - 1);
        if (blank == std::string_view::npos || blank + 1 >= from) {
            break;
        }
        const std::string_view word = text.substr(blank + 1, from - blank - 1);
        const auto digit = [&](std::size_t at) { return word.size() > at && word[at] >= '0' && word[at] <= '9'; };
        const bool number =
            (word[0] == 'x' && digit(1)) || (digit(0) && word.find('/') != std::string_view::npos);  // of fighters
        if (!number && word[0] != '(') {
            break;
        }
        from = blank;
    }
    return from;
}

}  // namespace

BattleTilePlan battle_tiles_for(std::int32_t width, const ComfortFeatures& on) {
    return on.battle_tiles && width > kScreenSize.w ? plan_battle_tiles(width, on.battle_panel, on.battle_numbers)
                                                    : BattleTilePlan{};
}

// ---- tabs ----------------------------------------------------------------------------------------------------------

std::vector<BattleTab> battle_tabs(const BattleTilePlace& tile, BattleContent open, Language language) {
    std::vector<BattleTab> out;
    if (tile.has(BattleContent::ship)) {
        return out;
    }
    const auto lay = [&](bool brief) {
        out.clear();
        std::int32_t x = tile.from + kStripSide;
        for (const BattleContent c : tile.tabs) {
            const bool lit = c == open;
            const std::int32_t wide =
                tab_word_columns(tab_word(c, brief && !lit, language)) + 2 * (lit ? kTabOpenPad : kTabClosedPad);
            out.push_back({c, lit, brief && !lit, x, x + wide});
            x += wide + kTabBetween;
        }
        return x - kTabBetween;
    };
    const std::int32_t end =
        tile.to - kStripSide - (tile.numbers && open == BattleContent::weapons ? kTileHeadsWide : 0);
    if (lay(false) > end) {
        lay(true);
    }
    return out;
}

BattleTileHit battle_tile_at(const BattleTilePlan& plan, const BattleOpenTabs& tabs, Language language,
                             render::Point point) {
    const auto tile = std::ranges::find_if(plan.tiles, [&](const BattleTilePlace& p) {
        return point.x >= p.from && point.x < p.to && point.y >= kTop && point.y <= kBottom;
    });
    if (tile == plan.tiles.end()) {
        return {};
    }
    BattleTileHit out{&*tile, std::nullopt};
    if (point.y <= kStripBottom) {
        for (const BattleTab& t : battle_tabs(*tile, tabs.open(*tile), language)) {
            if (point.x >= t.from && point.x < t.to) {
                out.tab = t.what;
            }
        }
    }
    return out;
}

std::string battle_speed_text(const TacticalPanel& panel, const TacticalTexts& texts) {
    const auto value = [&](int message) -> std::string {
        const auto at = std::ranges::find(panel.systems, texts.message(message), &TacticalPanel::System::label);
        return at == panel.systems.end() ? std::string{} : at->value;
    };
    const std::string left = value(tm::remaining_speed), most = value(tm::max_speed);
    const bool moves = !most.empty() && most != "0" && !most.starts_with('-');
    return moves && !left.empty() ? left + "/" + most : std::string{};
}

std::string shortened_line(const render::FontSet& fonts, const render::TextStyle& style, std::string_view text,
                           std::int32_t room) {
    if (render::text_width(fonts, style, text) <= room) {
        return std::string{text};
    }
    const std::size_t kept = kept_part(text);
    const std::string tail = "..." + std::string{text.substr(kept)};
    std::string_view name = text.substr(0, kept);
    std::string out = tail;
    while (!name.empty()) {
        name.remove_suffix(1);
        while (name.ends_with(' ')) {
            name.remove_suffix(1);
        }
        out = std::string{name} + tail;
        if (render::text_width(fonts, style, out) <= room) {
            break;
        }
    }
    return out;
}

// ---- drawing and help
// ------------------------------------------------------------------------------------------------

void draw_battle_tiles(Surface& surface, const BattleTilesScene& scene, const TacticalPortrait& portrait) {
    if (scene.plan.tiles.empty() || !scene.art.fonts) {
        return;
    }
    draw_in_panel_rows(surface, [&](Surface& rows) { Painter(rows, scene).draw(portrait); });
}

void clear_battle_weapons(Surface& surface, const BattleTilePlan& plan, const BattleOpenTabs& tabs) {
    const BattleTilePlace* p = plan.find(true, BattleContent::weapons);
    if (p == nullptr || tabs.open(*p) != BattleContent::weapons) {
        return;
    }
    draw_in_panel_rows(surface, [p](Surface& rows) {
        for (std::int32_t y = kInsideTop; y <= kInsideBottom; ++y) {
            const auto row = rows.pixels().row(y);
            // The empty column inside the frame, in the colours of its row.
            const std::uint8_t colour = row[static_cast<std::size_t>(p->from + kStripSide - 1)];
            std::fill(row.begin() + p->from + kStripSide, row.begin() + p->to - kStripSide, colour);
        }
    });
}

void add_battle_tiles_help(ScreenHelp& help, const BattleTilePlan& plan, const BattleOpenTabs& tabs,
                           const std::vector<std::int16_t>& weapon_technologies,
                           const std::vector<std::int16_t>& special_technologies, std::int32_t down,
                           std::size_t first_special) {
    // Records of the player's help archive: the own ship, the ship under the pointer, the two lists.
    constexpr std::int16_t kOwnShip = 618, kTargetShip = 622, kLists = 629;
    const auto s = [](std::int32_t v) { return static_cast<std::int16_t>(v); };
    for (const BattleTilePlace& p : plan.tiles) {
        const BattleContent open = tabs.open(p);
        const bool listed = p.own && (open == BattleContent::weapons || open == BattleContent::specials);
        if (listed) {
            const auto& technologies = open == BattleContent::weapons ? weapon_technologies : special_technologies;
            const std::size_t first =
                open == BattleContent::specials ? battle_list_scrolled(technologies.size(), first_special, 0) : 0;
            for (std::size_t row = 0; row < kBattleWindowRows; ++row) {
                if (const auto k = battle_list_entry(technologies.size(), first, row)) {
                    const std::int32_t y = kTacticalRowY + kTacticalRowH * static_cast<std::int32_t>(row) + down;
                    help.areas.push_back({technologies[*k], s(p.from), s(y), s(p.to - 1), s(y + kTacticalRowH - 1)});
                }
            }
        }
        const std::int16_t record = listed ? kLists : p.own && open == BattleContent::ship ? kOwnShip : kTargetShip;
        help.areas.push_back({record, s(p.from), s(kTop + down), s(p.to - 1), s(kBottom + down)});
    }
}

std::optional<Bilingual> battle_tiles_note(std::string_view key, std::int32_t width, const ComfortFeatures& on) {
    const bool numbers = key == "battle_numbers";
    if (!numbers && key != "battle_tiles" && key != "open:battle_panel") {
        return std::nullopt;
    }
    ComfortFeatures wanted = on;
    wanted.battle_tiles = true;
    wanted.battle_numbers = wanted.battle_numbers || numbers;
    const BattleTilePlan plan = battle_tiles_for(width, wanted);
    const BattleTilePlace* weapons = plan.find(true, BattleContent::weapons);
    if (plan.tiles.empty() || (numbers && weapons != nullptr && !weapons->numbers)) {
        return Bilingual{"The game's window is too narrow for it now.",
                         "Dafür ist das Fenster des Spiels jetzt zu schmal."};
    }
    return std::nullopt;
}

}  // namespace openmoo2::ui
