// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/native_look.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <utility>

#include "letter_hole.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/units.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kGameArchive = "GAME.LBX";
constexpr std::string_view kBufferArchive = "BUFFER0.LBX";
constexpr std::string_view kRaceOptArchive = "RACEOPT.LBX";
constexpr std::string_view kPatchArchive = "PATCH13.LBX";
constexpr std::size_t kMetalPalette = 0;
constexpr std::size_t kConsolePalette = 9;

// ---- geometry of the original's settings dialog (entry 29 of the menu archive, docs/re/game-menu.md) ----
constexpr std::size_t kDialogEntry = 29;
constexpr std::size_t kMenuEntry = 0;
constexpr std::size_t kVolumeLitEntry = 7;
constexpr std::size_t kSwitchEntry = 9;
constexpr std::size_t kAcceptEntry = 10;
constexpr render::Rect kTitleArea{58, 14, 164, 15};
constexpr render::Rect kTitleTile{26, 14, 32, 15};
constexpr render::Rect kSocketArea{90, 330, 90, 36};
constexpr render::Rect kSocketTile{34, 330, 50, 36};
constexpr render::Rect kSocketPart{91, 331, 88, 33};  // the recess around the ACCEPT button
constexpr render::Point kSocketButton{97, 338};       // the button in it
constexpr std::int32_t kListLeft = 22;                // the dark field: x 22 .. 254, y 32 .. 327
constexpr std::int32_t kListRight = 255;
constexpr std::int32_t kListTop = 32;
constexpr std::int32_t kListBottom = 328;
constexpr render::Rect kColumnArea{22, 32, 26, 296};   // the switch column in the field
constexpr render::Rect kFieldTile{60, 32, 26, 296};    // a plain part of the field
constexpr render::Rect kColumnTop{22, 32, 26, 9};      // its upper end, down to the first switch
constexpr render::Rect kColumnRail{22, 41, 26, 17};    // a row of the column with its switch
constexpr std::int32_t kRailPlainRow = 14;             // the row of it that lies between two switches
constexpr render::Rect kColumnBottom{22, 325, 26, 3};  // its lower end
constexpr render::Point kSwitchAt{26, 3};              // x from the panel, y from the row's top
constexpr render::Rect kRulePart{60, 29, 26, 3};       // the line around the field
constexpr render::Rect kDarkVolume{62, 194, 155, 12};  // the dark segments in the game menu
// Where the frame is cut to make it larger: the columns / rows from `kCutFrom` to `kCutBefore` repeat with no visible
// seam (side notches every 58 rows, plain rail above and below between the corner pieces).
constexpr render::Point kCutFrom{74, 173};
constexpr render::Point kCutBefore{180, 231};
static_assert(kCutBefore.y - kCutFrom.y == kMetalPieceHeight);
// The columns that repeat with the least visible seam, for a dialog wider by whole pieces.
constexpr std::int32_t kPieceFrom = 99;

// Texts of the original's dialogs (6-bit values seen in the running game, 2026-12-18).
constexpr formats::Vga6 kOrange{63, 34, 0};
constexpr std::size_t kButtonFont = 4;
constexpr std::int32_t kHelpTitleDown = 12;  // from the top of the box
constexpr std::int32_t kHelpTextDown = 44;
constexpr std::int32_t kHelpTextX = 20;
constexpr std::int32_t kHelpTextExtra = 8;
constexpr std::int32_t kHelpTitlePitch = 20;  // between the lines of a long title

// How the title of the help box is written.
TextLook help_title_look() {
    TextLook look = kHelpBoxText;
    look.font = 4;
    return look;
}

// Loads pictures and keeps the first error.
class PartLoader {
public:
    explicit PartLoader(Assets& assets) : assets_(&assets) {}
    PixelImage image(std::string_view archive, std::size_t entry, std::size_t frame = 0) {
        auto sprite = assets_->sprite(archive, entry, frame);
        if (!sprite) {
            note(sprite.error());
            return {};
        }
        return to_pixels(**sprite);
    }
    // A picture that must have this size (the cuts below depend on it).
    PixelImage image_sized(std::string_view archive, std::size_t entry, render::Size size, std::size_t frame = 0) {
        PixelImage img = image(archive, entry, frame);
        if (!img.empty() && !(img.size == size)) {
            note(std::format("{} entry {}: picture is {}x{}, expected {}x{}", archive, entry, img.size.w, img.size.h,
                             size.w, size.h));
        }
        return img;
    }
    std::shared_ptr<const formats::PaletteEntry> palette(std::size_t n) {
        auto p = assets_->font_palette(n);
        if (!p) {
            note(p.error());
            return nullptr;
        }
        return *p;
    }
    // `base` with the palette part of a picture on top.
    // The palette with the colours of one picture's part on top; `base` when the picture cannot be loaded.
    formats::Vga6Palette with_part(formats::Vga6Palette base, std::string_view archive, std::size_t entry) {
        auto picture = assets_->picture(archive, entry);
        if (!picture) {
            note(picture.error());
            return base;
        }
        if (const auto& part = (*picture)->palette) {
            for (std::size_t i = 0; i < part->colours.size() && part->start + i < base.size(); ++i) {
                base[part->start + i] = part->colours[i];
            }
        }
        return base;
    }
    std::shared_ptr<const render::FontSet> fonts() {
        auto f = assets_->fonts();
        if (!f) {
            note(f.error());
            return nullptr;
        }
        return *f;
    }
    // The box art behind the help texts of the drawn dialogs.
    std::shared_ptr<const HelpBoxArt> help(std::shared_ptr<const render::FontSet> fonts) {
        auto box = load_notice_box_art(*assets_);
        if (!box) {
            note(box.error());
            return nullptr;
        }
        auto art = std::make_shared<HelpBoxArt>();
        art->box = *box;
        art->fonts = std::move(fonts);
        return art;
    }
    // The scroll bar's parts, taken from the original's fleet panel.
    ScrollBarArt scroll() {
        ScrollBarArt art;
        if (const auto pal = palette(kMetalPalette)) {
            art.palette = pal->colours;
        }
        art.track = image_sized(kBufferArchive, 57, {15, 106});
        for (std::size_t end = 0; end < 2; ++end) {
            for (std::size_t frame = 0; frame < 2; ++frame) {
                art.arrows[end][frame] = image(kBufferArchive, 58 + end, frame);
            }
        }
        // The colours of the original's thumb in its fleet panel, left to right.
        constexpr std::array<std::uint8_t, 8> kThumb{115, 115, 114, 114, 113, 113, 112, 112};
        for (std::size_t i = 0; i < kThumb.size(); ++i) {
            art.thumb[i] = art.palette[kThumb[i]];
        }
        return art;
    }
    void note(const std::string& e) {
        if (error_.empty()) {
            error_ = e;
        }
    }
    [[nodiscard]] const std::string& error() const { return error_; }

private:
    Assets* assets_;
    std::string error_{};
};

