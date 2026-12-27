// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A tool of the build (docs/design/reading-font.md, #1726): makes pictures of the letters of Inter, the font for texts
// that are read and written for a long time, and writes them as C++ tables for src/reading_font.cpp. The program itself
// opens no font file.
//
//   openmoo2_make_reading_letters FONT.ttf SHA256 OUT.inc
//
// The font must be exactly the file with that check number. Capital I and small l are taken in the second forms the
// font brings, so that they cannot be mistaken (S101). Sizes are chosen by the height of a small x in whole pixels, and
// the lines at the bottom and the top of the letters are pulled onto whole rows: at these sizes nothing else is sharp.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/sha256.hpp"

namespace {

// Heights of a small x in pixels, one table each; kReadingSizes in reading_font.hpp counts them.
constexpr std::array<int, 6> kHeights{7, 8, 9, 10, 11, 12};
constexpr int kLevels = 15;  // cover of a pixel that is all letter; two pixels go into a byte
constexpr int kFine = 16;    // lines looked at in each row

// The letters: Latin with its marks, Greek, Cyrillic, and the signs of a text.
constexpr std::array<std::pair<char32_t, char32_t>, 11> kRanges{{{0x20, 0x7E},
                                                                 {0xA0, 0x17F},
                                                                 {0x218, 0x21B},
                                                                 {0x386, 0x3CE},
                                                                 {0x400, 0x45F},
                                                                 {0x490, 0x491},
                                                                 {0x1E9E, 0x1E9E},
                                                                 {0x2010, 0x2026},
                                                                 {0x2030, 0x203A},
                                                                 {0x20AC, 0x20AC},
                                                                 {0x2190, 0x2193}}};
// The second forms: a small l with a tail and a capital I with bars.
constexpr std::array<std::string_view, 2> kSecondForms{"cv05", "cv08"};

struct Point {
    double x = 0, y = 0;
};
using Contour = std::vector<Point>;  // closed, straight pieces

// ---- the font file --------------------------------------------------------------------------------------------------

// Reads a TrueType file; everything outside of it is an error with the place.
class Font {
public:
    explicit Font(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {
        const std::size_t count = u16(4);
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t at = 12 + 16 * i;
            tables_[tag(at)] = u32(at + 8);
        }
        units_ = u16(table("head") + 18);
        long_offsets_ = u16(table("head") + 50) != 0;
        metrics_ = u16(table("hhea") + 34);
        glyphs_ = u16(table("maxp") + 4);
        read_letters();
        for (const std::string_view feature : kSecondForms) {
            read_forms(feature);
        }
    }

    [[nodiscard]] int units() const { return units_; }
    // The picture of a character; 0 = the font has none.
    [[nodiscard]] std::size_t glyph(char32_t letter) const {
        const auto at = letters_.find(letter);
        if (at == letters_.end()) {
            return 0;
        }
        const auto other = forms_.find(at->second);
        return other == forms_.end() ? at->second : other->second;
    }
    [[nodiscard]] int advance(std::size_t glyph) const {
        return u16(table("hmtx") + 4 * std::min(glyph, metrics_ - 1));
    }
    [[nodiscard]] std::vector<Contour> outline(std::size_t glyph, int depth = 0) const {
        if (glyph >= glyphs_ || depth > 5) {
            throw std::runtime_error(std::format("glyph {} of {} cannot be read", glyph, glyphs_));
        }
        const std::size_t loca = table("loca");
        const std::size_t from = long_offsets_ ? u32(loca + 4 * glyph) : std::size_t{2} * u16(loca + 2 * glyph);
        const std::size_t to = long_offsets_ ? u32(loca + 4 * glyph + 4) : std::size_t{2} * u16(loca + 2 * glyph + 2);
        if (from == to) {
            return {};  // a blank
        }
        const std::size_t at = table("glyf") + from;
        const int contours = s16(at);
        return contours >= 0 ? simple(at + 10, static_cast<std::size_t>(contours)) : composite(at + 10, depth);
    }

private:
    [[nodiscard]] std::uint8_t u8(std::size_t at) const {
        if (at >= bytes_.size()) {
            throw std::runtime_error(std::format("the font ends before byte {}", at));
        }
        return bytes_[at];
    }
    [[nodiscard]] std::uint16_t u16(std::size_t at) const {
        return static_cast<std::uint16_t>(u8(at) * 256 + u8(at + 1));
    }
    [[nodiscard]] std::int16_t s16(std::size_t at) const { return static_cast<std::int16_t>(u16(at)); }
    [[nodiscard]] std::uint32_t u32(std::size_t at) const {
        return std::uint32_t{u16(at)} * 65536U + std::uint32_t{u16(at + 2)};
    }
    [[nodiscard]] std::string tag(std::size_t at) const {
        std::string out;
        for (std::size_t i = 0; i < 4; ++i) {
            out.push_back(static_cast<char>(u8(at + i)));
        }
        return out;
    }
    [[nodiscard]] std::size_t table(const std::string& name) const {
        const auto at = tables_.find(name);
        if (at == tables_.end()) {
            throw std::runtime_error(std::format("the font has no table '{}'", name));
        }
        return at->second;
    }

