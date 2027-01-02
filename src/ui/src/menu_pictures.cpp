// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How the pictures of the Remake's menus are put together from the player's own.
#include "openmoo2/ui/menu_pictures.hpp"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <span>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/menu_space.hpp"

namespace openmoo2::ui {
namespace {

// ---- colours ----------------------------------------------------------------------------------------------------

// A colour while it is mixed: four times the 6-bit values.
struct Tone {
    std::int32_t r = 0;
    std::int32_t g = 0;
    std::int32_t b = 0;
    friend bool operator==(const Tone&, const Tone&) = default;
    friend auto operator<=>(const Tone&, const Tone&) = default;
};
constexpr Tone tone_of(const formats::Vga6& c) noexcept {
    return {c.r * 4, c.g * 4, c.b * 4};
}
// `n` of 16 parts of b.
Tone mixed(const Tone& a, const Tone& b, std::int32_t n) noexcept {
    const auto mix = [n](std::int32_t x, std::int32_t y) { return (x * (16 - n) + y * n + 8) / 16; };
    return {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b)};
}
constexpr std::int32_t brightness(const Tone& c) noexcept {
    return (c.r * 30 + c.g * 59 + c.b * 11) / 100;
}

// The colours that the pictures of one menu use: a mixed colour becomes the nearest of them, so that a new button has
// no colour the painted ones do not have.
class Paints {
public:
    explicit Paints(const formats::Vga6Palette& palette) : palette_(&palette) {}
    void add(const PixelImage& image) {
        for (const std::int16_t v : image.pixels) {
            if (v >= 0) {
                used_[static_cast<std::size_t>(v)] = true;
            }
        }
    }
    [[nodiscard]] Tone tone(std::int16_t index) const { return tone_of((*palette_)[static_cast<std::size_t>(index)]); }
    [[nodiscard]] std::int16_t nearest(const Tone& c) const {
        if (const auto known = found_.find(c); known != found_.end()) {
            return known->second;
        }
        std::int16_t best = 0;
        std::int32_t least = 1 << 30;
        for (std::size_t i = 0; i < used_.size(); ++i) {
            if (!used_[i]) {
                continue;
            }
            const Tone t = tone_of((*palette_)[i]);
            const std::int32_t d =
                3 * (t.r - c.r) * (t.r - c.r) + 4 * (t.g - c.g) * (t.g - c.g) + 2 * (t.b - c.b) * (t.b - c.b);
            if (d < least) {
                least = d;
                best = static_cast<std::int16_t>(i);
            }
        }
        found_.emplace(c, best);
        return best;
    }

    // The grey of the metal whose red is nearest to `light` thousandths of a full one (0 .. 255), the darker of two.
    [[nodiscard]] std::int16_t grey(std::int64_t light) const {
        constexpr int kBluer = 3;  // the metal is a little blue
        std::int16_t best = 0;
        std::int32_t best_red = 0;
        std::int64_t least = std::int64_t{1} << 40;
        for (std::size_t i = 0; i < used_.size(); ++i) {
            const formats::Vga6& c = (*palette_)[i];
            if (!used_[i] || c.r != c.g || c.b < c.r || c.b > c.r + kBluer) {
                continue;
            }
            const std::int32_t red = shown(c.r);
            const std::int64_t d = std::abs(std::int64_t{red} * 1000 - light);
            if (d < least || (d == least && red < best_red)) {
                least = d;
                best = static_cast<std::int16_t>(i);
                best_red = red;
            }
        }
        return best;
    }
    // A 6-bit part of a colour as the screen shows it, 0 .. 255.
    [[nodiscard]] static constexpr std::int32_t shown(std::int32_t part) noexcept { return (part * 255 + 31) / 63; }

private:
    const formats::Vga6Palette* palette_;
    std::array<bool, 256> used_{};
    mutable std::map<Tone, std::int16_t> found_{};
};

// The value that occurs most often, the first of equals.
std::int16_t most_common(std::span<const std::int16_t> values) {
    std::int16_t best = PixelImage::kClear;
    std::ptrdiff_t most = 0;
    for (const std::int16_t v : values) {
        const std::ptrdiff_t n = std::ranges::count(values, v);
        if (n > most) {
            most = n;
            best = v;
        }
    }
    return best;
}

// ---- a button without its word, and a word on it ----------------------------------------------------------------

// The rows y0 .. y1 - 1 between the columns x0 and x1 filled in even steps from the plain rows above and below them,
// each column with its neighbours, so that no stroke of the word is left.
PixelImage without_word(const PixelImage& button, std::int32_t x0, std::int32_t x1, std::int32_t y0, std::int32_t y1,
                        const Paints& paints) {
    constexpr std::int32_t kSoft = 3;
    PixelImage out = button;
    const auto average = [&](std::int32_t x, std::int32_t y) {
        Tone sum;
        std::int32_t n = 0;
        for (std::int32_t k = std::max(x0 - kSoft, x - kSoft); k < std::min(x1 + kSoft, x + kSoft + 1); ++k) {
            if (const std::int16_t v = button.at(k, y); v >= 0) {
                const Tone t = paints.tone(v);
                sum = {sum.r + t.r, sum.g + t.g, sum.b + t.b};
                ++n;
            }
        }
        return n == 0 ? Tone{} : Tone{sum.r / n, sum.g / n, sum.b / n};
    };
    for (std::int32_t x = x0; x < x1; ++x) {
        const Tone above = average(x, y0 - 1);
        const Tone below = average(x, y1);
        for (std::int32_t y = y0; y < y1; ++y) {
            out.set(x, y, paints.nearest(mixed(above, below, (y - y0 + 1) * 16 / (y1 - y0 + 1))));
        }
    }
    return out;
}

// The same along the rows, from the plain metal left and right of the word: the light of a held console button.
PixelImage without_word_across(const PixelImage& button, std::int32_t x0, std::int32_t x1, std::int32_t y0,
                               std::int32_t y1, const Paints& paints) {
    constexpr std::int32_t kSide = 4;
    PixelImage out = button;
    for (std::int32_t y = y0; y < y1; ++y) {
        const auto average = [&](std::int32_t from) {
            Tone sum;
            for (std::int32_t x = from; x < from + kSide; ++x) {
                const Tone t = paints.tone(std::max<std::int16_t>(button.at(x, y), 0));
                sum = {sum.r + t.r, sum.g + t.g, sum.b + t.b};
            }
            return Tone{sum.r / kSide, sum.g / kSide, sum.b / kSide};
        };
        const Tone left = average(x0 - kSide);
        const Tone right = average(x1);
        for (std::int32_t x = x0; x < x1; ++x) {
            out.set(x, y, paints.nearest(mixed(left, right, (x - x0) * 16 / (x1 - x0))));
        }
    }
    return out;
}

// A painted button without its letters (#3033). Only they go, with their soft edge and the light beside them: in every
// row the pixels from the first letter to the last. That hole takes the mean of its four neighbours again and again, so
// it meets the painted metal on all sides without an edge, and the light at both ends runs on into it. `around`: where
// the letters are looked for.
PixelImage without_letters(const PixelImage& button, const render::Rect& around, MenuLook look, const Paints& paints) {
    constexpr std::int32_t kBefore = 1, kBehind = 2;  // pixels of edge and light round a letter
    const auto is_letter = [&](std::int32_t x, std::int32_t y) {
        constexpr std::int32_t kDark = 84, kDarkOnDimmed = 44, kOrange = 12;
        const std::int16_t v = button.at(x, y);
        if (v < 0) {
            return false;
        }
        const Tone c = paints.tone(v);
        return look == MenuLook::active ? c.r > c.b + kOrange
                                        : brightness(c) < (look == MenuLook::dimmed ? kDarkOnDimmed : kDark);
    };
    struct Span {
        std::int32_t from = 1 << 30;
        std::int32_t to = -1;  // the last one
    };
    const render::Size size = button.size;
    std::vector<Span> hole(static_cast<std::size_t>(size.h));
    for (std::int32_t y = around.y; y < around.y + around.h; ++y) {
        for (std::int32_t x = around.x; x < around.x + around.w; ++x) {
            if (!is_letter(x, y)) {
                continue;
            }
            // The outermost pixels of the picture stay: every pixel of the hole has four neighbours.
            for (std::int32_t k = std::max(y - kBefore, 1); k <= std::min(y + kBehind, size.h - 2); ++k) {
                Span& row = hole.at(static_cast<std::size_t>(k));
                row.from = std::min(row.from, std::max(x - kBefore, 1));
                row.to = std::max(row.to, std::min(x + kBehind, size.w - 2));
            }
        }
    }
    // Over-relaxation (factor 13/8) in 256ths of a tone; the hole is about 15 rows high, so the rounds are plenty.
    constexpr std::int32_t kFine = 256, kRounds = 40;
    std::vector<Tone> metal;
    metal.reserve(button.pixels.size());
    for (const std::int16_t v : button.pixels) {
        const Tone c = paints.tone(std::max<std::int16_t>(v, 0));
        metal.push_back({c.r * kFine, c.g * kFine, c.b * kFine});
    }
    const auto at = [&](std::int32_t x, std::int32_t y) -> Tone& {
        return metal.at(static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) + static_cast<std::size_t>(x));
    };
    const auto each = [&](const auto& what) {
        for (std::int32_t y = 0; y < size.h; ++y) {
            const Span& row = hole.at(static_cast<std::size_t>(y));
            for (std::int32_t x = row.from; x <= row.to; ++x) {
                what(x, y);
            }
        }
    };
    each([&](std::int32_t x, std::int32_t y) { at(x, y) = at(x, y - 1); });  // no letter is left to begin with
    for (std::int32_t round = 0; round < kRounds; ++round) {
        each([&](std::int32_t x, std::int32_t y) {
            Tone& own = at(x, y);
            const auto relaxed = [&](std::int32_t Tone::* part) {
                const std::int32_t sum =
                    at(x - 1, y).*part + at(x + 1, y).*part + at(x, y - 1).*part + at(x, y + 1).*part;
                return own.*part + (sum - 4 * (own.*part)) * 13 / 32;
            };
            own = {relaxed(&Tone::r), relaxed(&Tone::g), relaxed(&Tone::b)};
        });
    }
    PixelImage out = button;
    each([&](std::int32_t x, std::int32_t y) {
        const auto whole = [](std::int32_t v) { return std::clamp((v + kFine / 2) / kFine, 0, 252); };
        const Tone& c = at(x, y);
        if (button.at(x, y) >= 0) {
            out.set(x, y, paints.nearest({whole(c.r), whole(c.g), whole(c.b)}));
        }
    });
    return out;
}

