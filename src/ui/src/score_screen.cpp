// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/score_screen.hpp"

#include <algorithm>
#include <format>
#include <tuple>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/ui/colour_finder.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kScoreArchive = "SCORE.LBX";
constexpr std::string_view kRaceIconArchive = "RACEICON.LBX";
constexpr std::size_t kFont = 4;
constexpr std::size_t kPlayableRaces = 13;
constexpr std::int32_t kDotGap = 4;  // blank before the first dot of a row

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

render::TextStyle style(std::uint8_t base) {
    render::TextStyle s;
    s.font = kFont;
    s.colours = ramp(base);
    s.hspace = 1;  // the screens' own spacing (the captures show 1 where the font table says 2)
    return s;
}

void text_at(Surface& surface, const render::FontSet& fonts, std::int32_t x, std::int32_t y, std::string_view text,
             std::uint8_t base = 0xD0, std::uint8_t limit = 0) {
    render::TextStyle s = style(base);
    s.colours = ramp(base, limit);
    render::draw_text(surface.pixels(), fonts, s, {x, y}, text, nullptr);
}

// The leader dots use the colour set (0xD0, 0xD1): the dimmer orange.
void dot_at(Surface& surface, const render::FontSet& fonts, std::int32_t x, std::int32_t y) {
    render::TextStyle s = style(0xD0);
    s.colours = ramp(0xD0, 0xD1);
    render::draw_text(surface.pixels(), fonts, s, {x, y}, ".", nullptr);
}

void text_right(Surface& surface, const render::FontSet& fonts, std::int32_t x, std::int32_t y, std::string_view text,
                std::uint8_t base = 0xD0, std::uint8_t limit = 0) {
    render::TextStyle s = style(base);
    s.colours = ramp(base, limit);
    render::draw_text(surface.pixels(), fonts, s, {x - render::text_width(fonts, s, text), y}, text, nullptr);
}

// A row: the label on the left, dots up to the number, the number right-aligned (the original's leader line).
void row(Surface& surface, const render::FontSet& fonts, const ScorePlaces& places, std::int32_t y,
         const std::string& label, int value, bool total = false) {
    const std::int32_t left = places.left();
    const std::int32_t right = places.right();
    const std::string number = std::format("{}", value);
    text_at(surface, fonts, left, y, label);
    const render::TextStyle s = style(0xD0);
    const std::int32_t dot = std::max(1, render::text_width(fonts, s, "."));
    const std::int32_t from = left + render::text_width(fonts, s, label) + kDotGap;
    const std::int32_t width = render::text_width(fonts, s, number);
    const std::int32_t to = total ? right - 1 - width : right - width - 5;
    std::int32_t x = from;
    for (; x < to; x += dot) {
        dot_at(surface, fonts, x, y);
    }
    // The total stands where its dots end, so its place depends on the label's width; the others are right-aligned.
    text_at(surface, fonts, total ? x : right - width, y, number);
}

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
    ring(0, outer);
    ring(1, inner);
    if (art.cross) {
        surface.draw(*art.cross, {at.x + 1, at.y + 1});
    }
    // Small text on a dark ground: the stardate over the picture's top, the race name over its bottom.
    const auto small = [&](std::int32_t y, const std::string& text) {
        render::TextStyle s;
        s.font = 1;
        s.colours.fill(0xD2);
        s.outline_style = 1;
        s.outline_colour = 0;
        const std::int32_t w = render::text_width(fonts, s, text);
        const std::int32_t x = at.x + (43 - w) / 2 + 1;
        render::draw_text(surface.pixels(), fonts, s, {x, y}, text, nullptr);
    };
    small(at.y + 3, std::format("{}.{}", e.stamp / 10, e.stamp % 10));
    small(at.y + 38, e.leader);
}

}  // namespace

