// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/race_words.hpp"

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "openmoo2/core/font_letters.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kFirstRaceName = 645;  // E string
constexpr std::size_t kColumn = 7;           // buttons one below the other: they have the same plate

// Measured on the painted buttons: where the capitals begin, the middle of the plate, the room of the longest word.
constexpr std::int32_t kWordTop = 14;
constexpr std::array<std::int32_t, 2> kWordMiddle{61, 60};  // left and right column
constexpr std::int32_t kWordRoom = 86;                      // of a word in ordinary letters
constexpr std::int32_t kLongRoom = 92;                      // of one that needs narrower letters
constexpr std::int32_t kMetalWidth = 98;  // between the rims; even the narrowest letters may need more
// The half-tones at the edges are averages over all painted buttons: beside a dark stroke the metal keeps two thirds of
// its light, beside a lit one it shines a little brighter. The painted lit strokes are a pixel wider than the dark
// ones.
constexpr LetterLook kDark{
    .body = {6, 0, 0},
    .soft = LetterEdge{.colour = {0, 0, 0}, .left = 33, .right = 30, .above = 20, .below = 28, .most = 58}};
constexpr LetterLook kLit{
    .body = {53, 38, 0},
    .soft = LetterEdge{.colour = {32, 32, 27}, .left = 30, .right = 30, .above = 28, .below = 30, .most = 40}};

// The edges at a softness (kLetterSoftness).
LetterLook softened_look(LetterLook look, std::int32_t softness) {
    for (std::int32_t* part :
         {&look.soft->left, &look.soft->right, &look.soft->above, &look.soft->below, &look.soft->most}) {
        *part = softened(0, *part, softness);
    }
    return look;
}

// The titles stand in the middle over the two columns.
constexpr std::int32_t kTitleMiddle = 475;
constexpr std::int32_t kTitleTop = 53;
constexpr std::int32_t kTitleRoom = 232;
constexpr LetterLook kTitleLook{
    .body = {45, 45, 45},
    .soft = LetterEdge{.colour = {45, 45, 45}, .left = 49, .right = 48, .above = 67, .below = 68, .most = 78}};

// The colours our letters may use: those the painted pictures use. The palette of the portrait changes with every
// people, so an entry only near in colour could turn into another one. `palette` holds a permitted colour everywhere.
struct SafeColours {
    formats::Vga6Palette palette{};
    std::array<std::uint8_t, 256> entry{};
};

SafeColours safe_colours(const RaceSelectArt& art) {
    std::array<bool, 256> used{};
    const auto take = [&](const std::shared_ptr<const render::Sprite>& picture) {
        if (!picture) {
            return;
        }
        for (const std::int16_t v : to_pixels(*picture).pixels) {
            if (v > 0) {
                used[static_cast<std::size_t>(v)] = true;
            }
        }
    };
    for (const auto& button : art.buttons) {
        take(button[0]);
        take(button[1]);
    }
    take(art.title);
    take(art.picture_title);
    Surface screen;
    screen.set_palette(art.base_palette);
    if (art.frame_palette) {
        screen.apply(*art.frame_palette);
    }
    const auto first = static_cast<std::uint8_t>(std::ranges::find(used, true) - used.begin());
    SafeColours out;
    for (std::size_t i = 0; i < used.size(); ++i) {
        out.entry[i] = used[i] ? static_cast<std::uint8_t>(i) : first;
        out.palette[i] = screen.palette()[out.entry[i]];
    }
    return out;
}

// The ground (nothing = see-through) with a word on it, as a picture; `at` = the upper left corner of the capitals.
std::shared_ptr<const render::Sprite> written(const PixelImage& ground, const LetterWord& word, const LetterLook& look,
                                              render::Point at, const SafeColours& colours) {
    Surface surface;
    surface.set_palette(colours.palette);
    NativePainter painter(surface, colours.palette, nullptr);
    draw_word(painter, word, look, at);
    // What the word does to black, for see-through places; then on the ground itself.
    std::vector<std::uint8_t> alone;
    for (std::int32_t y = 0; y < ground.size.h; ++y) {
        for (std::int32_t x = 0; x < ground.size.w; ++x) {
            alone.push_back(surface.pixels().at({x, y}));
            surface.pixels().put({x, y}, static_cast<std::uint8_t>(std::max<std::int16_t>(ground.at(x, y), 0)));
        }
    }
    draw_word(painter, word, look, at);
    const auto on = [&](std::uint8_t hole) {
        render::Framebuffer8 fb(ground.size, hole);
        std::size_t n = 0;
        for (std::int32_t y = 0; y < ground.size.h; ++y) {
            for (std::int32_t x = 0; x < ground.size.w; ++x, ++n) {
                const std::int16_t below = ground.at(x, y);
                const std::uint8_t now = surface.pixels().at({x, y});
                if (below >= 0) {  // an untouched pixel keeps its own number
                    fb.put({x, y}, now == below ? now : colours.entry[now]);
                } else if (alone[n] != 0) {
                    fb.put({x, y}, colours.entry[alone[n]]);
                }
            }
        }
        return fb;
    };
    return std::make_shared<const render::Sprite>(make_holed_sprite(on(0), on(1)));
}

