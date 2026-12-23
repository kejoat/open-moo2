// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Screen compositions: a small script of layers, texts and cursors, drawn and compared with a capture.
#include "openmoo2/viewer/compose.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <sstream>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"

namespace openmoo2::viewer {
namespace {

using Err = Unexpected<std::string>;

// Whole numbers and "X,Y".
bool to_uint(std::string_view s, std::uint64_t max, std::uint64_t& out) {
    std::uint64_t v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (s.empty() || ec != std::errc{} || end != s.data() + s.size() || v > max) {
        return false;
    }
    out = v;
    return true;
}

bool to_int(std::string_view s, std::int32_t& out) {
    std::int32_t v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (s.empty() || ec != std::errc{} || end != s.data() + s.size()) {
        return false;
    }
    out = v;
    return true;
}

bool parse_point(std::string_view s, render::Point& out) {
    const auto comma = s.find(',');
    return comma != std::string_view::npos && to_int(s.substr(0, comma), out.x) && to_int(s.substr(comma + 1), out.y);
}

// Splits a line into words; a word may contain a quoted part ("..." keeps its blanks, \" is a quote).
std::vector<std::string> split_words(std::string_view line, bool& bad_quote) {
    std::vector<std::string> words;
    std::string cur;
    bool in_word = false;
    bool in_quote = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (in_quote) {
            if (c == '\\' && i + 1 < line.size() && line[i + 1] == '"') {
                cur += '"';
                ++i;
            } else if (c == '"') {
                in_quote = false;
            } else {
                cur += c;
            }
        } else if (c == '"') {
            in_quote = true;
            in_word = true;
        } else if (c == ' ' || c == '\t' || c == '\r') {
            if (in_word) {
                words.push_back(cur);
                cur.clear();
                in_word = false;
            }
        } else {
            cur += c;
            in_word = true;
        }
    }
    bad_quote = in_quote;
    if (in_word) {
        words.push_back(cur);
    }
    return words;
}

// A refusal with its line number.
std::string at(std::size_t line, const std::string& msg) {
    OPENMOO2_LOG_DEBUG("viewer", "composition refused at line {}: {}", line, log::untrusted(msg));
    return std::format("composition line {}: {}", line, msg);
}

}  // namespace