    // Characters to glyphs: the table of all Unicode characters (format 12).
    void read_letters() {
        const std::size_t cmap = table("cmap");
        for (std::size_t i = 0; i < u16(cmap + 2); ++i) {
            const std::size_t at = cmap + u32(cmap + 8 + 8 * i);
            if (u16(at) != 12) {
                continue;
            }
            for (std::size_t g = 0; g < u32(at + 12); ++g) {
                const std::size_t group = at + 16 + 12 * g;
                const std::uint32_t first = u32(group), last = u32(group + 4), glyph = u32(group + 8);
                for (std::uint32_t c = first; c <= last && c <= 0xFFFF; ++c) {
                    letters_[static_cast<char32_t>(c)] = glyph + (c - first);
                }
            }
            return;
        }
        throw std::runtime_error("the font has no table of all characters (cmap format 12)");
    }

    // One picture for another, by a feature of the font (GSUB, single substitution).
    void read_forms(std::string_view feature) {
        const std::size_t gsub = table("GSUB");
        const std::size_t features = gsub + u16(gsub + 6), lookups = gsub + u16(gsub + 8);
        const std::size_t before = forms_.size();
        for (std::size_t f = 0; f < u16(features); ++f) {
            if (tag(features + 2 + 6 * f) != feature) {
                continue;
            }
            const std::size_t at = features + u16(features + 2 + 6 * f + 4);
            for (std::size_t l = 0; l < u16(at + 2); ++l) {
                const std::size_t lookup = lookups + u16(lookups + 2 + std::size_t{2} * u16(at + 4 + 2 * l));
                for (std::size_t s = 0; s < u16(lookup + 4); ++s) {
                    read_form(u16(lookup), lookup + u16(lookup + 6 + 2 * s));
                }
            }
        }
        if (forms_.size() == before) {
            throw std::runtime_error(std::format("the font has no second forms '{}'", feature));
        }
    }
    void read_form(int type, std::size_t at) {
        if (type == 7) {  // the same behind a longer offset
            type = u16(at + 2);
            at += u32(at + 4);
        }
        if (type != 1) {
            return;
        }
        const std::size_t covered = at + u16(at + 2);
        std::vector<std::size_t> from;
        for (std::size_t i = 0; i < u16(covered + 2); ++i) {
            if (u16(covered) == 1) {
                from.push_back(u16(covered + 4 + 2 * i));
                continue;
            }
            const std::size_t range = covered + 4 + 6 * i;
            for (std::size_t g = u16(range); g <= u16(range + 2); ++g) {
                from.push_back(g);
            }
        }
        for (std::size_t i = 0; i < from.size(); ++i) {
            forms_[from[i]] = u16(at) == 1 ? static_cast<std::uint16_t>(from[i] + u16(at + 4)) : u16(at + 6 + 2 * i);
        }
    }

