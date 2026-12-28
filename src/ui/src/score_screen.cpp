// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/score_screen.hpp"

#include <algorithm>
#include <format>
#include <tuple>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/pop_icons.hpp"

namespace openmoo2::ui {
namespace {

// Archives, pictures and font of the score screen and the hall of fame.
constexpr std::string_view kScoreArchive = "SCORE.LBX";
constexpr std::size_t kScorePointers = 12;  // the palette whose mouse pointers both screens take
constexpr std::string_view kRaceIconArchive = "RACEICON.LBX";
constexpr std::string_view kColonyArchive = "COLONY2.LBX";
constexpr std::size_t kColonyPalettePicture = 50;
constexpr std::size_t kFont = 4;
constexpr std::size_t kPlayableRaces = 13;
constexpr std::size_t kRaceIconStride = 13, kGoldIcon = 12;  // RACEICON.LBX entries of a race
constexpr std::size_t kLastRaceIcon = 170;                   // two more after the races: those of no empire
constexpr std::int32_t kDotGap = 4;                          // blank before the first dot of a row

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;

// The orange text ramp of the score screens (font colour set 4 on palette colours 0xD0 and up).
Colours ramp(std::uint8_t base, std::uint8_t limit = 0) {
    // font_colors_set(4, base, limit): slot 0 = base, the others = limit, slot 2 = base + 1 (hall of fame, #235).
    const std::uint8_t top = limit != 0 ? limit : static_cast<std::uint8_t>(base + 2);
    Colours c;
    c.fill(top);
    c[0] = base;
    c[2] = static_cast<std::uint8_t>(base + 1);
    return c;
}

// The set with every colour but the shadow (slot 0) `by` places further up the palette.
Colours shifted(Colours c, int by) {
    for (std::size_t i = 1; i < c.size(); ++i) {
        c[i] = static_cast<std::uint8_t>(c[i] + by);
    }
    return c;
}

// The screens' text style on one of the orange colours.
render::TextStyle style(std::uint8_t base) {
    render::TextStyle s;
    s.font = kFont;
    s.colours = ramp(base);
    s.hspace = 1;  // the screens' own spacing (the captures show 1 where the font table says 2)
    return s;
}

// Orange text at a place.
void text_at(Surface& surface, const render::FontSet& fonts, std::int32_t x, std::int32_t y, std::string_view text) {
    render::draw_text(surface.pixels(), fonts, style(0xD0), {x, y}, text, nullptr);
}

// The leader dots use the colour set (0xD0, 0xD1): the dimmer orange.
void dot_at(Surface& surface, const render::FontSet& fonts, std::int32_t x, std::int32_t y) {
    render::TextStyle s = style(0xD0);
    s.colours = ramp(0xD0, 0xD1);
    render::draw_text(surface.pixels(), fonts, s, {x, y}, ".", nullptr);
}

// A row: the label on the left, dots up to the number, the number right-aligned (the original's leader line).
void row(Surface& surface, const render::FontSet& fonts, const ScorePlaces& places, std::int32_t y,
         const std::string& label, const std::string& number, bool total = false) {
    const std::int32_t left = places.left();
    const std::int32_t right = places.right();
    text_at(surface, fonts, left, y, label);
    const render::TextStyle s = style(0xD0);
    const std::int32_t dot = std::max(1, render::text_width(fonts, s, "."));
    const std::int32_t from = left + render::text_width(fonts, s, label) + kDotGap;
    const std::int32_t width = render::text_width(fonts, s, number);
    const std::int32_t to = total ? right - 1 - width : right - width - 4;
    std::int32_t x = from;
    for (; x < to; x += dot) {
        dot_at(surface, fonts, x, y);
    }
    // The total stands where its dots end, so its place depends on the label's width; the others are right-aligned.
    text_at(surface, fonts, total ? x : right - width, y, number);
}

// The same row with a plain number.
void row(Surface& surface, const render::FontSet& fonts, const ScorePlaces& places, std::int32_t y,
         const std::string& label, int value) {
    row(surface, fonts, places, y, label, std::format("{}", value));
}

// A message of the data with its number filled in.
std::string with_number(const std::string& format, int n) {
    return format_game_text(format, std::array<FormatArg, 1>{static_cast<std::int32_t>(n)});
}

// The picture box of an eliminated empire: its portrait in two frame rings, the red cross over it, the stardate of
// its end on top and its race name at the bottom.
void draw_eliminated(Surface& surface, const ScoreArt& art, const render::FontSet& fonts, const sim::ScoreEliminated& e,
                     render::Point at) {
    const std::size_t race = std::min<std::size_t>(static_cast<std::size_t>(e.race), art.portraits.size() - 1);
    if (race < art.portraits.size() && art.portraits[race]) {
        surface.draw(*art.portraits[race], {at.x + 2, at.y + 2});
    }
    // The frame colours are found in the screen palette (6-bit values 27/26/22 and 13/13/12).
    const auto find = [&](std::uint8_t r, std::uint8_t g, std::uint8_t b) -> std::uint8_t {
        const auto& pal = surface.palette();
        for (std::size_t i = 0; i < pal.size(); ++i) {
            if (pal[i].r == r && pal[i].g == g && pal[i].b == b) {
                return static_cast<std::uint8_t>(i);
            }
        }
        return 0;
    };
    const std::uint8_t outer = find(27, 26, 22);
    const std::uint8_t inner = find(13, 13, 12);
    auto& fb = surface.pixels();
    const auto ring = [&](std::int32_t inset, std::uint8_t value) {
        for (std::int32_t i = inset; i < 43 - inset; ++i) {
            fb.put({at.x + i, at.y + inset}, value);
            fb.put({at.x + i, at.y + 48 - inset}, value);
        }
        for (std::int32_t j = inset; j < 49 - inset; ++j) {
            fb.put({at.x + inset, at.y + j}, value);
            fb.put({at.x + 42 - inset, at.y + j}, value);
        }
    };
    // Small text on a dark ground: the stardate over the picture's top, the race name over its bottom; a name wider
    // than the picture starts at its left edge and is cut off.
    constexpr std::int32_t kWidth = 40, kHeight = 46;
    const render::ClipRect inside{at.x + 2, at.y + 2, at.x + 2 + kWidth, at.y + 2 + kHeight};
    const auto small = [&](std::int32_t y, const std::string& text) {
        render::TextStyle s;
        s.font = 1;
        s.colours = ramp(0xD0);
        s.outline_style = 4;
        s.outline_colour = 2;
        s.outline_slot0 = std::uint8_t{1};
        const std::int32_t w = render::text_width(fonts, s, text);
        const std::int32_t x = at.x + 2 + (w > kWidth ? 1 : kWidth / 2 - w / 2);
        render::draw_text(surface.pixels(), fonts, s, {x, y}, text, &inside);
    };
    small(at.y + 3, std::format("{}.{}", e.stamp / 10, e.stamp % 10));
    small(at.y + 38, e.leader);
    if (art.cross) {
        surface.draw(*art.cross, {at.x + 1, at.y + 1});
    }
    ring(0, outer);
    ring(1, inner);
}

}  // namespace

// See the header. The original prints the hundredths as a plain number; its factors are whole tenths, so nothing is
// lost there. Those of a mod may be 2.05, which must not read "2.5" (#1707).
std::string score_total_text(const sim::FinalScore& parts) {
    const int sum = static_cast<std::int16_t>(parts.total);
    const int score = static_cast<std::int16_t>(parts.score);
    if (sum == score) {
        return std::format("{}", score);
    }
    const int hundredths = parts.percent % 100;
    const std::string_view zero = hundredths > 0 && hundredths < 10 ? "0" : "";
    const std::string whole = parts.percent < 100 ? std::string{} : std::to_string(parts.percent / 100);
    return std::format("({} x {}.{}{}) {}", sum, whole, zero, hundredths, score);
}

Expected<std::shared_ptr<const ScoreArt>, std::string> load_score_art(Assets& assets) {
    auto art = std::make_shared<ScoreArt>();
    const auto fail = [](const std::string& what) { return Unexpected<std::string>{"score screen: " + what}; };
    // The screen's palette and background.
    auto picture = assets.picture(kScoreArchive, kScoreBackground);
    if (!picture) {
        return fail(picture.error());
    }
    art->palette = (*picture)->palette;
    art->pointer_images = pointer_of_palette(assets, kScorePointers);
    auto background = assets.sprite(kScoreArchive, kScoreBackground);
    if (!background) {
        return fail(background.error());
    }
    art->background = *background;
    // The race icons are pictures of the colony screens' palette; on this screen their colours are looked up in the
    // screen palette, as the original does for pictures made for another palette. It takes the colours from 80 on from
    // one of the colony screen's own pictures, whose entries 120..127 are not those of the palette in FONTS.LBX.
    std::array<std::uint8_t, 256> icon_remap{};
    for (std::size_t i = 0; i < icon_remap.size(); ++i) {
        icon_remap[i] = static_cast<std::uint8_t>(i);
    }
    if (art->palette) {
        formats::Vga6Palette screen{};
        for (std::size_t i = 0; i < art->palette->colours.size() && art->palette->start + i < screen.size(); ++i) {
            screen[art->palette->start + i] = art->palette->colours[i];
        }
        auto source = assets.picture(kColonyArchive, kColonyPalettePicture);
        if (!source) {
            return fail(source.error());
        }
        if (!(*source)->palette) {
            return fail("the race icons' colours are missing (COLONY2.LBX 50 has no palette)");
        }
        const auto& part = *(*source)->palette;
        const ColourFinder finder(screen);
        for (std::size_t i = 0; i < part.colours.size() && part.start + i < icon_remap.size(); ++i) {
            icon_remap[part.start + i] = finder.closest(part.colours[i]);
        }
    }
    // A copy of a picture in this screen's colours.
    const auto remapped = [&](const std::shared_ptr<const render::Sprite>& sprite) {
        render::Sprite copy = *sprite;
        for (std::uint8_t& value : copy.bytes) {
            value = icon_remap[value];
        }
        return std::make_shared<const render::Sprite>(std::move(copy));
    };
    // The cross over eliminated empires.
    auto cross = assets.sprite(kScoreArchive, kScoreCross);
    if (!cross) {
        return fail(cross.error());
    }
    art->cross = *cross;
    // Portraits and race icons.
    std::vector<std::size_t> entries{kLastRaceIcon - 1, kLastRaceIcon};
    for (std::size_t r = 0; r < kPlayableRaces; ++r) {  // race 13 (the extra enemy) has no icons
        auto portrait = assets.sprite(kScoreArchive, kScorePortrait + r);
        if (!portrait) {
            return fail(portrait.error());
        }
        art->portraits.push_back(*portrait);
        for (const std::size_t icon : {std::size_t{1}, std::size_t{3}, std::size_t{5}, kGoldIcon}) {
            entries.push_back(r * kRaceIconStride + icon);
        }
    }
    for (const std::size_t entry : entries) {
        auto icon = assets.sprite(kRaceIconArchive, entry);
        if (!icon) {
            return fail(icon.error());
        }
        art->pop_icons.emplace(entry, remapped(*icon));
    }
    // Race names.
    auto estrings = assets.e_strings();
    if (!estrings) {
        return fail(estrings.error());
    }
    for (std::size_t r = 0; r < sim::kScoreRaces; ++r) {
        auto name = (*estrings)->at(kEStringRaceName + r);
        art->race_names.push_back(name ? std::string{*name} : std::string{});
    }
    auto fonts = assets.fonts();
    if (!fonts) {
        return fail(fonts.error());
    }
    art->fonts = *fonts;
    // The box of the closing message, in the screen's colours.
    if (art->palette) {
        formats::Vga6Palette screen{};
        for (std::size_t i = 0; i < art->palette->colours.size() && art->palette->start + i < screen.size(); ++i) {
            screen[art->palette->start + i] = art->palette->colours[i];
        }
        if (auto box = load_warning_box_art(assets, screen)) {
            art->warning_box = *box;
        } else {
            return fail(box.error());
        }
    }
    // The rows' texts and the box's messages.
    auto hstrings = assets.h_strings();
    if (!hstrings) {
        return fail(hstrings.error());
    }
    std::string error;
    const auto message = [&](std::size_t n) {
        auto m = (*hstrings)->at(n);
        if (!m && error.empty()) {
            error = std::format("H string {} is missing", n);
        }
        return m ? std::string{*m} : std::string{};
    };
    art->time = message(kMsgTime);
    art->people = message(kMsgPeople);
    art->none_eliminated = message(kMsgNoneEliminated);
    art->one_eliminated = message(kMsgOneEliminated);
    art->many_eliminated = message(kMsgManyEliminated);
    art->one_captured = message(kMsgOneCaptured);
    art->many_captured = message(kMsgManyCaptured);
    art->technology = message(kMsgTechnology);
    art->orion = message(kMsgOrion);
    art->antares = message(kMsgAntares);
    art->council = message(kMsgCouncil);
    art->total = message(kMsgTotal);
    art->best_message = message(kMsgBestScore);
    art->good_message = message(kMsgGoodScore);
    art->cheat_message = message(kMsgCheat);
    if (!error.empty()) {
        return fail(error);
    }
    return std::shared_ptr<const ScoreArt>{std::move(art)};
}

void draw_score(Surface& surface, const ScoreArt& art, const sim::ScoreView& view, const ScorePlaces& places,
                const render::Framebuffer8* wide) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_pointer_images(art.pointer_images);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (wide != nullptr) {
        surface.pixels().blit(*wide, {0, 0});
    } else if (art.background) {
        surface.draw(*art.background, {0, 0});
    }
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    const auto count = [](std::size_t n) { return static_cast<int>(n); };
    // More rows go evenly between the lines: from one to the next `rows` as in the original and a share of them.
    const std::int32_t steps = view.council_part > 0 ? 8 : 7;
    std::int32_t step = 0;
    std::int32_t y = 143;
    const auto go_on = [&](std::int32_t rows) {
        y += rows + places.rows_after(step + 1, steps) - places.rows_after(step, steps);
        ++step;
    };
    // Time and population.
    // The time part is a signed word: below 0 in a long game (docs/re/council.md section 9a).
    row(surface, fonts, places, y, with_number(art.time, view.turns), static_cast<std::int16_t>(view.parts.time));
    go_on(22);
    row(surface, fonts, places, y, with_number(art.people, view.people), view.parts.people);
    // Up to 16 icons under the row, 22 pixels apart; a row without them takes less room.
    const auto icon_at = [&](std::size_t slot, std::size_t entry) {
        if (const auto icon = art.pop_icons.find(entry); icon != art.pop_icons.end() && icon->second) {
            surface.draw(*icon->second, {places.left() - 4 + static_cast<std::int32_t>(slot) * 22, y + 13});
        }
    };
    const auto height = [](bool icons) { return icons ? 45 : 20; };
    for (std::size_t i = 0; i < view.people_icons.size(); ++i) {
        icon_at(i, pop_icon_entry(view.people_icons[i]));
    }
    go_on(height(!view.people_icons.empty()));
    // Eliminated empires: the row and their boxes.
    const std::size_t dead = view.eliminated.size();
    const std::string& elim = dead == 0 ? art.none_eliminated : dead == 1 ? art.one_eliminated : art.many_eliminated;
    row(surface, fonts, places, y, dead == 0 ? elim : with_number(elim, count(dead)), view.parts.conquest);
    for (std::size_t i = 0; i < dead; ++i) {
        draw_eliminated(surface, art, fonts, view.eliminated[i],
                        {places.eliminated_x(static_cast<std::int32_t>(i), count(dead)), y + 13});
    }
    go_on(dead == 0 ? 17 : 67);
    // Captured colonists.
    const std::string& cap = view.captured_colonists == 1 ? art.one_captured : art.many_captured;
    row(surface, fonts, places, y, with_number(cap, view.captured_colonists), view.parts.captured);
    // The golden icons show the races the colonists were taken from.
    for (std::size_t i = 0; i < view.captured_icons.size(); ++i) {
        icon_at(i, view.captured_icons[i] * kRaceIconStride + kGoldIcon);
    }
    go_on(height(!view.captured_icons.empty()));
    // Technology, the two victories and the council.
    row(surface, fonts, places, y, art.technology, view.parts.tech);
    go_on(17);
    row(surface, fonts, places, y, art.orion, view.parts.orion);
    go_on(17);
    row(surface, fonts, places, y, art.antares, view.parts.antares);
    if (view.council_part > 0) {
        go_on(17);
        row(surface, fonts, places, y, art.council, view.parts.council);
    }
    go_on(23);
    // The total, with a rule of three rows over the number.
    const std::string total = score_total_text(view.parts);
    row(surface, fonts, places, y, art.total, total, true);
    const std::int32_t width = render::text_width(fonts, style(0xD0), total) + 3;
    const std::array<std::uint8_t, 3> rule{0xD1, 0xD2, 0xD1};
    for (std::int32_t i = 0; i < 3; ++i) {
        for (std::int32_t x = places.right() + 1 - width; x < places.right() - 1; ++x) {
            surface.pixels().put({x, y - 4 + i}, rule[static_cast<std::size_t>(i)]);
        }
    }
}

