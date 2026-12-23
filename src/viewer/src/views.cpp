// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The viewer's views of one entry: picture, palette and cursors, font file and hex dump.
#include "views.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/viewer/animation.hpp"
#include "openmoo2/viewer/mini_font.hpp"
#include "openmoo2/viewer/wrap.hpp"

namespace openmoo2::viewer {

using formats::Palette;
using formats::Rgb;

// Index of the palette colour closest to an RGB value.
std::uint8_t nearest_index(const Palette& palette, int r, int g, int b) noexcept {
    std::uint8_t best = 0;
    int best_d = 1 << 30;
    for (std::size_t i = 0; i < palette.colors.size(); ++i) {
        const Rgb& c = palette.colors[i];
        const int dr = c.r - r;
        const int dg = c.g - g;
        const int db = c.b - b;
        const int d = dr * dr + dg * dg + db * db;
        if (d < best_d) {
            best_d = d;
            best = static_cast<std::uint8_t>(i);
        }
    }
    return best;
}

// The viewer's own text and frame colours, as near as a game palette has them.
UiColours UiColours::nearest_in(const Palette& p) {
    UiColours c;
    c.black = nearest_index(p, 0, 0, 0);
    c.white = nearest_index(p, 255, 255, 255);
    c.grey = nearest_index(p, 170, 170, 170);
    c.dark = nearest_index(p, 64, 64, 64);
    c.accent = nearest_index(p, 255, 224, 64);
    return c;
}

// The palette of the lists and of views without a picture.
Palette ui_palette() {
    Palette p;
    p.colors[0] = {0, 0, 0};
    p.colors[1] = {255, 255, 255};
    p.colors[2] = {170, 170, 170};
    p.colors[3] = {64, 64, 64};
    p.colors[4] = {255, 224, 64};
    p.colors[5] = {255, 96, 96};
    p.colors[6] = {96, 224, 255};
    p.colors[7] = {128, 255, 128};
    for (std::size_t i = 0; i < 8; ++i) {  // 16..23: shading ramp for fonts with several colour slots
        const auto v = static_cast<std::uint8_t>(255 - i * 20);
        p.colors[16 + i] = {v, v, v};
    }
    return p;
}

void fill_canvas(ViewCanvas& t, std::uint8_t index) {
    t.canvas.fill(index);
}

namespace {

// Width of the viewer's canvas.
constexpr int kViewW = 640;

std::string hex2(std::uint8_t v) {
    return std::format("{:02X}", v);
}

// ---- picture view --------------------------------------------------------------------------------------------------

// A picture or animation, frame by frame, with a choice of palettes.
class PictureView final : public EntryView {
public:
    PictureView(const EntryContext& c, formats::Picture pic)
        : catalog_(c.catalog),
          bytes_(c.bytes),
          name_(std::format("{}:{}", c.archive->name, c.index)),
          pic_(std::move(pic)) {
        palette_count_ = catalog_.font_palette_count();
        choice_ = palette_count_ > 0 ? 1 : 0;
        use_embedded_ = pic_.palette.has_value();
        archive_ = c.archive;  // keeps `bytes_` alive
        blend_cache_.fill(-1);
    }

    void draw(ViewCanvas& t) override {
        // Palette, then the wanted frame (decoded anew only when it changed), then its pixels at the zoom.
        build_palette();
        t.palette = display_;
        const UiColours ui = UiColours::nearest_in(display_);
        t.canvas.fill(ui.black);
        error_.clear();
        if (!frame_ || frame_index_ != cached_index_ || cached_alone_ != alone_) {
            auto f = alone_ ? formats::decode_frame_alone(bytes_, pic_, frame_index_, name_)
                            : formats::decode_frame(bytes_, pic_, frame_index_, name_);
            if (f) {
                frame_ = std::move(*f);
                cached_index_ = frame_index_;
                cached_alone_ = alone_;
            } else {
                frame_.reset();
                error_ = f.error().message;
            }
        }
        if (!frame_) {
            draw_text(t.canvas, 8, 8, "CANNOT DECODE THIS FRAME", ui.accent);
            draw_text(t.canvas, 8, 24, error_.substr(0, 76), ui.white);
            return;
        }
        const std::int32_t w = pic_.width;
        const std::int32_t h = pic_.height;
        std::int32_t z = zoom_;
        if (z <= 0) {
            z = std::clamp(std::min(kViewW / w, std::max(1, t.height / h)), 1, 8);
        }
        const std::int32_t x0 = std::max(0, (kViewW - w * z) / 2);
        const std::int32_t y0 = std::max(0, (t.height - h * z) / 2);
        const std::uint8_t b0 = checker_ ? nearest_index(display_, 64, 64, 64) : ui.black;
        const std::uint8_t b1 = checker_ ? nearest_index(display_, 96, 96, 96) : ui.black;
        for (std::int32_t y = 0; y < h; ++y) {
            for (std::int32_t x = 0; x < w; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * pic_.width + static_cast<std::size_t>(x);
                const bool odd = (((x / 8) + (y / 8)) & 1) != 0;
                const std::uint8_t back = odd ? b1 : b0;
                std::uint8_t v = back;
                if (frame_->mask[i] != 0) {
                    v = frame_->pixels[i];
                    if (pic_.translucent() && v >= formats::kBlendFirst) {
                        v = blend(v, back, odd);
                    }
                }
                if (z == 1) {
                    t.canvas.put({x0 + x, y0 + y}, v);
                } else {
                    t.canvas.fill_rect({x0 + x * z, y0 + y * z, z, z}, v);
                }
            }
        }
    }