// The picture for another palette: colours that differ are matched to the nearest.
PixelImage recoloured(PixelImage image, const formats::Vga6Palette& from, const formats::Vga6Palette& to) {
    const ColourFinder finder(to);
    std::array<std::int16_t, 256> map{};
    for (std::size_t i = 0; i < map.size(); ++i) {
        map[i] = from[i] == to[i] ? static_cast<std::int16_t>(i) : std::int16_t{finder.closest(from[i])};
    }
    for (std::int16_t& v : image.pixels) {
        if (v >= 0) {
            v = map[static_cast<std::size_t>(v)];
        }
    }
    return image;
}

}  // namespace

// ---- pictures ---------------------------------------------------------------------------------------------------

PixelImage::PixelImage(render::Size s, std::int16_t fill)
    : size(s), pixels(static_cast<std::size_t>(std::max(s.w, 0)) * static_cast<std::size_t>(std::max(s.h, 0)), fill) {}

std::int16_t PixelImage::at(std::int32_t x, std::int32_t y) const noexcept {
    if (x < 0 || y < 0 || x >= size.w || y >= size.h) {
        return kClear;
    }
    return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) + static_cast<std::size_t>(x)];
}

void PixelImage::set(std::int32_t x, std::int32_t y, std::int16_t value) noexcept {
    if (x >= 0 && y >= 0 && x < size.w && y < size.h) {
        pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) + static_cast<std::size_t>(x)] = value;
    }
}

PixelImage to_pixels(const render::Sprite& sprite) {
    PixelImage out(sprite.size);
    if (sprite.coding == render::Sprite::Coding::raw) {
        for (std::size_t i = 0; i < out.pixels.size() && i < sprite.bytes.size(); ++i) {
            out.pixels[i] = sprite.bytes[i] == 0 ? PixelImage::kClear : std::int16_t{sprite.bytes[i]};
        }
        return out;
    }
    for (const render::SpriteRun& run : sprite.runs) {
        for (std::uint32_t i = 0; i < run.count; ++i) {
            out.set(run.column + static_cast<std::int32_t>(i), run.row, sprite.bytes[run.offset + i]);
        }
    }
    return out;
}

PixelImage cropped(const PixelImage& image, render::Rect part) {
    PixelImage out({part.w, part.h});
    for (std::int32_t y = 0; y < part.h; ++y) {
        for (std::int32_t x = 0; x < part.w; ++x) {
            out.set(x, y, image.at(part.x + x, part.y + y));
        }
    }
    return out;
}

void fill_with_tile(PixelImage& image, render::Rect area, render::Rect tile) {
    if (tile.empty()) {
        return;
    }
    const PixelImage part = cropped(image, tile);
    for (std::int32_t y = 0; y < area.h; ++y) {
        for (std::int32_t x = 0; x < area.w; ++x) {
            image.set(area.x + x, area.y + y, part.at(x % tile.w, y % tile.h));
        }
    }
}

PixelImage stretched(const PixelImage& image, render::Size extra, render::Point before, render::Point from) {
    // The source column / row of an output column / row.
    // The repeated span is [start, cut); rows and columns after it move out by `add`.
    const auto source = [](std::int32_t out, std::int32_t add, std::int32_t cut, std::int32_t start) {
        if (out < cut) {
            return out;
        }
        if (out >= cut + add) {
            return out - add;
        }
        return start < cut ? start + (out - cut) % (cut - start) : cut;
    };
    PixelImage out({image.size.w + extra.w, image.size.h + extra.h});
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        const std::int32_t sy = source(y, extra.h, before.y, from.y);
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            out.set(x, y, image.at(source(x, extra.w, before.x, from.x), sy));
        }
    }
    return out;
}

PixelImage blank_face(const PixelImage& button, render::Rect letters) {
    PixelImage out = button;
    // The letters are painted over with the row just above (upper half) or below them.
    for (std::int32_t y = letters.y; y < letters.y + letters.h; ++y) {
        const std::int32_t from = y - letters.y < letters.h / 2 ? letters.y - 1 : letters.y + letters.h;
        for (std::int32_t x = letters.x; x < letters.x + letters.w; ++x) {
            out.set(x, y, button.at(x, from));
        }
    }
    return out;
}

PixelImage blank_face(const PixelImage& button, render::Rect letters, const formats::Vga6Palette& palette) {
    PixelImage out = button;
    const ColourFinder finder(palette);
    const std::int32_t steps = letters.h + 1;
    for (std::int32_t x = letters.x; x < letters.x + letters.w; ++x) {
        const std::int16_t above = button.at(x, letters.y - 1);
        const std::int16_t below = button.at(x, letters.y + letters.h);
        if (above < 0 || below < 0) {
            continue;
        }
        const formats::Vga6& a = palette[static_cast<std::size_t>(above)];
        const formats::Vga6& b = palette[static_cast<std::size_t>(below)];
        // The brightness goes over in even steps, the hue stays the upper row's: the lower one can be tinted by the
        // word.
        const std::int32_t from = std::max(a.r + a.g + a.b, 1);
        const std::int32_t to = b.r + b.g + b.b;
        for (std::int32_t k = 1; k < steps; ++k) {
            const std::int32_t light = from * (steps - k) + to * k;  // times `steps`
            const auto lit = [light, whole = from * steps](std::uint8_t v) {
                return static_cast<std::uint8_t>(std::min((v * light + whole / 2) / whole, 63));
            };
            out.set(x, letters.y + k - 1, a == b ? above : finder.closest({lit(a.r), lit(a.g), lit(a.b)}));
        }
    }
    return out;
}