    [[nodiscard]] std::vector<Contour> simple(std::size_t at, std::size_t contours) const {
        std::vector<std::size_t> ends;
        for (std::size_t i = 0; i < contours; ++i) {
            ends.push_back(u16(at + 2 * i));
        }
        const std::size_t count = ends.empty() ? 0 : ends.back() + 1;
        at += 2 * contours;
        at += std::size_t{2} + u16(at);  // the font's own program for small sizes is not used
        std::vector<std::uint8_t> flags;
        while (flags.size() < count) {
            const std::uint8_t flag = u8(at++);
            const int more = (flag & 8U) != 0 ? u8(at++) : 0;
            flags.insert(flags.end(), static_cast<std::size_t>(more) + 1, flag);
        }
        std::vector<Point> points(count);
        const auto read = [&](unsigned is_short, unsigned same, double Point::* axis) {
            int value = 0;
            for (std::size_t i = 0; i < count; ++i) {
                if ((flags[i] & is_short) != 0) {
                    const int step = u8(at++);
                    value += (flags[i] & same) != 0 ? step : -step;
                } else if ((flags[i] & same) == 0) {
                    value += s16(at);
                    at += 2;
                }
                points[i].*axis = value;
            }
        };
        read(2U, 16U, &Point::x);
        read(4U, 32U, &Point::y);
        std::vector<Contour> out;
        std::size_t first = 0;
        for (const std::size_t end : ends) {
            out.push_back(straight(std::span{points}.subspan(first, end + 1 - first),
                                   std::span{flags}.subspan(first, end + 1 - first)));
            first = end + 1;
        }
        return out;
    }

    // The curves of a contour as straight pieces.
    static Contour straight(std::span<const Point> p, std::span<const std::uint8_t> flags) {
        constexpr int kPieces = 8;
        const std::size_t n = p.size();
        const auto on = [&](std::size_t i) { return (flags[i % n] & 1U) != 0; };
        const auto between = [](Point a, Point b) { return Point{(a.x + b.x) / 2, (a.y + b.y) / 2}; };
        Contour out;
        for (std::size_t i = 0; i < n; ++i) {
            if (on(i)) {
                out.push_back(p[i]);
                continue;
            }
            // A point beside the curve, between two on it; two such points have one on it in their middle.
            const Point a = on(i + n - 1) ? p[(i + n - 1) % n] : between(p[(i + n - 1) % n], p[i]);
            const Point b = on(i + 1) ? p[(i + 1) % n] : between(p[i], p[(i + 1) % n]);
            for (int k = 0; k <= kPieces; ++k) {
                const double t = static_cast<double>(k) / kPieces, u = 1 - t;
                out.push_back(
                    {u * u * a.x + 2 * u * t * p[i].x + t * t * b.x, u * u * a.y + 2 * u * t * p[i].y + t * t * b.y});
            }
        }
        return out;
    }

    // A picture put together from others: a letter and its mark.
    [[nodiscard]] std::vector<Contour> composite(std::size_t at, int depth) const {
        std::vector<Contour> out;
        for (unsigned flags = 32U; (flags & 32U) != 0;) {
            flags = u16(at);
            const std::size_t part = u16(at + 2);
            at += 4;
            if ((flags & 2U) == 0) {
                throw std::runtime_error(std::format("glyph part {} is placed by points", part));
            }
            const bool words = (flags & 1U) != 0;
            const double dx = words ? s16(at) : static_cast<std::int8_t>(u8(at));
            const double dy = words ? s16(at + 2) : static_cast<std::int8_t>(u8(at + 1));
            at += words ? 4 : 2;
            std::array<double, 4> m{1, 0, 0, 1};
            const auto part_of_one = [&] {
                const double value = s16(at) / 16384.0;
                at += 2;
                return value;
            };
            if ((flags & 8U) != 0) {
                m[0] = m[3] = part_of_one();
            } else if ((flags & 64U) != 0) {
                m[0] = part_of_one();
                m[3] = part_of_one();
            } else if ((flags & 128U) != 0) {
                for (double& value : m) {
                    value = part_of_one();
                }
            }
            for (Contour contour : outline(part, depth + 1)) {
                for (Point& p : contour) {
                    p = {m[0] * p.x + m[2] * p.y + dx, m[1] * p.x + m[3] * p.y + dy};
                }
                out.push_back(std::move(contour));
            }
        }
        return out;
    }