Expected<std::shared_ptr<const HallArt>, std::string> load_hall_art(Assets& assets) {
    auto art = std::make_shared<HallArt>();
    const auto fail = [](const std::string& what) { return Unexpected<std::string>{"hall of fame: " + what}; };
    auto picture = assets.picture(kScoreArchive, kHallBackground);
    if (!picture) {
        return fail(picture.error());
    }
    art->palette = (*picture)->palette;
    art->pointer_images = pointer_of_palette(assets, kScorePointers);
    auto background = assets.sprite(kScoreArchive, kHallBackground);
    if (!background) {
        return fail(background.error());
    }
    art->background = *background;
    // Fonts and the words of the difficulty levels.
    auto fonts = assets.fonts();
    if (!fonts) {
        return fail(fonts.error());
    }
    art->fonts = *fonts;
    art->fit_words = assets.language() != 0;
    auto estrings = assets.e_strings();
    if (!estrings) {
        return fail(estrings.error());
    }
    for (std::size_t d = 0; d < kDifficultyStrings.size(); ++d) {
        auto s = (*estrings)->at(kDifficultyStrings[d]);
        art->difficulty[d] = s ? std::string{*s} : std::string{};
    }
    return std::shared_ptr<const HallArt>{std::move(art)};
}

namespace {

// Word spacing and the widths of the hall's two word columns.
constexpr std::int32_t kWordSpacing = 2;
constexpr std::int32_t kRaceWidth = 0x43;
constexpr std::int32_t kDifficultyWidth = 0x56;

// The word of the entry's difficulty.
std::string_view difficulty_word(const HallArt& art, const sim::HallEntry& e) {
    return art.difficulty[std::min<std::size_t>(e.difficulty, art.difficulty.size() - 1)];
}

// The original's fit: the spacing shrinks to 1, then the next smaller font starts at the full spacing again, until the
// text is narrower than `width`.
render::TextStyle fitted_word(const render::FontSet& fonts, render::TextStyle s, std::string_view text,
                              std::int32_t width) {
    for (s.font = kFont;; --s.font) {
        for (std::int32_t spacing = kWordSpacing; spacing >= 1; --spacing) {
            s.hspace = spacing;
            if (render::text_width(fonts, s, text) < width) {
                return s;
            }
        }
        if (s.font <= 1) {
            return s;  // the smallest font at spacing 1, fitting or not
        }
    }
}

}  // namespace