// One command per line: size, palette, ignore, layer, text, cursor.
Expected<Composition, std::string> parse_composition(std::string_view text) {
    Composition spec;
    std::istringstream in{std::string(text)};
    std::string raw;
    std::size_t line_no = 0;
    while (std::getline(in, raw)) {
        ++line_no;
        const auto hash = raw.find('#');
        // '#' starts a comment only outside quotes; strings with '#' are rare, so require it at a word start.
        std::string line = raw;
        if (hash != std::string::npos && raw.find('"') == std::string::npos) {
            line = raw.substr(0, hash);
        }
        bool bad_quote = false;
        const auto words = split_words(line, bad_quote);
        if (words.empty() || words[0].starts_with('#')) {
            continue;
        }
        if (bad_quote) {
            return Err{at(line_no, "unterminated quote")};
        }
        const std::string& cmd = words[0];
        if (cmd == "size") {
            std::int32_t w = 0;
            std::int32_t h = 0;
            if (words.size() != 3 || !to_int(words[1], w) || !to_int(words[2], h) || w < 1 || h < 1 || w > 4096 ||
                h > 4096) {
                return Err{at(line_no, "expected: size WIDTH HEIGHT (1..4096)")};
            }
            spec.size = {w, h};
        } else if (cmd == "palette") {
            std::uint64_t n = 0;
            if (words.size() != 2 || !to_uint(words[1], 1000, n)) {
                return Err{at(line_no, "expected: palette N (palette n of FONTS.LBX)")};
            }
            spec.base_palette = static_cast<std::size_t>(n);
            spec.has_base_palette = true;
        } else if (cmd == "ignore") {
            if (words.size() != 2) {
                return Err{at(line_no, "expected: ignore X,Y,W,H")};
            }
            render::Rect r;
            std::vector<std::int32_t> v;
            std::string_view rest = words[1];
            while (true) {
                const auto comma = rest.find(',');
                std::int32_t n = 0;
                if (!to_int(rest.substr(0, comma), n)) {
                    return Err{at(line_no, std::format("bad number in '{}'", words[1]))};
                }
                v.push_back(n);
                if (comma == std::string_view::npos) {
                    break;
                }
                rest.remove_prefix(comma + 1);
            }
            if (v.size() != 4) {
                return Err{at(line_no, "expected: ignore X,Y,W,H")};
            }
            r = {v[0], v[1], v[2], v[3]};
            spec.ignore.push_back(r);
        } else if (cmd == "layer") {
            Step s;
            s.kind = Step::Kind::layer;
            s.line = line_no;
            if (words.size() < 2) {
                return Err{at(line_no, "expected: layer ARCHIVE:ENTRY[:FRAME][@X,Y] [alone]")};
            }
            std::string_view w = words[1];
            if (const auto atpos = w.find('@'); atpos != std::string_view::npos) {
                if (!parse_point(w.substr(atpos + 1), s.layer.pos)) {
                    return Err{at(line_no, std::format("bad position in '{}' (expected @X,Y)", words[1]))};
                }
                w = w.substr(0, atpos);
            }
            const auto c1 = w.find(':');
            if (c1 == std::string_view::npos) {
                return Err{at(line_no, std::format("'{}' needs ARCHIVE:ENTRY", words[1]))};
            }
            s.layer.archive = upper_ascii(w.substr(0, c1));
            if (!s.layer.archive.ends_with(".LBX")) {
                s.layer.archive += ".LBX";
            }
            std::string_view rest = w.substr(c1 + 1);
            const auto c2 = rest.find(':');
            std::uint64_t entry = 0;
            std::uint64_t frame = 0;
            if (!to_uint(rest.substr(0, c2), 65535, entry) ||
                (c2 != std::string_view::npos && !to_uint(rest.substr(c2 + 1), 65535, frame))) {
                return Err{at(line_no, std::format("bad entry or frame number in '{}'", words[1]))};
            }
            s.layer.entry = static_cast<std::size_t>(entry);
            s.layer.frame = static_cast<std::size_t>(frame);
            for (std::size_t i = 2; i < words.size(); ++i) {
                if (words[i] == "alone") {
                    s.layer.alone = true;
                } else {
                    return Err{at(line_no, std::format("unknown layer option '{}'", words[i]))};
                }
            }
            spec.steps.push_back(std::move(s));
        } else if (cmd == "text") {
            Step s;
            s.kind = Step::Kind::text;
            s.line = line_no;
            bool have_text = false;
            bool have_pos = false;
            bool have_font = false;
            for (std::size_t i = 1; i < words.size(); ++i) {
                const std::string& w = words[i];
                std::uint64_t n = 0;
                if (w.starts_with("font=") && to_uint(std::string_view(w).substr(5), formats::kFontCount - 1, n)) {
                    s.text.font = static_cast<std::size_t>(n);
                    have_font = true;
                } else if (w.starts_with("style=") && to_uint(std::string_view(w).substr(6), 5, n)) {
                    s.text.style = static_cast<unsigned>(n);
                } else if (w.starts_with("outline=") && to_uint(std::string_view(w).substr(8), 255, n)) {
                    s.text.outline = static_cast<std::uint8_t>(n);
                } else if (w.starts_with("colours=")) {
                    std::string_view rest = std::string_view(w).substr(8);
                    while (!rest.empty()) {
                        const auto comma = rest.find(',');
                        if (!to_uint(rest.substr(0, comma), 255, n) ||
                            s.text.colours.size() >= formats::kFontColourSlots) {
                            return Err{at(line_no, std::format("bad colour list '{}' (1..8 palette indices)", w))};
                        }
                        s.text.colours.push_back(static_cast<std::uint8_t>(n));
                        if (comma == std::string_view::npos) {
                            break;
                        }
                        rest.remove_prefix(comma + 1);
                    }
                } else if (w.starts_with('@') && parse_point(std::string_view(w).substr(1), s.text.pos)) {
                    have_pos = true;
                } else if (i + 1 == words.size() && !have_text) {
                    s.text.text = w;
                    have_text = true;
                } else {
                    return Err{at(line_no, std::format("cannot read '{}'", w))};
                }
            }
            if (!have_text || !have_pos || !have_font || s.text.colours.empty()) {
                return Err{at(line_no, "expected: text font=N colours=A,B,... @X,Y \"string\" [style=N outline=I]")};
            }
            spec.steps.push_back(std::move(s));
        } else if (cmd == "cursor") {
            Step s;
            s.kind = Step::Kind::cursor;
            s.line = line_no;
            std::uint64_t n = 0;
            if (words.size() != 3 || !to_uint(words[1], formats::kCursorCount - 1, n) || !words[2].starts_with('@') ||
                !parse_point(std::string_view(words[2]).substr(1), s.cursor.pos)) {
                return Err{at(line_no, "expected: cursor N @X,Y (N 0..19)")};
            }
            s.cursor.index = static_cast<std::size_t>(n);
            spec.steps.push_back(std::move(s));
        } else {
            return Err{at(line_no, std::format("unknown command '{}'", cmd))};
        }
    }
    if (!spec.has_base_palette) {
        return Err{"composition: the base palette line (palette N) is missing"};
    }
    return spec;
}