    bool on_key(KeyPress k) override {
        const auto count = static_cast<std::size_t>(pic_.frame_count);
        switch (k.key) {
            case Key::left:
                frame_index_ = (frame_index_ + count - 1) % count;
                playing_ = false;
                return true;
            case Key::right:
                frame_index_ = (frame_index_ + 1) % count;
                playing_ = false;
                return true;
            case Key::home:
                frame_index_ = 0;
                playing_ = false;
                return true;
            case Key::end:
                frame_index_ = count - 1;
                playing_ = false;
                return true;
            case Key::space:
                playing_ = !playing_ && count > 1;
                acc_ms_ = 0;
                return true;
            case Key::character:
                break;
            default:
                return false;
        }
        switch (k.ch) {
            case 'p':
                choice_ = (choice_ + 1) % (palette_count_ + 1);
                return true;
            case 'o':
                choice_ = (choice_ + palette_count_) % (palette_count_ + 1);
                return true;
            case 'e':
                if (pic_.palette) {
                    use_embedded_ = !use_embedded_;
                }
                return true;
            case 'a':
                alone_ = !alone_;
                return true;
            case 't':
                checker_ = !checker_;
                return true;
            case 'l':
                rule_ = rule_ == LoopRule::memory ? LoopRule::stream : LoopRule::memory;
                return true;
            case '=':
                zoom_ = std::min(8, zoom_ + 1);
                return true;
            case '-':
                zoom_ = std::max(1, zoom_ <= 0 ? 1 : zoom_ - 1);
                return true;
            case 'z':
                zoom_ = 0;
                return true;
            case 'g':
                choice_ = 0;
                return true;
            default:
                if (k.ch >= '0' && k.ch <= '9' && static_cast<std::size_t>(k.ch - '0') < palette_count_) {
                    choice_ = static_cast<std::size_t>(k.ch - '0') + 1;  // font palette n
                    return true;
                }
                return false;
        }
    }

    void tick(std::uint32_t ms) override {
        if (!playing_) {
            return;
        }
        acc_ms_ += ms;
        while (acc_ms_ >= kFrameMs) {
            acc_ms_ -= kFrameMs;
            frame_index_ = next_frame(pic_, frame_index_, rule_);
        }
    }

    [[nodiscard]] std::string status() const override {
        std::string pal = choice_ == 0 ? "grey ramp" : std::format("font palette {}", choice_ - 1);
        if (pic_.palette) {
            pal += use_embedded_ ? std::format(" + part {}..{}", pic_.palette->start,
                                               pic_.palette->start + pic_.palette->colours.size() - 1)
                                 : " (part off)";
        }
        std::string flags;
        if (pic_.complete_frames())
            flags += " complete";
        if (pic_.translucent())
            flags += " translucent~";
        if ((pic_.flags & formats::kFlagLoopMode) != 0)
            flags += " loopflag";
        return std::format("{}x{} frame {}/{}{}{} {} [{}] zoom {}{}", pic_.width, pic_.height, frame_index_,
                           pic_.frame_count, playing_ ? " PLAY" : "", alone_ ? " alone" : "", pal, to_string(rule_),
                           zoom_ <= 0 ? std::string("auto") : std::format("{}x", zoom_), flags);
    }