// The marked row's colours step up and down.
void HallGlow::pass() noexcept {
    if (!place_ || ++passes_ % kPassesPerStep != 0) {
        return;
    }
    phase_ += step_;
    if (phase_ == -1 || phase_ == 6) {
        step_ = -step_;
        passes_ = 0;
    }
}

int HallGlow::phase_of(std::size_t place) const noexcept {
    constexpr int kHeld = 5;
    return place_ != place ? 0 : access_look().calm ? kHeld : phase_;
}

void draw_hall(Surface& surface, const HallArt& art, const sim::HallOfFame& hall, const ScorePlaces& places,
               const render::Framebuffer8* wide, const HallGlow& glow) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_pointer_images(art.pointer_images);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (wide != nullptr) {
        surface.pixels().blit(*wide, {0, 0});
    } else if (art.background) {
        surface.draw(*art.background, {0, 0});
    }
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    // The two word columns: in the other languages one font for both, the smallest any row needs, and one spacing per
    // column; the words stand on the line of the big font.
    render::TextStyle race = style(0xEF);
    race.colours = ramp(0xEF, 0xF4);
    render::TextStyle level = race;
    if (art.fit_words) {
        std::size_t font = kFont;
        race.hspace = level.hspace = kWordSpacing;
        for (const sim::HallEntry& e : hall.entries) {
            for (auto [column, text, width] :
                 {std::tuple{&race, std::string_view{e.race_name}, kRaceWidth + places.race_growth()},
                  std::tuple{&level, difficulty_word(art, e), kDifficultyWidth + places.level_growth()}}) {
                const render::TextStyle fitted = fitted_word(fonts, race, text, width);
                font = std::min(font, fitted.font);
                column->hspace = std::min(column->hspace, fitted.hspace);
            }
        }
        race.font = level.font = font;
    }
    const std::int32_t word_y = 16 - fonts.faces[race.font].height;
    // The highest score first.
    for (std::size_t i = 0; i < sim::kHallEntries; ++i) {
        const std::size_t place = sim::kHallEntries - 1 - i;
        const sim::HallEntry& e = hall.entries[place];
        if (e.leader.empty() && e.race_name.empty() && e.score == 0) {
            continue;
        }
        const int phase = glow.phase_of(place);
        race.colours = level.colours = shifted(ramp(0xEF, 0xF4), phase);
        const std::int32_t y = places.line_y(static_cast<std::int32_t>(i));
        render::TextStyle plain = style(0xEF);
        plain.colours = race.colours;
        render::draw_text(surface.pixels(), fonts, plain, {164, y}, e.leader, nullptr);
        render::draw_text(surface.pixels(), fonts, race, {places.race_x(), word_y + y}, e.race_name, nullptr);
        render::draw_text(surface.pixels(), fonts, level, {places.level_x(), word_y + y}, difficulty_word(art, e),
                          nullptr);
        const std::string score = std::format("{}", e.score);
        render::draw_text(surface.pixels(), fonts, plain,
                          {places.points_right() - render::text_width(fonts, plain, score), y}, score, nullptr);
    }
}