    std::vector<std::uint8_t> bytes_;
    std::map<std::string, std::size_t> tables_{};
    std::map<char32_t, std::size_t> letters_{};
    std::map<std::size_t, std::size_t> forms_{};
    int units_ = 0;
    bool long_offsets_ = false;
    std::size_t metrics_ = 0;
    std::size_t glyphs_ = 0;
};

// ---- the pictures ---------------------------------------------------------------------------------------------------

// The heights of a font in its own units, and where they go at one size.
struct Rows {
    double small = 0, capital = 0;  // tops of x and H
    int small_rows = 0, capital_rows = 0;
    double scale = 1;

    // Round letters reach a little over the lines of the flat ones; at these sizes that would be a grey row.
    [[nodiscard]] double pixel(double y) const {
        constexpr double kOver = 40;
        const auto near = [&](double line) { return y >= line && y <= line + kOver; };
        if (y <= 0) {
            return y >= -kOver ? 0 : (y + kOver) * scale;
        }
        if (near(small)) {
            return small_rows;
        }
        if (near(capital)) {
            return capital_rows;
        }
        if (y < small) {
            return y * small_rows / small;
        }
        if (y < capital) {
            return small_rows + (y - small - kOver) * (capital_rows - small_rows) / (capital - small - kOver);
        }
        return capital_rows + (y - capital - kOver) * scale;
    }
};

struct Picture {
    int left = 0, top = 0;  // of the first column and row, from the pen and up from the line the letters stand on
    int width = 0, height = 0;
    std::vector<double> cover{};  // 0 to 1
};

// How much of each pixel lies inside the contours (every contour that goes round a place counts: letters of this font
// are laid over each other).
Picture paint(const std::vector<Contour>& contours) {
    double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
    for (const Contour& c : contours) {
        for (const Point& p : c) {
            x0 = std::min(x0, p.x);
            x1 = std::max(x1, p.x);
            y0 = std::min(y0, p.y);
            y1 = std::max(y1, p.y);
        }
    }
    if (x0 >= x1 || y0 >= y1) {
        return {};
    }
    constexpr double kNothing = 1e-6;
    Picture out;
    out.left = static_cast<int>(std::floor(x0 + kNothing));
    out.top = static_cast<int>(std::ceil(y1 - kNothing));
    out.width = static_cast<int>(std::ceil(x1 - kNothing)) - out.left;
    out.height = out.top - static_cast<int>(std::floor(y0 + kNothing));
    out.cover.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height));
    for (int row = 0; row < out.height * kFine; ++row) {
        const double y = out.top - (row + 0.5) / kFine;
        std::vector<std::pair<double, int>> cuts;
        for (const Contour& c : contours) {
            for (std::size_t i = 0; i < c.size(); ++i) {
                const Point a = c[i], b = c[(i + 1) % c.size()];
                if ((a.y <= y) != (b.y <= y)) {
                    cuts.emplace_back(a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y), a.y < b.y ? 1 : -1);
                }
            }
        }
        std::ranges::sort(cuts);
        const auto line = static_cast<std::size_t>(row / kFine) * static_cast<std::size_t>(out.width);
        int inside = 0;
        for (std::size_t i = 0; i + 1 < cuts.size(); ++i) {
            inside += cuts[i].second;
            const double from = cuts[i].first - out.left, to = cuts[i + 1].first - out.left;
            for (int x = std::max(static_cast<int>(from), 0); inside != 0 && x < out.width && x < to; ++x) {
                const double part = std::min(to, x + 1.0) - std::max(from, static_cast<double>(x));
                out.cover[line + static_cast<std::size_t>(x)] += std::max(part, 0.0) / kFine;
            }
        }
    }
    return out;
}

// The letter at the place within a pixel where its upright strokes are sharpest.
Picture sharpest(const Font& font, std::size_t glyph, const Rows& rows) {
    std::vector<Contour> outline = font.outline(glyph);
    for (Contour& c : outline) {
        for (Point& p : c) {
            p = {p.x * rows.scale, rows.pixel(p.y)};
        }
    }
    Picture best;
    double most = -1;
    for (int step = -4; step <= 4; ++step) {
        std::vector<Contour> moved = outline;
        for (Contour& c : moved) {
            for (Point& p : c) {
                p.x += step / 8.0;
            }
        }
        Picture now = paint(moved);
        double sharp = -0.02 * std::abs(step);
        for (const double c : now.cover) {
            sharp += c * c;
        }
        if (sharp > most) {
            most = sharp;
            best = std::move(now);
        }
    }
    return best;
}

