// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The two pages the Remake adds to the information screen (#2416): six curves of the player's own empire, and the game
// with the player's wars. They take the plates, fonts and colours of the screen's other pages.
#include "openmoo2/ui/info_own_pages.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>

#include "info_draw.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {
namespace {

// The green field at 640x480; it grows with the canvas.
constexpr std::int32_t kLeft = 218, kTop = 60, kWidth = 395, kHeight = 354;
constexpr std::int32_t kGap = 7;             // between two plates
constexpr std::int32_t kThreeColumns = 640;  // the field is as wide as this: three columns of curves
constexpr std::int32_t kHeadRows = 31;       // name and values above a curve
constexpr std::int32_t kFootRows = 14;       // the turns below it
constexpr std::int32_t kScaleColumns = 30;   // the numbers left of it
constexpr std::int32_t kRightEdge = 8;       // free beside the last point
constexpr std::int32_t kStripTop = 427;      // the line below the plates, at 480 rows
constexpr std::int32_t kStripWidth = 306;    // left of RETURN at 640 columns
constexpr std::int32_t kAgo = 10;            // the older value beside the one of now
constexpr std::uint8_t kCurveInk = 188;      // brighter than all lines of the page
constexpr std::uint8_t kMarkInk = 191;       // of the turn that is looked at
constexpr std::uint8_t kFaintLine = 181;

struct CurveName {
    Bilingual words;
};
constexpr std::array<CurveName, kOwnCurves> kNames{{{{"Income", "Einkommen"}},
                                                    {{"Production", "Produktion"}},
                                                    {{"Research", "Forschung"}},
                                                    {{"Food left over", "Nahrung übrig"}},
                                                    {{"Population", "Bevölkerung"}},
                                                    {{"Command points", "Kommandopunkte"}}}};

std::string own(bool german, std::string_view en, std::string_view de) {
    return render::utf8_to_font_text(std::string{german ? de : en});
}

// "+46" where a value can be below 0 for a reason, else the plain number.
std::string value_text(const sim::TurnNumbers& t, OwnCurve curve, bool german) {
    const std::int32_t v = curve_value(t, curve);
    if (curve == OwnCurve::income || curve == OwnCurve::food) {
        return std::format("{:+}", v);
    }
    if (curve == OwnCurve::command) {
        return german ? std::format("{} von {}", v, t.command_points) : std::format("{} of {}", v, t.command_points);
    }
    return std::format("{}", v);
}

// The highest value of an axis: a round number that is not much more than `value`.
std::int32_t round_above(std::int32_t value) noexcept {
    std::int64_t ten = 1;
    while (true) {
        for (const std::int64_t part : {10, 15, 20, 30, 40, 50, 60, 80}) {
            if (part * ten >= value) {
                return static_cast<std::int32_t>(std::min<std::int64_t>(part * ten, sim::kHighestRecordNumber * 2LL));
            }
        }
        ten *= 10;
    }
}

std::int32_t columns_of(const InfoPlaces& places) noexcept {
    return kWidth + places.extra() >= kThreeColumns ? 3 : 2;
}

// Where a turn and a value stand in a field.
render::Point place_of(const std::vector<sim::TurnNumbers>& turns, const render::Rect& field, const CurveScale& scale,
                       std::int32_t turn, std::int32_t value) noexcept {
    const std::int64_t first = turns.front().turn;
    const std::int64_t span = std::max<std::int64_t>(turns.back().turn - first, 1);
    const std::int64_t height = std::max<std::int64_t>(std::int64_t{scale.highest} - scale.lowest, 1);
    return {field.x + static_cast<std::int32_t>((turn - first) * (field.w - 1) / span),
            field.y + field.h - 1 -
                static_cast<std::int32_t>((std::int64_t{value} - scale.lowest) * (field.h - 1) / height)};
}

// A dot of five by five pixels without its corners, with a dark rim so that it stands out from the curve.
void dot(Surface& surface, render::Point at, std::uint8_t ink) {
    for (std::int32_t y = -3; y <= 3; ++y) {
        for (std::int32_t x = -3; x <= 3; ++x) {
            const std::int32_t far = std::abs(x) + std::abs(y);
            if (far <= 4) {
                surface.pixels().put({at.x + x, at.y + y},
                                     far <= 3 && std::abs(x) < 3 && std::abs(y) < 3 ? ink : info::kDarkLine);
            }
        }
    }
}

// The largest font of `sizes` in which the text fits.
std::size_t fitting(const render::FontSet& fonts, std::string_view text, std::int32_t room,
                    std::initializer_list<std::size_t> sizes) {
    std::size_t last = 1;
    for (const std::size_t font : sizes) {
        last = font;
        if (render::text_width(fonts, info::style(font, info::kNormal), text) <= room) {
            break;
        }
    }
    return last;
}

// Ends at column `right`.
void print_right(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t right,
                 std::int32_t y, std::string_view text) {
    info::print(surface, fonts, style, {right - render::text_width(fonts, style, text), y}, text);
}

// One plate: name, value, the older value, axes, the curve.
void draw_curve(Surface& surface, const InfoArt& art, const InfoState& state, std::size_t k) {
    const OwnPages& pages = *state.own;
    const render::FontSet& fonts = *art.fonts;
    const auto curve = static_cast<OwnCurve>(k);
    const render::Rect plate = curve_plate(state.places, k);
    const render::Rect field = curve_field(state.places, k);
    info::draw_plates(surface, std::array{info::Plate{plate.x, plate.y, plate.x + plate.w - 1, plate.y + plate.h - 1}});
    const std::vector<sim::TurnNumbers>& turns = pages.turns;
    const sim::TurnNumbers& now = turns.back();
    const bool looks_back = state.looked_turn && *state.looked_turn + 1 < turns.size();
    const sim::TurnNumbers& shown = looks_back ? turns.at(*state.looked_turn) : now;

    const std::int32_t right = plate.x + plate.w - 7;
    info::print(surface, fonts, info::style(3, info::kNormal), {plate.x + 7, plate.y + 5},
                own(art.german, kNames.at(k).words.en, kNames.at(k).words.de));
    print_right(surface, fonts, info::style(3, info::kChosen), right, plate.y + 5,
                value_text(shown, curve, art.german));
    std::string older;
    if (looks_back) {
        older = own(art.german, "now: ", "jetzt: ") + value_text(now, curve, art.german);
    } else if (const auto ago = std::ranges::find(turns, now.turn - kAgo, &sim::TurnNumbers::turn);
               ago != turns.end()) {
        older = own(art.german, std::format("{} turns ago: ", kAgo), std::format("vor {} Spielzügen: ", kAgo)) +
                value_text(*ago, curve, art.german);
    }
    print_right(surface, fonts, info::style(fitting(fonts, older, plate.w - 14, {2, 1}), info::kNormal), right,
                plate.y + 19, older);

    // Axes: the foot, the line of 0 where it is not the foot, and the numbers at the left.
    const CurveScale scale = curve_scale(turns, curve);
    const render::TextStyle small = info::style(1, info::kNormal);
    const auto level = [&](std::int32_t value, std::uint8_t ink) {
        const std::int32_t y = place_of(turns, field, scale, turns.front().turn, value).y;
        info::line(surface, {field.x - 3, y}, {field.x + field.w - 1, y}, ink);
        print_right(surface, fonts, small, field.x - 5, y - 3, std::format("{}", value));
    };
    level(scale.highest, kFaintLine);
    level(0, info::kGreenLine);
    if (scale.lowest < 0) {
        level(scale.lowest, kFaintLine);
    }
    info::line(surface, {field.x - 1, field.y}, {field.x - 1, field.y + field.h - 1}, info::kGreenLine);
    const auto turn_word = [&](std::int32_t turn) {
        return own(art.german, std::format("turn {}", shown_turn(turn)), std::format("Spielzug {}", shown_turn(turn)));
    };
    print_right(surface, fonts, small, field.x + field.w, field.y + field.h + 4, turn_word(now.turn));
    if (turns.size() > 1) {
        info::print(surface, fonts, small, {field.x, field.y + field.h + 4}, turn_word(turns.front().turn));
        // The curve; where turns are missing (an older program played them) it has a gap.
        for (std::size_t i = 0; i + 1 < turns.size(); ++i) {
            if (turns[i + 1].turn != turns[i].turn + 1) {
                continue;
            }
            const render::Point a = place_of(turns, field, scale, turns[i].turn, curve_value(turns[i], curve));
            const render::Point b = place_of(turns, field, scale, turns[i + 1].turn, curve_value(turns[i + 1], curve));
            info::line(surface, {a.x, a.y + 1}, {b.x, b.y + 1}, kCurveInk);  // two rows thick
            info::line(surface, a, b, kCurveInk);
        }
    }
    if (looks_back) {
        const render::Point at = place_of(turns, field, scale, shown.turn, curve_value(shown, curve));
        info::line(surface, {at.x, field.y}, {at.x, field.y + field.h - 1}, info::kGreenLine);
        dot(surface, at, kMarkInk);
    } else {
        dot(surface, place_of(turns, field, scale, now.turn, curve_value(now, curve)), kMarkInk);
    }
}

// A box with a heading and lines.
void draw_facts(Surface& surface, const InfoArt& art, const render::Rect& box, std::string_view heading,
                const std::vector<OwnFact>& facts, std::int32_t pitch) {
    const render::FontSet& fonts = *art.fonts;
    info::draw_plates(surface, std::array{info::Plate{box.x, box.y, box.x + box.w - 1, box.y + box.h - 1}});
    info::print(surface, fonts, info::style(3, info::kChosen), {box.x + 7, box.y + 5}, heading);
    std::int32_t y = box.y + 24;
    for (const OwnFact& fact : facts) {
        const render::TextStyle label = info::style(2, info::kNormal);
        const std::int32_t room = box.w - 14 - render::text_width(fonts, label, fact.label) - 8;
        info::print(surface, fonts, label, {box.x + 7, y}, fact.label);
        print_right(surface, fonts, info::style(fitting(fonts, fact.value, room, {2, 1}), info::kChosen),
                    box.x + box.w - 7, y, fact.value);
        y += pitch;
    }
}

// The table of the wars: the names at the left, a column for each number, the sum at the foot.
void draw_wars(Surface& surface, const InfoArt& art, const OwnPages& pages, const render::Rect& box) {
    const render::FontSet& fonts = *art.fonts;
    info::draw_plates(surface, std::array{info::Plate{box.x, box.y, box.x + box.w - 1, box.y + box.h - 1}});
    info::print(surface, fonts, info::style(3, info::kChosen), {box.x + 7, box.y + 5},
                own(art.german, "Your wars", "Deine Kriege"));
    const render::TextStyle plain = info::style(2, info::kNormal);
    if (pages.since > 1) {  // a game that was running before there were these pages
        print_right(surface, fonts, plain, box.x + box.w - 7, box.y + 6,
                    own(art.german, std::format("counted since turn {}", pages.since),
                        std::format("gezählt seit Spielzug {}", pages.since)));
    }
    if (pages.wars.empty()) {
        info::print(surface, fonts, plain, {box.x + 7, box.y + 26},
                    own(art.german, "No battles yet.", "Noch keine Kämpfe."));
        return;
    }
    // Battles that nobody won are rare: their column is there only when there was one.
    struct Column {
        Bilingual head;
        std::int32_t OwnWar::* value;
    };
    std::vector<Column> columns{{{"Won", "Gewonnen"}, &OwnWar::won}, {{"Lost", "Verloren"}, &OwnWar::lost}};
    if (std::ranges::any_of(pages.wars, [](const OwnWar& w) { return w.drawn != 0; })) {
        columns.push_back({{"Undecided", "Offen"}, &OwnWar::drawn});
    }
    columns.push_back({{"Destroyed", "Zerstört"}, &OwnWar::destroyed});
    columns.push_back({{"Lost", "Verloren"}, &OwnWar::ships_lost});
    const std::int32_t names = std::max(box.w * 28 / 100, 104);
    const auto count = static_cast<std::int32_t>(columns.size());
    const std::int32_t step = (box.w - 14 - names) / count;
    const auto edge = [&](std::int32_t c) { return box.x + 7 + names + step * (c + 1); };
    // Two groups: the battles, and the ships.
    const std::int32_t battles = count - 2;
    const std::int32_t head = box.y + 23;
    const render::TextStyle bright = info::style(2, info::kChosen);
    info::print_centred(surface, fonts, bright, (edge(-1) + edge(battles - 1)) / 2 + step / 4, head,
                        own(art.german, "Battles", "Kämpfe"));
    info::print_centred(surface, fonts, bright, (edge(battles - 1) + edge(count - 1)) / 2 + step / 4, head,
                        own(art.german, "Ships", "Schiffe"));
    for (std::int32_t c = 0; c < count; ++c) {
        const Bilingual& words = columns.at(static_cast<std::size_t>(c)).head;
        const std::string text = own(art.german, words.en, words.de);
        print_right(surface, fonts, info::style(fitting(fonts, text, step - 4, {2, 1}), info::kNormal), edge(c),
                    head + 12, text);
    }
    info::line(surface, {box.x + 7, head + 24}, {box.x + box.w - 8, head + 24}, kFaintLine);
    const auto rows = static_cast<std::int32_t>(pages.wars.size()) + 1;
    const std::int32_t first = head + 28;
    const std::int32_t pitch = std::clamp((box.y + box.h - 6 - first) / rows, 9, 16);
    std::int32_t y = first;
    OwnWar all{.name = own(art.german, "Together", "Zusammen")};
    const auto row = [&](const OwnWar& war, const info::Colours& ink) {
        const std::int32_t sign = kSignBox + 2;
        const render::TextStyle name = info::style(fitting(fonts, war.name, names - sign - 2, {2, 1}),
                                                   war.colour ? info::empire_text(surface, *war.colour) : ink);
        info::print(surface, fonts, name, {box.x + 7 + sign, y}, war.name);
        if (war.colour) {
            draw_empire_sign(surface, {box.x + 7 + kSignBox / 2, y + 4}, *war.colour);
        }
        for (std::int32_t c = 0; c < count; ++c) {
            print_right(surface, fonts, info::style(2, ink), edge(c), y,
                        std::format("{}", war.*columns.at(static_cast<std::size_t>(c)).value));
        }
        y += pitch;
    };
    for (const OwnWar& war : pages.wars) {
        row(war, info::kNormal);
        for (const auto value :
             {&OwnWar::won, &OwnWar::lost, &OwnWar::drawn, &OwnWar::destroyed, &OwnWar::ships_lost}) {
            all.*value += war.*value;
        }
    }
    info::line(surface, {box.x + 7, y - 2}, {box.x + box.w - 8, y - 2}, kFaintLine);
    row(all, info::kChosen);
}

// ---- the two buttons of the menu ----

// The letters of the painted buttons beside them.
constexpr LetterStyle kMenuLetters{.height = 10,
                                   .width = 9,
                                   .stem = {13, 12, 11, 10, 9},
                                   .shrink = {0, 0, 1, 2, 3},
                                   .gap = {1, 1, 1, 1, 1},
                                   .bar = 8,
                                   .thin = 9,
                                   .round = 3,
                                   .space = 6,
                                   .small_top = 2,
                                   .descent = 2};
constexpr std::int32_t kWordRow = 6;                    // of a capital's top on the button
constexpr std::int32_t kWipeTop = 5, kWipeRows = 14;    // the rows a painted word touches
constexpr std::int32_t kPlainFrom = 25, kPlainTo = 31;  // columns left of the word: the button's own ground
constexpr std::int32_t kWordRoom = 120;

// The painted button without its word: beside the letters every row has one colour. The glow at the right end is that
// of the left end, turned round.
PixelImage wiped(const PixelImage& button) {
    PixelImage out = button;
    for (std::int32_t y = kWipeTop; y < kWipeTop + kWipeRows; ++y) {
        const std::int16_t ground = button.at(kPlainFrom, y);
        for (std::int32_t x = kPlainFrom; x < out.size.w - kPlainFrom; ++x) {
            out.set(x, y, ground);
        }
        for (std::int32_t x = out.size.w - kPlainTo; x < out.size.w - kPlainFrom + 8; ++x) {
            out.set(x, y, button.at(out.size.w - 1 - x, y));
        }
    }
    return out;
}

}  // namespace