// The background for a larger surface, made once into `kept`; null at 640x480.
static const render::Framebuffer8* wide_background(render::Framebuffer8& kept, const Surface& surface,
                                                   const std::shared_ptr<const render::Sprite>& picture,
                                                   const ScorePlaces& places, bool table) {
    if (surface.pixels().size() == kScreenSize || !picture) {
        return nullptr;
    }
    if (kept.width() == 0) {
        render::Framebuffer8 original(kScreenSize, 0);
        render::draw_sprite(original, *picture, {0, 0}, nullptr);
        kept = make_large_score_background(original, places, table);
    }
    return &kept;
}

namespace {

// Does this input go on? `box`: the message box is open.
bool goes_on(const InputEvent& event, EndPageKeys keys, bool box) {
    if (event.type == InputEvent::Type::mouse_down) {
        return event.button == MouseButton::left || (box && event.button == MouseButton::right);
    }
    if (event.type != InputEvent::Type::key_down) {
        return false;
    }
    // The original's page has Escape, its box the function keys (seen 2026-12-27, #1560).
    return keys == EndPageKeys::any_key || event.key == Key::enter || event.key == (box ? Key::function : Key::escape);
}

}  // namespace

// The score screen; a message box, if given, comes before going on.
ScoreScreen::ScoreScreen(sim::ScoreView view, std::shared_ptr<const ScoreArt> art, std::function<Transition()> next,
                         std::string message, EndPageKeys keys)
    : view_(std::move(view)), art_(std::move(art)), next_(std::move(next)), message_(std::move(message)), keys_(keys) {
    OPENMOO2_LOG_DEBUG("ui", "score screen: opened, {} turns, {} eliminated", view_.turns, view_.eliminated.size());
}