    [[nodiscard]] std::vector<std::string> help() const override {
        return {"PICTURE",
                "Left Right  frame      Home End  first/last   Space  play/pause",
                "0-9  font palette n    P O  next/previous palette    G  grey ramp",
                "E  embedded palette part on/off    A  frame alone / composed",
                "T  checker/black backdrop    Z  auto zoom    L  loop rule (hypotheses)",
                "= (plus)  zoom in    - (minus)  zoom out    1x to 8x"};
    }

    [[nodiscard]] std::size_t frame() const noexcept { return frame_index_; }

private:
    // Grey ramp or a font palette, with the picture's own part on top.
    void build_palette() {
        formats::Vga6Palette base{};
        if (choice_ == 0) {
            for (std::size_t i = 0; i < base.size(); ++i) {
                const auto v = static_cast<std::uint8_t>(i / 4);
                base[i] = {v, v, v};
            }
        } else if (auto pe = catalog_.font_palette(choice_ - 1)) {
            base = pe->colours;
        }
        if (use_embedded_ && pic_.palette) {
            const formats::PalettePart* part = &*pic_.palette;
            base = formats::compose_palette(base, std::span<const formats::PalettePart* const>(&part, 1));
        }
        const Palette p = formats::to_palette(base);
        if (!(p == display_)) {
            display_ = p;
            blend_cache_.fill(-1);
        }
    }

    // Approximation for the blend classes: closest palette colour to the blend of the backdrop colour (the game's own
    // closest-colour metric is not read yet, docs/re/formats/lbx-images.md).
    std::uint8_t blend(std::uint8_t v, std::uint8_t back, bool odd) {
        const std::size_t k = static_cast<std::size_t>(v - formats::kBlendFirst) * 2 + (odd ? 1 : 0);
        if (blend_cache_[k] < 0) {
            if (!blends_loaded_) {
                blends_loaded_ = true;
                blends_[0] = {50, 0, 0, 0};
                if (auto ff = catalog_.fonts()) {
                    blends_ = ff->blends;
                    blends_[0] = {50, 0, 0, 0};
                }
            }
            const formats::BlendColour& b = blends_[v - formats::kBlendFirst];
            const Rgb bc{formats::expand_6bit(b.r), formats::expand_6bit(b.g), formats::expand_6bit(b.b)};
            const Rgb o = display_.colors[back];
            const int p = b.percent;
            blend_cache_[k] = nearest_index(display_, (o.r * (100 - p) + bc.r * p) / 100,
                                            (o.g * (100 - p) + bc.g * p) / 100, (o.b * (100 - p) + bc.b * p) / 100);
        }
        return static_cast<std::uint8_t>(blend_cache_[k]);
    }

    Catalog& catalog_;
    std::span<const std::uint8_t> bytes_;
    std::string name_;
    formats::Picture pic_;
    ArchiveHandle archive_;
    std::size_t palette_count_ = 0;
    std::size_t choice_ = 0;  // 0 = grey ramp, n = font palette n - 1
    bool use_embedded_ = false;
    bool alone_ = false;
    bool checker_ = true;
    bool playing_ = false;
    LoopRule rule_ = LoopRule::memory;
    std::int32_t zoom_ = 0;
    std::size_t frame_index_ = 0;
    std::uint32_t acc_ms_ = 0;
    std::optional<formats::Frame> frame_;
    std::size_t cached_index_ = 0;
    bool cached_alone_ = false;
    std::string error_;
    Palette display_{};
    std::array<int, 32> blend_cache_{};
    bool blends_loaded_ = false;
    std::array<formats::BlendColour, formats::kFontBlendCount> blends_{};
};

// ---- palette view --------------------------------------------------------------------------------------------------

// A palette entry: its 256 colours and the mouse cursors.
class PaletteView final : public EntryView {
public:
    explicit PaletteView(formats::PaletteEntry pe) : pe_(std::move(pe)), pal_(formats::to_palette(pe_.colours)) {}