std::int32_t curve_value(const sim::TurnNumbers& numbers, OwnCurve curve) noexcept {
    switch (curve) {
        case OwnCurve::income:
            return numbers.income;
        case OwnCurve::production:
            return numbers.production;
        case OwnCurve::research:
            return numbers.research;
        case OwnCurve::food:
            return numbers.food;
        case OwnCurve::population:
            return numbers.population;
        case OwnCurve::command:
            return numbers.command_used;
    }
    return 0;
}

CurveScale curve_scale(const std::vector<sim::TurnNumbers>& turns, OwnCurve curve) noexcept {
    std::int32_t low = 0;
    std::int32_t high = 0;
    for (const sim::TurnNumbers& t : turns) {
        low = std::min(low, curve_value(t, curve));
        high = std::max(high, curve_value(t, curve));
    }
    return {.lowest = low < 0 ? -round_above(-low) : 0, .highest = round_above(high)};
}

render::Rect curve_plate(const InfoPlaces& places, std::size_t curve) noexcept {
    const std::int32_t columns = columns_of(places);
    const std::int32_t rows = static_cast<std::int32_t>(kOwnCurves) / columns;
    const std::int32_t w = (kWidth + places.extra() - kGap * (columns - 1)) / columns;
    const std::int32_t h = (kHeight + places.down() - kGap * (rows - 1)) / rows;
    const auto k = static_cast<std::int32_t>(curve);
    return {kLeft + k % columns * (w + kGap), kTop + k / columns * (h + kGap), w, h};
}

