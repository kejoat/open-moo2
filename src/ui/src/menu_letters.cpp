// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The words, the letters and the places of the Remake's menus. Whole numbers only: a pixel has 800 units and is looked
// at in 8 x 8 points.
#include "openmoo2/ui/menu_letters.hpp"

#include <algorithm>
#include <utility>

namespace openmoo2::ui {
namespace {

// ---- the words --------------------------------------------------------------------------------------------------

struct WordRow {
    MenuWord word{};
    Bilingual text{};
    Bilingual about{};
};
constexpr std::array<WordRow, kMenuWords> kWords{{
    {MenuWord::continue_game, {"CONTINUE", "FORTSETZEN"}, {}},
    {MenuWord::load_game, {"LOAD GAME", "SPIEL LADEN"}, {}},
    {MenuWord::new_game, {"NEW GAME", "NEUES SPIEL"}, {}},
    {MenuWord::campaign,
     {"CAMPAIGN", "KAMPAGNE"},
     {"Maps with a story and goals of their own, one after the other.",
      "Karten mit eigener Geschichte und eigenen Zielen, eine nach der anderen."}},
    {MenuWord::multi_player, {"MULTIPLAYER", "MEHRSPIELER"}, {}},
    {MenuWord::options,
     {"OPTIONS", "OPTIONEN"},
     {"Graphics, sound, gameplay, controls, interface and accessibility.",
      "Grafik, Audio, Spiel, Steuerung, Anzeige und Barrierefreiheit."}},
    {MenuWord::mods,
     {"MODS", "MODS"},
     {"Changes to the game made by players: switch them on for the next new game.",
      "Änderungen am Spiel von anderen Spielern: schalte sie für das nächste neue Spiel ein."}},
    {MenuWord::hall_of_fame, {"HALL OF FAME", "RUHMESHALLE"}, {}},
    {MenuWord::quit_game, {"QUIT GAME", "BEENDEN"}, {}},
    {MenuWord::save, {"SAVE GAME", "SPEICHERN"}, {}},
    {MenuWord::load, {"LOAD GAME", "LADEN"}, {}},
    {MenuWord::graphics, {"GRAPHICS", "GRAFIK"}, {}},
    {MenuWord::sound, {"SOUND", "AUDIO"}, {}},
    {MenuWord::gameplay, {"GAMEPLAY", "SPIEL"}, {}},
    {MenuWord::controls, {"CONTROLS", "STEUERUNG"}, {}},
    {MenuWord::interface_word, {"INTERFACE", "ANZEIGE"}, {}},
    {MenuWord::accessibility, {"ACCESSIBILITY", "BARRIEREFREI"}, {}},
    {MenuWord::back, {"RETURN", "ZURÜCK"}, {}},
    {MenuWord::cancel, {"CANCEL", "ABBRECHEN"}, {}},
}};

// ---- measures ---------------------------------------------------------------------------------------------------

constexpr std::int32_t kPixel = 800;              // units
constexpr std::int32_t kPoints = 8;               // points a pixel is looked at in, across and down
constexpr std::int32_t kStep = kPixel / kPoints;  // units from point to point
constexpr std::int32_t kRowsAbove = 3;            // rows over the capitals, for the dots of umlauts
constexpr std::string_view kDrawn = "ABCDEFGHIJKLMNOPQRSTUVWXYZ-";

// Hundredths of a pixel in units.
constexpr std::int32_t px(std::int32_t hundredths) noexcept {
    return hundredths * kPixel / 100;
}

// The hole of a small A (#2344): its right side is upright and stands on whole pixels, so that it stays plain metal at
// real size. Hundredths of a pixel from the letter's upper left corner.
struct Hole {
    std::int32_t top = 0;   // row where it begins ...
    std::int32_t end = 0;   // ... and where the bar does; 0 = the hole is what the strokes leave
    std::int32_t bar = 0;   // end of the bar
    std::int32_t tip = 0;   // left side at the top ...
    std::int32_t left = 0;  // ... and at the bar
    std::int32_t right = 0;
};

// The measures of one kind of letters, in hundredths of a pixel.
struct Measures {
    std::int32_t height = 1000;
    std::int32_t stem = 300;                          // thick strokes, on the left
    std::int32_t thin = 200;                          // thin ones, on the right
    std::int32_t bar = 140;                           // level ones
    std::int32_t radius = 120;                        // of a round corner
    std::int32_t gap = 100;                           // between two upright strokes of neighbours
    std::int32_t space = 500;                         // of a space
    std::int32_t spine = 260;                         // the thick middle of S
    std::int32_t slant = 360;                         // the slanting stroke of N, across
    std::int32_t bowl = 0;                            // what the right stroke of U is wider than a thin one
    Hole hole{};                                      // small letters only
    std::array<std::int32_t, kDrawn.size()> width{};  // of A to Z and the hyphen
};
// Main menu: the narrow letters of its two long words and the wide ones of the others.
constexpr Measures kNarrow{.height = 1140,
                           .stem = 400,
                           .thin = 145,
                           .radius = 200,
                           .gap = 160,
                           .space = 800,
                           .spine = 270,
                           .slant = 512,
                           .bowl = 50,
                           //         A     B     C     D     E    F    G     H     I    J    K     L    M     N
                           .width = {1240, 1100, 1100, 1180, 940, 900, 1190, 1190, 440, 900, 1200, 900, 1440, 1260,
                                     // O   P     Q     R     S     T     U     V     W     X     Y     Z     -
                                     1190, 1140, 1190, 1140, 1040, 1040, 1140, 1200, 1700, 1200, 1190, 1000, 500}};
constexpr Measures kWide{.height = 1000,
                         .stem = 490,
                         .thin = 185,
                         .radius = 200,
                         .gap = 270,
                         .space = 800,
                         .spine = 270,
                         .slant = 627,
                         .bowl = 50,
                         .width = {1400, 1340, 1340, 1340, 1140, 1080, 1340, 1390, 540,  1080, 1440, 1040, 1740, 1500,
                                   1390, 1340, 1390, 1340, 1240, 1240, 1390, 1400, 2000, 1400, 1400, 1200, 600}};
constexpr Measures kMenu{.height = 950,
                         .stem = 210,
                         .thin = 120,
                         .radius = 110,
                         .gap = 105,
                         .space = 440,
                         .spine = 250,
                         .slant = 252,
                         .bowl = 60,
                         .hole = {.top = 250, .end = 640, .bar = 770, .tip = 300, .left = 200, .right = 400},
                         .width = {700, 600, 600, 600, 500, 500, 600, 600, 200,  500, 600, 500, 900, 600,
                                   600, 600, 600, 600, 600, 600, 600, 700, 1000, 600, 600, 600, 300}};
constexpr Measures kConsole{.height = 1000,
                            .stem = 300,
                            .thin = 200,
                            .bar = 150,
                            .radius = 120,
                            .gap = 100,
                            .space = 550,
                            .spine = 260,
                            .slant = 360,
                            .hole = {.top = 250, .end = 650, .bar = 790, .tip = 400, .left = 300, .right = 500},
                            .width = {800, 800, 800, 800, 700, 700, 800, 800, 300,  700, 900, 700, 1100, 900,
                                      800, 800, 900, 800, 800, 800, 800, 800, 1200, 800, 800, 800, 400}};
constexpr Measures kTitle{.height = 1700,
                          .stem = 450,
                          .thin = 250,
                          .bar = 275,
                          .radius = 175,
                          .gap = 200,
                          .space = 650,
                          .spine = 460,
                          .slant = 540,
                          .width = {1300, 1150, 1100, 1150, 1000, 950,  1125, 1150, 450,  900,  1200, 950,  1500, 1250,
                                    1125, 1125, 1200, 1150, 1100, 1050, 1150, 1250, 1800, 1250, 1250, 1050, 500}};

// Between two neighbours: slanting and open letters come closer until their outlines are on the average as far apart as
// two upright strokes; a row counts for at most this much more than the gap, and nowhere do they come nearer than this.
constexpr std::int32_t kOpenRow = 100;      // hundredths of a pixel
constexpr std::int32_t kNearest = 80;       // percent of the gap
constexpr std::int32_t kNeighbourRows = 4;  // points up and down that count for the nearest place

// The main menu's words: painted ones are 127 columns wide. One nearly as wide gets this width, a longer one narrower
// letters, a short one stays short.
constexpr std::int32_t kMonitorRoom = 127;
constexpr std::int32_t kMonitorFill = 110;

// The nearest place of a grid.
constexpr std::int32_t on_grid(std::int32_t units, std::int32_t grid) noexcept {
    return (units + grid / 2) / grid * grid;
}

// ---- a letter ---------------------------------------------------------------------------------------------------

// The points of one letter, with the few strokes all letters are made of. Everything in units.
class Pen {
public:
    Pen(std::int32_t w, std::int32_t h)
        : w_(w),
          h_(h),
          across_((w + kStep - 1) / kStep),
          down_((h + kStep - 1) / kStep),
          points_(static_cast<std::size_t>(across_) * static_cast<std::size_t>(down_), 0) {}
    [[nodiscard]] std::int32_t w() const noexcept { return w_; }
    [[nodiscard]] std::int32_t h() const noexcept { return h_; }
    [[nodiscard]] std::int32_t across() const noexcept { return across_; }
    [[nodiscard]] std::int32_t down() const noexcept { return down_; }
    [[nodiscard]] bool at(std::int32_t i, std::int32_t j) const { return points_[index(i, j)] != 0; }