// A title of our own and where it is drawn.
std::pair<std::shared_ptr<const render::Sprite>, render::Point> title_picture(const std::string& text,
                                                                              const SafeColours& colours) {
    const LetterWord word = fitted_word(text, kRaceTitleLetters, kTitleRoom);
    const PixelImage ground({word.size.w + 2, word.size.h + 2});
    return {written(ground, word, kTitleLook, {1, 1 + word.above}, colours),
            {kTitleMiddle - word.size.w / 2 - 1, kTitleTop - word.above - 1}};
}

bool can_write(const std::string& text) {
    return !text.empty() && can_letter(text);
}

}  // namespace

std::string race_button_name(std::string_view utf8) {
    std::string out;
    while (!utf8.empty()) {
        const std::string_view sign = utf8.substr(0, utf8_sign(utf8));
        if (can_letter(sign)) {
            out += sign;
        } else if (sign == "\"") {
            out += '\'';
        }
        utf8.remove_prefix(sign.size());
    }
    return out.find_first_not_of(' ') == std::string::npos ? "?" : out;
}

Expected<RaceWords, std::string> german_race_words(Assets& assets) {
    const auto strings = assets.e_strings();
    if (!strings) {
        return Unexpected<std::string>{strings.error()};
    }
    RaceWords out;
    for (std::size_t r = 0; r + 1 < kRaceButtons; ++r) {
        if (const auto name = (*strings)->at(kFirstRaceName + r); name && !name->empty()) {
            out.buttons[r] = race_button_name(render::font_text_to_utf8(*name, DataLanguage::german));
        }
    }
    out.buttons.back() = "Eigenes";
    out.last_race = "Letztes";
    out.title = "VOLK WÄHLEN";
    out.picture_title = "BILD WÄHLEN";
    return out;
}

LetterStyle name_letters(std::int32_t softness) {
    constexpr std::array<std::int32_t, kLetterTiers> kHardStem{14, 13, 12, 10, 8};
    constexpr std::int32_t kHardGap = 1, kHardBar = 8, kHardThin = 10;
    LetterStyle out = kNameLetters;
    for (std::size_t tier = 0; tier < kLetterTiers; ++tier) {
        out.stem[tier] = softened(kHardStem.at(tier), kNameLetters.stem[tier], softness);
        out.gap[tier] = softened(kHardGap, kNameLetters.gap[tier], softness);
    }
    out.bar = softened(kHardBar, kNameLetters.bar, softness);
    out.thin = softened(kHardThin, kNameLetters.thin, softness);
    return out;
}

std::size_t race_name_tier(std::string_view utf8, std::int32_t softness) {
    // The room on the metal is no measure of softness, and strokes a quarter pixel heavier make no name narrower: every
    // step but the hard one has the widths of the soft letters (#2344).
    const bool hard = softness == 0;
    const LetterStyle style = hard ? name_letters(0) : kNameLetters;
    const std::int32_t long_room = hard ? kWordRoom : kLongRoom;
    for (std::size_t tier = 0; tier + 1 < kLetterTiers; ++tier) {
        if (letter_word(utf8, style, tier).size.w <= (tier == 0 ? kWordRoom : long_room)) {
            return tier;
        }
    }
    return kLetterTiers - 1;
}

