// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Remake: the windows between the parts of the battle's bottom panel on a wide canvas (#468).
#include "openmoo2/ui/battle_windows.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <span>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ship_window.hpp"
#include "openmoo2/ui/wide_tactical.hpp"
#include "tactical_text.hpp"

namespace openmoo2::ui {
namespace {

namespace sf = sim::sf;
using Look = TacticalPanelLine::Look;
using Place = BattleWindowPlaces::Place;

// The two gaps of the panel (wide_tactical.cpp cuts it at these columns), and the rows of a window.
constexpr std::int32_t kLeftGap = 268, kRightGap = 397;
constexpr std::int32_t kTop = 360, kBottom = 469, kInsideTop = 379, kInsideBottom = 467;
constexpr std::int32_t kBetween = 6;     // metal between two windows
constexpr std::int32_t kListEdge = 263;  // where the weapon list's frame begins: the numbers go on from there
constexpr std::int32_t kNumbersWide = 153, kNumbersNarrow = 100;  // columns of the gap for three or two numbers
constexpr std::int32_t kTargetFrom = 398, kTargetTo = 493;        // the target's window in the panel
constexpr std::int32_t kTitleY = 0x16A, kHeadingY = 0x16D, kLineY = 0x17C, kEmptyY = 0x1A2;

// A window that can stand in a gap: its smallest and its best width. `steps`: only these two, best first.
struct Kind {
    BattleWindow what;
    std::int32_t least;
    std::int32_t best;
    bool steps = false;
};
// In the order in which they stand, from the panel's edge to the buttons.
constexpr std::array<Kind, 4> kOwn{{
    {BattleWindow::numbers, kNumbersNarrow, kNumbersWide, true},
    {BattleWindow::specials, 150, 150},
    {BattleWindow::crew, 101, 122},
    {BattleWindow::ships_to_move, 101, 122},
}};
constexpr std::array<Kind, 3> kTarget{{
    {BattleWindow::target_systems, 101, 146},
    {BattleWindow::target_weapons, 150, 150},
    {BattleWindow::target_crew, 101, 122},
}};
constexpr std::int32_t kBesideList = 3;  // metal beside the weapon list when the numbers do not go on from it

// Takes the windows that fit into `room`, those first that the player's order names first, then makes them wider while
// there is some left. `room` keeps the rest.
std::vector<std::pair<BattleWindow, std::int32_t>> choose(std::span<const Kind> kinds, const ComfortFeatures& on,
                                                          std::int32_t& room) {
    std::vector<std::int32_t> width(kinds.size(), 0);
    const auto left = [&] {
        std::int32_t used = kinds.front().what == BattleWindow::numbers && width.front() == 0 ? kBesideList : 0;
        for (const std::int32_t w : width) {
            used += w > 0 ? w + kBetween : 0;
        }
        return room - used;  // the metal behind the last window is taken off as well
    };
    for (const std::uint8_t window : on.battle_window_order) {
        const auto at = std::ranges::find(kinds, static_cast<BattleWindow>(window), &Kind::what);
        if (at == kinds.end() || !(on.*kBattleWindows[window].on)) {
            continue;
        }
        const auto k = static_cast<std::size_t>(at - kinds.begin());
        width[k] = at->steps ? at->best : at->least;
        if (left() + kBetween < 0) {
            width[k] = at->least;
        }
        if (left() + kBetween < 0) {
            width[k] = 0;
        }
    }
    std::vector<std::pair<BattleWindow, std::int32_t>> out;
    for (std::size_t k = 0; k < kinds.size(); ++k) {
        if (width[k] == 0) {
            continue;
        }
        // The metal behind the last window is not needed.
        const std::int32_t more = std::clamp(left() + kBetween, 0, kinds[k].best - width[k]);
        width[k] += !kinds[k].steps || width[k] + more == kinds[k].best ? more : 0;
        out.emplace_back(kinds[k].what, width[k]);
    }
    room = left();
    return out;
}

// The key of a window's switch in the settings: "battle_crew".
std::string window_key(const BattleWindowSwitch& window) {
    return "battle_" + std::string{window.word};
}

// ---- texts ---------------------------------------------------------------------------------------------------------

struct Words {
    Bilingual text{};
    Bilingual brief{};
};
constexpr Bilingual kEach{"Each", "Schuß"}, kVolley{"Volley", "Salve"}, kHits{"Hits", "Treffer"};
constexpr Bilingual kNoTarget{"No target", "Kein Ziel"}, kNobody{"None", "Keine"};
constexpr Bilingual kTargetTitle{"Target", "Ziel"}, kCrewTitle{"Crew", "Besatzung"}, kWeaponsTitle{"Weapons", "Waffen"};
constexpr Words kToMove{{"Still to move: {}", "Noch am Zug: {}"}, {"To move: {}", "Am Zug: {}"}};
constexpr Bilingual kMore{"+{} more", "+{} weitere"};
constexpr Words kShields{{"Shields", "Schilde"}, {"Shields", "Schilde"}};
constexpr Words kArmour{{"Armor", "Panzerung"}, {"Armor", "Panzerung"}};
constexpr Words kStructure{{"Structure", "Struktur"}, {"Struct.", "Struktur"}};
constexpr Words kAttack{{"Beam Attack", "Strahlenangriff"}, {"Attack", "Angriff"}};
constexpr Words kDefence{{"Beam Defense", "Strahlenabwehr"}, {"Defense", "Abwehr"}};
constexpr Words kEvasion{{"Missile Evasion", "Raketenabwehr"}, {"Evasion", "Ausweichen"}};
constexpr Words kDistance{{"Distance", "Entfernung"}, {"Distance", "Entf."}};
constexpr Words kMarines{{"Marines", "Marinesoldaten"}, {"Marines", "Soldaten"}};
constexpr Words kTanks{{"Tanks", "Tanks"}, {"Tanks", "Tanks"}};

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
BattleRow row_of(const Words& words, Language language, std::string value, std::string brief = {}) {
    if (brief.empty()) {
        brief = value;
    }
    return {std::string{words.text.in(language)}, std::string{words.brief.in(language)}, std::move(value),
            std::move(brief)};
}
std::string with_sign(int value) {
    return std::format("{}{}", value > 0 ? "+" : "", value);
}
// Points left of the full number.
BattleRow points(const Words& words, Language language, int now, int full) {
    return row_of(words, language, std::format("{} / {}", now, full), std::to_string(now));
}

std::string ship_name(const sim::TacticalState& state, int ship) {
    std::string out;
    for (int k = 0; k < sf::owner && state.combat.ships.u8(ship, k) != 0; ++k) {
        out += static_cast<char>(state.combat.ships.u8(ship, k));
    }
    return out;
}

bool known(const sim::TacticalState& state, int ship) {
    return ship >= 0 && ship < state.combat.count && ship < state.combat.ships.count();
}

// ---- drawing -------------------------------------------------------------------------------------------------------

// The pieces of the original's panel the windows are made of, and the place they are drawn on.
class Painter {
public:
    Painter(Surface& surface, const BattleWindowScene& scene)
        : surface_(surface), scene_(scene), fonts_(*scene.art.fonts) {
        bare_.take_frame(surface, 0);  // its colours only
        draw_tactical_panel_frame(bare_, scene.map);
    }