render::Rect curve_field(const InfoPlaces& places, std::size_t curve) noexcept {
    const render::Rect plate = curve_plate(places, curve);
    return {plate.x + kScaleColumns, plate.y + kHeadRows, plate.w - kScaleColumns - kRightEdge,
            plate.h - kHeadRows - kFootRows};
}

std::optional<std::size_t> turn_at(const std::vector<sim::TurnNumbers>& turns, const InfoPlaces& places,
                                   render::Point at) noexcept {
    if (turns.size() < 2) {
        return std::nullopt;
    }
    for (std::size_t k = 0; k < kOwnCurves; ++k) {
        const render::Rect field = curve_field(places, k);
        if (!field.contains(at)) {
            continue;
        }
        const std::int64_t first = turns.front().turn;
        const std::int64_t span = turns.back().turn - first;
        const std::int64_t turn = first + ((at.x - field.x) * span + (field.w - 1) / 2) / std::max(field.w - 1, 1);
        const auto nearest = std::ranges::min_element(
            turns, {}, [turn](const sim::TurnNumbers& t) { return std::abs(std::int64_t{t.turn} - turn); });
        return static_cast<std::size_t>(nearest - turns.begin());
    }
    return std::nullopt;
}

std::size_t turn_beside(const std::vector<sim::TurnNumbers>& turns, std::size_t from, std::int32_t steps) noexcept {
    if (turns.empty() || steps == 0) {
        return from;
    }
    from = std::min(from, turns.size() - 1);
    const std::int64_t wanted = std::int64_t{turns[from].turn} + steps;
    std::size_t at = from;
    if (steps > 0) {
        while (at + 1 < turns.size() && (at == from || turns[at + 1].turn <= wanted)) {
            ++at;
        }
    } else {
        while (at > 0 && (at == from || turns[at - 1].turn >= wanted)) {
            --at;
        }
    }
    return at;
}