namespace {

// The plate without what is only the soft edge of a letter: darker than the way from the clean metal above it to that
// below. The ends of a button shine, so the metal at the left and right says nothing about the middle (#2431).
template <class Light>
PixelImage without_soft_edges(const PixelImage& plate, const std::vector<bool>& clean, const Light& light) {
    PixelImage out = plate;
    const auto index = [&](std::int32_t x, std::int32_t y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(plate.size.w) + static_cast<std::size_t>(x);
    };
    // The row of the next clean metal in the column; nothing up to the rim: none.
    const auto next = [&](std::int32_t x, std::int32_t y, std::int32_t step) -> std::optional<std::int32_t> {
        for (y += step; y >= 0 && y < plate.size.h; y += step) {
            if (clean[index(x, y)]) {
                return y;
            }
        }
        return std::nullopt;
    };
    for (std::int32_t y = 0; y < plate.size.h; ++y) {
        for (std::int32_t x = 0; x < plate.size.w; ++x) {
            if (plate.at(x, y) < 0 || clean[index(x, y)]) {
                continue;
            }
            const auto above = next(x, y, -1);
            const auto below = next(x, y, 1);
            if (!above || !below) {
                continue;
            }
            const std::int32_t from = light(plate.at(x, *above));
            const std::int32_t to = light(plate.at(x, *below));
            const std::int32_t way = *below - *above;
            if (light(plate.at(x, y)) * way < from * way + (to - from) * (y - *above)) {
                out.set(x, y, PixelImage::kClear);
            }
        }
    }
    return out;
}

// The plate with its unknown places filled: from the row or from the column, whichever changes less from the known
// pixel before the place to the one behind it, and is shorter; of the two the nearer one.
template <class Light>
PixelImage filled_up(const PixelImage& plate, const Light& light) {
    struct Known {
        std::int16_t colour = PixelImage::kClear;
        std::int32_t far = 0;
    };
    const auto next = [&](render::Point p, render::Point step) {
        Known out;
        while (p.x >= 0 && p.y >= 0 && p.x < plate.size.w && p.y < plate.size.h && plate.at(p.x, p.y) < 0) {
            p = {p.x + step.x, p.y + step.y};
            ++out.far;
        }
        out.colour =
            p.x >= 0 && p.y >= 0 && p.x < plate.size.w && p.y < plate.size.h ? plate.at(p.x, p.y) : PixelImage::kClear;
        return out;
    };
    PixelImage out = plate;
    for (std::int32_t y = 0; y < plate.size.h; ++y) {
        for (std::int32_t x = 0; x < plate.size.w; ++x) {
            if (plate.at(x, y) >= 0) {
                continue;
            }
            std::int32_t least = 0;
            for (const render::Point step : {render::Point{1, 0}, render::Point{0, 1}}) {
                const Known a = next({x, y}, {-step.x, -step.y});
                const Known b = next({x, y}, step);
                if (a.colour < 0 || b.colour < 0) {
                    // Known on one side only: better than the old word, but a place between two goes first.
                    if (out.at(x, y) < 0 && (a.colour >= 0 || b.colour >= 0)) {
                        least = 1 << 30;
                        out.set(x, y, std::max(a.colour, b.colour));
                    }
                    continue;
                }
                const std::int32_t cost = std::abs(light(a.colour) - light(b.colour)) + a.far + b.far;
                if (out.at(x, y) < 0 || cost < least) {
                    least = cost;
                    out.set(x, y, a.far <= b.far ? a.colour : b.colour);
                }
            }
        }
    }
    return out;
}

}  // namespace