// How a word is painted on metal: the colour of the letters, and what softens them. The painted strokes do not end on
// whole pixels: the pixel left of one is partly dark, on some buttons the last one of it is not wholly. The light falls
// from the upper left, so only the metal at the right and below is lighter (measured, #1885).
struct WordLook {
    Tone body{};
    std::int32_t glow = 0;            // how much lighter that metal is
    std::int32_t beside_half = 0;     // the same beside a stroke that covers half of its pixel
    std::int32_t around = 0;          // hard letters only: the light on the other sides
    std::int32_t before = 0;          // sixteenths of a stroke on the pixel left of it
    std::int32_t last = kLetterFull;  // sixteenths that its last pixel keeps
};
constexpr Tone kHeldLetters{252, 136, 0};  // the original's orange of a held button

void write_word(PixelImage& button, const PlacedWord& word, const WordLook& look, const Paints& paints) {
    constexpr std::int32_t kSolid = kLetterFull / 2;
    const PixelImage face = button;
    for (std::int32_t y = -1; y <= word.size.h; ++y) {
        for (std::int32_t x = -1; x <= word.size.w; ++x) {
            const render::Point p{word.at.x + x, word.at.y + y};
            const std::int16_t under = face.at(p.x, p.y);
            if (under < 0) {
                continue;
            }
            const std::int32_t own = word.cover_at(x, y);
            const std::int32_t left = word.cover_at(x - 1, y);
            const std::int32_t right = word.cover_at(x + 1, y);
            std::int32_t cover = own;
            if (own > kSolid && right < kSolid && left > kSolid) {
                cover = own * look.last / kLetterFull;
            } else if (own < kSolid && left < kSolid) {
                cover = std::max(own, right * look.before / kLetterFull);
            }
            const std::int32_t near = std::max(left, word.cover_at(x, y - 1));
            const std::int32_t other = std::max(right, word.cover_at(x, y + 1));
            std::int32_t light = 0;
            if (own < kLetterFull) {
                light = near > kSolid
                            ? look.glow
                            : std::max(near == kSolid ? look.beside_half : 0, other > kSolid ? look.around : 0);
            }
            const bool lighter = light > 0;
            if (cover == 0 && !lighter) {
                continue;
            }
            Tone c = paints.tone(under);
            if (lighter) {
                constexpr std::int32_t kWhite = 252;
                c = {std::min(c.r + light, kWhite), std::min(c.g + light, kWhite), std::min(c.b + light, kWhite)};
            }
            button.set(p.x, p.y, paints.nearest(cover > 0 ? mixed(c, look.body, cover) : c));
        }
    }
}

// The columns from..to - 1 once more behind themselves.
PixelImage columns_again(const PixelImage& image, std::int32_t from, std::int32_t to) {
    PixelImage out({image.size.w + to - from, image.size.h});
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            out.set(x, y, image.at(x < to ? x : x - (to - from), y));
        }
    }
    return out;
}