PixelImage clear_button_face(const PixelImage& button, bool held, const formats::Vga6Palette& palette) {
    constexpr render::Rect kWord{11, 6, 46, 11}, kHeldWord{12, 8, 47, 11};  // a pixel more than the letters
    constexpr std::int32_t kInk = 50, kOrangeInk = 90;  // the letters are darker than the brown metal
    const ColourFinder finder(palette);
    const auto colour_of = [&palette](std::int16_t v) {
        const formats::Vga6& c = palette[static_cast<std::size_t>(v)];
        return LetterHoleColour{c.r * 4, c.g * 4, c.b * 4};
    };
    const auto is_letter = [&](std::int16_t v) {
        const LetterHoleColour c = colour_of(v);
        return held ? c[0] > c[2] + kOrangeInk : (c[0] * 30 + c[1] * 59 + c[2] * 11) / 100 < kInk;
    };
    return fill_letters(button, held ? kHeldWord : kWord, is_letter, colour_of, [&](const LetterHoleColour& c) {
        const auto six_bits = [](std::int32_t part) { return static_cast<std::uint8_t>((part + 2) / 4); };
        return static_cast<std::int16_t>(finder.closest({six_bits(c[0]), six_bits(c[1]), six_bits(c[2])}));
    });
}

PixelImage with_width(const PixelImage& image, std::int32_t width) {
    const std::int32_t middle = image.size.w / 2;
    if (width >= image.size.w) {
        return stretched(image, {width - image.size.w, 0}, {middle, 0}, {std::max(middle - 8, 0), 0});
    }
    PixelImage out({width, image.size.h});
    const std::int32_t left = width / 2;
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            out.set(x, y, image.at(x < left ? x : image.size.w - width + x, y));
        }
    }
    return out;
}

PixelImage dimmed(const PixelImage& image, const formats::Vga6Palette& palette, std::int32_t percent) {
    formats::Vga6Palette dark = palette;
    for (formats::Vga6& c : dark) {
        c.r = static_cast<std::uint8_t>(c.r * percent / 100);
        c.g = static_cast<std::uint8_t>(c.g * percent / 100);
        c.b = static_cast<std::uint8_t>(c.b * percent / 100);
    }
    return recoloured(image, dark, palette);
}

// ---- drawing ----------------------------------------------------------------------------------------------------

NativePainter::NativePainter(Surface& surface, const formats::Vga6Palette& picture_palette,
                             const render::FontSet* fonts)
    : surface_(&surface), pictures_(picture_palette), fonts_(fonts), finder_(surface.palette()) {
    const formats::Vga6Palette& screen = surface.palette();
    for (std::size_t i = 0; i < remap_.size(); ++i) {
        remap_[i] =
            picture_palette[i] == screen[i] ? static_cast<std::uint8_t>(i) : finder_.closest(picture_palette[i]);
    }
}

void NativePainter::lamp(const PixelImage& image, render::Point at, const render::ClipRect* clip) {
    if (!lamp_) {
        // Lit parts are blue. A screen palette without a strong blue would turn them grey, and lit and unlit would look
        // the same: there they light up green (as the taken boxes of the new-game screens) when that comes out closer.
        const formats::Vga6Palette& screen = surface_->palette();
        const auto miss = [&](const formats::Vga6& c) { return colour_distance(screen[finder_.closest(c)], c); };
        constexpr formats::Vga6 kBlue{0, 0, 63};
        constexpr formats::Vga6 kGreen{0, 63, 0};
        constexpr std::int32_t kClose = 400;  // 20 of 63 steps off
        lamp_ = remap_;
        if (miss(kBlue) > kClose && miss(kGreen) < miss(kBlue)) {
            for (std::size_t i = 0; i < lamp_->size(); ++i) {
                const formats::Vga6& c = pictures_[i];
                if (c.b > c.g + 8 && c.b > c.r + 8) {
                    (*lamp_)[i] = finder_.closest({c.r, c.b, c.g});
                }
            }
        }
    }
    blit(image, at, clip, *lamp_);
}

void NativePainter::image(const PixelImage& image, render::Point at, const render::ClipRect* clip) {
    blit(image, at, clip, remap_);
}

// The picture through a colour table; clear pixels and those outside `clip` stay.
void NativePainter::blit(const PixelImage& image, render::Point at, const render::ClipRect* clip,
                         const PictureRemap& remap) {
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w; ++x) {
            const std::int16_t v = image.at(x, y);
            const render::Point p{at.x + x, at.y + y};
            if (v < 0 || (clip != nullptr && (p.x < clip->x1 || p.y < clip->y1 || p.x > clip->x2 || p.y > clip->y2))) {
                continue;
            }
            surface_->pixels().put(p, remap[static_cast<std::size_t>(v)]);
        }
    }
}

std::uint8_t NativePainter::colour(const formats::Vga6& c) const {
    return c == formats::Vga6{} ? std::uint8_t{0} : finder_.closest(c);
}

namespace {

// The look as a text style in the screen's colours; bold widens the spacing by one.
render::TextStyle style_of(const NativePainter& painter, const TextLook& look, const render::FontSet& fonts) {
    render::TextStyle style;
    style.font = look.font;
    style.colours.fill(painter.colour(look.body));
    style.colours[0] = painter.colour(look.shade);
    style.outline_style = look.outline;
    style.outline_colour = painter.colour(look.outline_colour);
    if (look.shade_outline) {
        style.outline_slot0 = painter.colour(*look.shade_outline);
    }
    style.hspace = look.hspace;
    if (look.bold) {
        style.hspace = look.hspace.value_or(fonts.faces[look.font].hspace) + 1;
    }
    return style;
}

}  // namespace

