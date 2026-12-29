// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The broad letters of our lettering (#1439): the names on the buttons of the race choice and the title above them.
// Heavy upright strokes, flat bars, slightly round corners; the capitals are those of lettering.cpp in other measures.
// Our own drawing from measures (height, stroke, width); no shape is taken from the game's pictures.
#include <algorithm>
#include <string_view>

#include "letter_pen.hpp"

namespace openmoo2::ui::letters {

std::int32_t broad_extra_width(char c) {
    switch (c) {
        case 'W':
        case 'm':
        case 'w':
            return 6;
        case 'A':
        case 'M':
            return 3;
        case 'V':
        case 'Y':
        case 'Q':
        case '&':
        case '%':
            return 2;
        case 'B':
        case 'D':
        case 'H':
        case 'K':
        case 'N':
        case 'O':
        case 'R':
        case 'T':
        case 'U':
        case 'X':
        case 'Z':
        case 'k':
            return 1;
        case 'c':
        case 'E':
        case 'F':
        case 's':
        case 'z':
            return -1;
        case 'J':
        case 'L':
        case 't':
            return -2;
        case 'f':
        case 'r':
        case '1':
        case '-':
        case '+':
        case '/':
            return -3;
        default:
            return 0;
    }
}

// The capitals with slanting strokes: as heavy as the others they would close, so the slants and the light upright
// strokes are thinner, and the bar of the A lies higher.
bool draw_broad_capital(Pen& p, char c, const Measures& m) {
    const std::int32_t w = m.w, h = m.h, s = m.s;
    const std::int32_t thin = m.t * 3 / 4, slant = s * 4 / 5;
    switch (c) {
        case 'A': {
            const std::int32_t top = w / 2 - m.t / 2;
            p.slant(top, 0, m.t, 0, h);
            p.slant(top + m.t / 2 - 1, w - s, s, 0, h);
            // Lower on the buttons than in the titles, or the hole would be small (#2344).
            constexpr std::int32_t kTitleHeight = 20 * kQ;
            const std::int32_t y = (h * (h > kTitleHeight ? 16 : 18) / 25 + kQ / 2) / kQ * kQ;
            p.rect(top - top * y / h, y, w - s, y + m.b);
            return true;
        }
        case 'M': {
            const std::int32_t valley = (w - s) / 2;
            p.rect(0, 0, thin, h);
            p.rect(w - s, 0, w, h);
            p.slant(0, valley - slant / 2, slant, 0, h);
            p.slant(w - s, valley, thin, 0, h);
            return true;
        }
        case 'N':
            p.rect(0, 0, thin + 1, h);
            p.rect(w - thin - 1, 0, w, h);
            p.slant(0, w - slant, slant, 0, h);
            return true;
        case 'W': {
            const std::int32_t quarter = w / 4;
            p.slant(0, quarter - slant / 2, slant, 0, h);
            p.slant(w / 2 - thin / 2, quarter - thin / 4, thin, 0, h);
            p.slant(w / 2 - slant / 2, w - quarter - slant / 2, slant, 0, h);
            p.slant(w - thin, w - quarter - thin / 4, thin, 0, h);
            return true;
        }
        default:
            return false;
    }
}

// The body of a small letter lies between the rows `u` and `l`; the rows below `l` are for tails.
void draw_broad_small(Pen& p, char c, const Measures& m, std::int32_t u) {
    const std::int32_t w = m.w, s = m.s, b = m.b;
    const std::int32_t l = m.h;
    const std::int32_t tail = p.h();
    // A row of the body, counted in elevenths of its height, on a whole pixel.
    const auto row = [&](std::int32_t part) { return u + ((l - u) * part / 11 + kQ / 2) / kQ * kQ; };
    const std::int32_t dot = u - kQ - kQ / 2;                     // the lower end of the dot of i and j
    const std::int32_t second = (w - s) / 2 / (kQ / 2) * kQ / 2;  // the middle stem of m and w
    switch (c) {
        case 'a':  // a bar, the right stem, and a low bowl
            p.rect(0, u, w, l);
            p.clear(0, u + b, w - s, row(4));
            p.clear(s, row(6), w - s, l - b);
            p.clear(0, u, kQ / 2, u + b);
            p.corner(w - 1, u, -1, 1);
            p.corner(0, row(4), 1, 1);
            p.corner(0, l - 1, 1, -1);
            break;
        case 'b':
            ring(p, m, u, l, {.ul = false, .ll = false});
            p.rect(0, 0, s, l);
            break;
        case 'c':
            ring(p, m, u, l, {.ur = false, .lr = false});
            p.clear(w - s, u + b, w, l - b);
            break;
        case 'd':
            ring(p, m, u, l, {.ur = false, .lr = false});
            p.rect(w - s, 0, w, l);
            break;
        case 'e':
            ring(p, m, u, l);
            p.rect(s, row(5), w, row(7));
            p.clear(w - s, row(7), w, l - b);
            break;
        case 'f':
            p.rect(kQ, 0, kQ + s, l);
            p.rect(kQ, 0, w, b);
            p.corner(kQ, 0, 1, 1);
            p.rect(0, u, w, u + b);
            break;
        case 'g':  // the bowl ends above the line, the right stem goes on into the tail
        case 'q':
            ring(p, m, u, row(9), {.ur = false, .lr = false});
            p.rect(w - s, u, w, tail);
            if (c == 'g') {
                p.rect(0, tail - b, w, tail);
                p.corner(w - 1, tail - 1, -1, -1);
            }
            break;
        case 'h':
            p.rect(0, 0, s, l);
            [[fallthrough]];
        case 'n':
            p.rect(0, u, w, l);
            p.clear(s, u + b, w - s, l);
            p.corner(w - 1, u, -1, 1);
            break;
        case 'i':
            p.rect(0, 0, s, dot);
            p.rect(0, u, s, l);
            break;
        case 'j':
            p.rect(w - s, 0, w, dot);
            p.rect(w - s, u, w, tail);
            p.rect(0, tail - b, w, tail);
            p.corner(w - 1, tail - 1, -1, -1);
            break;
        case 'k':
            p.rect(0, 0, s, l);
            p.slant(w - s - kQ / 2, s - kQ, s, u, row(6));
            p.slant(s - kQ / 2, w - s, s, row(4), l);
            break;
        case 'l':
            p.rect(0, 0, s, l);
            break;
        case 'm':
            p.rect(0, u, w, l);
            p.clear(s, u + b, second, l);
            p.clear(second + s, u + b, w - s, l);
            p.corner(w - 1, u, -1, 1);
            break;
        case 'o':
            ring(p, m, u, l);
            break;
        case 'p':
            ring(p, m, u, l, {.ul = false, .ll = false});
            p.rect(0, u, s, tail);
            break;
        case 'r':
            p.rect(0, u, s, l);
            p.rect(0, u, w, u + b + kQ);
            break;
        case 's':
            p.rect(0, u, w, l);
            p.clear(s, u + b, w, row(4));
            p.clear(0, row(7), w - s, l - b);
            round_box(p, {.ur = false, .ll = false}, w, u, l);
            p.corner(0, row(7) - 1, 1, -1);
            p.corner(w - 1, row(4), -1, 1);
            break;
        case 't':
            p.rect(kQ, u - 3 * kQ, kQ + s, l);
            p.rect(0, u, w, u + b);
            p.rect(kQ, l - b, w, l);
            p.corner(kQ, l - 1, 1, -1);
            break;
        case 'u':
            p.rect(0, u, w, l);
            p.clear(s, u, w - s, l - b);
            p.corner(0, l - 1, 1, -1);
            break;
        case 'v':
            p.slant(0, (w - s) / 2, s, u, l);
            p.slant(w - s, (w - s) / 2, s, u, l);
            break;
        case 'w':
            p.rect(0, u, w, l);
            p.clear(s, u, second, l - b);
            p.clear(second + s, u, w - s, l - b);
            round_box(p, {.ul = false, .ur = false}, w, u, l);
            break;
        case 'x':
            p.slant(0, w - s, s, u, l);
            p.slant(w - s, 0, s, u, l);
            break;
        case 'y':  // as u, with the tail of g
            p.rect(0, u, w, row(9));
            p.clear(s, u, w - s, row(9) - b);
            p.corner(0, row(9) - 1, 1, -1);
            p.rect(w - s, u, w, tail);
            p.rect(0, tail - b, w, tail);
            p.corner(w - 1, tail - 1, -1, -1);
            break;
        case 'z':
            p.rect(0, u, w, u + b);
            p.rect(0, l - b, w, l);
            p.slant(w - s, 0, s, u + b / 2, l - b / 2);
            break;
        default:
            break;
    }
}

// The feet of the titles' capitals: an upright or slanting stroke that ends at the top or on the line grows by a pixel
// there, at the letter's own edge only inwards, and the free ends of the bars turn towards the middle of the letter.
void add_serifs(Pen& p, char c, const Measures& m) {
    const std::int32_t out = kQ;             // how far a foot stands out
    const std::int32_t high = m.b - kQ / 2;  // of a foot
    const std::int32_t turn = m.b * 3 / 4;   // how far the end of a bar turns in
    const std::int32_t wide = m.s / 3;       // of such an end
    const auto foot = [&](std::int32_t x0, std::int32_t x1, bool top) {
        const std::int32_t y = top ? 0 : m.h - high;
        p.rect(x0 - out, y, x1 + out, y + high);
    };
    // The free end of a bar at the right or left edge, turned down from the top bar or up from the lower one.
    const auto end = [&](bool right, bool top) {
        const std::int32_t x = right ? m.w - wide : 0;
        p.rect(x, top ? 0 : m.h - m.b - turn, x + wide, top ? m.b + turn : m.h);
    };
    constexpr std::string_view kStemAtLeft = "BDEFHIKLMNPR";
    if (kStemAtLeft.find(c) != std::string_view::npos) {
        const std::int32_t s = c == 'N' || c == 'M' ? m.t : m.s;
        foot(0, s, true);
        foot(0, s, false);
    }
    switch (c) {
        case 'E':
        case 'C':
        case 'Z':
            end(true, false);
            end(c != 'Z', true);
            break;
        case 'S':
            end(true, true);
            end(false, false);
            break;
        case 'F':
        case 'G':
            end(true, true);
            break;
        case 'L':
            end(true, false);
            break;
        case 'T':
            end(true, true);
            end(false, true);
            foot((m.w - m.s) / 2, (m.w + m.s) / 2, false);
            break;
        case 'A':
            foot(out, m.t + out, false);
            foot(m.w - m.s, m.w - out, false);
            break;
        case 'H':
        case 'M':
            foot(m.w - m.s, m.w, true);
            foot(m.w - m.s, m.w, false);
            break;
        case 'K':
        case 'R':
            foot(m.w - m.s, m.w, false);
            break;
        case 'N':
        case 'U':
        case 'V':
        case 'W':
        case 'X':
        case 'Y':
            foot(m.w - m.t, m.w, true);
            foot(c == 'N' ? m.w : 0, m.s, true);
            break;
        default:
            break;
    }
}

}  // namespace openmoo2::ui::letters