// Copies a picture into another one; clear pixels leave what is there.
void paste(PixelImage& to, const PixelImage& image, render::Point at) {
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w; ++x) {
            if (const std::int16_t v = image.at(x, y); v >= 0) {
                to.set(at.x + x, at.y + y, v);
            }
        }
    }
}

}  // namespace

std::shared_ptr<const render::Sprite> to_sprite(const PixelImage& image) {
    auto out = std::make_shared<render::Sprite>();
    out->size = image.size;
    out->coding = render::Sprite::Coding::rle;
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w;) {
            if (image.at(x, y) < 0) {
                ++x;
                continue;
            }
            render::SpriteRun run{.row = y,
                                  .skip_from = x,
                                  .column = x,
                                  .offset = static_cast<std::uint32_t>(out->bytes.size()),
                                  .count = 0};
            for (; x < image.size.w && image.at(x, y) >= 0; ++x, ++run.count) {
                out->bytes.push_back(static_cast<std::uint8_t>(image.at(x, y)));
            }
            out->runs.push_back(run);
        }
    }
    return out;
}

// ---- main menu --------------------------------------------------------------------------------------------------

namespace {

constexpr std::int32_t kBlockLeft = 415, kBlockWidth = 153;  // the buttons on the monitor
constexpr std::size_t kPlainModel = 3;  // the painted button that new ones are made of: MULTI PLAYER
// The part of a button's face that the words may take.
constexpr std::int32_t kFaceLeft = 9, kFaceRight = 145, kFaceTop = 4, kFaceBottom = 19;

// The painted button without its word. Its colours repeat: one colour, or under the pointer the lines of the glass,
// which are read from the rows and columns without letters.
PixelImage monitor_face(const PixelImage& painted, MenuLook look, std::int32_t height) {
    PixelImage out = painted;
    const auto common = [&](std::span<const std::int32_t> rows) {
        std::vector<std::int16_t> seen;
        for (const std::int32_t y : rows) {
            for (std::int32_t x = 3; x < 150; ++x) {
                seen.push_back(painted.at(x, y));
            }
        }
        return most_common(seen);
    };
    constexpr std::array<std::int32_t, 3> kPlainRows{3, 4, 17};
    const std::int16_t light = common(kPlainRows);
    for (std::int32_t y = kFaceTop; y < kFaceBottom; ++y) {
        const bool line = look == MenuLook::active && painted.at(4, y) != light && painted.at(5, y) != light &&
                          painted.at(6, y) != light;
        for (std::int32_t x = kFaceLeft; x < kFaceRight; ++x) {
            if (look != MenuLook::active) {
                out.set(x, y, light);
            } else if (line) {
                out.set(x, y, painted.at(5, y));
            } else {
                const std::array<std::int16_t, 5> column{painted.at(x, 2), painted.at(x, 3), painted.at(x, 4),
                                                         painted.at(x, 17), painted.at(x, 18)};
                out.set(x, y, most_common(column));
            }
        }
    }
    if (height == out.size.h) {
        return out;
    }
    // A row more in the plain middle.
    constexpr std::int32_t kMiddle = 12;
    PixelImage higher({out.size.w, height});
    for (std::int32_t y = 0; y < height; ++y) {
        const std::int32_t from = y <= kMiddle ? y : std::max(y - (height - out.size.h), kMiddle);
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            higher.set(x, y, out.at(x, from));
        }
    }
    return higher;
}

// The colours of the painted letters: dark green in three steps, darkest between the lines of the glass.
bool is_letter_paint(const Tone& c) {
    constexpr std::array<Tone, 3> kPaints{{{28, 48, 20}, {32, 56, 24}, {40, 56, 28}}};
    return std::ranges::find(kPaints, c) != kPaints.end();
}
constexpr Tone kLetterEdge{32, 56, 24};

// The paint of the letters at a pixel of a button: what a painted word shows there, where one covers it and the pixels
// beside it. So a new word is as uneven as the painted ones. The words are asked in turn, from another one every few
// columns.
std::int16_t letter_paint(const PaintedMenu& painted, MenuLook look, std::int32_t x, std::int32_t y,
                          const Paints& paints) {
    constexpr std::array<std::size_t, 6> kOrder{1, 2, 5, 0, 3, 4};  // those with wide letters first
    constexpr std::int32_t kTurn = 13;
    for (std::size_t k = 0; k < kOrder.size(); ++k) {
        const std::size_t which = kOrder.at((k + static_cast<std::size_t>(x / kTurn)) % kOrder.size());
        const PixelImage& word = painted.at(which).at(static_cast<std::size_t>(look));
        const auto letter = [&](std::int32_t dx, std::int32_t dy) {
            const std::int16_t v = word.at(x + dx, y + dy);
            return v >= 0 && is_letter_paint(paints.tone(v));
        };
        if (y + 1 < word.size.h && letter(0, 0) && letter(1, 0) && letter(-1, 0) && letter(0, 1) && letter(0, -1)) {
            return word.at(x, y);
        }
    }
    return paints.nearest(kLetterEdge);
}

// A button of the monitor with a word in our letters.
PixelImage monitor_button(const PaintedMenu& painted, std::string_view word, MenuLook look, std::int32_t height,
                          const Paints& paints) {
    constexpr std::int32_t kWhole = kLetterFull - 1;
    PixelImage out = monitor_face(painted.at(kPlainModel).at(static_cast<std::size_t>(look)), look, height);
    const PlacedWord letters = place_menu_word(word, MenuLetters::monitor, out.size);
    for (std::int32_t y = 0; y < letters.size.h; ++y) {
        for (std::int32_t x = 0; x < letters.size.w; ++x) {
            const render::Point p{letters.at.x + x, letters.at.y + y};
            const std::int32_t cover = letters.cover_at(x, y);
            const std::int16_t under = out.at(p.x, p.y);
            if (cover == 0 || under < 0) {
                continue;
            }
            out.set(p.x, p.y,
                    cover >= kWhole ? letter_paint(painted, look, p.x, p.y, paints)
                                    : paints.nearest(mixed(paints.tone(under), kLetterEdge, cover)));
        }
    }
    return out;
}

// The painted button of a row, none for the new words.
std::optional<std::size_t> painted_row(MenuWord word) noexcept {
    switch (word) {
        case MenuWord::continue_game:
            return 0;
        case MenuWord::load_game:
            return 1;
        case MenuWord::new_game:
            return 2;
        case MenuWord::multi_player:
            return 3;
        case MenuWord::hall_of_fame:
            return 4;
        case MenuWord::quit_game:
            return 5;
        default:
            return std::nullopt;
    }
}