// A click or key opens the message box, the next one goes on.
Transition ScoreScreen::handle(const InputEvent& event) {
    if (!goes_on(event, keys_, message_open_)) {
        return Transition::stay();
    }
    if (!message_.empty() && !message_open_) {
        OPENMOO2_LOG_DEBUG("ui", "score screen: message box opened");
        message_open_ = true;
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "score screen: done");
    return next_ ? next_() : Transition::pop();
}

Transition ScoreScreen::tick() {
    if (lights_.tick()) {
        ++light_passes_;
    }
    return Transition::stay();
}

void ScoreScreen::canvas_changed() {
    places_ = ScorePlaces::for_canvas({canvas_width(), canvas_height()});
    background_ = {};
}

// The frame of the message's lights: 0..6 and back, one a pass of the box's loop (two timer ticks, 9.1 a second).
std::size_t ScoreScreen::light_frame() const noexcept {
    const std::size_t phase = light_passes_ % (2 * (kWarningBoxFrames - 1));
    return phase < kWarningBoxFrames ? phase : 2 * (kWarningBoxFrames - 1) - phase;
}

// The open message, for "Larger boxes".
std::function<void(Surface&)> ScoreScreen::inner_box() const {
    if (!message_open_ || !art_->warning_box || !art_->fonts) {
        return {};
    }
    return [this](Surface& to) { draw_warning_box(to, *art_->warning_box, *art_->fonts, message_, light_frame()); };
}