// Three bytes per pixel.
std::vector<std::uint8_t> canvas_to_rgb(const render::Framebuffer8& canvas, const formats::Palette& pal) {
    std::vector<std::uint8_t> out(canvas.pixels().size() * 3);
    std::size_t o = 0;
    for (const std::uint8_t v : canvas.pixels()) {
        const formats::Rgb& c = pal.colors[v];
        out[o++] = c.r;
        out[o++] = c.g;
        out[o++] = c.b;
    }
    return out;
}

// Runs the steps in order; a layer with an own palette part changes the palette of the whole picture.
Expected<Composed, std::string> compose(const Composition& spec, Catalog& catalog) {
    auto base = catalog.font_palette(spec.base_palette);
    if (!base) {
        return Err{base.error()};
    }
    Composed out;
    out.canvas.resize(spec.size);
    out.covered.assign(static_cast<std::size_t>(spec.size.w) * static_cast<std::size_t>(spec.size.h), 0);
    formats::Vga6Palette pal = base->colours;
    const auto draw = [&](render::Point p, std::uint8_t index) {
        if (p.x < 0 || p.y < 0 || p.x >= spec.size.w || p.y >= spec.size.h) {
            return;
        }
        out.canvas.put(p, index);
        out.covered[static_cast<std::size_t>(p.y) * static_cast<std::size_t>(spec.size.w) +
                    static_cast<std::size_t>(p.x)] = 1;
    };
    std::optional<formats::FontFile> fonts;
    for (const Step& s : spec.steps) {
        if (s.kind == Step::Kind::layer) {
            const LayerStep& l = s.layer;
            const std::string name = std::format("{}:{}:{}", l.archive, l.entry, l.frame);
            auto ar = catalog.open(l.archive);
            if (!ar) {
                return Err{at(s.line, ar.error())};
            }
            if ((*ar)->file.kind != formats::LbxFileKind::archive || l.entry >= (*ar)->file.archive.count()) {
                return Err{at(s.line, std::format("{} has no entry {}", l.archive, l.entry))};
            }
            const auto& bytes = (*ar)->file.archive.entries[l.entry];
            auto pic = formats::parse_picture(bytes, name);
            if (!pic) {
                return Err{at(s.line, pic.error().message)};
            }
            if (l.frame >= pic->frame_count) {
                return Err{at(s.line, std::format("{} has {} frames, not frame {}", name, pic->frame_count, l.frame))};
            }
            if (pic->palette) {
                const formats::PalettePart* part = &*pic->palette;
                pal = formats::compose_palette(pal, std::span<const formats::PalettePart* const>(&part, 1));
            }
            auto frame = l.alone ? formats::decode_frame_alone(bytes, *pic, l.frame, name)
                                 : formats::decode_frame(bytes, *pic, l.frame, name);
            if (!frame) {
                return Err{at(s.line, frame.error().message)};
            }
            for (std::int32_t y = 0; y < pic->height; ++y) {
                for (std::int32_t x = 0; x < pic->width; ++x) {
                    const std::size_t i = static_cast<std::size_t>(y) * pic->width + static_cast<std::size_t>(x);
                    if (frame->mask[i] != 0) {
                        draw({l.pos.x + x, l.pos.y + y}, frame->pixels[i]);
                    }
                }
            }
        } else if (s.kind == Step::Kind::text) {
            if (!fonts) {
                auto ff = catalog.fonts();
                if (!ff) {
                    return Err{at(s.line, ff.error())};
                }
                fonts = std::move(*ff);
            }
            std::array<std::uint8_t, formats::kFontColourSlots> slots{};
            for (std::size_t i = 0; i < slots.size(); ++i) {
                slots[i] = s.text.colours[std::min(i, s.text.colours.size() - 1)];
            }
            const std::span<const std::uint8_t> chars(reinterpret_cast<const std::uint8_t*>(s.text.text.data()),
                                                      s.text.text.size());
            auto rt = s.text.style == 0
                          ? formats::render_text(*fonts, s.text.font, chars, slots)
                          : formats::render_styled(*fonts, s.text.font, chars, slots, s.text.style, s.text.outline);
            if (!rt) {
                return Err{at(s.line, rt.error().message)};
            }
            for (const formats::TextPixel& p : rt->pixels) {
                draw({s.text.pos.x + p.x, s.text.pos.y + p.y}, p.colour);
            }
        } else {
            auto pe = catalog.font_palette(spec.base_palette);
            if (!pe) {
                return Err{at(s.line, pe.error())};
            }
            const auto& cur = pe->cursors[s.cursor.index];
            for (std::size_t i = 0; i < cur.size(); ++i) {
                if (cur[i] != 0) {
                    draw({s.cursor.pos.x + static_cast<std::int32_t>(i % formats::kCursorSize),
                          s.cursor.pos.y + static_cast<std::int32_t>(i / formats::kCursorSize)},
                         cur[i]);
                }
            }
        }
    }
    out.palette = formats::to_palette(pal);
    return out;
}