// Where the monitor grows (rows of the original's picture): the even part of its side pipes, between the clamps, stands
// once more. What is above moves up, what is below moves down.
constexpr std::int32_t kEvenRow = 206;  // rows 206 .. 274 come twice
constexpr std::int32_t kRowsUp = 34;
constexpr std::int32_t kRowsDown = kMonitorMoreRows - kRowsUp;
constexpr std::int32_t kMovedTop = 128;  // the frame's pipes behind the arm meet the moved part at these rows
constexpr std::int32_t kMovedBottom = 349;
constexpr std::int32_t kFramePipes = 603;  // their first column

// The row of the original's picture that a row of the grown monitor shows.
constexpr std::int32_t monitor_row(std::int32_t y) noexcept {
    constexpr std::int32_t kAgain = kEvenRow + kMonitorMoreRows;
    if (y + kRowsUp < kAgain) {
        return y + kRowsUp;
    }
    return y + kRowsUp < kAgain + kMonitorMoreRows ? y + kRowsUp - kMonitorMoreRows : y - kRowsDown;
}

}  // namespace

std::optional<PaintedMenu> load_painted_menu(Assets& assets) {
    constexpr std::size_t kFirstEntry = 3;
    constexpr std::array<std::int32_t, 6> kHeights{23, 22, 23, 22, 23, 22};
    PaintedMenu out;
    for (std::size_t b = 0; b < out.size(); ++b) {
        for (std::size_t k = 0; k < kMenuLooks; ++k) {
            const auto sprite = assets.sprite("MAINMENU.LBX", kFirstEntry + kMenuLooks * b + k);
            const render::Size size = sprite ? (*sprite)->size : render::Size{};
            if (size.w != kBlockWidth || size.h != kHeights.at(b)) {
                OPENMOO2_LOG_INFO("ui", "main menu: button {} is {}x{}, not {}x{}: the original's menu is kept", b,
                                  size.w, size.h, kBlockWidth, kHeights.at(b));
                return std::nullopt;
            }
            out.at(b).at(k) = to_pixels(**sprite);
        }
    }
    return out;
}

MonitorButtons make_monitor_buttons(const PaintedMenu& painted, const formats::Vga6Palette& palette,
                                    Language language) {
    Paints paints(palette);
    for (const auto& faces : painted) {
        for (const PixelImage& face : faces) {
            paints.add(face);
        }
    }
    MonitorButtons out;
    for (std::size_t row = 0; row < kMainMenuRows.size(); ++row) {
        const MainMenuRow& place = kMainMenuRows.at(row);
        const auto own = painted_row(place.word);
        for (std::size_t look = 0; look < kMenuLooks; ++look) {
            // The painted MULTI PLAYER is two words, ours is one (#1847).
            const bool same_word = language == Language::english && place.word != MenuWord::multi_player;
            out.at(row).at(look) = own && same_word ? painted.at(*own).at(look)
                                                    : monitor_button(painted, menu_word(place.word).in(language),
                                                                     static_cast<MenuLook>(look), place.height, paints);
        }
    }
    return out;
}

render::Framebuffer8 grow_monitor(const render::Framebuffer8& bare, const render::Framebuffer8& picture) {
    // A small scratch of the glass, right of the third button, must not be seen twice: another row of the same grid.
    constexpr std::int32_t kScratchLeft = 566, kScratchRight = 581, kScratchTop = 232, kScratchBottom = 247;
    constexpr std::int32_t kGridRows = 26;
    render::Framebuffer8 out = picture;
    const std::vector<bool> monitor = menu_monitor_pixels(bare, picture);
    if (monitor.empty()) {
        return out;
    }
    const auto on_monitor = [&](std::int32_t x, std::int32_t y) {
        return monitor[static_cast<std::size_t>(y) * static_cast<std::size_t>(kScreenSize.w) +
                       static_cast<std::size_t>(x)];
    };
    const auto moves = [&](std::int32_t x, std::int32_t from) {
        return from >= kMovedTop && from < kMovedBottom && (x >= kFramePipes || on_monitor(x, from));
    };
    for (std::int32_t y = kMovedTop - kRowsUp; y < kMovedBottom + kRowsDown; ++y) {
        std::int32_t from = monitor_row(y);
        const bool again = y + kRowsUp >= kEvenRow + kMonitorMoreRows &&
                           y + kRowsUp < kEvenRow + 2 * kMonitorMoreRows;  // the second time a row is shown
        for (std::int32_t x = 0; x < kScreenSize.w; ++x) {
            if (moves(x, from)) {
                const bool scratch = again && x >= kScratchLeft && x < kScratchRight && from >= kScratchTop &&
                                     from < kScratchBottom && on_monitor(x, from + kGridRows);
                out.put({x, y}, picture.at({x, scratch ? from + kGridRows : from}));
            } else if (on_monitor(x, y)) {
                out.put({x, y}, bare.at({x, y}));  // it stood here and does not any more
            }
        }
    }
    return out;
}