    void draw(ViewCanvas& t) override {
        t.palette = pal_;
        const UiColours ui = UiColours::nearest_in(pal_);
        t.canvas.fill(ui.black);
        constexpr int kCell = 22;
        for (int i = 0; i < 256; ++i) {
            const int x = 16 + (i % 16) * kCell;
            const int y = 16 + (i / 16) * kCell;
            t.canvas.fill_rect({x, y, kCell - 2, kCell - 2}, static_cast<std::uint8_t>(i));
        }
        const int sx = 16 + static_cast<int>(sel_ % 16) * kCell;
        const int sy = 16 + static_cast<int>(sel_ / 16) * kCell;
        const std::uint8_t wh = ui.white;
        t.canvas.fill_rect({sx - 2, sy - 2, kCell + 2, 1}, wh);
        t.canvas.fill_rect({sx - 2, sy + kCell - 1, kCell + 2, 1}, wh);
        t.canvas.fill_rect({sx - 2, sy - 2, 1, kCell + 2}, wh);
        t.canvas.fill_rect({sx + kCell - 1, sy - 2, 1, kCell + 2}, wh);
        // The 20 mouse cursors at 2x, drawn with this palette (0 = transparent, shown on dark grey).
        for (std::size_t c = 0; c < formats::kCursorCount; ++c) {
            const int cx = 400 + static_cast<int>(c % 4) * 56;
            const int cy = 16 + static_cast<int>(c / 4) * 56;
            t.canvas.fill_rect({cx, cy, 52, 52}, ui.dark);
            for (std::size_t i = 0; i < pe_.cursors[c].size(); ++i) {
                const std::uint8_t v = pe_.cursors[c][i];
                if (v != 0) {
                    t.canvas.fill_rect({cx + static_cast<int>(i % formats::kCursorSize) * 2 + 2,
                                        cy + static_cast<int>(i / formats::kCursorSize) * 2 + 2, 2, 2},
                                       v);
                }
            }
            if (c == cursor_) {
                t.canvas.fill_rect({cx, cy + 52, 52, 1}, ui.white);
            }
        }
        const Rgb& rgb = pal_.colors[sel_];
        const formats::Vga6& v6 = pe_.colours[sel_];
        draw_text(t.canvas, 16, 16 + 16 * kCell + 8,
                  std::format("COLOUR {}  6-BIT {} {} {}  8-BIT {} {} {}", sel_, v6.r, v6.g, v6.b, rgb.r, rgb.g, rgb.b),
                  ui.white);
        draw_text(t.canvas, 400, 16 + 5 * 56 + 4, std::format("CURSOR {} (C: NEXT)", cursor_), ui.white);
    }

    bool on_key(KeyPress k) override {
        switch (k.key) {
            case Key::left:
                sel_ = (sel_ + 255) % 256;
                return true;
            case Key::right:
                sel_ = (sel_ + 1) % 256;
                return true;
            case Key::up:
                sel_ = (sel_ + 240) % 256;
                return true;
            case Key::down:
                sel_ = (sel_ + 16) % 256;
                return true;
            case Key::home:
                sel_ = 0;
                return true;
            case Key::end:
                sel_ = 255;
                return true;
            case Key::character:
                if (k.ch == 'c') {
                    cursor_ = (cursor_ + 1) % formats::kCursorCount;
                    return true;
                }
                return false;
            default:
                return false;
        }
    }

    [[nodiscard]] std::string status() const override {
        return std::format("palette + 20 cursors; colour {} cursor {}", sel_, cursor_);
    }
    [[nodiscard]] std::vector<std::string> help() const override {
        return {"PALETTE ENTRY", "Arrows  select a colour (6-bit and 8-bit values in the status line)",
                "Home End  first / last colour    C  next of the 20 mouse cursors"};
    }

private:
    formats::PaletteEntry pe_;
    Palette pal_;
    std::size_t sel_ = 0;
    std::size_t cursor_ = 0;
};

// ---- font view -----------------------------------------------------------------------------------------------------

// A font file: every glyph of a font, or sample lines in all of them.
class FontView final : public EntryView {
public:
    explicit FontView(formats::FontFile ff) : ff_(std::move(ff)) {}

    void draw(ViewCanvas& t) override {
        t.palette = ui_palette();
        t.canvas.fill(0);
        std::array<std::uint8_t, formats::kFontColourSlots> colours{};
        for (std::size_t i = 0; i < colours.size(); ++i) {
            colours[i] = static_cast<std::uint8_t>(16 + i);
        }
        if (sample_) {
            draw_sample(t, colours);
        } else {
            draw_sheet(t, colours);
        }
    }