Expected<CompareResult, std::string> compare_with_capture(const Composition& spec, const Composed& composed,
                                                          const RgbImage& capture) {
    if (static_cast<std::int64_t>(capture.width) != spec.size.w ||
        static_cast<std::int64_t>(capture.height) != spec.size.h) {
        return Err{std::format("the capture is {}x{} but the composition is {}x{}", capture.width, capture.height,
                               spec.size.w, spec.size.h)};
    }
    // Each pixel counts as ignored, uncovered, equal or different; differences are red in the diff picture.
    CompareResult r;
    r.total = static_cast<std::size_t>(capture.width) * capture.height;
    r.diff_rgb.resize(r.total * 3);
    const std::vector<std::uint8_t> mine = canvas_to_rgb(composed.canvas, composed.palette);
    for (std::size_t i = 0; i < r.total; ++i) {
        const render::Point p{static_cast<std::int32_t>(i % capture.width),
                              static_cast<std::int32_t>(i / capture.width)};
        const bool ign = std::ranges::any_of(spec.ignore, [&](const render::Rect& rc) { return rc.contains(p); });
        const std::uint8_t* c = &capture.rgb[i * 3];
        std::uint8_t* d = &r.diff_rgb[i * 3];
        if (ign) {
            ++r.ignored;
        } else if (composed.covered[i] == 0) {
            ++r.uncovered;
        } else if (std::equal(c, c + 3, &mine[i * 3])) {
            ++r.equal;
        } else {
            ++r.differ;
            d[0] = 255;
            d[1] = 0;
            d[2] = 0;
            continue;
        }
        d[0] = static_cast<std::uint8_t>(c[0] / 2);
        d[1] = static_cast<std::uint8_t>(c[1] / 2);
        d[2] = static_cast<std::uint8_t>(c[2] / 2);
    }
    return r;
}

}  // namespace openmoo2::viewer