namespace {

// Where the painted buttons stand in the pictures of the opening, measured on them: the monitor turns towards the
// player while it comes in, so the block of six is a little higher at its left side. Rows in tenths.
struct OpeningBlock {
    std::int32_t left = 0, right = 0;                // columns, the right one behind the block
    std::int32_t top_left = 0, top_right = 0;        // the first row of the first face
    std::int32_t bottom_left = 0, bottom_right = 0;  // the row behind the last face
};
constexpr std::size_t kFirstBlock = 8;  // before this picture no button is in sight
constexpr std::array<OpeningBlock, 29> kTurning{{
    {621, 678, 1685, 1712, 3125, 3080}, {607, 670, 1685, 1713, 3126, 3079}, {596, 665, 1685, 1713, 3125, 3079},
    {583, 659, 1685, 1714, 3125, 3078}, {569, 651, 1685, 1714, 3125, 3078}, {556, 644, 1686, 1715, 3123, 3078},
    {543, 637, 1687, 1716, 3122, 3078}, {533, 632, 1688, 1717, 3120, 3078}, {522, 628, 1689, 1718, 3117, 3077},
    {512, 624, 1690, 1719, 3115, 3076}, {503, 619, 1692, 1720, 3112, 3075}, {494, 615, 1694, 1720, 3110, 3075},
    {486, 611, 1695, 1721, 3105, 3075}, {479, 608, 1697, 1722, 3104, 3074}, {472, 604, 1700, 1722, 3101, 3073},
    {465, 600, 1702, 1723, 3098, 3072}, {459, 597, 1705, 1723, 3095, 3071}, {453, 594, 1707, 1724, 3092, 3070},
    {448, 591, 1709, 1724, 3089, 3069}, {443, 588, 1712, 1725, 3085, 3068}, {439, 585, 1715, 1725, 3082, 3067},
    {435, 583, 1718, 1726, 3079, 3066}, {432, 581, 1720, 1726, 3076, 3066}, {429, 579, 1722, 1727, 3073, 3065},
    {427, 577, 1724, 1727, 3070, 3064}, {425, 576, 1726, 1728, 3068, 3063}, {423, 574, 1727, 1728, 3066, 3062},
    {421, 573, 1728, 1729, 3064, 3061}, {420, 572, 1729, 1729, 3062, 3060},
}};
constexpr std::array<std::int32_t, 7> kSliding{419, 417, 416, 415, 414, 414, 414};  // from picture 37 on: flat

OpeningBlock opening_block(std::size_t picture) noexcept {
    const std::size_t n = picture - kFirstBlock;
    if (n < kTurning.size()) {
        return kTurning.at(n);
    }
    const std::size_t s = n - kTurning.size();
    const std::int32_t left = s < kSliding.size() ? kSliding.at(s) : kBlockLeft;
    return {left, left + kBlockWidth, 1730, 1730, 3060, 3060};
}

// The light on the painted buttons at this column: the mean colour of their plain faces in a few columns, as the light
// on the glass runs down it. `before` = what the column at the left had, for places without enough of a face.
Tone light_at(const render::Framebuffer8& picture, const Paints& paints, std::int32_t x, const Tone& before) {
    constexpr std::int32_t kFaceGreen = 68;  // the glass and the letters are darker
    constexpr std::int32_t kTop = 175, kBottom = 306, kBeside = 4, kEnough = 40;
    Tone sum;
    std::int32_t n = 0;
    for (std::int32_t c = std::max(x - kBeside, 0); c <= std::min(x + kBeside, kScreenSize.w - 1); ++c) {
        for (std::int32_t y = kTop; y < kBottom; ++y) {
            if (const Tone t = paints.tone(picture.at({c, y})); t.g >= kFaceGreen) {
                sum = {sum.r + t.r, sum.g + t.g, sum.b + t.b};
                ++n;
            }
        }
    }
    return n < kEnough ? before : Tone{(sum.r + n / 2) / n, (sum.g + n / 2) / n, (sum.b + n / 2) / n};
}

}  // namespace

void put_monitor_buttons(render::Framebuffer8& grown, const render::Framebuffer8& before,
                         const formats::Vga6Palette& palette, const MonitorButtons& buttons,
                         const std::array<MenuLook, kMainMenuRows.size()>& looks, std::size_t opening) {
    if (opening < kFirstBlock || before.size() != kScreenSize || grown.size() != kScreenSize) {
        return;
    }
    // The nine buttons as they stand in the finished menu.
    constexpr std::int32_t kTop = kMainMenuRows.front().y;
    constexpr std::int32_t kRows = kMainMenuRows.back().y + kMainMenuRows.back().height - kTop;
    PixelImage block({kBlockWidth, kRows});
    Paints paints(palette);
    for (std::size_t row = 0; row < buttons.size(); ++row) {
        for (const PixelImage& face : buttons.at(row)) {
            paints.add(face);
        }
        paste(block, buttons.at(row).at(static_cast<std::size_t>(looks.at(row))), {0, kMainMenuRows.at(row).y - kTop});
    }
    const Tone plain = paints.tone(std::max<std::int16_t>(buttons.front().front().at(4, 3), 0));

    const OpeningBlock at = opening_block(opening);
    const std::int64_t high_left = at.bottom_left - at.top_left;
    const std::int64_t high_right = at.bottom_right - at.top_right;
    const std::int32_t wide = at.right - at.left;
    // The column of the block, in 256ths, that is seen at a place between its two sides: the nearer side is larger.
    const auto block_column = [&](std::int64_t place) {  // in 256ths of a pixel from the left side
        const std::int64_t whole = std::int64_t{wide} * 256;
        const std::int64_t far = place * high_right;
        return static_cast<std::int32_t>(std::int64_t{kBlockWidth} * 256 * far / ((whole - place) * high_left + far));
    };
    Tone light = plain;
    for (std::int32_t x = at.left; x < std::min(at.right, kScreenSize.w); ++x) {
        if (opening < kFirstBlock + kTurning.size()) {  // later the monitor is flat and evenly lit
            light = light_at(before, paints, x, light);
        }
        // Rows of the block's faces in this column, in 2560ths.
        const auto between = [&](std::int32_t left, std::int32_t right) {
            return (std::int64_t{left} * wide + std::int64_t{right - left} * (x - at.left)) * 256 / wide;
        };
        const std::int64_t top = between(at.top_left, at.top_right) - std::int64_t{kRowsUp} * 2560;
        const std::int64_t bottom = between(at.bottom_left, at.bottom_right) + std::int64_t{kRowsDown} * 2560;
        for (std::int32_t y = static_cast<std::int32_t>(top / 2560); y <= bottom / 2560 && y < kScreenSize.h; ++y) {
            const std::int64_t down = std::int64_t{y} * 2560 + 1280 - top;
            if (down < 0 || down >= bottom - top) {
                continue;
            }
            const auto v = static_cast<std::int32_t>(1 + down * (kRows - 2) / (bottom - top));
            // The pixel shows a little more than one column of the block: four looks at it.
            Tone sum;
            std::int32_t n = 0;
            for (std::int32_t k = 0; k < 4; ++k) {
                const std::int32_t u = block_column(std::int64_t{x - at.left} * 256 + 32 + 64 * k) / 256;
                if (const std::int16_t c = block.at(u, v); c >= 0) {
                    const Tone t = paints.tone(c);
                    sum = {sum.r + t.r, sum.g + t.g, sum.b + t.b};
                    ++n;
                }
            }
            if (n < 2) {
                continue;  // the round corner of a button
            }
            const auto lit = [n](std::int32_t s, std::int32_t l, std::int32_t p) {
                return std::min(s * l / (n * std::max(p, 1)), std::int32_t{252});
            };
            const Tone c{lit(sum.r, light.r, plain.r), lit(sum.g, light.g, plain.g), lit(sum.b, light.b, plain.b)};
            grown.put({x, y}, static_cast<std::uint8_t>(paints.nearest(c)));
        }
    }
}

// ---- game menu --------------------------------------------------------------------------------------------------