std::vector<ScoreIcon> score_icon_layout(const sim::ScoreView& view) {
    // The original shuffles both rows and picks a job picture per inhabitant with the game's generator, so no two
    // captures are equal. A screen must not draw from the simulation's stream: this stream depends only on what the
    // screen shows (same idea as the council ceremony's order), so a screen looks the same every time it is drawn.
    constexpr std::uint64_t kSeed = 0x5C0DE1C0, kTurns = 0x9E3779B97F4A7C15, kPeople = 0xD1B54A32D192ED03,
                            kScore = 0x8CB92BA72F3D8DD7;
    std::uint64_t x =
        kSeed + static_cast<std::uint64_t>(view.turns) * kTurns + static_cast<std::uint64_t>(view.people) * kPeople +
        static_cast<std::uint64_t>(view.parts.score) * kScore + static_cast<std::uint64_t>(view.captured_colonists);
    constexpr std::uint64_t kMixA = 0xBF58476D1CE4E5B9, kMixB = 0x94D049BB133111EB;
    const auto next = [&x](std::size_t bound) {
        x ^= x >> 30;
        x *= kMixA;
        x ^= x >> 27;
        x *= kMixB;
        x ^= x >> 31;
        return static_cast<std::size_t>(x % bound);
    };
    const auto shuffle = [&next](std::vector<ScoreIcon>& icons) {
        for (std::size_t i = icons.size(); i > 1; --i) {
            std::swap(icons[i - 1], icons[next(i)]);
        }
    };
    std::vector<ScoreIcon> layout;
    for (std::uint8_t race : view.people_icons) {
        layout.push_back({race, static_cast<std::uint8_t>(next(3)), false});
    }
    shuffle(layout);
    // The colonists row: the races of the eliminated empires side by side (own race when none), counted per race.
    const int gold = std::min(sim::kScoreMaxIcons, view.captured_colonists);
    std::vector<std::size_t> sources;
    for (const sim::ScoreEliminated& e : view.eliminated) {
        sources.push_back(static_cast<std::size_t>(e.race));
    }
    if (sources.empty()) {
        sources.push_back(static_cast<std::size_t>(view.race));
    }
    std::vector<ScoreIcon> captured;
    for (int i = 0; i < gold; ++i) {
        const std::size_t race = sources[static_cast<std::size_t>(i) * sources.size() / static_cast<std::size_t>(gold)];
        captured.push_back({static_cast<std::uint8_t>(race), 0, true});
    }
    shuffle(captured);
    layout.insert(layout.end(), captured.begin(), captured.end());
    return layout;
}

Expected<std::shared_ptr<const ScoreArt>, std::string> load_score_art(Assets& assets) {
    auto art = std::make_shared<ScoreArt>();
    const auto fail = [](const std::string& what) { return Unexpected<std::string>{"score screen: " + what}; };
    auto picture = assets.picture(kScoreArchive, kScoreBackground);
    if (!picture) {
        return fail(picture.error());
    }
    art->palette = (*picture)->palette;
    auto background = assets.sprite(kScoreArchive, kScoreBackground);
    if (!background) {
        return fail(background.error());
    }
    art->background = *background;
    // The race icons are pictures of the colony screens' palette (FONTS.LBX palette 1); on this screen their colours
    // are looked up in the screen palette, as the original does for pictures made for another palette.
    std::array<std::uint8_t, 256> icon_remap{};
    for (std::size_t i = 0; i < icon_remap.size(); ++i) {
        icon_remap[i] = static_cast<std::uint8_t>(i);
    }
    if (art->palette) {
        formats::Vga6Palette screen{};
        for (std::size_t i = 0; i < art->palette->colours.size() && art->palette->start + i < screen.size(); ++i) {
            screen[art->palette->start + i] = art->palette->colours[i];
        }
        if (auto colony_palette = assets.font_palette(1)) {
            const ColourFinder finder(screen);
            for (std::size_t i = 1; i < icon_remap.size(); ++i) {
                icon_remap[i] = finder.closest((*colony_palette)->colours[i]);
            }
        } else {
            return fail(colony_palette.error());
        }
    }
    const auto remapped = [&](const std::shared_ptr<const render::Sprite>& sprite) {
        render::Sprite copy = *sprite;
        for (std::uint8_t& value : copy.bytes) {
            value = icon_remap[value];
        }
        return std::make_shared<const render::Sprite>(std::move(copy));
    };
    auto cross = assets.sprite(kScoreArchive, kScoreCross);
    if (!cross) {
        return fail(cross.error());
    }
    art->cross = *cross;
    for (std::size_t r = 0; r < kPlayableRaces; ++r) {  // race 13 (the extra enemy) has no icons
        auto portrait = assets.sprite(kScoreArchive, kScorePortrait + r);
        if (!portrait) {
            return fail(portrait.error());
        }
        art->portraits.push_back(*portrait);
        std::array<std::shared_ptr<const render::Sprite>, 3> jobs{};
        for (std::size_t job = 0; job < jobs.size(); ++job) {
            auto icon = assets.sprite(kRaceIconArchive, r * 13 + 2 * job + 1);
            if (!icon) {
                return fail(icon.error());
            }
            jobs[job] = remapped(*icon);
        }
        art->pop_icons.push_back(jobs);
        auto gold = assets.sprite(kRaceIconArchive, r * 13 + 12);
        if (!gold) {
            return fail(gold.error());
        }
        art->gold_icons.push_back(remapped(*gold));
    }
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
    if (!error.empty()) {
        return fail(error);
    }
    return std::shared_ptr<const ScoreArt>{std::move(art)};
}