std::array<PixelImage, kRaceButtons> bare_race_buttons(const RaceSelectArt& art) {
    std::array<PixelImage, kRaceButtons> normal;
    std::array<std::vector<bool>, kRaceButtons> word;  // the pixels that belong to the word
    for (std::size_t b = 0; b < kRaceButtons; ++b) {
        if (!art.buttons[b][0] || !art.buttons[b][1] || art.buttons[b][0]->size != art.buttons[0][0]->size) {
            return {};
        }
        normal[b] = to_pixels(*art.buttons[b][0]);
        const PixelImage lit = to_pixels(*art.buttons[b][1]);
        for (std::int32_t y = 0; y < normal[b].size.h; ++y) {
            for (std::int32_t x = 0; x < normal[b].size.w; ++x) {
                const std::int16_t v = lit.at(x, y);
                word[b].push_back(v >= 0 && v != normal[b].at(x, y));
            }
        }
        if (std::ranges::find(word[b], true) == word[b].end()) {
            return {};  // no lit word: changed pictures, and nobody knows where their words stand
        }
    }
    const render::Size size = normal[0].size;
    const SafeColours colours = safe_colours(art);
    const auto light = [&](std::int16_t v) {
        const formats::Vga6& c = colours.palette[static_cast<std::size_t>(v)];
        return c.r + c.g + c.b;
    };
    const auto index = [&](std::int32_t x, std::int32_t y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) + static_cast<std::size_t>(x);
    };
    // The word or up to two pixels beside it, which its soft edge may have darkened.
    const auto near_word = [&](std::size_t b, std::int32_t x, std::int32_t y) {
        for (std::int32_t v = std::max(y - 2, 0); v <= std::min(y + 2, size.h - 1); ++v) {
            for (std::int32_t u = std::max(x - 2, 0); u <= std::min(x + 2, size.w - 1); ++u) {
                if (word[b][index(u, v)]) {
                    return true;
                }
            }
        }
        return false;
    };
    std::array<PixelImage, kRaceButtons> out = normal;
    for (std::size_t from = 0; from < kRaceButtons; from += kColumn) {
        // The plate of the column: the brightest colour a button without a word at this place shows.
        PixelImage plate(size);
        std::vector<bool> clean(word[from].size(), false);  // seen away from every word
        for (std::int32_t y = 0; y < size.h; ++y) {
            for (std::int32_t x = 0; x < size.w; ++x) {
                for (std::size_t b = from; b < from + kColumn; ++b) {
                    const std::int16_t v = normal[b].at(x, y);
                    if (v < 0 || word[b][index(x, y)]) {
                        continue;
                    }
                    if (!near_word(b, x, y)) {
                        clean[index(x, y)] = true;
                    }
                    if (plate.at(x, y) < 0 || light(v) > light(plate.at(x, y))) {
                        plate.set(x, y, v);
                    }
                }
            }
        }
        plate = filled_up(without_soft_edges(plate, clean, light), light);
        for (std::size_t b = from; b < from + kColumn; ++b) {
            for (std::int32_t y = 0; y < size.h; ++y) {
                for (std::int32_t x = 0; x < size.w; ++x) {
                    if (near_word(b, x, y) && plate.at(x, y) >= 0 && normal[b].at(x, y) >= 0) {
                        out[b].set(x, y, plate.at(x, y));
                    }
                }
            }
        }
    }
    return out;
}

std::shared_ptr<const RaceSelectArt> with_race_words(std::shared_ptr<const RaceSelectArt> art, const RaceWords& words,
                                                     std::int32_t softness) {
    const auto bare = bare_race_buttons(*art);
    if (bare[0].size.w == 0) {
        return art;  // no pictures, or not those the words belong to
    }
    const SafeColours colours = safe_colours(*art);
    auto out = std::make_shared<RaceSelectArt>(*art);
    // Both pictures of a button: dark, and lit under the pointer.
    const auto write = [&](std::array<std::shared_ptr<const render::Sprite>, 2>& button, std::size_t place,
                           const std::string& text) {
        if (!can_write(text)) {
            return;
        }
        const LetterStyle style = name_letters(softness);
        LetterWord word = letter_word(text, style, race_name_tier(text, softness));
        if (word.size.w > kMetalWidth) {
            std::string prefix = text;
            do {
                drop_last_character(prefix);
                while (prefix.ends_with(' ')) {  // no gap before the dots
                    prefix.pop_back();
                }
                word = letter_word(prefix + "...", style, kLetterTiers - 1);
            } while (word.size.w > kMetalWidth && !prefix.empty());
        }
        const render::Point at{kWordMiddle[place / kColumn] - word.size.w / 2, kWordTop};
        const LetterWord heavier = heavier_word(word, softened(0, 100, softness));
        button = {written(bare[place], word, softened_look(kDark, softness), at, colours),
                  written(bare[place], heavier, softened_look(kLit, softness), at, colours)};
    };
    for (std::size_t b = 0; b < kRaceButtons; ++b) {
        write(out->buttons[b], b, words.buttons[b]);
    }
    if (art->last_race_button[0]) {
        write(out->last_race_button, kRaceButtons - 1, words.last_race);
    }
    if (can_write(words.title)) {
        std::tie(out->title, out->title_at) = title_picture(words.title, colours);
    }
    if (can_write(words.picture_title)) {
        std::tie(out->picture_title, out->picture_title_at) = title_picture(words.picture_title, colours);
    }
    return out;
}

}  // namespace openmoo2::ui