    // From row y0 to y1: between a0 and a1 at the top, b0 and b1 at the bottom. `on` = false takes it away.
    void slope(std::int32_t y0, std::int32_t y1, std::int32_t a0, std::int32_t a1, std::int32_t b0, std::int32_t b1,
               bool on = true) {
        for (std::int32_t j = 0; j < down_; ++j) {
            const std::int32_t y = j * kStep + kStep / 2;
            if (y < y0 || y >= y1) {
                continue;
            }
            const auto between = [&](std::int32_t a, std::int32_t b) {
                return a + static_cast<std::int32_t>(std::int64_t{b - a} * (y - y0) / (y1 - y0));
            };
            const std::int32_t left = between(a0, b0);
            const std::int32_t right = between(a1, b1);
            for (std::int32_t i = 0; i < across_; ++i) {
                const std::int32_t x = i * kStep + kStep / 2;
                if (x >= left && x < right) {
                    points_[index(i, j)] = on ? 1 : 0;
                }
            }
        }
    }
    void box(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) { slope(y0, y1, x0, x1, x0, x1); }
    void clear(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) {
        slope(y0, y1, x0, x1, x0, x1, false);
    }
    // Takes the outside of a round corner at (x, y) away; dx, dy point into the letter.
    void corner(std::int32_t x, std::int32_t y, std::int32_t dx, std::int32_t dy, std::int32_t r) {
        for (std::int32_t j = 0; j < down_; ++j) {
            for (std::int32_t i = 0; i < across_; ++i) {
                const std::int64_t a = std::int64_t{i * kStep + kStep / 2 - x} * dx;
                const std::int64_t b = std::int64_t{j * kStep + kStep / 2 - y} * dy;
                if (a >= 0 && b >= 0 && a < r && b < r && (r - a) * (r - a) + (r - b) * (r - b) > std::int64_t{r} * r) {
                    points_[index(i, j)] = 0;
                }
            }
        }
    }
    // Empty points before the first and behind the last one of a row; nullopt = an empty row.
    struct Sides {
        std::int32_t left = 0;
        std::int32_t right = 0;
    };
    [[nodiscard]] std::optional<Sides> sides(std::int32_t j) const {
        std::int32_t first = 0;
        while (first < across_ && !at(first, j)) {
            ++first;
        }
        if (first == across_) {
            return std::nullopt;
        }
        std::int32_t last = across_ - 1;
        while (!at(last, j)) {
            --last;
        }
        return Sides{first, across_ - 1 - last};
    }

private:
    [[nodiscard]] std::size_t index(std::int32_t i, std::int32_t j) const noexcept {
        return static_cast<std::size_t>(j) * static_cast<std::size_t>(across_) + static_cast<std::size_t>(i);
    }
    std::int32_t w_;
    std::int32_t h_;
    std::int32_t across_;
    std::int32_t down_;
    std::vector<std::uint8_t> points_;
};

// The strokes of a letter in units.
struct Strokes {
    std::int32_t w = 0, h = 0;  // the letter
    std::int32_t s = 0;         // stem
    std::int32_t t = 0;         // thin stroke
    std::int32_t b = 0;         // bar
    std::int32_t r = 0;         // corner
    std::int32_t mid = 0;       // top of the middle bar
    std::int32_t spine = 0;
    std::int32_t slant = 0;
    std::int32_t bowl = 0;
    Hole hole{};  // hundredths
};

// A box with an empty inside, down to row `end`.
void ring(Pen& p, const Strokes& m, std::int32_t end, std::int32_t right) {
    p.box(0, 0, m.w, end);
    p.clear(m.s, m.b, m.w - right, end - m.b);
}
void round_left(Pen& p, const Strokes& m) {
    p.corner(0, 0, 1, 1, m.r);
    p.corner(0, m.h, 1, -1, m.r);
}
void round_right(Pen& p, const Strokes& m, std::int32_t r) {
    p.corner(m.w, 0, -1, 1, r);
    p.corner(m.w, m.h, -1, -1, r);
}
// The small hook at the end of an upper bar (C, G, S).
void hook(Pen& p, const Strokes& m) {
    p.box(m.w - px(110), m.b, m.w, m.b + px(45));
}

// Letters A to M.
void draw_first(Pen& p, char c, const Strokes& m) {
    [[maybe_unused]] const auto [w, h, s, t, b, r, mid, spine, slant, bowl, hole] = m;
    switch (c) {
        case 'A': {
            const std::int32_t top = w * 36 / 100;
            const std::int32_t thick = s * 98 / 100;
            const std::int32_t y = h * 63 / 100;
            p.slope(0, h, top, top + t, 0, t);
            p.slope(0, h, top + px(20), top + thick, w - thick, w);
            if (hole.end > 0) {
                // Filled down to the end of the bar, then the hole is cut out.
                const std::int32_t bar = px(hole.bar);
                const auto leg = [&](std::int32_t from, std::int32_t to) {
                    return from + static_cast<std::int32_t>(std::int64_t{to - from} * bar / h);
                };
                p.slope(0, bar, top + t / 2, top + thick - px(20), leg(top, 0) + t / 2, leg(top + thick, w) - px(20));
                p.slope(px(hole.top), px(hole.end), px(hole.tip), px(hole.right), px(hole.left), px(hole.right), false);
                break;
            }
            p.box(static_cast<std::int32_t>(std::int64_t{top} * (h - y) / h) + t / 2, y, w - thick * 8 / 10,
                  y + b * 85 / 100);
            break;
        }
        case 'B': {
            const std::int32_t upper = w - px(60);  // the upper half is a little narrower
            p.box(0, 0, upper, mid + b);
            p.box(0, mid, w, h);
            // The holes of small letters end on whole pixels.
            const std::int32_t grid = hole.end > 0 ? kPixel : 1;
            p.clear(on_grid(s, grid), b, on_grid(upper - s * 9 / 10, grid), mid);
            p.clear(on_grid(s, grid), mid + b, on_grid(w - s, grid), h - b);
            p.corner(upper, 0, -1, 1, r);
            p.corner(w, h, -1, -1, r);
            p.corner(w, mid, -1, 1, r * 7 / 10);
            p.clear(upper - px(80), mid - px(25), w, mid + px(35));
            break;
        }
        case 'C':
            ring(p, m, h, s);
            p.clear(w - s, b, w, h - b);
            hook(p, m);
            p.box(w - px(110), h - b - px(45), w, h - b);
            round_left(p, m);
            break;
        case 'D':
            ring(p, m, h, s);
            round_right(p, m, r * 12 / 10);
            break;
        case 'E':
            p.box(0, h - b, w, h);
            [[fallthrough]];
        case 'F':
            p.box(0, 0, s, h);
            p.box(0, 0, w, b);
            p.box(0, mid, w - px(c == 'E' ? 70 : 120), mid + b);
            break;
        case 'G':
            ring(p, m, h, s);
            p.clear(w - s, b, w, mid);
            hook(p, m);
            p.box(w / 2, mid, w, mid + b);
            round_left(p, m);
            break;
        case 'H':
            p.box(0, 0, s, h);
            p.box(w - s, 0, w, h);
            p.box(0, mid, w, mid + b);
            break;
        case 'I':
            p.box(0, 0, w, h);
            break;
        case 'J':
            p.box(w - s, 0, w, h);
            p.box(0, h - b, w, h);
            p.box(0, h - b - px(100), t, h);
            p.corner(0, h, 1, -1, r);
            p.corner(w, h, -1, -1, r);
            break;
        case 'K':
            p.box(0, 0, s, h);
            p.slope(0, mid + b, w - t - px(160), w - px(80), s - px(60), s + t + px(40));
            p.slope(mid - px(20), h, s + px(20), s + px(20) + s * 95 / 100, w - s, w);
            break;
        case 'L':
            p.box(0, 0, s, h);
            p.box(0, h - b, w, h);
            break;
        case 'M': {
            const std::int32_t valley = w * 42 / 100;
            p.box(0, 0, t * 85 / 100, h);
            p.box(w - s, 0, w, h);
            p.slope(0, h, px(20), s + px(60), valley - s * 42 / 100, valley + s * 42 / 100);
            p.slope(0, h, w - s - px(120), w - s + px(60), valley + s / 10, valley + s * 42 / 100);
            break;
        }
        default:
            break;
    }
}

// Letters N to Z and the hyphen.
void draw_last(Pen& p, char c, const Strokes& m) {
    [[maybe_unused]] const auto [w, h, s, t, b, r, mid, spine, slant, bowl, hole] = m;
    switch (c) {
        case 'N':
            p.box(0, 0, t, h);
            p.box(w - t, 0, w, h);
            p.slope(0, h, t * 6 / 10, t * 6 / 10 + slant, w - slant, w);
            break;
        case 'O':
        case 'Q':
            ring(p, m, h, s);
            round_left(p, m);
            round_right(p, m, r);
            if (c == 'Q') {
                p.slope(h * 66 / 100, h, w / 2 - px(60), w / 2 - px(60) + slant, w - slant, w);
            }
            break;
        case 'P': {
            const std::int32_t end = mid + b + px(50);
            ring(p, m, end, s * 86 / 100);
            p.corner(w, 0, -1, 1, r);
            p.corner(w, end, -1, -1, r);
            p.box(0, 0, s, h);
            break;
        }
        case 'R': {
            const std::int32_t end = mid + b;
            ring(p, m, end, s * 86 / 100);
            p.corner(w, 0, -1, 1, r);
            p.corner(w, end, -1, -1, r * 8 / 10);
            p.box(0, 0, s, h);
            p.slope(mid + px(20), h, w - s - px(130), w - px(120), w - s, w);
            break;
        }
        case 'S': {
            const std::int32_t y = (h - spine) / 2;
            p.box(0, 0, w, h);
            p.clear(s, b, w, y);
            p.clear(0, y + spine, w - s, h - b);
            p.corner(0, 0, 1, 1, r);
            p.corner(w, h, -1, -1, r);
            p.slope(h / 2 - px(10), y + spine, 0, 0, 0, s * 3 / 4, false);
            p.slope(y, h / 2 + px(10), w - s * 3 / 4, w, w, w, false);
            hook(p, m);
            p.box(0, h - b - px(45), px(110), h - b);
            break;
        }
        case 'T': {
            const std::int32_t x = (w - s) / 2;
            p.box(0, 0, w, b);
            p.box(x, 0, x + s, h);
            break;
        }
        case 'U':
            p.box(0, 0, w, h);
            p.clear(s, 0, w - t - bowl, h - b);
            p.corner(0, h, 1, -1, r);
            p.corner(w, h, -1, -1, r * 6 / 10);
            break;
        case 'V': {
            const std::int32_t tip = w * 6 / 10;
            p.slope(0, h, 0, s, tip - s * 55 / 100, tip + s * 4 / 10);
            p.slope(0, h, w - t, w, tip, tip + t * 6 / 10);
            break;
        }
        case 'W': {
            const std::int32_t one = w * 29 / 100;
            const std::int32_t two = w * 71 / 100;
            const std::int32_t peak = w * 52 / 100;
            p.slope(0, h, 0, s, one - s * 45 / 100, one + s * 45 / 100);
            p.slope(0, h, peak - t / 2, peak + t / 2, one + s / 10, one + s * 45 / 100);
            p.slope(0, h, peak - s * 55 / 100, peak + s * 45 / 100, two - s * 45 / 100, two + s * 45 / 100);
            p.slope(0, h, w - t, w, two + s / 10, two + s * 45 / 100);
            break;
        }
        case 'X':
            p.slope(0, h, 0, slant, w - slant, w);
            p.slope(0, h, w - t - px(50), w - px(50), px(40), t + px(40));
            break;
        case 'Y': {
            const std::int32_t x = (w - s) / 2;
            p.slope(0, mid + b / 2, 0, s, x, x + s);
            p.slope(0, mid + b / 2, w - t, w, x + s * 3 / 4, x + s);
            p.box(x, mid + b * 4 / 10, x + s, h);
            break;
        }
        case 'Z':
            p.box(0, 0, w, b);
            p.box(0, h - b, w, h);
            p.slope(b / 2, h - b / 2, w - slant, w, 0, slant);
            break;
        case '-':
            p.box(0, mid, w, mid + b);
            break;
        default:
            break;
    }
}

// ---- a word -----------------------------------------------------------------------------------------------------

struct Letter {
    char c = '\0';  // '\0' = no drawing for it
    bool dots = false;
};

// The letters of a UTF-8 word.
std::vector<Letter> letters_of(std::string_view utf8) {
    std::vector<Letter> out;
    for (std::size_t i = 0; i < utf8.size(); ++i) {
        const char c = utf8[i];
        if (c == ' ' || kDrawn.find(c) != std::string_view::npos) {
            out.push_back({c, false});
        } else if (static_cast<unsigned char>(c) == 0xC3U && i + 1 < utf8.size()) {
            const auto second = static_cast<unsigned char>(utf8[++i]);
            out.push_back({second == 0x84U ? 'A' : second == 0x96U ? 'O' : second == 0x9CU ? 'U' : '\0', true});
        } else {
            out.push_back({'\0', false});
        }
    }
    return out;
}

// The measures of a word: those of its letters (`k` thousandths of the way from `a` to `b`), placed on whole or half
// pixels.
struct Style {
    Measures m{};
    std::int32_t grid = kPixel;
};
Measures between(const Measures& a, const Measures& b, std::int32_t k) noexcept {
    const auto mix = [k](std::int32_t x, std::int32_t y) { return x + (y - x) * k / 1000; };
    Measures out{.height = mix(a.height, b.height),
                 .stem = mix(a.stem, b.stem),
                 .thin = mix(a.thin, b.thin),
                 .bar = mix(a.bar, b.bar),
                 .radius = mix(a.radius, b.radius),
                 .gap = mix(a.gap, b.gap),
                 .space = mix(a.space, b.space),
                 .spine = mix(a.spine, b.spine),
                 .slant = mix(a.slant, b.slant),
                 .bowl = mix(a.bowl, b.bowl)};
    for (std::size_t i = 0; i < out.width.size(); ++i) {
        out.width[i] = mix(a.width[i], b.width[i]);
    }
    return out;
}
// Wider than the wide letters: the strokes stay, only the letters and the gaps grow.
Measures wider(const Measures& wide, const Measures& narrow, std::int32_t k) noexcept {
    Measures out = wide;
    const Measures more = between(narrow, wide, k);
    out.width = more.width;
    out.width[kDrawn.find('I')] = wide.width[kDrawn.find('I')];
    out.gap = wide.gap + (more.gap - wide.gap) / 2;
    return out;
}

Pen draw_letter(char c, const Style& style) {
    const Measures& m = style.m;
    const std::int32_t h = px(m.height);
    const Strokes s{.w = on_grid(px(m.width[kDrawn.find(c)]), style.grid),
                    .h = h,
                    .s = px(m.stem),
                    .t = px(m.thin),
                    .b = px(m.bar),
                    .r = px(m.radius),
                    .mid = h * 47 / 100,
                    .spine = px(m.spine),
                    .slant = px(m.slant),
                    .bowl = px(m.bowl),
                    .hole = m.hole};
    Pen pen(s.w, s.h);
    if (c <= 'M' && c >= 'A') {
        draw_first(pen, c, s);
    } else {
        draw_last(pen, c, s);
    }
    return pen;
}

// How far the left edge of `right` stands behind the right edge of `left`.
std::int32_t distance(const Pen& left, const Pen& right, std::int32_t gap) {
    const std::int32_t cap = gap + px(kOpenRow);
    const std::int32_t rows = left.down();
    std::vector<std::optional<Pen::Sides>> a;
    std::vector<std::optional<Pen::Sides>> b;
    for (std::int32_t j = 0; j < rows; ++j) {
        a.push_back(left.sides(j));
        b.push_back(right.sides(j));
    }
    // What is free between the two outlines while the letters touch: in each row, and the least of all near rows.
    constexpr std::int32_t kFar = 1'000'000;
    std::vector<std::int32_t> free(static_cast<std::size_t>(rows), kFar);
    std::int32_t least = kFar;
    for (std::int32_t j = 0; j < rows; ++j) {
        const auto& from = a[static_cast<std::size_t>(j)];
        for (std::int32_t k = std::max(j - kNeighbourRows, 0); from && k <= std::min(j + kNeighbourRows, rows - 1);
             ++k) {
            if (const auto& to = b[static_cast<std::size_t>(k)]) {
                const std::int32_t between_them = (from->right + to->left) * kStep;
                least = std::min(least, between_them);
                if (k == j) {
                    free[static_cast<std::size_t>(j)] = between_them;
                }
            }
        }
    }
    const std::int32_t stop = gap * kNearest / 100 - least;
    const auto enough = [&](std::int32_t e) {
        std::int64_t sum = 0;
        for (const std::int32_t f : free) {
            sum += std::min(f + e, cap);
        }
        return sum >= std::int64_t{gap} * rows;
    };
    std::int32_t out = gap;
    while (out >= stop && enough(out - kStep)) {
        out -= kStep;
    }
    return std::max(out, stop);
}

// A word laid out: every letter with its left edge, and the width of all.
struct Line {
    struct Part {
        std::int32_t x = 0;
        Pen pen;
        bool dots = false;
    };
    std::vector<Part> parts{};
    std::int32_t width = 0;
};
Line lay_out(const std::vector<Letter>& word, const Style& style) {
    Line out;
    bool after_letter = false;
    for (const Letter& letter : word) {
        if (letter.c == ' ' || letter.c == '\0') {
            out.width += px(style.m.space);
            after_letter = false;
            continue;
        }
        Pen pen = draw_letter(letter.c, style);
        if (after_letter) {
            // Rounded down for a negative distance too: letters that overlap.
            const std::int32_t e = distance(out.parts.back().pen, pen, px(style.m.gap)) + style.grid / 2;
            out.width += (e >= 0 ? e / style.grid : -((-e + style.grid - 1) / style.grid)) * style.grid;
        }
        const std::int32_t x = out.width;
        out.width += pen.w();
        out.parts.push_back({x, std::move(pen), letter.dots});
        after_letter = true;
    }
    return out;
}

// The word in the letters of its kind, narrower or wider where the kind asks for it.
struct Fitted {
    Line line{};
    std::int32_t height = 0;  // units
    std::int32_t grid = kPixel;
};
Fitted fit(const std::vector<Letter>& word, MenuLetters letters) {
    if (letters == MenuLetters::monitor) {
        Style style{kWide, kPixel / 2};
        Line line = lay_out(word, style);
        if (line.width > kMonitorRoom * kPixel) {
            constexpr std::int32_t kNarrowest = -450, kLess = 20;
            for (std::int32_t k = 1000 - kLess; line.width > kMonitorRoom * kPixel && k >= kNarrowest; k -= kLess) {
                style.m = between(kNarrow, kWide, k);
                line = lay_out(word, style);
            }
        } else if (line.width >= kMonitorFill * kPixel) {
            constexpr std::int32_t kWidest = 1500, kMore = 20;
            for (std::int32_t k = 1000 + kMore; line.width < kMonitorRoom * kPixel && k <= kWidest; k += kMore) {
                const Style next{wider(kWide, kNarrow, k), kPixel / 2};
                Line longer = lay_out(word, next);
                if (longer.width > kMonitorRoom * kPixel) {
                    break;
                }
                style = next;
                line = std::move(longer);
            }
        }
        return {std::move(line), px(style.m.height), style.grid};
    }
    const Measures& own = letters == MenuLetters::game_menu ? kMenu
                          : letters == MenuLetters::console ? kConsole
                                                            : kTitle;
    Style style{own, kPixel};
    Line line = lay_out(word, style);
    // None of our words needs this; a longer one of another language gets narrower letters, without the measured hole.
    for (std::int32_t percent = 95; line.width > menu_word_room(letters) * kPixel && percent >= 60; percent -= 5) {
        for (std::size_t i = 0; i < own.width.size(); ++i) {
            style.m.width[i] = std::max(own.width[i] * percent / 100, own.stem);
        }
        style.m.hole = {};
        style.grid = kPixel / 2;
        line = lay_out(word, style);
    }
    return {std::move(line), px(style.m.height), style.grid};
}

}  // namespace

// ---- what the menus ask for -------------------------------------------------------------------------------------

Bilingual menu_word(MenuWord word) noexcept {
    return kWords.at(static_cast<std::size_t>(word)).text;
}

std::optional<SettingsPage> menu_page(MenuWord word) noexcept {
    switch (word) {
        case MenuWord::graphics:
            return SettingsPage::graphics;
        case MenuWord::sound:
            return SettingsPage::sound;
        case MenuWord::gameplay:
            return SettingsPage::gameplay;
        case MenuWord::controls:
            return SettingsPage::controls;
        case MenuWord::interface_word:
            return SettingsPage::interface_page;
        case MenuWord::accessibility:
            return SettingsPage::accessibility;
        default:
            return std::nullopt;
    }
}

Bilingual menu_word_about(MenuWord word) noexcept {
    const auto page = menu_page(word);
    return page ? settings_page_info(*page).about : kWords.at(static_cast<std::size_t>(word)).about;
}

Bilingual menu_word_title(MenuWord word) noexcept {
    const auto page = menu_page(word);
    return page ? settings_page_info(*page).title : menu_word(word);
}

render::Point game_menu_button_at(std::size_t index) noexcept {
    constexpr std::array<std::int32_t, 2> kX{40, 161};
    constexpr std::array<std::int32_t, 6> kY{43, 88, 172, 217, 262, 307};
    return {kX.at(index % 2), kY.at(index / 2)};
}

render::Point options_button_at(std::size_t index) noexcept {
    constexpr std::array<render::Point, 7> kAt{
        {{59, 91}, {269, 91}, {59, 122}, {269, 122}, {59, 155}, {269, 155}, {176, 219}}};
    return kAt.at(index);
}

bool can_letter_menu(std::string_view utf8) noexcept {
    return std::ranges::none_of(letters_of(utf8), [](const Letter& l) { return l.c == '\0'; });
}

std::int32_t menu_word_room(MenuLetters letters) noexcept {
    switch (letters) {
        case MenuLetters::monitor:
            return kMonitorRoom;
        case MenuLetters::game_menu:
            return 81;
        case MenuLetters::console:
            return 118;
        case MenuLetters::title:
            return 280;
    }
    return 0;
}

PlacedWord place_menu_word(std::string_view utf8, MenuLetters letters, render::Size button,
                           std::optional<std::int32_t> half_top) {
    const Fitted word = fit(letters_of(utf8), letters);
    // The middle, on the grid the letters stand on.
    std::int32_t x = (button.w * kPixel - word.line.width) / 2;
    x = (x + word.grid / 2) / word.grid * word.grid;
    std::int32_t y = 0;
    if (half_top) {
        y = *half_top * kPixel / 2;
    } else {
        y = button.h * kPixel / 2 - word.height / 2;
        if (button.h % 2 == 0) {
            y = y / kPixel * kPixel;  // on whole rows, as the painted words of these buttons
        }
    }
    PlacedWord out;
    out.at = {x / kPixel, y / kPixel - kRowsAbove};
    const std::int32_t in_x = x % kPixel;
    const std::int32_t in_y = y % kPixel + kRowsAbove * kPixel;
    out.size = {(word.line.width + in_x + kPixel - 1) / kPixel, (word.height + in_y + kPixel - 1) / kPixel};
    out.width = (word.line.width + kPixel - 1) / kPixel;
    // The points of every pixel are counted, then 64 become kLetterFull.
    std::vector<std::int32_t> count(static_cast<std::size_t>(out.size.w) * static_cast<std::size_t>(out.size.h), 0);
    const auto add = [&](std::int32_t i, std::int32_t j) {
        const std::int32_t cx = i / kPoints;
        const std::int32_t cy = j / kPoints;
        if (i >= 0 && j >= 0 && cx < out.size.w && cy < out.size.h) {
            ++count[static_cast<std::size_t>(cy) * static_cast<std::size_t>(out.size.w) + static_cast<std::size_t>(cx)];
        }
    };
    for (const Line::Part& part : word.line.parts) {
        const std::int32_t left = (part.x + in_x) / kStep;
        const std::int32_t top = in_y / kStep;
        for (std::int32_t j = 0; j < part.pen.down(); ++j) {
            for (std::int32_t i = 0; i < part.pen.across(); ++i) {
                if (part.pen.at(i, j)) {
                    add(left + i, top + j);
                }
            }
        }
        if (part.dots) {
            // Two dots, 1.7 wide and 1.5 high, a pixel above the letter.
            const std::int32_t middle = part.pen.w() / 2;
            for (const std::int32_t from : {middle - px(240), middle + px(70)}) {
                for (std::int32_t j = top - 21; j < top - 9; ++j) {
                    for (std::int32_t i = from / kStep; i < (from + px(170)) / kStep; ++i) {
                        add(left + i, j);
                    }
                }
            }
        }
    }
    out.cover.reserve(count.size());
    for (const std::int32_t n : count) {
        out.cover.push_back(static_cast<std::uint8_t>(std::min((n + 2) / 4, std::int32_t{kLetterFull})));
    }
    return out;
}

}  // namespace openmoo2::ui