void draw_score(Surface& surface, const ScoreArt& art, const sim::ScoreView& view, const ScorePlaces& places,
                const render::Framebuffer8* wide) {
    surface.clear_clip();
    surface.fill(0);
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
    std::int32_t y = 143;
    row(surface, fonts, places, y, with_number(art.time, view.turns), view.parts.time);
    y += 22;
    row(surface, fonts, places, y, with_number(art.people, view.people), view.parts.people);
    // The people icons: up to 16 in a row, 22 pixels apart, shuffled with a job picture each.
    const std::vector<ScoreIcon> layout = score_icon_layout(view);
    std::int32_t slot = 0;
    for (const ScoreIcon& icon : layout) {
        if (icon.gold) {
            continue;
        }
        const std::size_t race = std::min<std::size_t>(icon.race, art.pop_icons.size() - 1);
        if (race < art.pop_icons.size() && art.pop_icons[race][icon.job]) {
            surface.draw(*art.pop_icons[race][icon.job], {places.left() - 3 + slot * 22, y + 15});
        }
        ++slot;
    }
    y += 45;
    const std::size_t dead = view.eliminated.size();
    const std::string& elim = dead == 0 ? art.none_eliminated : dead == 1 ? art.one_eliminated : art.many_eliminated;
    row(surface, fonts, places, y, dead == 0 ? elim : with_number(elim, count(dead)), view.parts.conquest);
    for (std::size_t i = 0; i < dead && i < 8; ++i) {
        draw_eliminated(surface, art, fonts, view.eliminated[i],
                        {places.left() - 4 + static_cast<std::int32_t>(i) * 44, y + 13});
    }
    y += 67;
    const std::string& cap = view.captured_colonists == 1 ? art.one_captured : art.many_captured;
    row(surface, fonts, places, y, with_number(cap, view.captured_colonists), view.parts.captured);
    // The gold icons show the races the colonists were taken from.
    slot = 0;
    for (const ScoreIcon& icon : layout) {
        if (!icon.gold) {
            continue;
        }
        const std::size_t race = std::min<std::size_t>(icon.race, art.gold_icons.size() - 1);
        if (race < art.gold_icons.size() && art.gold_icons[race]) {
            surface.draw(*art.gold_icons[race], {places.left() - 3 + slot * 22, y + 15});
        }
        ++slot;
    }
    y += 45;
    row(surface, fonts, places, y, art.technology, view.parts.tech);
    y += 17;
    row(surface, fonts, places, y, art.orion, view.parts.orion);
    y += 17;
    row(surface, fonts, places, y, art.antares, view.parts.antares);
    if (view.council_part > 0) {
        y += 17;
        row(surface, fonts, places, y, art.council, view.parts.council);
    }
    y += 23;
    // The total, with a rule of three rows over the number.
    row(surface, fonts, places, y, art.total, view.parts.score, true);
    const std::string total = std::format("{}", view.parts.score);
    const std::int32_t width = render::text_width(fonts, style(0xD0), total) + 3;
    const std::array<std::uint8_t, 3> rule{0xD1, 0xD2, 0xD1};
    for (std::int32_t i = 0; i < 3; ++i) {
        for (std::int32_t x = places.right() + 1 - width; x < places.right(); ++x) {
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
    auto background = assets.sprite(kScoreArchive, kHallBackground);
    if (!background) {
        return fail(background.error());
    }
    art->background = *background;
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

constexpr std::int32_t kWordSpacing = 2;
constexpr std::int32_t kRaceWidth = 0x43;
constexpr std::int32_t kDifficultyWidth = 0x56;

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

void draw_hall(Surface& surface, const HallArt& art, const sim::HallOfFame& hall, const ScorePlaces& places,
               const render::Framebuffer8* wide) {
    surface.clear_clip();
    surface.fill(0);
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
    // The highest score first; rows 29 pixels apart.
    for (std::size_t i = 0; i < sim::kHallEntries; ++i) {
        const sim::HallEntry& e = hall.entries[sim::kHallEntries - 1 - i];
        const std::int32_t y = 135 + 29 * static_cast<std::int32_t>(i);
        text_at(surface, fonts, 164, y, e.leader, 0xEF, 0xF4);
        render::draw_text(surface.pixels(), fonts, race, {places.race_x(), word_y + y}, e.race_name, nullptr);
        render::draw_text(surface.pixels(), fonts, level, {places.level_x(), word_y + y}, difficulty_word(art, e),
                          nullptr);
        text_right(surface, fonts, places.points_right(), y, std::format("{}", e.score), 0xEF, 0xF4);
    }
}

// The background for a wide surface, made once into `kept`; null at 640 columns.
static const render::Framebuffer8* wide_background(render::Framebuffer8& kept, const Surface& surface,
                                                   const std::shared_ptr<const render::Sprite>& picture,
                                                   const ScorePlaces& places, bool table) {
    if (surface.width() == kScreenSize.w || !picture) {
        return nullptr;
    }
    if (kept.width() == 0) {
        render::Framebuffer8 original(kScreenSize, 0);
        render::draw_sprite(original, *picture, {0, 0}, nullptr);
        kept = make_wide_score_background(original, places, table);
    }
    return &kept;
}

ScoreScreen::ScoreScreen(sim::ScoreView view, std::shared_ptr<const ScoreArt> art, std::function<Transition()> next,
                         std::string message)
    : view_(std::move(view)), art_(std::move(art)), next_(std::move(next)), message_(std::move(message)) {}

Transition ScoreScreen::handle(const InputEvent& event) {
    const bool go = event.type == InputEvent::Type::key_down ||
                    (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left);
    if (!go) {
        return Transition::stay();
    }
    if (!message_.empty() && !message_open_) {
        message_open_ = true;
        return Transition::stay();
    }
    return next_ ? next_() : Transition::pop();
}

Transition ScoreScreen::tick() {
    if (lights_.tick()) {
        ++light_passes_;
    }
    return Transition::stay();
}

void ScoreScreen::canvas_changed() {
    places_ = ScorePlaces::for_width(canvas_width());
    background_ = {};
}

void ScoreScreen::draw(Surface& surface) {
    draw_score(surface, *art_, view_, places_, wide_background(background_, surface, art_->background, places_, false));
    if (message_open_ && art_->warning_box && art_->fonts) {
        // The lights step 0..6 and back, one frame per pass of the box's loop (two timer ticks, 9.1 a second).
        const std::size_t phase = light_passes_ % (2 * (kWarningBoxFrames - 1));
        const std::size_t frame = phase < kWarningBoxFrames ? phase : 2 * (kWarningBoxFrames - 1) - phase;
        Surface middle;  // the box stands in the middle in its own size
        middle.take_frame(surface, places_.extra() / 2);
        draw_warning_box(middle, *art_->warning_box, *art_->fonts, message_, frame);
        middle.give_frame(surface, places_.extra() / 2);
    }
}

HallScreen::HallScreen(sim::HallOfFame hall, std::shared_ptr<const HallArt> art, std::function<Transition()> next)
    : hall_(std::move(hall)), art_(std::move(art)), next_(std::move(next)) {}

Transition HallScreen::handle(const InputEvent& event) {
    const bool go = event.type == InputEvent::Type::key_down ||
                    (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left);
    if (!go) {
        return Transition::stay();
    }
    return next_ ? next_() : Transition::pop();
}

void HallScreen::canvas_changed() {
    places_ = ScorePlaces::for_width(canvas_width());
    background_ = {};
}

void HallScreen::draw(Surface& surface) {
    draw_hall(surface, *art_, hall_, places_, wide_background(background_, surface, art_->background, places_, true));
}

}  // namespace openmoo2::ui