namespace {

constexpr std::int32_t kHalfWider = kGameMenuButtonWider;  // what each half of the panel and each button gets
constexpr std::int32_t kHeldDown = 2;                      // rows a held button is lower
constexpr std::int32_t kWordRows = 13;                     // of the painted words

constexpr std::int32_t kInnerLeft = 23, kInnerRight = 256;  // the panel's columns between its side pipes

// A row of the panel out of the shadow round the volumes: as light as the plain rows near it, each place by the mean of
// the columns around it, so that the lines and plates painted in the row stay.
std::vector<std::int16_t> row_in_the_light(const PixelImage& panel, std::int32_t row, const Paints& paints) {
    constexpr std::int32_t kAround = 12, kLightLine = 250;  // the upright line at the right is lighter by itself
    struct Rows {
        std::int32_t from = 0;
        std::int32_t end = 0;
    };
    constexpr std::array<Rows, 2> kPlainRows{{{132, 140}, {284, 296}}};
    const auto mean = [&](const Rows& rows, std::int32_t x) {
        std::int32_t sum = 0;
        std::int32_t n = 0;
        for (std::int32_t y = rows.from; y < rows.end; ++y) {
            for (std::int32_t k = std::max(kInnerLeft, x - kAround); k < std::min(kLightLine, x + kAround + 1); ++k) {
                sum += brightness(paints.tone(std::max<std::int16_t>(panel.at(k, y), 0)));
                ++n;
            }
        }
        return sum / n;
    };
    std::vector<std::int16_t> out;
    for (std::int32_t x = kInnerLeft; x < kInnerRight; ++x) {
        const std::int16_t own = panel.at(x, row);
        out.push_back(own);
        if (x >= kLightLine || own < 0) {
            continue;
        }
        const std::int32_t plain = (mean(kPlainRows[0], x) * 2 + mean(kPlainRows[1], x) * 3) / 5;
        if (const std::int32_t more = plain - mean({row, row + 1}, x); more > 0) {
            const Tone c = paints.tone(own);
            const auto lit = [more](std::int32_t v) { return std::min(v + more, 252); };
            out.back() = paints.nearest({lit(c.r), lit(c.g), lit(c.b)});
        }
    }
    return out;
}

// The panel with four more rows of buttons in place of the volumes, then wider by columns that stand once more.
PixelImage wide_game_panel(const PixelImage& panel, const Paints& paints) {
    constexpr std::int32_t kSockets = 34, kSocketRows = 90;  // two rows of buttons with their recesses
    constexpr std::int32_t kPlain = 124, kPlainRows = 39, kLowerSockets = 163;  // the plain metal between the groups
    PixelImage high = panel;
    const auto row = [&](std::int32_t to, std::int32_t from) {
        for (std::int32_t x = kInnerLeft; x < kInnerRight; ++x) {
            high.set(x, to, panel.at(x, from));
        }
    };
    for (std::int32_t k = 0; k < 2 * kSocketRows; ++k) {
        row(kLowerSockets + k, kSockets + k % kSocketRows);
    }
    // All plain rows there are above and below the volumes, each once and in its order (#3032). The upright lines of
    // the panel go on behind the volumes, so both parts fit; the rows where they meet lay in the shadow of the volumes.
    constexpr std::int32_t kUpperRows = 22, kLowerPart = 281;  // 124 .. 145, then 281 .. 297
    constexpr std::int32_t kShadowFrom = 142, kShadowEnd = 283;
    for (std::int32_t k = 0; k < kPlainRows; ++k) {
        const std::int32_t from = k < kUpperRows ? kPlain + k : kLowerPart + k - kUpperRows;
        row(kPlain + k, from);
        if (from >= kShadowFrom && from < kShadowEnd) {
            const std::vector<std::int16_t> lit = row_in_the_light(panel, from, paints);
            for (std::size_t x = 0; x < lit.size(); ++x) {
                high.set(kInnerLeft + static_cast<std::int32_t>(x), kPlain + k, lit[x]);
            }
        }
    }
    // Bands of rows, each with the columns that come once more in its left and in its right half.
    struct Band {
        std::int32_t end = 0;  // the row behind it
        std::int32_t left = 0;
        std::int32_t right = 0;
    };
    constexpr std::array<Band, 7> kBands{
        {{8, 45, 204}, {22, 41, 181}, {34, 83, 164}, {124, 85, 175}, {163, 48, 146}, {343, 85, 175}, {356, 68, 196}}};
    constexpr Band kLast{0, 41, 179};
    PixelImage out({panel.size.w + kGameMenuWider, panel.size.h});
    for (std::int32_t y = 0; y < panel.size.h; ++y) {
        const auto found = std::ranges::find_if(kBands, [y](const Band& b) { return y < b.end; });
        const Band& band = found == kBands.end() ? kLast : *found;
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            std::int32_t from = x;
            if (from >= band.left + kHalfWider) {
                from -= kHalfWider;
            }
            if (from >= band.right + kHalfWider) {
                from -= kHalfWider;
            }
            out.set(x, y, high.at(from, y));
        }
    }
    return out;
}

// A player's button with the place of its word.
struct MetalButton {
    PixelImage painted{};
    PixelImage blank{};    // without the word
    PixelImage wide{};     // the same, wider
    std::int32_t top = 0;  // first row of the word
    std::int32_t left = 0, right = 0;
    std::int32_t half_top = 0;  // of our letters
    MenuLook look{};
};
// `model`: 0 .. 5 of the six painted buttons.
MetalButton metal_button(const GameMenuSource& source, std::size_t model, MenuLook look, const Paints& paints) {
    struct Word {
        std::int32_t left = 0, right = 0, top = 0;
    };
    constexpr std::array<Word, 6> kWord{{{13, 77, 7}, {15, 78, 7}, {15, 77, 7}, {15, 77, 7}, {17, 74, 8}, {21, 71, 8}}};
    MetalButton out;
    out.look = look;
    Word word = kWord.at(model);
    if (look == MenuLook::dimmed) {
        out.painted = source.dimmed.at(model < 2 ? 0 : 1);
        word = {15, 78, 7};
    } else {
        out.painted = source.buttons.at(model).at(look == MenuLook::active ? 1 : 0);
    }
    const std::int32_t down = look == MenuLook::active ? kHeldDown : 0;
    out.top = word.top + down;
    out.left = word.left;
    out.right = word.right;
    out.half_top = 2 * out.top + (word.top == 7 ? 4 : 3);
    // Two columns and a row more than the letters take; the tail of the Q hangs below the others.
    out.blank = without_letters(out.painted, {word.left - 3, out.top - 1, word.right - word.left + 9, kWordRows + 2},
                                look, paints);
    constexpr std::int32_t kAgain = 39;  // columns 39 .. 52 of the plain face stand once more
    out.wide = columns_again(out.blank, kAgain, kAgain + kHalfWider);
    return out;
}

// The wider button with our word.
PixelImage lettered(const MetalButton& button, std::string_view word, const Paints& paints, std::int32_t softness) {
    constexpr Tone kDark{0, 12, 0};
    const bool held = button.look == MenuLook::active;
    PixelImage out = button.wide;
    PlacedWord letters = place_menu_word(word, MenuLetters::game_menu, out.size, button.half_top);
    letters.at.x += held ? 1 : 0;
    // Hard letters had light on all sides, soft ones have it at the right and below.
    constexpr std::int32_t kBefore = 7;
    const std::int32_t glow = held ? 10 : button.look == MenuLook::dimmed ? 5 : 20;
    const std::int32_t hard_glow = std::min(glow, 14);
    write_word(out, letters,
               {.body = held ? kHeldLetters : kDark,
                .glow = softened(hard_glow, glow, softness),
                .beside_half = softened(0, glow, softness),
                .around = softened(hard_glow, 0, softness),
                .before = softened(0, kBefore, softness)},
               paints);
    return out;
}