    void draw(const TacticalPortrait& portrait) {
        const bool own =
            known(scene_.state, scene_.shown) && !battle_ship_cloaked(scene_.state, scene_.shown, scene_.viewer);
        const int target = known(scene_.state, scene_.target.ship) && scene_.target.ship != scene_.shown &&
                                   !battle_ship_cloaked(scene_.state, scene_.target.ship, scene_.viewer)
                               ? scene_.target.ship
                               : -1;
        for (const Place& p : scene_.places.windows) {
            switch (p.what) {
                case BattleWindow::numbers:
                    numbers(p, own && scene_.weapons);
                    break;
                case BattleWindow::specials:
                    specials(p, own);
                    break;
                case BattleWindow::crew:
                    frame(p, kCrewTitle.in(scene_.language));
                    if (own) {
                        rows(p, battle_crew_rows(scene_.state, scene_.shown, scene_.language));
                    }
                    break;
                case BattleWindow::ships_to_move:
                    ships_to_move(p);
                    break;
                case BattleWindow::target_systems:
                    // Without its picture the ship's name stands here.
                    if (target >= 0 && !scene_.places.has(BattleWindow::target_portrait)) {
                        title(p, ship_name(scene_.state, target));
                    } else {
                        frame(p, kTargetTitle.in(scene_.language));
                    }
                    if (target >= 0) {
                        rows(p, battle_system_rows(scene_.state, scene_.battle, scene_.rules, scene_.design, target,
                                                   scene_.language));
                    } else {
                        message(p, font_text(kNoTarget.in(scene_.language)));
                    }
                    break;
                case BattleWindow::target_weapons:
                    frame(p, kWeaponsTitle.in(scene_.language));
                    if (target >= 0) {
                        target_weapons(p, target);
                    } else {
                        no_target(p);
                    }
                    break;
                case BattleWindow::target_crew:
                    frame(p, kCrewTitle.in(scene_.language));
                    if (target >= 0) {
                        rows(p, battle_crew_rows(scene_.state, target, scene_.language));
                    } else {
                        no_target(p);
                    }
                    break;
                case BattleWindow::target_portrait:
                    target_portrait(p, target, portrait);
                    break;
            }
        }
        surface_.clear_clip();
    }