void ScoreScreen::draw(Surface& surface) {
    draw_score(surface, *art_, view_, places_, wide_background(background_, surface, art_->background, places_, false));
    if (message_open_ && art_->warning_box && art_->fonts) {
        Surface middle;  // the box stands in the middle in its own size
        const render::Point corner{places_.extra() / 2, places_.down() / 2};
        middle.take_frame(surface, corner);
        draw_warning_box(middle, *art_->warning_box, *art_->fonts, message_, light_frame());
        middle.give_frame(surface, corner);
    }
}

// The hall of fame.
HallScreen::HallScreen(sim::HallOfFame hall, std::shared_ptr<const HallArt> art, std::function<Transition()> next,
                       EndPageKeys keys, HallGlow glow)
    : hall_(std::move(hall)), art_(std::move(art)), next_(std::move(next)), keys_(keys), glow_(glow) {
    OPENMOO2_LOG_DEBUG("ui", "hall of fame: opened");
}

Transition HallScreen::tick() {
    glow_.pass();
    return Transition::stay();
}

// A click or key goes on. The original does nothing at a right click (seen 2026-12-28); in the Remake it leaves, too,
// as it does elsewhere (#1849).
Transition HallScreen::handle(const InputEvent& event) {
    const bool right = keys_ == EndPageKeys::any_key && event.type == InputEvent::Type::mouse_down &&
                       event.button == MouseButton::right;
    if (!right && !goes_on(event, keys_, false)) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "hall of fame: done");
    return next_ ? next_() : Transition::pop();
}

// A larger canvas needs new places and a new background.
void HallScreen::canvas_changed() {
    places_ = ScorePlaces::for_canvas({canvas_width(), canvas_height()});
    background_ = {};
}

void HallScreen::draw(Surface& surface) {
    draw_hall(surface, *art_, hall_, places_, wide_background(background_, surface, art_->background, places_, true),
              glow_);
}

}  // namespace openmoo2::ui