// The wider button with our word in the second lettering (#2978). The light falls from the upper left here, too: what
// is right of a stroke or below it gets lighter, and a part of each stroke lies on the pixel left of it.
PixelImage differently_lettered(const MetalButton& button, std::string_view word, const Paints& paints) {
    constexpr std::int64_t kWhole = 10000;                                                         // all ink
    constexpr std::array<std::int64_t, 11> kStrength{0, 12, 24, 36, 46, 56, 66, 76, 84, 92, 100};  // percent by tenths
    constexpr std::int64_t kOwnPart = 71, kLeftPart = 29;  // percent of a stroke on its own pixel and left of it
    constexpr std::int64_t kSolid = 9550;                  // from here on plain dark
    constexpr Tone kDark{0, 12, 0};
    // Held: from the edge of a letter to its middle.
    constexpr std::array<Tone, 6> kOrange{
        {{136, 112, 84}, {160, 136, 104}, {168, 116, 80}, {192, 136, 92}, {224, 124, 32}, kHeldLetters}};
    constexpr std::int32_t kFew = 2, kSome = 4, kMost = 6;  // tenths of ink beside a pixel of a held button
    const bool held = button.look == MenuLook::active;
    const std::int64_t glow = held ? 9 : button.look == MenuLook::dimmed ? 6 : 29;
    PixelImage out = button.wide;
    PlacedWord letters = place_different_word(word, out.size);
    letters.at = {letters.at.x + (held ? 1 : 0), letters.at.y + (held ? kHeldDown : 0)};
    for (std::int32_t y = 0; y <= letters.size.h; ++y) {
        for (std::int32_t x = -1; x <= letters.size.w; ++x) {
            const render::Point p{letters.at.x + x, letters.at.y + y};
            const std::int32_t own = letters.cover_at(x, y);
            const std::int32_t left = letters.cover_at(x - 1, y);
            const std::int32_t right = letters.cover_at(x + 1, y);
            const std::int32_t lit = std::max(left, letters.cover_at(x, y - 1));
            const std::int16_t under = button.wide.at(p.x, p.y);
            if (std::max({own, right, lit}) == 0 || under < 0) {
                continue;
            }
            const std::int64_t ink = kStrength.at(static_cast<std::size_t>(own)) * kOwnPart + right * 10 * kLeftPart;
            // Ten times the metal's light with the glow on it.
            const std::int64_t metal = std::int64_t{Paints::shown(paints.tone(under).r / 4)} * 10 + glow * lit;
            if (held) {
                if (own > 0) {
                    out.set(p.x, p.y, paints.nearest(kOrange.at(static_cast<std::size_t>((ink + 1000) / 2000))));
                } else if (right >= kMost && left <= kFew) {
                    out.set(p.x, p.y, paints.nearest(kOrange[1]));
                } else if (lit >= kSome) {
                    out.set(p.x, p.y, paints.grey(metal * 100));
                }
            } else if (ink >= kSolid) {
                out.set(p.x, p.y, paints.nearest(kDark));
            } else {
                // The pixel before a stroke gets a little darker still, by 12 percent at most.
                const std::int64_t free = kWhole - ink;
                const std::int64_t shade = kWhole * kWhole - 12 * right * (10 - left) * free;
                out.set(p.x, p.y, paints.grey(metal * free / 100 * shade / (kWhole * kWhole)));
            }
        }
    }
    return out;
}

// The wider button with the painted word: what the word changes on its plain face moves to the middle of the wider one.
PixelImage with_painted_word(const MetalButton& button, const Paints& paints) {
    constexpr std::int32_t kDarkLetter = 62, kPlainMetal = 80, kLetterInk = 70;
    PixelImage out = button.wide;
    const auto tone = [&](const PixelImage& image, std::int32_t x, std::int32_t y) {
        return paints.tone(std::max<std::int16_t>(image.at(x, y), 0));
    };
    const auto orange = [](const Tone& c) { return c.r > c.b + 60; };
    const auto ink = [&](std::int32_t x, std::int32_t y) {
        if (y < button.top || y >= button.top + kWordRows + 3 || x < button.left - 1 || x >= button.right + 5) {
            return false;
        }
        const Tone c = tone(button.painted, x, y);
        const std::int32_t light = brightness(c);
        const std::int32_t metal = brightness(tone(button.blank, x, y));
        if (button.look == MenuLook::dimmed) {
            constexpr std::int32_t kStep = 14;
            return metal - light > kStep;
        }
        return (light < kDarkLetter && metal > kPlainMetal) || orange(c);
    };
    for (std::int32_t y = 0; y < button.painted.size.h; ++y) {
        for (std::int32_t x = button.left - 3; x < button.right + 6; ++x) {
            bool near = false;
            for (std::int32_t j = -1; j <= 1 && !near; ++j) {
                for (std::int32_t i = -1; i <= 1 && !near; ++i) {
                    near = ink(x + i, y + j);
                }
            }
            const Tone a = tone(button.painted, x, y);
            const Tone b = tone(button.blank, x, y);
            const std::int32_t to = x + kHalfWider / 2;
            if (!near || a == b || out.at(to, y) < 0) {
                continue;
            }
            if (brightness(a) < kLetterInk || orange(a)) {
                out.set(to, y, button.painted.at(x, y));
                continue;
            }
            const Tone t = tone(out, to, y);
            const auto add = [](std::int32_t v, std::int32_t m, std::int32_t n) {
                return std::clamp(v + m - n, 0, 252);
            };
            out.set(to, y, paints.nearest({add(t.r, a.r, b.r), add(t.g, a.g, b.g), add(t.b, a.b, b.b)}));
        }
    }
    return out;
}

}  // namespace