    void numbers(const Place& p, bool filled) {
        // The list's own frame ends at p.from; its window goes on to the right with the edge of the systems' window.
        plain(p, 0);
        black(p.from, p.to - 4);
        if (!filled) {
            return;
        }
        const bool three = p.width() >= kNumbersWide;
        const std::int32_t chance = p.to - 9;
        const std::int32_t volley = chance - 40;
        const std::int32_t each = volley - 58;
        const render::TextStyle head = blue(kListFont);
        clip(p.from, p.to - 4, kTop);
        const auto heading = [&](std::int32_t x, const Bilingual& text) {
            print_right(surface_, fonts_, head, x, kHeadingY, font_text(text.in(scene_.language)));
        };
        heading(chance, kHits);
        heading(volley, kVolley);
        if (three) {
            heading(each, kEach);
        }
        if (scene_.battle == nullptr) {
            return;
        }
        const auto lines = tactical_weapon_lines(scene_.state, scene_.pointing, scene_.rules, scene_.art.texts,
                                                 scene_.shown, scene_.target);
        const TacticalTarget at =
            battle_ship_cloaked(scene_.state, scene_.target.ship, scene_.viewer) ? TacticalTarget{} : scene_.target;
        for (const BattleNumbers& n : battle_numbers(scene_.state, *scene_.battle, scene_.rules, scene_.shown, at)) {
            const auto line = std::ranges::find(lines, n.row, &TacticalPanelLine::row);
            const render::TextStyle s = shown_style(surface_, line == lines.end() ? Look::normal : line->look);
            const std::int32_t y = kLineY + kTacticalRowH * n.row;
            print_right(surface_, fonts_, s, chance, y, n.chance);
            print_right(surface_, fonts_, s, volley, y, fitted(s, n.volley, 54));
            if (three) {
                print_right(surface_, fonts_, s, each, y, fitted(s, n.each, 44));
            }
        }
    }

private:
    [[nodiscard]] static render::TextStyle blue(std::size_t font) {
        render::TextStyle s = title_style(font);
        s.hspace = 1;
        return s;
    }

    void clip(std::int32_t from, std::int32_t to, std::int32_t top = kInsideTop) {
        surface_.set_clip({from, top, to - 1, kInsideBottom});
    }

    // The systems' window with its plain column repeated; `left`: columns of its left edge.
    void plain(const Place& p, std::int32_t left) {
        constexpr std::int32_t kEdge = 6, kLeft = kTargetFrom, kPlain = kTargetFrom + kEdge, kRight = kTargetTo - kEdge;
        for (std::int32_t y = kTop; y <= kBottom; ++y) {
            const auto from = bare_.pixels().row(y);
            const auto to = surface_.pixels().row(y);
            for (std::int32_t x = p.from; x < p.to; ++x) {
                const std::int32_t at = x - p.from < left   ? kLeft + x - p.from
                                        : x >= p.to - kEdge ? kRight + x - (p.to - kEdge)
                                                            : kPlain;
                to[static_cast<std::size_t>(x)] = from[static_cast<std::size_t>(at)];
            }
        }
    }
    // The inside in the black of the weapon list.
    void black(std::int32_t from, std::int32_t to) {
        constexpr std::int32_t kOfList = 261;
        for (std::int32_t y = kInsideTop; y <= kInsideBottom; ++y) {
            const std::uint8_t colour = bare_.pixels().row(y)[kOfList];
            const auto row = surface_.pixels().row(y);
            std::fill(row.begin() + from, row.begin() + to, colour);
        }
    }