namespace info {

render::Rect turn_strip(const InfoPlaces& places) noexcept {
    return {kLeft, kStripTop + places.down(), kStripWidth + places.extra(), 17};
}

void draw_over_time_page(Surface& surface, const InfoArt& art, const InfoState& state) {
    if (!state.own || state.own->turns.empty()) {
        return;
    }
    for (std::size_t k = 0; k < kOwnCurves; ++k) {
        draw_curve(surface, art, state, k);
    }
    const std::vector<sim::TurnNumbers>& turns = state.own->turns;
    std::string text;
    if (turns.size() < 2) {
        text =
            own(art.german, "The curves begin with the next turn.", "Die Kurven beginnen mit dem nächsten Spielzug.");
    } else if (state.looked_turn && *state.looked_turn + 1 < turns.size()) {
        const std::int32_t turn = turns.at(*state.looked_turn).turn;
        const std::int32_t ago = turns.back().turn - turn;
        text = own(art.german, std::format("Turn {}, {} {} ago", shown_turn(turn), ago, ago == 1 ? "turn" : "turns"),
                   std::format("Spielzug {}, vor {} {}", shown_turn(turn), ago, ago == 1 ? "Spielzug" : "Spielzügen"));
    } else {
        text = own(art.german, "Pointer or arrow keys: the values of a turn",
                   "Zeiger oder Pfeiltasten: Werte eines Spielzugs");
    }
    const render::Rect strip = turn_strip(state.places);
    print_centred(surface, *art.fonts, style(fitting(*art.fonts, text, strip.w - 6, {2, 1}), kNormal),
                  strip.x + strip.w / 2, strip.y + 4, text);
}

void draw_game_page(Surface& surface, const InfoArt& art, const InfoState& state) {
    if (!state.own) {
        return;
    }
    const OwnPages& pages = *state.own;
    const std::int32_t width = kWidth + state.places.extra();
    const std::int32_t height = kHeight + state.places.down();
    const std::int32_t pitch = state.places.down() >= 60 ? 16 : 14;
    const auto lines = static_cast<std::int32_t>(std::max(pages.game.size(), pages.counts.size()));
    const std::int32_t upper = 24 + lines * pitch + 5;
    // The left box has the longer values.
    const std::int32_t left = (width - kGap) * 56 / 100;
    draw_facts(surface, art, {kLeft, kTop, left, upper}, own(art.german, "This game", "Dieses Spiel"), pages.game,
               pitch);
    draw_facts(surface, art, {kLeft + left + kGap, kTop, width - kGap - left, upper},
               own(art.german, "Colonies and ships", "Kolonien und Schiffe"), pages.counts, pitch);
    draw_wars(surface, art, pages, {kLeft, kTop + upper + kGap, width, height - upper - kGap});
}

std::string own_page_title(InfoPage page, bool german) {
    return page == InfoPage::over_time ? own(german, "YOUR EMPIRE OVER TIME", "DEIN REICH IM LAUF DER ZEIT")
                                       : own(german, "THIS GAME AND YOUR WARS", "DIESES SPIEL UND DEINE KRIEGE");
}

std::size_t title_font(const InfoArt& art, const InfoPlaces& places, std::string_view title) {
    return fitting(*art.fonts, title, 384 + places.extra(), {5, 4, 3});
}

std::array<InfoSprite, 2> own_menu_button(const std::array<InfoSprite, 2>& painted, std::string_view word,
                                          const formats::Vga6Palette& palette) {
    // Grey and white with a dark ring, as the words beside them.
    constexpr std::array<LetterLook, 2> kLooks{{{.body = {39, 39, 39}, .ring = formats::Vga6{2, 2, 2}},
                                                {.body = {59, 59, 59}, .ring = formats::Vga6{2, 2, 2}}}};
    std::array<InfoSprite, 2> out;
    for (std::size_t f = 0; f < out.size(); ++f) {
        if (!painted[f] || painted[f]->size.w < kWordRoom || painted[f]->size.h < kWipeTop + kWipeRows) {
            continue;
        }
        const PixelImage ground = wiped(to_pixels(*painted[f]));
        // Drawn on both colours a hole can have, so that the holes stay holes.
        const auto on = [&](std::uint8_t hole) {
            Surface surface;
            surface.set_palette(palette);
            surface.fill(hole);
            NativePainter painter(surface, palette, nullptr);
            painter.image(ground, {0, 0});
            const LetterWord letters = fitted_word(word, kMenuLetters, kWordRoom);
            draw_word(painter, letters, kLooks[f], {(ground.size.w - letters.size.w) / 2 + 1, kWordRow});
            render::Framebuffer8 part(ground.size, hole);
            for (std::int32_t y = 0; y < ground.size.h; ++y) {
                for (std::int32_t x = 0; x < ground.size.w; ++x) {
                    part.put({x, y}, surface.pixels().at({x, y}));
                }
            }
            return part;
        };
        out[f] = std::make_shared<const render::Sprite>(make_holed_sprite(on(0), on(1)));
    }
    return out;
}

}  // namespace info
}  // namespace openmoo2::ui
