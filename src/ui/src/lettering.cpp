// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Our own lettering: how every letter is built, how letters become a word, how a word is drawn.
#include "openmoo2/ui/lettering.hpp"

#include <algorithm>
#include <utility>

#include "letter_pen.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
using namespace letters;
namespace {

constexpr std::int32_t kSmallTop = LetterStyle{}.small_top;
constexpr std::int32_t kMaxKern = kQ;  // how far two letters may move together
constexpr std::string_view kSigns = " .,:;!?-+/()'&%";

// Pixels a letter is wider than an ordinary one.
std::int32_t extra_width(char c) {
    switch (c) {
        case 'W':
            return 6;
        case 'M':
        case 'm':
        case 'w':
            return 4;
        case 'A':
            return 3;
        case 'V':
        case 'Y':
            return 2;
        case 'C':
        case 'D':
        case 'G':
        case 'H':
        case 'K':
        case 'N':
        case 'O':
        case 'R':
        case 'T':
        case 'X':
        case '%':
        case '&':
            return 1;
        case 'Q':
            return 2;
        case 'E':
        case 'F':
        case 'J':
        case 'L':
        case 'f':
        case 'r':
        case 't':
            return -1;
        case '1':
            return -3;
        case '-':
        case '+':
        case '/':
            return -3;
        default:
            return 0;
    }
}

bool is_small(char c) {
    return c >= 'a' && c <= 'z';
}

// The width of a letter in pixels.
std::int32_t letter_width(char c, const LetterStyle& style, std::size_t tier) {
    const std::int32_t stem = (style.stem[tier] + kQ - 1) / kQ;
    switch (c) {
        case 'I':
        case 'i':
        case 'l':
        case '.':
        case ',':
        case ':':
        case ';':
        case '!':
        case '\'':
            return stem;
        case '(':
        case ')':
        case 'j':
            return stem + 1;
        default:
            break;
    }
    const std::int32_t extra =
        (style.face == LetterFace::plain ? extra_width(c) : broad_extra_width(c)) * style.special;
    const std::int32_t rounded = (extra >= 0 ? extra + 50 : extra - 50) / 100;
    // Two stems and a pixel between them, or the inside of B, H, 8 ... would close.
    const std::int32_t least = (2 * style.stem[tier] + kQ - 1) / kQ + 1;
    return std::max(style.width + rounded - style.shrink[tier], least);
}

// Capitals A to M.
void draw_first_capitals(Pen& p, char c, const Measures& m) {
    [[maybe_unused]] const auto [w, h, s, b, t, r, mid, tall] = m;
    switch (c) {
        case 'A': {
            const std::int32_t top = w / 2 - t / 2;
            p.slant(top, 0, t, 0, h);
            p.slant(top + t / 2 - 1, w - s, s, 0, h);
            const std::int32_t y = h - b - 2 * kQ;
            p.rect(top - top * y / h, y, w - s, y + b);
            break;
        }
        case 'B': {
            const std::int32_t upper = w - kQ / 2;  // the upper bowl is a little narrower
            p.rect(0, 0, upper, mid + b / 2);
            p.rect(0, mid + b / 2, w, h);
            p.clear(s, b, upper - s, mid);
            p.clear(s, mid + b, w - s, h - b);
            p.corner(upper - 1, 0, -1, 1);
            p.corner(w - 1, h - 1, -1, -1);
            break;
        }
        case 'C':
            ring(p, m, 0, h);
            p.clear(w - s, b, w, h - b);
            p.rect(w - r, 0, w, b);
            p.rect(w - r, h - b, w, h);
            break;
        case 'D':
            ring(p, m, 0, h, {.ul = false, .ll = false});
            break;
        case 'E':
            p.rect(0, h - b, w, h);
            [[fallthrough]];
        case 'F':
            p.rect(0, 0, s, h);
            p.rect(0, 0, w, b);
            p.rect(0, mid, w - kQ / 2, mid + b);
            break;
        case 'G':
            ring(p, m, 0, h);
            p.clear(w - s, b, w, mid);
            p.rect(w - r, 0, w, b);
            p.rect(w / 2, mid, w, mid + b);
            p.rect(w - s, mid, w, h - r);
            break;
        case 'H':
            p.rect(0, 0, s, h);
            p.rect(w - s, 0, w, h);
            p.rect(0, mid, w, mid + b);
            break;
        case 'I':
            p.rect(0, 0, s, h);
            break;
        case 'J':
            p.rect(w - s, 0, w, h);
            p.rect(0, h - b, w, h);
            p.rect(0, h - b - kQ, t, h);
            round_box(p, {.ul = false, .ur = false}, w, 0, h);
            break;
        case 'K':
            p.rect(0, 0, s, h);
            p.slant(w - t - kQ / 2, s, t + 1, 0, mid + b);
            p.slant(s + kQ / 2, w - s, s, mid, h);
            p.rect(s, mid, s + kQ, mid + b);
            break;
        case 'L':
            p.rect(0, 0, s, h);
            p.rect(0, h - b, w, h);
            break;
        case 'M': {
            const std::int32_t valley = (w - s) / 2 + 1;
            p.rect(0, 0, t, h);
            p.rect(w - s, 0, w, h);
            p.slant(0, valley - s / 2 + 1, s, 0, h - kQ / 2);
            p.slant(w - t - kQ / 2, valley, t, 0, h - kQ / 2);
            break;
        }
        default:
            break;
    }
}

// Capitals N to Z.
void draw_last_capitals(Pen& p, char c, const Measures& m) {
    [[maybe_unused]] const auto [w, h, s, b, t, r, mid, tall] = m;
    switch (c) {
        case 'N':
            p.rect(0, 0, t, h);
            p.rect(w - t, 0, w, h);
            p.slant(0, w - s, s, 0, h);
            break;
        case 'O':
            ring(p, m, 0, h);
            break;
        case 'P': {
            const std::int32_t end = mid + b + (tall ? kQ : 0);
            ring(p, m, 0, end, {.ul = false, .ll = false});
            p.rect(0, 0, s, h);
            break;
        }
        case 'Q': {
            Measures bowl = m;  // the tail stands out by a pixel
            bowl.w = w - kQ;
            ring(p, bowl, 0, h, {.lr = false});
            p.slant(w / 2 - kQ / 2, w - s, s, h - 2 * kQ - 2, h);
            break;
        }
        case 'R':
            ring(p, m, 0, mid + b, {.ul = false, .ll = false});
            p.rect(0, 0, s, h);
            p.slant(w >= 2 * s + kQ ? w - 2 * s + kQ / 2 : w - s - kQ / 2, w - s, s, mid + b, h);
            break;
        case 'S':
            p.rect(0, 0, w, h);
            p.clear(s, b, w, mid);
            p.clear(0, mid + b, w - s, h - b);
            round_box(p, {}, w, 0, h);
            p.corner(0, mid + b - 1, 1, -1);
            p.corner(w - 1, mid, -1, 1);
            break;
        case 'T': {
            const std::int32_t x = ((w - s) / 2 + 1) / 2 * 2;
            p.rect(0, 0, w, b);
            p.rect(x, 0, x + s, h);
            break;
        }
        case 'U':
            p.rect(0, 0, w, h);
            p.clear(s, 0, w - s, h - b);
            round_box(p, {.ul = false, .ur = false}, w, 0, h);
            break;
        case 'V': {
            const std::int32_t tip = w / 2 - t / 2;
            p.slant(0, tip - s / 2 + t / 2, s, 0, h);
            p.slant(w - t, tip, t, 0, h);
            break;
        }
        case 'W': {
            const std::int32_t quarter = w / 4;
            p.slant(0, quarter - s / 2 + 1, s, 0, h);
            p.slant(w / 2 - t / 2, quarter - t / 2 + 2, t, 0, h);
            p.slant(w / 2 - s / 2 - 1, w - quarter - s / 2, s, 0, h);
            p.slant(w - t, w - quarter - t / 2 + 1, t, 0, h);
            break;
        }
        case 'X':
            p.slant(0, w - s, s, 0, h);
            p.slant(w - t - kQ / 2, kQ / 2, t, 0, h);
            break;
        case 'Y': {
            const std::int32_t x = (w - s) / 2;
            p.slant(0, x, s, 0, mid + b);
            p.slant(w - t, x + s - t, t, 0, mid + b);
            p.rect(x, mid + b - 1, x + s, h);
            break;
        }
        case 'Z':
            p.rect(0, 0, w, b);
            p.rect(0, h - b, w, h);
            p.slant(w - s, 0, s, b / 2, h - b / 2);
            break;
        default:
            break;
    }
}

// Digits.
void draw_digit(Pen& p, char c, const Measures& m) {
    [[maybe_unused]] const auto [w, h, s, b, t, r, mid, tall] = m;
    // Most digits are the full box with parts taken out: the upper and the lower inside, open to a side.
    const auto box = [&](std::int32_t up0, std::int32_t up1, std::int32_t low0, std::int32_t low1) {
        p.rect(0, 0, w, h);
        p.clear(up0, b, up1, mid);
        p.clear(low0, mid + b, low1, h - b);
    };
    switch (c) {
        case '0':
            ring(p, m, 0, h);
            break;
        case '1':
            p.rect(w - s, 0, w, h);
            p.rect(w - s - kQ - 1, 0, w - s, b);
            break;
        case '2':
            box(0, w - s, s, w);
            round_box(p, {.ll = false, .lr = false}, w, 0, h);
            p.corner(0, mid, 1, 1);
            p.corner(w - 1, mid + b - 1, -1, -1);
            break;
        case '3':
            box(0, w - s, 0, w - s);
            p.clear(0, mid, kQ, mid + b);
            round_box(p, {.ul = false, .ll = false}, w, 0, h);
            break;
        case '4': {
            const std::int32_t y = (h - b - kQ - kQ / 2) / kQ * kQ;
            p.rect(w - s - kQ, 0, w - kQ, h);
            p.rect(0, y, w, y + b);
            p.slant(w - s - kQ - 1, 0, t, 0, y + b);
            break;
        }
        case '5':
            box(s, w, 0, w - s);
            round_box(p, {.ul = false, .ur = false}, w, 0, h);
            p.corner(w - 1, mid, -1, 1);
            break;
        case '6':
            box(s, w, s, w - s);
            round_box(p, {}, w, 0, h);
            p.corner(w - 1, mid, -1, 1);
            break;
        case '7':
            p.rect(0, 0, w, b);
            p.slant(w - s, s / 2, s, 0, h);
            break;
        case '8':
            box(s, w - s, s, w - s);
            round_box(p, {}, w, 0, h);
            break;
        case '9':
            box(s, w - s, 0, w - s);
            round_box(p, {}, w, 0, h);
            p.corner(0, mid + b - 1, 1, -1);
            break;
        default:
            break;
    }
}

// Signs.
void draw_sign(Pen& p, char c, const Measures& m) {
    [[maybe_unused]] const auto [w, h, s, b, t, r, mid, tall] = m;
    const std::int32_t dot = 2 * kQ - 2;  // height of a dot
    switch (c) {
        case ',':
        case ';':
            p.rect(s / 2, h, s, h + kQ);
            [[fallthrough]];
        case '.':
        case ':':
            p.rect(0, h - dot, s, h);
            if (c == ':' || c == ';') {
                p.rect(0, 2 * kQ, s, 2 * kQ + dot);
            }
            break;
        case '!':
            p.rect(0, h - dot, s, h);
            p.rect(0, 0, s, h - 3 * kQ);
            break;
        case '?': {
            const std::int32_t x = (w - s) / 2;
            p.rect(0, 0, w, mid + b);
            p.clear(0, b, w - s, mid);
            p.corner(w - 1, 0, -1, 1);
            p.corner(w - 1, mid + b - 1, -1, -1);
            p.clear(0, mid, x, mid + b);
            p.rect(x, mid, x + s, h);
            p.clear(x, h - dot - kQ / 2, x + s, h - dot);
            break;
        }
        case '\'':
            p.rect(0, 0, s, 2 * kQ);
            break;
        case '+': {
            const std::int32_t arm = std::min(w, h - 2 * kQ) / 2;
            p.rect(w / 2 - s / 2, mid + b / 2 - arm, w / 2 - s / 2 + s, mid + b / 2 + arm);
            p.rect(0, mid, w, mid + b);
            break;
        }
        case '-':
            p.rect(0, mid, w, mid + b + 1);
            break;
        case '/':
            p.slant(w - t, 0, t, 0, h);
            break;
        case '(':
            p.rect(0, 0, w, h);
            p.clear(s, b, w, h - b);
            round_box(p, {.ur = false, .lr = false}, w, 0, h);
            break;
        case ')':
            p.rect(0, 0, w, h);
            p.clear(0, b, w - s, h - b);
            round_box(p, {.ul = false, .ll = false}, w, 0, h);
            break;
        case '%':
            p.slant(w - t - kQ, kQ, t, 0, h);
            p.rect(0, 0, 2 * kQ, 2 * kQ);
            p.rect(w - 2 * kQ, h - 2 * kQ, w, h);
            break;
        case '&':
            p.rect(0, 0, w - kQ, h);
            p.clear(s, b, w - kQ - s, mid);
            p.clear(s, mid + b, w - kQ - s, h - b);
            p.clear(w - kQ - s, b + kQ / 2, w, mid + b);
            round_box(p, {}, w - kQ, 0, h);
            p.rect(w - kQ, mid + b, w, mid + 2 * b);
            break;
        default:
            break;
    }
}

// Small letters. Their body lies between `u` and `l`; the rows below `l` are for tails.
void draw_small(Pen& p, char c, const Measures& m) {
    [[maybe_unused]] const auto [w, h, s, b, t, r, mid, tall] = m;
    const std::int32_t u = kSmallTop * kQ;
    const std::int32_t l = h;
    const std::int32_t inner = (w - s) / 2 / kQ * kQ;  // the middle stem of m and w
    switch (c) {
        case 'a':
            ring(p, m, u, l);
            p.rect(s, u + 2 * b, w - s, u + 3 * b);
            p.clear(0, u + b, w - s, u + 2 * b);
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
            p.rect(s, u + 2 * b, w, u + 3 * b);
            p.clear(w - s, u + 3 * b, w, l - b);
            break;
        case 'f':
            p.rect(kQ, 0, kQ + s, l);
            p.rect(kQ, 0, w, b);
            p.corner(kQ, 0, 1, 1);
            p.rect(0, u, w, u + b);
            break;
        case 'g':
            // The bowl ends a row above the line, so the tail below stays apart from it.
            ring(p, m, u, l - b, {.lr = false});
            p.rect(w - s, u + b, w, l + b);
            p.rect(0, l, w, l + b);
            p.corner(w - 1, l + b - 1, -1, -1);
            break;
        case 'h':
            p.rect(0, 0, s, l);
            [[fallthrough]];
        case 'n':
            p.rect(0, u, w, u + b);
            p.rect(0, u, s, l);
            p.rect(w - s, u, w, l);
            p.corner(w - 1, u, -1, 1);
            break;
        case 'i':
            p.rect(0, 0, s, b);
            [[fallthrough]];
        case 'l':
            p.rect(0, c == 'i' ? u : 0, s, l);
            break;
        case 'j':
            p.rect(w - s, 0, w, b);
            p.rect(w - s, u, w, l + b);
            p.rect(0, l, w, l + b);
            break;
        case 'k':
            p.rect(0, 0, s, l);
            p.slant(w - s, s - kQ / 2, s, u, u + 3 * b);
            p.slant(s - kQ / 2, w - s, s, u + 2 * b, l);
            break;
        case 'm':
            p.rect(0, u, w, u + b);
            p.rect(0, u, s, l);
            p.rect(inner, u, inner + s, l);
            p.rect(w - s, u, w, l);
            p.corner(w - 1, u, -1, 1);
            break;
        case 'o':
            ring(p, m, u, l);
            break;
        case 'p':
            ring(p, m, u, l, {.ul = false, .ll = false});
            p.rect(0, u, s, l + 2 * b);
            break;
        case 'q':
            ring(p, m, u, l, {.ur = false, .lr = false});
            p.rect(w - s, u, w, l + 2 * b);
            break;
        case 'r':
            p.rect(0, u, s, l);
            p.rect(0, u, w, u + b);
            break;
        case 's':
            p.rect(0, u, w, l);
            p.clear(s, u + b, w, u + 2 * b);
            p.clear(0, u + 3 * b, w - s, l - b);
            round_box(p, {}, w, u, l);
            break;
        case 't':
            p.rect(kQ, u - b, kQ + s, l);
            p.rect(0, u, w, u + b);
            p.rect(kQ, l - b, w, l);
            p.corner(kQ, l - 1, 1, -1);
            break;
        case 'u':
            p.rect(0, u, s, l);
            p.rect(w - s, u, w, l);
            p.rect(0, l - b, w, l);
            round_box(p, {.ul = false, .ur = false}, w, u, l);
            break;
        case 'v':
            p.slant(0, (w - s) / 2, s, u, l);
            p.slant(w - s, (w - s) / 2, s, u, l);
            break;
        case 'w':
            p.rect(0, u, s, l);
            p.rect(inner, u, inner + s, l);
            p.rect(w - s, u, w, l);
            p.rect(0, l - b, w, l);
            round_box(p, {.ul = false, .ur = false}, w, u, l);
            break;
        case 'x':
            p.slant(0, w - s, s, u, l);
            p.slant(w - s, 0, s, u, l);
            break;
        case 'y':
            p.rect(0, u, s, l - b);
            p.rect(0, l - 2 * b, w, l - b);
            p.corner(0, l - b - 1, 1, -1);
            p.rect(w - s, u, w, l + b);
            p.rect(0, l, w, l + b);
            p.corner(w - 1, l + b - 1, -1, -1);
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

// One letter: its drawing with the rows for dots above and for tails below.
Pen draw_letter(char c, bool dots, const LetterStyle& style, std::size_t tier) {
    Measures m;
    m.w = letter_width(c, style, tier) * kQ;
    m.h = style.height * kQ;
    m.s = std::min(style.stem[tier], m.w);
    m.b = style.bar;
    m.t = style.thin;
    m.r = style.round;
    m.mid = (m.h - m.b) / 2 / kQ * kQ;
    m.tall = style.height > 7;
    const std::int32_t small_top = style.small_top * kQ;
    Pen body(m.w, m.h + style.descent * kQ, m.r);
    if (is_small(c) && style.face != LetterFace::plain) {
        draw_broad_small(body, c, m, small_top);
    } else if (is_small(c)) {
        draw_small(body, c, m);
    } else if (style.face != LetterFace::plain && draw_broad_capital(body, c, m)) {
        // one of the few with a drawing of its own
    } else if (c >= 'A' && c <= 'M') {
        draw_first_capitals(body, c, m);
    } else if (c >= 'N' && c <= 'Z') {
        draw_last_capitals(body, c, m);
    } else if (c >= '0' && c <= '9') {
        draw_digit(body, c, m);
    } else {
        draw_sign(body, c, m);
    }
    if (style.face == LetterFace::serif) {
        add_serifs(body, c, m);
    }
    const std::int32_t above = style.above * kQ;
    Pen out(m.w, body.h() + above, m.r);
    for (std::int32_t y = 0; y < body.h(); ++y) {
        for (std::int32_t x = 0; x < m.w; ++x) {
            if (body.at(x, y)) {
                out.rect(x, y + above, x + 1, y + above + 1);
            }
        }
    }
    if (dots && style.face != LetterFace::plain) {
        // As wide as they are high, a row clear of the letter below them.
        const std::int32_t high = is_small(c) ? small_top - kQ : above - kQ;
        const std::int32_t wide = std::min(std::max(high, m.s), (m.w - kQ) / 2);
        const std::int32_t left = std::max((m.w / 2 - wide - kQ / 2) / kQ * kQ / 2 / kQ * kQ, 0);
        const std::int32_t y = is_small(c) ? above : 0;
        out.rect(left, y, left + wide, y + high);
        out.rect(m.w - left - wide, y, m.w - left, y + high);
    } else if (dots) {
        // Two dots, two pixels wide, over a capital in the topmost row; over a small letter just above its body.
        const std::int32_t y = is_small(c) ? above : 0;
        const std::int32_t left = (m.w / 2 - 2 * kQ - kQ / 2) / kQ * kQ;
        const std::int32_t right = m.w - left - 2 * kQ;
        out.rect(left, y, left + 2 * kQ, y + kQ + (is_small(c) ? 0 : 1));
        out.rect(right, y, right + 2 * kQ, y + kQ + (is_small(c) ? 0 : 1));
    }
    return out;
}

// The letters of a UTF-8 text: the plain letter and whether it carries dots; 0 = no drawing for it.
std::vector<std::pair<char, bool>> letters_of(std::string_view utf8) {
    std::vector<std::pair<char, bool>> out;
    for (std::size_t i = 0; i < utf8.size(); ++i) {
        const char c = utf8[i];
        const auto byte = static_cast<unsigned char>(c);
        if (is_small(c) || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            kSigns.find(c) != std::string_view::npos) {
            out.emplace_back(c, false);
        } else if (byte == 0xC3U && i + 1 < utf8.size()) {
            // The German letters of Latin-1.
            switch (static_cast<unsigned char>(utf8[++i])) {
                case 0x84U:
                    out.emplace_back('A', true);
                    break;
                case 0x96U:
                    out.emplace_back('O', true);
                    break;
                case 0x9CU:
                    out.emplace_back('U', true);
                    break;
                case 0xA4U:
                    out.emplace_back('a', true);
                    break;
                case 0xB6U:
                    out.emplace_back('o', true);
                    break;
                case 0xBCU:
                    out.emplace_back('u', true);
                    break;
                case 0x9FU:  // sharp s: two letters
                    out.emplace_back('s', false);
                    out.emplace_back('s', false);
                    break;
                default:
                    out.emplace_back('\0', false);
            }
        } else {
            out.emplace_back('\0', false);
        }
    }
    return out;
}

// How far two letters may move together (as A and V): by the empty space between them, looked at in rows close to each
// other. Whole pixels only, so that upright strokes stay sharp.
std::int32_t kerning(const Pen& left, const Pen& right) {
    constexpr std::int32_t kNear = 3;
    constexpr std::int32_t kNone = 1000;
    std::vector<std::int32_t> free(static_cast<std::size_t>(left.h()), kNone);  // empty cells at the right of each row
    for (std::int32_t y = 0; y < left.h(); ++y) {
        for (std::int32_t x = left.w() - 1; x >= 0; --x) {
            if (left.at(x, y)) {
                free[static_cast<std::size_t>(y)] = left.w() - 1 - x;
                break;
            }
        }
    }
    std::int32_t best = kNone;
    for (std::int32_t y = 0; y < right.h(); ++y) {
        for (std::int32_t x = 0; x < right.w(); ++x) {
            if (!right.at(x, y)) {
                continue;
            }
            for (std::int32_t v = std::max(y - kNear, 0); v <= std::min(y + kNear, left.h() - 1); ++v) {
                best = std::min(best, x + free[static_cast<std::size_t>(v)]);
            }
            break;
        }
    }
    return std::clamp(best, 0, kMaxKern) / kQ * kQ;
}

// A 6-bit colour value between two, `part` of `whole` of the first.
std::uint8_t mixed(std::uint8_t a, std::uint8_t b, std::int32_t part, std::int32_t whole) {
    return static_cast<std::uint8_t>((a * part + b * (whole - part) + whole / 2) / whole);
}
formats::Vga6 mixed(const formats::Vga6& a, const formats::Vga6& b, std::int32_t part, std::int32_t whole) {
    return {mixed(a.r, b.r, part, whole), mixed(a.g, b.g, part, whole), mixed(a.b, b.b, part, whole)};
}

// The pixels inside closed letters: less than half covered, and no way out of the word past such pixels.
std::vector<bool> closed_places(const LetterWord& word) {
    constexpr std::int32_t kSolid = kLetterFull / 2;
    const auto index = [&](std::int32_t x, std::int32_t y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(word.size.w) + static_cast<std::size_t>(x);
    };
    std::vector<bool> closed(word.cover.size(), false);
    std::vector<render::Point> open;
    const auto leave = [&](std::int32_t x, std::int32_t y) {  // this place leads outside
        if (x >= 0 && y >= 0 && x < word.size.w && y < word.size.h && closed[index(x, y)]) {
            closed[index(x, y)] = false;
            open.push_back({x, y});
        }
    };
    for (std::size_t i = 0; i < closed.size(); ++i) {
        closed[i] = word.cover[i] < kSolid;
    }
    for (std::int32_t x = 0; x < word.size.w; ++x) {
        leave(x, 0);
        leave(x, word.size.h - 1);
    }
    for (std::int32_t y = 0; y < word.size.h; ++y) {
        leave(0, y);
        leave(word.size.w - 1, y);
    }
    while (!open.empty()) {
        const render::Point p = open.back();
        open.pop_back();
        leave(p.x - 1, p.y);
        leave(p.x + 1, p.y);
        leave(p.x, p.y - 1);
        leave(p.x, p.y + 1);
    }
    return closed;
}

}  // namespace

bool can_letter(std::string_view utf8) {
    return std::ranges::none_of(letters_of(utf8), [](const auto& l) { return l.first == '\0'; });
}

LetterWord letter_word(std::string_view utf8, const LetterStyle& style, std::size_t tier) {
    tier = std::min(tier, kLetterTiers - 1);
    // Every letter with its left edge, in quarter pixels.
    std::vector<std::pair<std::int32_t, Pen>> placed;
    std::int32_t end = 0;
    bool after_letter = false;
    const auto letters = letters_of(utf8);
    for (const auto& [c, dots] : letters) {
        if (c == ' ' || c == '\0') {
            end += (style.space - static_cast<std::int32_t>(tier) / 2) * kQ;
            after_letter = false;
            continue;
        }
        Pen pen = draw_letter(c, dots, style, tier);
        std::int32_t x = end;
        if (after_letter) {
            x += style.gap[tier] * kQ - kerning(placed.back().second, pen);
        }
        end = x + pen.w();
        placed.emplace_back(x, std::move(pen));
        after_letter = true;
    }
    LetterWord out;
    out.size = {end / kQ, style.height + style.above + style.descent};
    out.above = style.above;
    out.cover.assign(static_cast<std::size_t>(out.size.w) * static_cast<std::size_t>(out.size.h), 0);
    for (const auto& [left, pen] : placed) {
        for (std::int32_t y = 0; y < pen.h(); ++y) {
            for (std::int32_t x = 0; x < pen.w(); ++x) {
                if (pen.at(x, y)) {
                    std::uint8_t& cell =
                        out.cover[static_cast<std::size_t>(y / kQ) * static_cast<std::size_t>(out.size.w) +
                                  static_cast<std::size_t>((left + x) / kQ)];
                    cell = std::min<std::uint8_t>(static_cast<std::uint8_t>(cell + 1), kLetterFull);
                }
            }
        }
    }
    return out;
}

LetterWord fitted_word(std::string_view utf8, const LetterStyle& style, std::int32_t room) {
    LetterWord word;
    for (std::size_t tier = 0; tier < kLetterTiers; ++tier) {
        word = letter_word(utf8, style, tier);
        if (word.size.w <= room) {
            break;
        }
    }
    return word;
}

LetterWord heavier_word(const LetterWord& word, std::int32_t percent) {
    LetterWord out{.size = {word.size.w + 1, word.size.h}, .above = word.above};
    const std::vector<bool> closed = closed_places(word);
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            const bool inside =
                x < word.size.w && closed[static_cast<std::size_t>(y) * static_cast<std::size_t>(word.size.w) +
                                          static_cast<std::size_t>(x)];
            const std::int32_t wider = inside ? 0 : word.at(x - 1, y) * percent / 100;
            out.cover.push_back(static_cast<std::uint8_t>(std::max(word.at(x, y), wider)));
        }
    }
    return out;
}