    // A window with its title in the player's codes, or one of the remake's own.
    void title(const Place& p, std::string_view text) {
        plain(p, 6);
        clip(p.from + 4, p.to - 4, kTop);
        render::TextStyle s = blue(kTitleFont);
        for (int space = 1; render::text_width(fonts_, s, text) > p.width() - 10 && space >= 0; --space) {
            s.hspace = space;  // a long name is squeezed, as in the original's windows
        }
        print_centred(surface_, fonts_, s, (p.from + p.to) / 2, kTitleY, text);
    }
    void frame(const Place& p, std::string_view own_text) { title(p, font_text(own_text)); }

    // One line in the middle of a window that has nothing to show.
    void message(const Place& p, std::string_view text) {
        clip(p.from + 4, p.to - 4);
        render::TextStyle s = blue(kTitleFont);
        if (render::text_width(fonts_, s, text) > p.width() - 10) {
            s = blue(kListFont);
        }
        print_centred(surface_, fonts_, s, (p.from + p.to) / 2, kEmptyY, text);
    }

    // A window about the target alone says so itself (#891); beside the target's systems that one does.
    void no_target(const Place& p) {
        if (!scene_.places.has(BattleWindow::target_systems)) {
            message(p, font_text(kNoTarget.in(scene_.language)));
        }
    }

    // Labels at the left, values at the right; short forms where the long ones do not fit.
    void rows(const Place& p, const std::vector<BattleRow>& list) {
        constexpr std::int32_t kSide = 7, kApart = 4;  // not an empire: pixels
        clip(p.from + 4, p.to - 4);
        const render::TextStyle s = blue(kListFont);
        const std::int32_t room = p.width() - 2 * kSide - kApart;
        std::int32_t y = kLineY;
        for (const BattleRow& r : list) {
            std::string label = font_text(r.label), value = font_text(r.value);
            const auto fits = [&] {
                return render::text_width(fonts_, s, label) + render::text_width(fonts_, s, value) <= room;
            };
            if (!fits()) {
                label = font_text(r.brief_label);
            }
            if (!fits()) {
                value = font_text(r.brief_value);
            }
            print(surface_, fonts_, s, p.from + kSide, y, label);
            print_right(surface_, fonts_, s, p.to - 1 - kSide, y, value);
            y += kTacticalRowH;
        }
    }

    // A range of damage as it fits: exact, else in thousands.
    [[nodiscard]] std::string fitted(const render::TextStyle& s, const std::string& text, std::int32_t room) const {
        if (render::text_width(fonts_, s, text) <= room) {
            return text;
        }
        const auto dash = text.find('-');
        const auto low = std::stoll(text.substr(0, dash));
        const auto high = dash == std::string::npos ? low : std::stoll(text.substr(dash + 1));
        return battle_range_text(low, high, true);
    }

    // The special systems under the lit tab of the panel.
    void specials(const Place& p, bool filled) {
        plain(p, 6);
        black(p.from + 3, p.to - 4);
        constexpr std::int32_t kTabTop = 361, kTabBottom = 374;
        if (const auto& tab = scene_.art.tabs[1][1]; tab) {
            surface_.clear_clip();
            // The strip behind it has the colours of the tab's first column.
            const render::Point at{(p.from + p.to - tab->size.w) / 2, kTabTop};
            surface_.draw(*tab, at);
            for (std::int32_t y = kTabTop; y <= kTabBottom; ++y) {
                const auto row = surface_.pixels().row(y);
                const std::uint8_t colour = row[static_cast<std::size_t>(at.x)];
                std::fill(row.begin() + p.from + 3, row.begin() + at.x, colour);
                std::fill(row.begin() + at.x + tab->size.w, row.begin() + p.to - 4, colour);
            }
        }
        if (!filled) {
            return;
        }
        const auto lines = tactical_special_lines(scene_.state, scene_.art.texts, scene_.shown);
        if (lines.empty()) {
            message(p, scene_.art.texts.message(tm::no_specials));
            return;
        }
        clip(p.from + 4, p.to - 4);
        for (const TacticalPanelLine& l : lines) {
            const std::int32_t y = kLineY + kTacticalRowH * l.row;
            if (lines.size() > kBattleWindowRows && l.row + 1 == static_cast<int>(kBattleWindowRows)) {
                print(surface_, fonts_, blue(kListFont), p.from + 10, y,
                      with_number(kMore.in(scene_.language), lines.size() - kBattleWindowRows + 1));
                break;
            }
            const render::TextStyle s = shown_style(surface_, l.look);
            print(surface_, fonts_, s, p.from + 10, y, l.text);
            const BattleMark mark = l.look == Look::off    ? BattleMark::out
                                    : l.look == Look::used ? BattleMark::used
                                                           : BattleMark::none;
            draw_battle_mark(surface_, {p.from + 4, y + 1}, mark, s.colours[1]);
        }
    }