    bool on_key(KeyPress k) override {
        switch (k.key) {
            case Key::tab:
                sample_ = !sample_;
                return true;
            case Key::page_up:
                font_ = (font_ + formats::kFontCount - 1) % formats::kFontCount;
                return true;
            case Key::page_down:
                font_ = (font_ + 1) % formats::kFontCount;
                return true;
            case Key::left:
                if (!sample_)
                    code_ = (code_ + 255) % 256;
                return true;
            case Key::right:
                if (!sample_)
                    code_ = (code_ + 1) % 256;
                return true;
            case Key::up:
                if (sample_)
                    style_ = (style_ + 5) % 6;
                else
                    code_ = (code_ + 240) % 256;
                return true;
            case Key::down:
                if (sample_)
                    style_ = (style_ + 1) % 6;
                else
                    code_ = (code_ + 16) % 256;
                return true;
            default:
                return false;
        }
    }

    [[nodiscard]] std::string status() const override {
        const formats::Font& f = ff_.fonts[font_];
        if (sample_) {
            return std::format("font file, sample text, style {} (Up Down), PgUp PgDn font {}", style_, font_);
        }
        return std::format("font {}: height {} hspace {} vspace {}; char {} width {}", font_, f.height, f.hspace,
                           f.vspace, code_, f.widths[code_]);
    }
    [[nodiscard]] std::vector<std::string> help() const override {
        return {"FONT FILE", "PgUp PgDn  font 0..5    Tab  glyph sheet / sample text",
                "sheet: Left Right Up Down  select a character",
                "sample: Up Down  outline style 0..5 (long lines wrap)"};
    }

private:
    void draw_sheet(ViewCanvas& t, const std::array<std::uint8_t, 8>& colours) {
        const formats::Font& f = ff_.fonts[font_];
        const int ch = std::max<int>(f.height + 3, 12);
        const int cw = 38;
        for (int code = 0; code < 256; ++code) {
            const int x = 8 + (code % 16) * cw;
            const int y = 8 + (code / 16) * ch;
            if (static_cast<std::size_t>(code) == code_) {
                t.canvas.fill_rect({x - 2, y - 1, cw - 2, ch - 1}, 3);
            }
            const std::uint8_t byte = static_cast<std::uint8_t>(code);
            if (auto rt = formats::render_text(ff_, font_, std::span<const std::uint8_t>(&byte, 1), colours)) {
                for (const formats::TextPixel& p : rt->pixels) {
                    t.canvas.put({x + p.x, y + p.y}, p.colour);
                }
            }
        }
    }

    void draw_sample(ViewCanvas& t, const std::array<std::uint8_t, 8>& colours) {
        static constexpr std::array<std::string_view, 3> lines = {
            "The quick brown fox jumps over the lazy dog 0123456789", "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG",
            "Master of Orion II: Battle at Antares !?.,;:+-*/()"};
        constexpr std::size_t kMaxWidth = kViewW - 12 - 12 - 4;  // left margin, right margin, outline passes
        int y = 8;
        for (std::size_t f = 0; f < formats::kFontCount; ++f) {
            const formats::Font& fd = ff_.fonts[f];
            const auto measure = [&](std::string_view text) -> std::size_t {
                const std::span<const std::uint8_t> chars(reinterpret_cast<const std::uint8_t*>(text.data()),
                                                          text.size());
                auto rt = formats::render_text(ff_, f, chars, colours);
                return rt ? rt->advance : 0;
            };
            for (std::size_t l = 0; l < lines.size(); ++l) {
                if (f != font_ && l != 0) {
                    continue;
                }
                for (const std::string& part : wrap_words(lines[l], kMaxWidth, measure)) {
                    const std::span<const std::uint8_t> chars(reinterpret_cast<const std::uint8_t*>(part.data()),
                                                              part.size());
                    auto rt = style_ == 0 ? formats::render_text(ff_, f, chars, colours)
                                          : formats::render_styled(ff_, f, chars, colours, style_, 3);
                    if (rt) {
                        for (const formats::TextPixel& p : rt->pixels) {
                            t.canvas.put({12 + p.x, y + p.y}, p.colour);
                        }
                    }
                    y += fd.height + fd.vspace + 4;
                }
            }
        }
    }

    formats::FontFile ff_;
    std::size_t font_ = 1;
    std::size_t code_ = 65;
    unsigned style_ = 0;
    bool sample_ = false;
};

// ---- hex dump ------------------------------------------------------------------------------------------------------

// Any entry as bytes, 16 per line.
class HexView final : public EntryView {
public:
    explicit HexView(const EntryContext& c) : archive_(c.archive), bytes_(c.bytes), type_(c.type) {}