std::int32_t edge_percent(const LetterWord& word, const LetterEdge& edge, std::int32_t x, std::int32_t y) {
    const std::int32_t sum = edge.left * word.at(x + 1, y) + edge.right * word.at(x - 1, y) +
                             edge.above * word.at(x, y + 1) + edge.below * word.at(x, y - 1);
    return std::min(sum / kLetterFull, edge.most);
}

void draw_word(NativePainter& painter, const LetterWord& word, const LetterLook& look, render::Point at) {
    constexpr std::int32_t kSolid = kLetterFull / 2;
    render::Framebuffer8& canvas = painter.surface().pixels();
    const formats::Vga6Palette& palette = painter.surface().palette();
    const std::int32_t top = at.y - word.above;
    // One pixel more on every side for the ring, the shadow and the glow.
    for (std::int32_t y = -1; y <= word.size.h; ++y) {
        for (std::int32_t x = -1; x <= word.size.w; ++x) {
            const render::Point p{at.x + x, top + y};
            if (p.x < 0 || p.y < 0 || p.x >= canvas.width() || p.y >= canvas.height()) {
                continue;
            }
            const std::int32_t cover = word.at(x, y);
            const formats::Vga6 under = palette[canvas.at(p)];
            formats::Vga6 back = under;
            if (cover < kLetterFull && look.ring) {
                for (std::int32_t v = y - 1; v <= y + 1; ++v) {
                    for (std::int32_t u = x - 1; u <= x + 1; ++u) {
                        if (word.at(u, v) >= kSolid) {
                            back = *look.ring;
                        }
                    }
                }
            } else if (cover < kLetterFull && look.soft) {
                back = mixed(look.soft->colour, under, edge_percent(word, *look.soft, x, y), 100);
            } else if (cover < kLetterFull && look.shadow) {
                if (std::max({word.at(x - 1, y), word.at(x, y - 1), word.at(x - 1, y - 1)}) >= kSolid) {
                    back = mixed(*look.shadow, under, 1, 2);
                }
            } else if (cover < kLetterFull && look.glow_percent > 0) {
                const std::int32_t near =
                    std::max({word.at(x - 1, y), word.at(x + 1, y), word.at(x, y - 1), word.at(x, y + 1)});
                back = mixed(look.glow, under, look.glow_percent * near, 100 * kLetterFull);
            }
            const bool edge = word.at(x - 1, y) < kSolid || word.at(x, y - 1) < kSolid;
            const formats::Vga6 colour = mixed(look.lit && edge ? *look.lit : look.body, back, cover, kLetterFull);
            if (!(colour == under)) {
                canvas.put(p, painter.colour(colour));
            }
        }
    }
}

}  // namespace openmoo2::ui