    void ships_to_move(const Place& p) {
        const auto ships = battle_ships_to_move(scene_.state, scene_.viewer);
        std::string head = with_number(kToMove.text.in(scene_.language), ships.size());
        if (render::text_width(fonts_, blue(kTitleFont), head) > p.width() - 10) {
            head = with_number(kToMove.brief.in(scene_.language), ships.size());
        }
        title(p, head);
        if (ships.empty()) {
            message(p, font_text(kNobody.in(scene_.language)));
            return;
        }
        clip(p.from + 4, p.to - 4);
        const std::size_t first = battle_waiting_scrolled(ships.size(), scene_.first_waiting, 0);
        const std::size_t lines = battle_waiting_lines(ships.size(), first);
        for (std::size_t k = 0; k < lines; ++k) {
            print(surface_, fonts_, shown_style(surface_, Look::normal), p.from + 8,
                  kLineY + kTacticalRowH * static_cast<std::int32_t>(k), ship_name(scene_.state, ships[first + k]));
        }
        if (first + lines < ships.size()) {
            print(surface_, fonts_, blue(kListFont), p.from + 8,
                  kLineY + kTacticalRowH * static_cast<std::int32_t>(lines),
                  with_number(kMore.in(scene_.language), ships.size() - first - lines));
        }
    }

    void target_weapons(const Place& p, int target) {
        clip(p.from + 4, p.to - 4);
        const render::TextStyle s = blue(kListFont);
        for (const TacticalPanelLine& l :
             tactical_weapon_lines(scene_.state, nullptr, scene_.rules, scene_.art.texts, target, {}, true)) {
            const std::int32_t y = kLineY + kTacticalRowH * l.row;
            print_right(surface_, fonts_, s, p.from + 16, y, l.count);
            print(surface_, fonts_, s, p.from + 20, y, l.text);
        }
    }

    // The target's window as the panel draws it, copied to its place.
    void target_portrait(const Place& p, int target, const TacticalPortrait& portrait) {
        surface_.clear_clip();
        if (target < 0) {
            plain(p, 6);
            return;
        }
        Surface panel;
        panel.take_frame(surface_, 0);
        draw_tactical_panel_frame(panel, scene_.map);
        draw_tactical_target(panel, scene_.art, tactical_panel_ship(scene_.state, target, scene_.design, &scene_.rules),
                             scene_.state, portrait);
        for (std::int32_t y = kTop; y <= kBottom; ++y) {
            const auto from = panel.pixels().row(y);
            const auto to = surface_.pixels().row(y);
            std::copy(from.begin() + kTargetFrom, from.begin() + kTargetTo, to.begin() + p.from);
        }
    }