    void draw(ViewCanvas& t) override {
        t.palette = ui_palette();
        t.canvas.fill(0);
        const int rows = std::max(1, t.height / kRowHeight - 1);
        rows_ = rows;
        const std::size_t total_lines = (bytes_.size() + 15) / 16;
        first_ = std::min(
            first_, total_lines > static_cast<std::size_t>(rows) ? total_lines - static_cast<std::size_t>(rows) : 0);
        draw_text(t.canvas, 8, 2, std::format("{} BYTES, TYPE GUESS: {}", bytes_.size(), formats::to_string(type_)), 4);
        for (int r = 0; r < rows; ++r) {
            const std::size_t line = first_ + static_cast<std::size_t>(r);
            if (line >= total_lines) {
                break;
            }
            std::string s = std::format("{:08X}  ", line * 16);
            std::string asc;
            for (std::size_t i = 0; i < 16; ++i) {
                const std::size_t o = line * 16 + i;
                if (o < bytes_.size()) {
                    s += hex2(bytes_[o]) + ' ';
                    asc += (bytes_[o] >= 32 && bytes_[o] < 127) ? static_cast<char>(bytes_[o]) : '.';
                } else {
                    s += "   ";
                }
            }
            draw_text(t.canvas, 8, 16 + r * kRowHeight, s + " " + asc, 1);
        }
    }

    bool on_key(KeyPress k) override {
        const std::size_t page = static_cast<std::size_t>(std::max(1, rows_ - 1));
        switch (k.key) {
            case Key::up:
                first_ = first_ > 0 ? first_ - 1 : 0;
                return true;
            case Key::down:
                ++first_;
                return true;
            case Key::page_up:
                first_ = first_ > page ? first_ - page : 0;
                return true;
            case Key::page_down:
                first_ += page;
                return true;
            case Key::home:
                first_ = 0;
                return true;
            case Key::end:
                first_ = (bytes_.size() + 15) / 16;
                return true;
            default:
                return false;
        }
    }

    [[nodiscard]] std::string status() const override {
        return std::format("hex dump, {} bytes, line {}", bytes_.size(), first_);
    }
    [[nodiscard]] std::vector<std::string> help() const override {
        return {"HEX DUMP", "Up Down  one line    PgUp PgDn  one page    Home End  start / end"};
    }

private:
    ArchiveHandle archive_;
    std::span<const std::uint8_t> bytes_;
    formats::EntryType type_;
    std::size_t first_ = 0;
    int rows_ = 20;
};

}  // namespace

// The views the model offers; the first one that accepts an entry shows it.
EntryViewProvider hex_provider() {
    return {.name = "hex",
            .accepts = [](const EntryContext&) { return true; },
            .create = [](const EntryContext& c) -> std::unique_ptr<EntryView> { return std::make_unique<HexView>(c); }};
}

std::vector<EntryViewProvider> builtin_providers() {
    std::vector<EntryViewProvider> v;
    v.push_back(sound_list_provider());
    v.push_back(sound_provider());
    v.push_back(text_provider());
    v.push_back({.name = "picture",
                 .accepts =
                     [](const EntryContext& c) {
                         return (c.type == formats::EntryType::image || c.type == formats::EntryType::image_anim) &&
                                formats::parse_picture(c.bytes).has_value();
                     },
                 .create = [](const EntryContext& c) -> std::unique_ptr<EntryView> {
                     auto pic = formats::parse_picture(c.bytes, std::format("{}:{}", c.archive->name, c.index));
                     return std::make_unique<PictureView>(c, std::move(*pic));
                 }});
    v.push_back({.name = "palette",
                 .accepts =
                     [](const EntryContext& c) {
                         return c.bytes.size() == formats::kPaletteEntrySize &&
                                formats::parse_palette_entry(c.bytes).has_value();
                     },
                 .create = [](const EntryContext& c) -> std::unique_ptr<EntryView> {
                     return std::make_unique<PaletteView>(std::move(*formats::parse_palette_entry(c.bytes)));
                 }});
    v.push_back({.name = "font",
                 .accepts =
                     [](const EntryContext& c) {
                         return c.index == 0 && c.archive->name.find("FONTS") != std::string::npos &&
                                formats::parse_font_file(c.bytes).has_value();
                     },
                 .create = [](const EntryContext& c) -> std::unique_ptr<EntryView> {
                     return std::make_unique<FontView>(std::move(*formats::parse_font_file(c.bytes)));
                 }});
    return v;
}

}  // namespace openmoo2::viewer