std::int32_t NativePainter::width(const TextLook& look, std::string_view utf8) const {
    return line_width(look, render::utf8_to_font_text(utf8));
}

std::int32_t NativePainter::line_width(const TextLook& look, std::string_view font_text) const {
    if (fonts_ == nullptr) {
        return 0;
    }
    return render::text_width(*fonts_, style_of(*this, look, *fonts_), font_text);
}

std::int32_t NativePainter::text(const TextLook& look, render::Point at, std::string_view utf8, TextPlace place) const {
    if (fonts_ == nullptr) {
        return 0;
    }
    const std::int32_t w = width(look, utf8);
    const std::int32_t x = place == TextPlace::left ? at.x : (place == TextPlace::right ? at.x - w : at.x - w / 2);
    line(look, {x, at.y}, render::utf8_to_font_text(utf8));
    return w;
}

void NativePainter::line(const TextLook& look, render::Point at, std::string_view font_text) const {
    if (fonts_ == nullptr) {
        return;
    }
    render::TextStyle style = style_of(*this, look, *fonts_);
    if (look.bold) {
        // The second stroke first, so the outline of the first one does not cut into it.
        render::draw_text(surface_->pixels(), *fonts_, style, {at.x + 1, at.y}, font_text, nullptr);
        style.outline_style = 0;
    }
    render::draw_text(surface_->pixels(), *fonts_, style, at, font_text, nullptr);
}

std::vector<std::string> NativePainter::wrap(const TextLook& look, std::string_view utf8, std::int32_t width) const {
    std::vector<std::string> out;
    if (fonts_ == nullptr) {
        return out;
    }
    const render::TextStyle style = style_of(*this, look, *fonts_);
    const std::string text = render::utf8_to_font_text(utf8);
    std::string current;
    // Word by word.
    for (std::size_t pos = 0; pos < text.size();) {
        const std::size_t end = std::min(text.find(' ', pos), text.size());
        std::string word = text.substr(pos, end - pos);
        // A word wider than a line is cut where the line is full.
        while (word.size() > 1 && render::text_width(*fonts_, style, word) > width) {
            std::size_t fits = 1;
            while (fits + 1 < word.size() && render::text_width(*fonts_, style, word.substr(0, fits + 1)) <= width) {
                ++fits;
            }
            if (!current.empty()) {
                out.push_back(std::exchange(current, {}));
            }
            out.push_back(word.substr(0, fits));
            word.erase(0, fits);
        }
        const std::string longer = current.empty() ? word : current + ' ' + word;
        if (!current.empty() && render::text_width(*fonts_, style, longer) > width) {
            out.push_back(std::exchange(current, word));
        } else {
            current = longer;
        }
        pos = end + 1;
    }
    if (!current.empty()) {
        out.push_back(std::move(current));
    }
    return out;
}

// ---- scrolling --------------------------------------------------------------------------------------------------

void ListScroller::set_place(render::Rect bar, std::size_t visible) noexcept {
    bar_ = bar;
    visible_ = visible;
    first_ = std::min(first_, max_first());
}

void ListScroller::set_total(std::size_t total) noexcept {
    total_ = total;
    first_ = std::min(first_, max_first());
}

void ListScroller::scroll_to(std::size_t first) noexcept {
    first_ = std::min(first, max_first());
}

void ListScroller::scroll_by(std::int32_t rows) noexcept {
    const auto next =
        std::clamp(static_cast<std::int64_t>(first_) + rows, std::int64_t{0}, static_cast<std::int64_t>(max_first()));
    first_ = static_cast<std::size_t>(next);
}

void ListScroller::show(std::size_t row) noexcept {
    if (row < first_) {
        scroll_to(row);
    } else if (row >= first_ + visible_) {
        scroll_to(row + 1 - visible_);
    }
}

std::size_t ListScroller::nearest_seen(std::size_t row) const noexcept {
    const std::size_t end = std::min(first_ + visible_, total_);
    return std::clamp(row, first_, end > first_ ? end - 1 : first_);
}

render::Rect ListScroller::arrow(std::size_t index) const noexcept {
    return {bar_.x, index == 0 ? bar_.y : bar_.y + bar_.h - kScrollArrowHeight, bar_.w, kScrollArrowHeight};
}

render::Rect ListScroller::track() const noexcept {
    return {bar_.x, bar_.y + kScrollArrowHeight, bar_.w, bar_.h - 2 * kScrollArrowHeight};
}

render::Rect ListScroller::thumb() const noexcept {
    const render::Rect t = track();
    const render::Rect inner{t.x + 4, t.y + 2, 8, t.h - 4};
    if (!scrolls()) {
        return inner;
    }
    const auto total = static_cast<std::int32_t>(total_);
    const std::int32_t h = std::max<std::int32_t>(12, inner.h * static_cast<std::int32_t>(visible_) / total);
    const std::int32_t top =
        inner.y + (inner.h - h) * static_cast<std::int32_t>(first_) / static_cast<std::int32_t>(max_first());
    return {inner.x, top, inner.w, h};
}

void ListScroller::drag_to(std::int32_t thumb_top) noexcept {
    const render::Rect t = track();
    const std::int32_t span = t.h - 4 - thumb().h;
    if (!scrolls() || span <= 0) {
        return;
    }
    const std::int32_t rel = std::clamp(thumb_top - (t.y + 2), 0, span);
    first_ = static_cast<std::size_t>((rel * static_cast<std::int32_t>(max_first()) + span / 2) / span);
}