// The top of a letter in the font's units.
double top_of(const Font& font, char32_t letter) {
    double top = 0;
    for (const Contour& c : font.outline(font.glyph(letter))) {
        for (const Point& p : c) {
            top = std::max(top, p.y);
        }
    }
    return top;
}

// ---- the tables -----------------------------------------------------------------------------------------------------

std::string tables(const Font& font) {
    std::string letters, dots, sizes;
    std::size_t bytes = 0, count = 0, total = 0;
    std::string line;
    const auto put = [&](int value) {
        line += std::format("{},", value);
        if (line.size() > 110) {
            dots += line + "\n";
            line.clear();
        }
        ++bytes;
    };
    for (const int height : kHeights) {
        Rows rows;
        rows.small = top_of(font, U'x');
        rows.capital = top_of(font, U'H');
        rows.scale = height / rows.small;
        rows.small_rows = height;
        rows.capital_rows = static_cast<int>(std::lround(rows.capital * rows.scale));
        const std::size_t first = total;
        int above = 0, below = 0;
        count = 0;
        for (const auto& [from, to] : kRanges) {
            for (char32_t c = from; c <= to; ++c) {
                const std::size_t glyph = font.glyph(c);
                if (glyph == 0) {
                    continue;
                }
                const Picture p = sharpest(font, glyph, rows);
                const auto advance = static_cast<int>(std::lround(font.advance(glyph) * rows.scale));
                letters += std::format("{{{},{},{},{},{},{},{}}},{}", static_cast<std::uint32_t>(c), advance, p.left,
                                       p.top, p.width, p.height, bytes, total % 5 == 4 ? "\n" : "");
                for (std::size_t i = 0; i < p.cover.size(); i += 2) {
                    const auto level = [&](std::size_t at) {
                        return at < p.cover.size()
                                   ? static_cast<int>(std::lround(std::clamp(p.cover[at], 0.0, 1.0) * kLevels))
                                   : 0;
                    };
                    put(level(i) * 16 + level(i + 1));
                }
                above = std::max(above, c < 0x180 ? p.top : 0);
                below = std::max(below, c < 0x180 ? p.height - p.top : 0);
                ++count;
                ++total;
            }
        }
        sizes += std::format("{{{},{},{},{},{},{}}},\n", height, rows.capital_rows, above, below, first, count);
    }
    dots += line + "\n";
    return std::format(
        "// Made by src/ui/tools/make_reading_letters.cpp from the font Inter, SIL Open Font License 1.1,\n"
        "// Copyright (c) 2016 The Inter Project Authors (https://github.com/rsms/inter). Do not change.\n"
        "inline constexpr std::array<LetterTable, {}> kTables{{{{\n{}}}}};\n"
        "inline constexpr std::array<LetterPlace, {}> kLetters{{{{\n{}\n}}}};\n"
        "inline constexpr std::array<std::uint8_t, {}> kDots{{{{\n{}}}}};\n",
        kHeights.size(), sizes, total, letters, bytes, dots);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const std::vector<std::string> args(argv, argv + argc);
        if (args.size() != 4) {
            throw std::runtime_error("usage: make_reading_letters FONT.ttf SHA256 OUT.inc");
        }
        std::ifstream in(args[1], std::ios::binary);
        std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        if (bytes.empty()) {
            throw std::runtime_error(std::format("{} cannot be read", args[1]));
        }
        const std::string hash = openmoo2::sha256_hex(std::span<const std::uint8_t>{bytes});
        if (hash != args[2]) {
            throw std::runtime_error(
                std::format("{} is another file: its SHA-256 is {}, expected {}", args[1], hash, args[2]));
        }
        const std::string text = tables(Font{std::move(bytes)});
        std::ofstream out(args[3], std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        if (!out) {
            throw std::runtime_error(std::format("{} cannot be written", args[3]));
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "reading letters: %s\n", e.what());
        return 1;
    }
}