    Surface& surface_;
    const BattleWindowScene& scene_;
    const render::FontSet& fonts_;
    Surface bare_{};
};

}  // namespace

// ---- places --------------------------------------------------------------------------------------------------------

BattleWindowPlaces BattleWindowPlaces::for_width(std::int32_t canvas_width, const ComfortFeatures& on) {
    BattleWindowPlaces out;
    const std::int32_t gap = (canvas_width - kScreenSize.w) / 2;
    if (gap <= 0) {
        return out;
    }
    // Left of the buttons: the numbers belong to the weapon list and stand beside it.
    std::int32_t x = kLeftGap;
    std::int32_t room = gap;
    const auto own = choose(kOwn, on, room);
    if (own.empty() || own.front().first != BattleWindow::numbers) {
        x += kBesideList;
    }
    for (const auto& [what, width] : own) {
        out.windows.push_back({what, what == BattleWindow::numbers ? kListEdge : x, x + width});
        x += width + kBetween;
    }
    // Right of them, from the own systems on to the left.
    constexpr std::int32_t kBesideSystems = 5;
    x = kRightGap + 2 * gap - kBesideSystems;
    room = gap - kBesideSystems;
    for (const auto& [what, width] : choose(kTarget, on, room)) {
        out.windows.push_back({what, x - width, x});
        x -= width + kBetween;
    }
    constexpr std::int32_t kPortrait = kTargetTo - kTargetFrom;
    if (out.has(BattleWindow::target_systems) && room >= kPortrait) {
        out.windows.push_back({BattleWindow::target_portrait, x - kPortrait, x});
    }
    return out;
}

std::optional<Bilingual> battle_window_note(std::string_view key, std::int32_t canvas_width,
                                            const ComfortFeatures& on) {
    const auto window =
        std::ranges::find_if(kBattleWindows, [key](const BattleWindowSwitch& w) { return key == window_key(w); });
    if (window == kBattleWindows.end()) {
        return std::nullopt;
    }
    const auto what = static_cast<BattleWindow>(window - kBattleWindows.begin());
    if (BattleWindowPlaces::for_width(canvas_width, on).has(what)) {
        return std::nullopt;
    }
    ComfortFeatures alone = ComfortFeatures::none();
    alone.*window->on = true;
    if (!BattleWindowPlaces::for_width(canvas_width, alone).has(what)) {
        return Bilingual{"The game's window is too narrow for it now.",
                         "Dafür ist das Fenster des Spiels jetzt zu schmal."};
    }
    if (!(on.*window->on)) {
        return std::nullopt;
    }
    return Bilingual{"No room now: switch it off and on again to see it first.",
                     "Jetzt kein Platz: aus- und wieder einschalten holt es nach vorn."};
}

const BattleWindowPlaces::Place* BattleWindowPlaces::find(BattleWindow what) const noexcept {
    const auto it = std::ranges::find(windows, what, &Place::what);
    return it == windows.end() ? nullptr : &*it;
}

const BattleWindowPlaces::Place* BattleWindowPlaces::at(render::Point point) const noexcept {
    const auto it = std::ranges::find_if(windows, [point](const Place& p) {
        return point.x >= p.from && point.x < p.to && point.y >= kTop && point.y <= kBottom;
    });
    return it == windows.end() ? nullptr : &*it;
}

// ---- contents ------------------------------------------------------------------------------------------------------

bool battle_ship_cloaked(const sim::TacticalState& state, int ship, int viewer) {
    constexpr int kHidden = 4;
    return ship > 0 && known(state, ship) && state.combat.ships.u8(ship, sf::cloak_state) == kHidden &&
           state.combat.ships.u8(ship, sf::owner) != viewer;
}

std::string battle_range_text(std::int64_t low, std::int64_t high, bool brief) {
    constexpr std::int64_t kThousand = 1000;
    const auto number = [brief](std::int64_t v) {
        return brief && v >= kThousand ? std::format("{}k", v / kThousand) : std::to_string(v);
    };
    const std::string a = number(low), b = number(high);
    return a == b ? a : a + "-" + b;
}

std::vector<BattleNumbers> battle_numbers(const sim::TacticalState& state, const sim::TacticalBattle& battle,
                                          const sim::CombatRules& rules, int ship, TacticalTarget target) {
    std::vector<BattleNumbers> out;
    if (!known(state, ship)) {
        return out;
    }
    const sim::RecordTable& S = state.combat.ships;
    const bool stack = target.stack >= 0;
    const bool foe = stack ? state.combat.stacks.i16(target.stack, sim::mf::owner) != S.u8(ship, sf::owner)
                           : known(state, target.ship) && S.u8(target.ship, sf::owner) != S.u8(ship, sf::owner);
    const int at = !foe ? -1 : stack ? target.stack : target.ship;
    for (int k = 0; k < static_cast<int>(kBattleWindowRows); ++k) {
        const int weapon = S.i16(ship, sf::weapon(k, sf::w_id));
        if (weapon == 0) {
            continue;
        }
        const sim::ShotForecast f =
            battle.shot_forecast(ship, weapon, S.u16(ship, sf::weapon(k, sf::w_mods)), at, foe && stack);
        BattleNumbers n{.row = k, .each = "-", .volley = "-", .chance = "-"};
        if (f.damages()) {
            n.each = battle_range_text(f.low, f.high);
            if (const std::int64_t shots = std::int64_t{tactical_slot_shots(state, rules, ship, k)} * f.shots;
                shots > 0) {
                n.volley = battle_range_text(f.low * shots, f.high * shots);
            }
        }
        if (at >= 0 && f.chance >= 0 && battle.slot_reaches(ship, k, at, stack)) {
            n.chance = std::format("{}%", f.chance);
        }
        out.push_back(std::move(n));
    }
    return out;
}

std::vector<int> battle_ships_to_move(const sim::TacticalState& state, int viewer) {
    const sim::RecordTable& S = state.combat.ships;
    constexpr int kEnd = -10;
    int length = 0;
    while (length < sim::kTacticalTurnList && state.turn_list[static_cast<std::size_t>(length)] != kEnd) {
        ++length;
    }
    std::vector<int> out;
    for (int k = 1; k <= length; ++k) {  // from the one after the current ship round to it
        const int at = (std::max(state.turn_ptr, 0) + k) % length;
        const int ship = state.turn_list[static_cast<std::size_t>(at)];
        const bool gone = !known(state, ship) || S.u8(ship, sf::removed) != 0 || S.u8(ship, sf::departed) != 0;
        if (gone || ship == state.current || S.u8(ship, sf::owner) != viewer ||
            (ship == 0 && sim::planet_garrison(state).defences.empty())) {
            continue;
        }
        if (std::ranges::find(out, ship) == out.end()) {
            out.push_back(ship);
        }
    }
    return out;
}

std::vector<BattleRow> battle_system_rows(const sim::TacticalState& state, const sim::TacticalBattle* battle,
                                          const sim::CombatRules& rules, const sim::DesignRules* design, int ship,
                                          Language language) {
    std::vector<BattleRow> out;
    if (!known(state, ship)) {
        return out;
    }
    const sim::RecordTable& S = state.combat.ships;
    const bool planet = ship == 0;
    const bool monster = !planet && sim::layout_of(state.combat.players).from_monsters(S.u8(ship, sf::original_owner));
    const int full_shield = S.i16(ship, sf::shield_max);
    if (full_shield <= 0) {
        out.push_back(row_of(kShields, language, std::string{kNobody.in(language)}));
    } else if (battle != nullptr) {
        out.push_back(points(kShields, language, battle->shield_towards(ship, state.current), full_shield));
    } else {
        out.push_back(row_of(kShields, language, std::to_string(full_shield)));
    }
    if (planet) {
        if (design != nullptr) {
            const int full = sim::planet_structure(state, rules, *design);
            out.push_back(points(kStructure, language, std::max(full - S.i16(0, sf::structure_damage), 0), full));
        }
    } else {
        if (!monster) {
            const int armour = S.i16(ship, sf::armour);
            if (design != nullptr) {
                out.push_back(points(kArmour, language, armour,
                                     sim::combat_ship_window(state, rules, *design, ship).full_armour));
            } else {
                out.push_back(row_of(kArmour, language, std::to_string(armour)));
            }
        }
        const int structure = S.i16(ship, sf::structure_max);
        out.push_back(points(kStructure, language, structure - S.i16(ship, sf::structure_damage), structure));
    }
    out.push_back(row_of(kDefence, language, with_sign(S.i16(ship, sf::beam_defence))));
    if (!planet) {
        out.push_back(row_of(kEvasion, language, std::format("{}%", S.i16(ship, sf::missile_defence))));
    }
    if (battle != nullptr && known(state, state.current)) {
        out.push_back(row_of(kDistance, language, std::to_string(battle->range_to_ship(state.current, ship))));
    }
    return out;
}

std::vector<BattleRow> battle_crew_rows(const sim::TacticalState& state, int ship, Language language) {
    std::vector<BattleRow> out;
    if (!known(state, ship)) {
        return out;
    }
    const sim::RecordTable& S = state.combat.ships;
    out.push_back(row_of(kAttack, language, with_sign(S.i16(ship, sf::beam_attack))));
    out.push_back(row_of(kDefence, language, with_sign(S.i16(ship, sf::beam_defence))));
    if (ship == 0) {
        const sim::PlanetGarrison g = sim::planet_garrison(state);
        out.push_back(row_of(kMarines, language, std::to_string(g.infantry)));
        out.push_back(row_of(kTanks, language, std::to_string(g.tanks)));
        return out;
    }
    out.push_back(row_of(kEvasion, language, std::format("{}%", S.i16(ship, sf::missile_defence))));
    constexpr int kNoMarines = 0xFF;
    if (S.u8(ship, sf::marines) != kNoMarines) {
        out.push_back(row_of(kMarines, language, std::to_string(S.u8(ship, sf::marines))));
    }
    return out;
}

// ---- the list of ships ---------------------------------------------------------------------------------------------

std::size_t battle_waiting_lines(std::size_t ships, std::size_t first) noexcept {
    const std::size_t left = ships - std::min(first, ships);
    return left <= kBattleWindowRows ? left : kBattleWindowRows - 1;
}

std::size_t battle_waiting_scrolled(std::size_t ships, std::size_t first, std::int32_t rows) noexcept {
    const std::size_t last = ships > kBattleWindowRows ? ships - kBattleWindowRows : 0;
    const auto to = static_cast<std::int64_t>(std::min(first, last)) + rows;
    return static_cast<std::size_t>(std::clamp<std::int64_t>(to, 0, static_cast<std::int64_t>(last)));
}

std::optional<std::size_t> battle_window_row(render::Point point) noexcept {
    if (point.y < kTacticalRowY || point.y > kInsideBottom) {
        return std::nullopt;
    }
    const auto row = static_cast<std::size_t>((point.y - kTacticalRowY) / kTacticalRowH);
    return row < kBattleWindowRows ? std::optional{row} : std::nullopt;
}

// ---- help, drawing -------------------------------------------------------------------------------------------------

void add_battle_window_help(ScreenHelp& help, const BattleWindowPlaces& places,
                            const std::vector<std::int16_t>& weapon_technologies,
                            const std::vector<std::int16_t>& special_technologies, std::int32_t down) {
    constexpr std::int16_t kListRecord = 629;  // the text about the two lists
    const auto s = [](std::int32_t v) { return static_cast<std::int16_t>(v); };
    const auto add = [&](BattleWindow what, const std::vector<std::int16_t>& technologies) {
        const Place* p = places.find(what);
        if (p == nullptr) {
            return;
        }
        for (std::size_t k = 0; k < std::min(technologies.size(), kBattleWindowRows); ++k) {
            const std::int32_t y = kTacticalRowY + kTacticalRowH * static_cast<std::int32_t>(k) + down;
            help.areas.push_back({technologies[k], s(p->from), s(y), s(p->to - 1), s(y + kTacticalRowH - 1)});
        }
        help.areas.push_back({kListRecord, s(p->from), s(kTop + down), s(p->to - 1), s(kBottom + down)});
    };
    add(BattleWindow::numbers, weapon_technologies);
    add(BattleWindow::specials, special_technologies);
}

void draw_battle_windows(Surface& surface, const BattleWindowScene& scene, const TacticalPortrait& portrait) {
    if (scene.places.windows.empty() || !scene.art.fonts) {
        return;
    }
    draw_in_panel_rows(surface, [&](Surface& rows) { Painter(rows, scene).draw(portrait); });
}

void clear_battle_numbers(Surface& surface, const BattleWindowPlaces& places) {
    const Place* p = places.find(BattleWindow::numbers);
    if (p == nullptr) {
        return;
    }
    draw_in_panel_rows(surface, [p](Surface& rows) {
        for (std::int32_t y = kInsideTop; y <= kInsideBottom; ++y) {
            const auto row = rows.pixels().row(y);
            std::fill(row.begin() + p->from, row.begin() + p->to - 4, std::uint8_t{0});
        }
    });
}

}  // namespace openmoo2::ui