bool ListScroller::handle(const InputEvent& e) noexcept {
    switch (e.type) {
        case InputEvent::Type::mouse_wheel:
            scroll_by(-e.wheel * kWheelRows);  // wheel up shows earlier rows
            return true;
        case InputEvent::Type::mouse_move:
            if (drag_) {
                drag_to(e.pos.y - *drag_);
                return true;
            }
            return pressed_.has_value();
        case InputEvent::Type::mouse_up: {
            const bool mine = drag_.has_value() || pressed_.has_value();
            drag_.reset();
            pressed_.reset();
            return mine;
        }
        case InputEvent::Type::mouse_down:
            break;
        default:
            return false;
    }
    if (e.button != MouseButton::left || !bar_.contains(e.pos)) {
        return false;
    }
    if (!scrolls()) {
        return true;
    }
    for (std::size_t i = 0; i < 2; ++i) {
        if (arrow(i).contains(e.pos)) {
            pressed_ = i;
            scroll_by(i == 0 ? -1 : 1);
            return true;
        }
    }
    // A press on the thumb drags it; elsewhere in the track the thumb jumps there first.
    const render::Rect t = thumb();
    const bool on_thumb = e.pos.y >= t.y && e.pos.y < t.y + t.h;
    drag_ = on_thumb ? e.pos.y - t.y : t.h / 2;
    drag_to(e.pos.y - *drag_);
    return true;
}

// ---- buttons ----------------------------------------------------------------------------------------------------

std::optional<std::size_t> ButtonRow::at(render::Point p) const {
    for (std::size_t i = 0; i < rects_.size(); ++i) {
        if (rects_[i].contains(p)) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> ButtonRow::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        const auto hit = at(e.pos);
        pressed_ = hit && enabled_[*hit] ? hit : std::nullopt;
        inside_ = pressed_.has_value();
        return std::nullopt;
    }
    if (!pressed_) {
        return std::nullopt;
    }
    if (e.type == InputEvent::Type::mouse_move) {
        inside_ = rects_[*pressed_].contains(e.pos);
    } else if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left) {
        const std::size_t button = *pressed_;
        pressed_.reset();
        inside_ = false;
        if (rects_[button].contains(e.pos)) {
            return button;
        }
    }
    return std::nullopt;
}

// ---- loading ----------------------------------------------------------------------------------------------------

Expected<std::shared_ptr<const MetalArt>, std::string> load_metal_art(Assets& assets) {
    PartLoader l(assets);
    auto art = std::make_shared<MetalArt>();
    // Cuts the parts out of the original's settings dialog and clears the frame's title, socket and column.
    if (const auto pal = l.palette(kMetalPalette)) {
        art->palette = pal->colours;
    }
    art->fonts = l.fonts();
    PixelImage frame = l.image_sized(kGameArchive, kDialogEntry, kMetalPanelSize);
    const PixelImage menu = l.image_sized(kGameArchive, kMenuEntry, kMetalPanelSize);
    art->socket = cropped(frame, kSocketPart);
    art->switches = {l.image(kGameArchive, kSwitchEntry, 0), l.image(kGameArchive, kSwitchEntry, 1)};
    art->column = {cropped(frame, kColumnTop), cropped(frame, kColumnRail), cropped(frame, kColumnBottom)};
    // The rail without its switch: where the switch is, the plain row between two switches.
    PixelImage& rail = art->column[1];
    for (std::int32_t y = 0; y < art->switches[0].size.h; ++y) {
        for (std::int32_t x = 0; x < art->switches[0].size.w; ++x) {
            if (art->switches[0].at(x, y) >= 0) {
                const std::int32_t column = kSwitchAt.x - kColumnRail.x + x;
                rail.set(column, y, rail.at(column, kRailPlainRow));
            }
        }
    }
    art->rule = cropped(frame, kRulePart);
    fill_with_tile(frame, kTitleArea, kTitleTile);
    fill_with_tile(frame, kSocketArea, kSocketTile);
    fill_with_tile(frame, kColumnArea, kFieldTile);
    art->frame = std::move(frame);
    art->volume = {cropped(menu, kDarkVolume), l.image(kGameArchive, kVolumeLitEntry)};
    // Button faces from the original's ACCEPT with the lettering painted over.
    ButtonArt& b = art->button;
    b.faces[0] = blank_face(l.image(kGameArchive, kAcceptEntry, 0), {5, 6, 65, 8}, art->palette);
    b.faces[1] = blank_face(l.image(kGameArchive, kAcceptEntry, 1), {7, 7, 66, 9}, art->palette);
    b.faces[2] = dimmed(b.faces[0], art->palette, 60);
    // The colours of the painted words: near black; held, orange with brighter upper and left edges.
    b.letters = kMetalLetters;
    b.looks[0] = {.body = {0, 3, 0}, .glow_percent = 8};
    b.looks[1] = {.body = kOrange, .lit = formats::Vga6{63, 41, 10}};
    b.looks[2] = {.body = {0, 3, 0}};
    b.letters_top = {6, 8};
    b.margin = 5;
    b.label_top = {3, 5};
    b.label = {.font = kButtonFont, .shade = {13, 13, 15}, .body = {0, 3, 0}, .bold = true};
    b.pressed_label = {.font = kButtonFont, .shade = {42, 29, 20}, .body = kOrange, .bold = true};
    b.dim_label = {.font = kButtonFont, .shade = {10, 10, 12}, .body = {0, 3, 0}, .bold = true};
    art->scroll = l.scroll();
    art->help = l.help(art->fonts);
    if (!l.error().empty()) {
        return Unexpected<std::string>{std::format("dialog parts: {}", l.error())};
    }
    return std::shared_ptr<const MetalArt>{std::move(art)};
}