GameMenuPictures make_game_menu_pictures(const GameMenuSource& source, const formats::Vga6Palette& palette,
                                         Language language, std::int32_t softness, bool different_text) {
    Paints paints(palette);
    paints.add(source.panel);
    for (const auto& button : source.buttons) {
        paints.add(button[0]);
        paints.add(button[1]);
    }
    paints.add(source.dimmed[0]);
    // The painted button whose face each of the twelve has, and whose word where it is the same.
    constexpr std::array<std::size_t, kGameMenuWords.size()> kModel{0, 1, 2, 3, 4, 5, 2, 0, 4, 5, 4, 5};
    constexpr std::size_t kQuitModel = 3, kNewModel = 2;
    GameMenuPictures out;
    out.panel = wide_game_panel(source.panel, paints);
    for (std::size_t i = 0; i < kGameMenuWords.size(); ++i) {
        const MenuWord word = kGameMenuWords.at(i);
        const bool painted = language == Language::english && (i < 4 || word == MenuWord::back);
        for (std::size_t l = 0; l < kMenuLooks; ++l) {
            const auto look = static_cast<MenuLook>(l);
            const bool has_picture = look != MenuLook::dimmed || word == MenuWord::load || word == MenuWord::new_game;
            if (different_text) {
                const std::size_t model = painted || kModel.at(i) != kQuitModel ? kModel.at(i) : kNewModel;
                out.buttons.at(i).at(l) = differently_lettered(metal_button(source, model, look, paints),
                                                               menu_word(word).in(language), paints);
            } else if (painted && has_picture) {
                out.buttons.at(i).at(l) = with_painted_word(metal_button(source, kModel.at(i), look, paints), paints);
            } else {
                const std::size_t model = kModel.at(i) == kQuitModel ? kNewModel : kModel.at(i);
                out.buttons.at(i).at(l) =
                    lettered(metal_button(source, model, look, paints), menu_word(word).in(language), paints, softness);
            }
        }
        paste(out.panel, out.buttons.at(i).at(static_cast<std::size_t>(MenuLook::plain)), game_menu_button_at(i));
    }
    return out;
}

// ---- options screen ---------------------------------------------------------------------------------------------

namespace {

constexpr std::int32_t kConsoleShorter = 67;  // rows

// The console of the screen for several players: its title plate with another word, then 67 rows less.
PixelImage options_console(const PixelImage& console, std::string_view title, const Paints& paints) {
    PixelImage high = console;
    // The dark plate: two tones, more of the lighter one towards the middle, as it is painted.
    constexpr std::int32_t kPlateLeft = 96, kPlateRight = 387, kPlateTop = 21, kPlateBottom = 39, kPlateMiddle = 241;
    const std::int16_t lighter = paints.nearest({32, 32, 28});
    const std::int16_t darker = paints.nearest({28, 28, 24});
    std::uint32_t seed = 538;
    for (std::int32_t y = kPlateTop; y < kPlateBottom; ++y) {
        for (std::int32_t x = kPlateLeft; x < kPlateRight; ++x) {
            if (x < kPlateLeft - 3 + (kPlateBottom - 1 - y) / 3) {
                continue;  // its slanting edge
            }
            seed = seed * 1103515245U + 12345U;
            const auto dice = static_cast<std::int32_t>((seed >> 16U) % 1000U);
            high.set(x, y, dice < std::max(120, 750 - std::abs(x - kPlateMiddle) * 5) ? lighter : darker);
        }
    }
    constexpr std::int32_t kTitleHalfTop = 43;
    PlacedWord letters = place_menu_word(title, MenuLetters::title, {2 * kPlateMiddle, kPlateBottom}, kTitleHalfTop);
    write_word(high, letters, {.body = {104, 100, 92}}, paints);
    // The field ends in plain dark where the rows meet.
    constexpr std::int32_t kFieldLeft = 44, kFieldRight = 436, kCut = 187;
    const std::int16_t dark = console.at(220, 150);
    for (std::int32_t y = kCut - 4; y < kCut; ++y) {
        for (std::int32_t x = kFieldLeft; x < kFieldRight; ++x) {
            high.set(x, y, dark);
        }
    }
    // The pipes at the sides lose their rows where both ends fit best.
    constexpr std::int32_t kLeftPipe = 28, kRightPipe = 454, kLeftCut = 103, kRightCut = 152;
    PixelImage out({console.size.w, console.size.h - kConsoleShorter});
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            const std::int32_t cut = x < kLeftPipe ? kLeftCut : x < kRightPipe ? kCut : kRightCut;
            out.set(x, y, high.at(x, y < cut ? y : y + kConsoleShorter));
        }
    }
    return out;
}

// A button of the console with our word.
PixelImage console_button(const OptionsSource& source, std::size_t model, std::string_view word, MenuLook look,
                          const Paints& paints, std::int32_t softness) {
    struct Word {
        std::int32_t left = 0, right = 0, top = 0;
    };
    constexpr std::array<Word, 5> kWord{{{41, 112, 6}, {49, 106, 6}, {0, 0, 0}, {42, 108, 6}, {37, 95, 5}}};
    constexpr Tone kDark{16, 12, 12};
    const Word& at = kWord.at(model);
    const PixelImage& painted = source.buttons.at(model).at(static_cast<std::size_t>(look));
    const bool held = look == MenuLook::active;
    PixelImage out = held ? without_word_across(painted, at.left, at.right + 2, at.top - 1, at.top + 15, paints)
                          : without_word(painted, at.left, at.right, at.top, at.top + 14, paints);
    PlacedWord letters = place_menu_word(word, MenuLetters::console, out.size, 2 * at.top + 3 + (held ? 2 : 0));
    letters.at.x += held ? 1 : 0;
    // These painted words have no light beside them.
    constexpr std::int32_t kBefore = 3, kLast = 10, kHardGlow = 3;
    const std::int32_t glow = look == MenuLook::plain ? softened(kHardGlow, 0, softness) : 0;
    write_word(out, letters,
               {.body = held ? kHeldLetters : kDark,
                .glow = glow,
                .around = glow,
                .before = softened(0, kBefore, softness),
                .last = softened(kLetterFull, kLast, softness)},
               paints);
    return out;
}

}  // namespace

OptionsPictures make_options_pictures(const OptionsSource& source, const formats::Vga6Palette& palette,
                                      Language language, std::int32_t softness) {
    Paints paints(palette);
    for (const auto& faces : source.buttons) {
        for (const PixelImage& face : faces) {
            paints.add(face);
        }
    }
    Paints metal(palette);
    metal.add(source.console);
    constexpr std::array<std::size_t, kOptionsWords.size()> kModel{0, 3, 1, 3, 0, 1, 4};
    constexpr std::size_t kCancel = 4;
    OptionsPictures out;
    out.console = options_console(source.console, menu_word(MenuWord::options).in(language), metal);
    for (std::size_t i = 0; i < kOptionsWords.size(); ++i) {
        for (std::size_t l = 0; l < kMenuLooks; ++l) {
            const auto look = static_cast<MenuLook>(l);
            const std::size_t model = kModel.at(i);
            if (model == kCancel && (language == Language::english || look == MenuLook::dimmed)) {
                out.buttons.at(i).at(l) = source.buttons.at(model).at(look == MenuLook::active ? 1 : 0);
                continue;
            }
            out.buttons.at(i).at(l) =
                console_button(source, model, menu_word(kOptionsWords.at(i)).in(language), look, paints, softness);
        }
    }
    return out;
}

}  // namespace openmoo2::ui