Expected<std::shared_ptr<const ConsoleArt>, std::string> load_console_art(Assets& assets) {
    PartLoader l(assets);
    auto art = std::make_shared<ConsoleArt>();
    art->pointer_images = l.palette(kConsolePalette);
    const formats::Vga6Palette base = art->pointer_images ? art->pointer_images->colours : formats::Vga6Palette{};
    // The custom race screen's palette (its greens), and its frame with the plain device at the bottom, which belongs
    // to the other new-game screens and has fewer colours of its own.
    art->palette = l.with_part(base, kRaceOptArchive, 4);
    art->backdrop =
        recoloured(l.image_sized(kRaceOptArchive, 0, kScreenSize), l.with_part(base, kRaceOptArchive, 0), art->palette);
    art->name_bar = l.image(kPatchArchive, 0);
    art->boxes = {l.image(kRaceOptArchive, 1, 0), l.image(kRaceOptArchive, 1, 1), l.image(kRaceOptArchive, 5, 0)};
    art->fonts = l.fonts();
    art->money = money_unit(assets.language());
    ButtonArt& b = art->button;
    b.faces[0] = clear_button_face(l.image(kRaceOptArchive, 2, 0), false, art->palette);
    b.faces[1] = clear_button_face(l.image(kRaceOptArchive, 2, 1), true, art->palette);
    b.faces[2] = dimmed(b.faces[0], art->palette, 60);
    b.letters = kConsoleLetters;
    b.looks[0] = {.body = {2, 2, 2}};
    b.looks[1] = {.body = kOrange, .lit = formats::Vga6{63, 41, 10}};
    b.looks[2] = {.body = {2, 2, 2}};
    b.letters_top = {8, 10};
    b.margin = 7;
    b.label_top = {4, 6};
    b.label = {.font = kButtonFont, .shade = {12, 11, 8}, .body = {2, 2, 2}, .bold = true};
    b.pressed_label = {.font = kButtonFont, .shade = {42, 25, 10}, .body = kOrange, .bold = true};
    b.dim_label = {.font = kButtonFont, .shade = {8, 7, 5}, .body = {2, 2, 2}, .bold = true};
    art->scroll = l.scroll();
    art->help = l.help(art->fonts);
    if (!l.error().empty()) {
        return Unexpected<std::string>{std::format("console parts: {}", l.error())};
    }
    return std::shared_ptr<const ConsoleArt>{std::move(art)};
}

// ---- the metal dialog -------------------------------------------------------------------------------------------

render::Rect MetalPanel::rect() const noexcept {
    return {at.x, at.y, kMetalPanelSize.w + extra.w, kMetalPanelSize.h + extra.h + (rows - 1) * kMetalButtonPitch};
}

render::Rect MetalPanel::list() const noexcept {
    return {at.x + kListLeft, at.y + kListTop, kListRight - kListLeft + extra.w, kListBottom - kListTop + extra.h};
}

std::int32_t bar_edge(const ListScroller& bar, const render::Rect& line) noexcept {
    const auto beside = [&line](const render::Rect& arrow) {
        return line.y >= arrow.y && line.y + line.h <= arrow.y + arrow.h;
    };
    return bar.bar().x + (beside(bar.arrow(0)) || beside(bar.arrow(1)) ? 1 : 0);
}

render::Rect metal_line(const MetalPanel& panel, const render::Rect& line, const ListScroller* bar,
                        std::int32_t column) noexcept {
    const render::Rect field = panel.list();
    const std::int32_t left = field.x + column;
    const std::int32_t right = bar != nullptr && bar->scrolls() ? bar_edge(*bar, line) : field.x + field.w;
    return {left, line.y, right - left, line.h};
}

render::Rect MetalPanel::button(std::int32_t centre_x, std::int32_t width, std::int32_t row) const noexcept {
    return {at.x + centre_x - width / 2, at.y + extra.h + kSocketButton.y + row * kMetalButtonPitch, width,
            kMetalButtonHeight};
}

void drop_last_character(std::string& text) {
    // The bytes that go on (10xxxxxx), then the one that begins the character.
    while (text.size() > 1 && (static_cast<unsigned char>(text.back()) & 0xC0U) == 0x80U) {
        text.pop_back();
    }
    if (!text.empty()) {
        text.pop_back();
    }
}

std::string shortened(const NativePainter& painter, const TextLook& look, std::string text, std::int32_t width) {
    if (painter.width(look, text) <= width) {
        return text;
    }
    while (!text.empty()) {
        drop_last_character(text);
        if (painter.width(look, text + "...") <= width) {
            break;
        }
    }
    return text + "...";
}

void draw_metal_panel(NativePainter& painter, const MetalArt& art, const MetalPanel& panel, std::string_view title,
                      std::int32_t column_height) {
    if (art.frame.empty()) {
        return;
    }
    // The stretched frame, then the switch column and the title.
    // A less high one leaves out the rows above the cut, which are pieces of the side pipes too.
    const bool pieces = panel.extra.w > 0 && panel.extra.w % kMetalPieceWidth == 0;
    const render::Point before{pieces ? kPieceFrom + kMetalPieceWidth : kCutBefore.x,
                               kCutBefore.y + std::min(panel.extra.h, 0)};
    const render::Point from{pieces ? kPieceFrom : kCutFrom.x, std::min(kCutFrom.y, before.y)};
    PixelImage frame = stretched(art.frame, panel.extra, before, from);
    if (const std::int32_t more = (panel.rows - 1) * kMetalButtonPitch; more > 0) {
        // Further rows of buttons: the plain strip below the list is shown again. The side pipes beside it go on with
        // their own pieces, so they come from a frame that is higher by as much.
        constexpr std::int32_t kPipe = 14;
        const std::int32_t end = panel.extra.h + kSocketPart.y + kMetalButtonPitch;
        const PixelImage pipes = stretched(art.frame, {panel.extra.w, panel.extra.h + more}, before, from);
        PixelImage higher = stretched(frame, {0, more}, {0, end}, {0, end - kMetalButtonPitch});
        for (std::int32_t y = 0; y < higher.size.h; ++y) {
            for (std::int32_t x = 0; x < kPipe; ++x) {
                higher.set(x, y, pipes.at(x, y));
                higher.set(higher.size.w - 1 - x, y, pipes.at(higher.size.w - 1 - x, y));
            }
        }
        frame = std::move(higher);
    }
    painter.image(frame, panel.at);
    const render::Rect list = panel.list();
    if (column_height > 0) {
        painter.image(art.column[0], {list.x, list.y});
        const std::int32_t bottom = list.y + column_height - art.column[2].size.h;
        const render::ClipRect clip{list.x, list.y, list.x + list.w - 1, bottom - 1};
        for (std::int32_t y = list.y + art.column[0].size.h; y < bottom; y += art.column[1].size.h) {
            painter.image(art.column[1], {list.x, y}, &clip);
        }
        painter.image(art.column[2], {list.x, bottom});
    }
    constexpr std::int32_t kTitleDown = 17;  // top of the capitals in the original's own title
    draw_metal_title(painter, title, {panel.rect().x + panel.rect().w / 2, panel.at.y + kTitleDown},
                     panel.rect().w - 2 * kTitleTile.x);
}

void draw_metal_title(NativePainter& painter, std::string_view title, render::Point at, std::int32_t room) {
    const std::string words = upper_utf8(title);
    if (can_letter(words)) {
        const LetterWord word = fitted_word(words, kTitleLetters, room);
        const LetterLook look{
            .body = {47, 47, 49}, .lit = formats::Vga6{50, 50, 52}, .shadow = formats::Vga6{8, 8, 10}};
        draw_word(painter, word, look, {at.x - word.size.w / 2, at.y});
        return;
    }
    // A character without a drawing: the whole title in the game's font.
    const TextLook look{.font = 4,
                        .shade = {30, 30, 33},
                        .body = {49, 49, 51},
                        .outline = 1,
                        .outline_colour = {9, 9, 11},
                        .bold = true};
    painter.text(look, {at.x, at.y - 3}, words, TextPlace::centre);
}

void draw_switch(NativePainter& painter, const MetalArt& art, const MetalPanel& panel, std::int32_t row_top, bool on) {
    painter.lamp(art.switches[on ? 1 : 0], {panel.at.x + kSwitchAt.x, row_top + kSwitchAt.y});
}

void draw_volume_bar(NativePainter& painter, const MetalArt& art, render::Point at, std::int32_t percent) {
    painter.lamp(art.volume[0], at);
    const std::int32_t lit = (art.volume[1].size.w * std::clamp(percent, 0, 100) + 50) / 100;
    if (lit > 0) {
        const render::ClipRect clip{at.x, at.y, at.x + lit - 1, at.y + art.volume[1].size.h - 1};
        painter.lamp(art.volume[1], at, &clip);
    }
}

void draw_metal_rule(NativePainter& painter, const MetalArt& art, const MetalPanel& panel, std::int32_t y) {
    if (art.rule.empty()) {
        return;
    }
    const render::Rect list = panel.list();
    const render::ClipRect clip{list.x, y, list.x + list.w - 1, y + art.rule.size.h - 1};
    for (std::int32_t x = list.x; x < list.x + list.w; x += art.rule.size.w) {
        painter.image(art.rule, {x, y}, &clip);
    }
}

void draw_socket(NativePainter& painter, const MetalArt& art, render::Rect button) {
    if (art.socket.empty()) {
        return;
    }
    const std::int32_t border = kSocketPart.w - 75;  // 75 = the width of the button that belongs in it
    painter.image(with_width(art.socket, button.w + border),
                  {button.x - (kSocketButton.x - kSocketPart.x), button.y - (kSocketButton.y - kSocketPart.y)});
}

void draw_socket_field(NativePainter& painter, const MetalArt& art, render::Rect button, std::string_view utf8) {
    draw_socket(painter, art, button);
    render::Framebuffer8& s = painter.surface().pixels();
    s.fill_rect(button, painter.colour({0, 3, 4}));
    s.fill_rect({button.x, button.y, button.w, 1}, painter.colour({0, 0, 0}));  // the shadow of the upper edge
    constexpr TextLook kWord{.font = 2, .shade = {12, 12, 13}, .body = {44, 44, 46}, .hspace = 1};
    constexpr std::int32_t kEdge = 5;  // the name of a file can have 200 letters
    painter.text(kWord, {button.x + button.w / 2, button.y + 5},
                 shortened(painter, kWord, std::string{utf8}, button.w - 2 * kEdge), TextPlace::centre);
}

render::Rect console_middle_button(std::size_t index) noexcept {
    return {index == 0 ? 220 : 328, 444, 92, 21};
}
void draw_console_slot(NativePainter& painter, render::Point moved) {
    const render::Rect slot{206 + moved.x, 442 + moved.y, 228, 26};  // the opening of the device
    render::Framebuffer8& s = painter.surface().pixels();
    s.fill_rect(slot, painter.colour({5, 5, 4}));
    s.fill_rect({slot.x, slot.y, slot.w, 1}, painter.colour({2, 2, 2}));  // the shadow of the upper edge
}
void draw_button(NativePainter& painter, const ButtonArt& art, render::Rect r, std::string_view label, bool pressed,
                 bool enabled) {
    const std::size_t face = !enabled ? 2 : (pressed ? 1 : 0);
    if (art.faces[face].empty()) {
        return;
    }
    painter.image(with_width(art.faces[face], r.w), {r.x, r.y});
    const std::size_t down = face == 1 ? 1 : 0;
    const std::string words = upper_utf8(label);
    const render::Point middle{r.x + r.w / 2 + static_cast<std::int32_t>(down), r.y};
    std::int32_t width = 0;
    if (can_letter(words)) {
        const LetterWord word = fitted_word(words, art.letters, r.w - 2 * art.margin);
        width = word.size.w;
        draw_word(painter, word, art.looks[face], {middle.x - width / 2, r.y + art.letters_top[down]});
    } else {
        // A character without a drawing: the whole word in the game's font, never two styles in one word.
        const TextLook& look = !enabled ? art.dim_label : (pressed ? art.pressed_label : art.label);
        width = painter.text(look, {middle.x, r.y + art.label_top[down]}, words, TextPlace::centre);
    }
    if (art.drawn) {
        art.drawn(label, r, width);
    }
}

void draw_scroll_bar(Surface& surface, const ScrollBarArt& art, const ListScroller& scroller) {
    if (art.track.empty() || !scroller.scrolls()) {
        return;
    }
    NativePainter painter(surface, art.palette, nullptr);
    const render::Rect track = scroller.track();
    surface.pixels().fill_rect({track.x + 3, track.y + 2, 9, track.h - 4}, painter.colour({0, 3, 4}));
    const std::int32_t middle = art.track.size.h / 2;
    if (track.h >= art.track.size.h) {
        painter.image(stretched(art.track, {0, track.h - art.track.size.h}, {0, middle}, {0, middle - 20}),
                      {track.x, track.y});
    } else {
        // Shorter than the original's: its upper and lower part.
        const std::int32_t upper = track.h / 2;
        const std::int32_t lower = track.h - upper;
        painter.image(cropped(art.track, {0, 0, art.track.size.w, upper}), {track.x, track.y});
        painter.image(cropped(art.track, {0, art.track.size.h - lower, art.track.size.w, lower}),
                      {track.x, track.y + upper});
    }
    const render::Rect thumb = scroller.thumb();
    for (std::int32_t c = 0; c < thumb.w; ++c) {
        // The first and the last line are a pixel shorter at both sides, as the original's.
        const std::int32_t round = c == 0 || c == thumb.w - 1 ? 1 : 0;
        surface.pixels().fill_rect({thumb.x + c, thumb.y + round, 1, thumb.h - 2 * round},
                                   painter.colour(art.thumb[static_cast<std::size_t>(c)]));
    }
    const auto pressed = scroller.pressed_arrow();  // lit while it is held
    for (std::size_t i = 0; i < 2; ++i) {
        const render::Rect a = scroller.arrow(i);
        painter.lamp(art.arrows[i][pressed == i ? 1 : 0], {a.x + 1, a.y});
    }
}

// ---- the help box -----------------------------------------------------------------------------------------------

HelpBoxScreen::HelpBoxScreen(std::shared_ptr<const HelpBoxArt> art, std::string title, std::string text)
    : art_(std::move(art)), title_(std::move(title)), text_(std::move(text)) {}

Transition HelpBoxScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down || e.type == InputEvent::Type::mouse_down) {
        OPENMOO2_LOG_DEBUG("ui", "help box: closed");
        return Transition::pop();
    }
    return Transition::stay();
}

std::vector<std::string> wrap_paragraphs(const NativePainter& painter, const TextLook& look, std::string_view text,
                                         std::int32_t width, bool keep_empty) {
    std::vector<std::string> out;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        std::vector<std::string> lines = painter.wrap(look, text.substr(0, end), width);
        if (lines.empty() && keep_empty) {
            lines.emplace_back();
        }
        std::ranges::move(lines, std::back_inserter(out));
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

void HelpBoxScreen::draw(Surface& surface) {
    if (!art_ || !art_->box || !art_->fonts) {
        return;
    }
    NativePainter painter(surface, surface.palette(), art_->fonts.get());
    const auto lines = wrap_paragraphs(painter, kHelpBoxText, text_, kHelpBoxTextWidth);
    render::Point at = draw_help_box(surface, painter, *art_->box, title_, lines.size());
    for (const auto& line : lines) {
        painter.line(kHelpBoxText, at, line);
        at.y += kHelpBoxPitch;
    }
}

render::Point draw_help_box(Surface& surface, const NativePainter& painter, const NoticeBoxArt& art,
                            std::string_view title, std::size_t lines) {
    // A title wider than the box goes on in further lines, and the box grows by them (#514).
    const auto titles = help_title_lines(painter, title);
    const std::int32_t more = static_cast<std::int32_t>(std::max<std::size_t>(titles.size(), 1) - 1) * kHelpTitlePitch;
    const NoticeLayout box =
        draw_notice_frame(surface, art, static_cast<std::int32_t>(lines) * kHelpBoxPitch + kHelpTextExtra + more);
    std::int32_t y = box.at.y + kHelpTitleDown;
    for (const std::string& line : titles) {
        painter.line(help_title_look(), {box.at.x + kHelpTextX, y}, line);
        y += kHelpTitlePitch;
    }
    return {box.at.x + kHelpTextX, box.at.y + kHelpTextDown + more};
}

std::vector<std::string> help_title_lines(const NativePainter& painter, std::string_view title) {
    return painter.wrap(help_title_look(), title, kHelpBoxTextWidth);
}

std::string tail_fitting(const NativePainter& painter, const TextLook& look, std::string text, std::int32_t width) {
    if (painter.width(look, text) <= width) {
        return text;
    }
    while (!text.empty()) {
        do {  // whole characters only
            text.erase(0, 1);
        } while (!text.empty() && (static_cast<unsigned char>(text.front()) & 0xC0U) == 0x80U);
        if (painter.width(look, "..." + text) <= width) {
            break;
        }
    }
    return "..." + text;
}

std::string upper_utf8(std::string_view utf8) {
    std::string out{utf8};
    for (std::size_t i = 0; i < out.size(); ++i) {
        const auto c = static_cast<unsigned char>(out[i]);
        if (c >= 'a' && c <= 'z') {
            out[i] = static_cast<char>(c - 'a' + 'A');
        } else if (c == 0xC3U && i + 1 < out.size()) {
            const auto next = static_cast<unsigned char>(out[i + 1]);
            if (next >= 0xA0U && next <= 0xBEU && next != 0xB7U) {  // the lower-case letters of Latin-1
                out[i + 1] = static_cast<char>(next - 0x20U);
            } else if (next == 0x9FU) {  // sharp s: two capitals, as long as its two bytes
                out[i] = out[i + 1] = 'S';
            }
            ++i;
        }
    }
    return out;
}

}  // namespace openmoo2::ui
