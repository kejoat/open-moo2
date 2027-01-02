// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The three choice boxes of the ship design screen (shield and computer, special systems, weapons) with their lists.
#include "openmoo2/ui/design_boxes.hpp"

#include <algorithm>
#include <bit>
#include <format>
#include <string_view>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/design_frame.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/scroll_bar.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"

namespace openmoo2::ui {
namespace {

using Kind = DesignBoxHit::Kind;
using render::Point;
using render::Rect;

constexpr std::string_view kArchive = "DESIGN.LBX";

// H strings of the boxes (docs/re/ship-design-screen.md "Texts").
constexpr std::size_t kHComputerNone = 45, kHWeaponName = 46, kHDamage = 47, kHSpace = 48, kHNotes = 49,
                      kHWeaponNone = 50, kHShieldType = 51, kHShieldNone = 54, kHSystem = 55, kHDescription = 56,
                      kHSpecialNone = 57, kHCost = 43, kHSpecialWord = 101;

// Sizes and places of the boxes.
// The boxes for parts and special systems (DESIGN.LBX 68..71): a top, a middle cut to the rows and a bottom picture.
constexpr int kSystemX = 3, kSystemWidth = 633, kSystemTop = 55, kSystemBottom = 37;
constexpr int kPartMiddle = 129, kPartPitch = 14, kPartFirstRow = kSystemTop + 18;
constexpr int kSpecialPitch = 16, kSpecialFirstRow = 89, kSpecialTrack = kDesignSpecialTrack;
constexpr int kSpecialArrowX = kSystemX + 602, kSpecialUp = 75, kSpecialDown = 240;
constexpr render::Size kSystemCancel{87, 33};

// The weapon box (DESIGN.LBX 28..30).
constexpr int kWeaponX = 2, kWeaponWidth = 636, kWeaponTop = 54, kWeaponBottom = 193;
constexpr int kWeaponPitch = 14, kWeaponTrack = kDesignWeaponTrack, kWeaponFirstRow = 19;
constexpr int kListX = kWeaponX + 22;
constexpr std::array<int, 4> kFilterLeft{102, 204, 326, 429};
constexpr std::array<int, 4> kFilterRight{197, 319, 422, 527};
// The boxes of the Remake that look like it (#2989): CANCEL in the strip below the list, and the columns behind the
// name, counted from the edge of the list: the middle of two columns of figures, and the text.
constexpr Rect kStripCancel{537, 9, 73, 23};
constexpr int kOwnNameHeading = 28, kOwnFirst = 226, kOwnSecond = 276, kOwnText = 305;
constexpr int kPartFirst = 290, kPartSecond = 430;  // the two columns of shields and computers

// The line that fills the rest of the ship (#1053, Remake).
constexpr Bilingual kFillLine{"Fill the rest of this ship", "Rest des Schiffs füllen"};
constexpr Bilingual kFillAbout{"weapons and systems, all in one go", "Waffen und Systeme, alles auf einmal"};

std::string fill_words(const Bilingual& words, const ShipDesignTexts& texts) {
    return render::utf8_to_font_text(words.in(texts.german ? Language::german : Language::english));
}

// A rectangle from two corners, both inside.
Rect from_corners(int x0, int y0, int x1, int y1) {
    return {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

// Boxes are centred above the bottom strip.
int box_top(int height) {
    return (440 - height) / 2;
}

// CANCEL of the shield, computer and special boxes.
Rect system_cancel_at(int top, int height) {
    return {kSystemX + kSystemWidth - kSystemCancel.w - 35, top + height - kSystemCancel.h - 16, kSystemCancel.w,
            kSystemCancel.h};
}

// The parts of the weapon box; they move with the number of rows.
struct WeaponLayout {
    int top = 0;   // of the whole box
    int list = 0;  // of the list picture
    int low = 0;   // of the lower picture (arc and modification panels)
};
// The list part is cut when there are fewer than seven rows.
WeaponLayout weapon_layout(int rows) {
    const int middle = rows < 7 ? 102 : 160;
    WeaponLayout l;
    const int height = kWeaponTop + middle + kWeaponBottom;
    l.top = std::max(38, (405 - height) / 2 + 38);
    l.list = l.top + kWeaponTop;
    l.low = l.list + middle;
    return l;
}

// Where the parts of a box without arcs and modifications are: the original's, or in the Remake those of the weapon box
// with a list of the same length, so that nothing moves from one box to the next.
struct ListLayout {
    Rect box{};
    int list = 0;  // top of the list picture
    int low = 0;   // top of the lower end
    Rect cancel{};
    Rect first_row{};
    int pitch = 0;
    Point up{}, down{};
    Rect track{};  // where the mouse takes the scroll bar
};
ListLayout own_layout(int rows) {
    const WeaponLayout l = weapon_layout(rows);
    return {.box = {kWeaponX, l.top, kWeaponWidth + 1, l.low + kDesignStripHeight - l.top + 1},
            .list = l.list,
            .low = l.low,
            .cancel = {kWeaponX + kStripCancel.x, l.low + kStripCancel.y, kStripCancel.w, kStripCancel.h},
            .first_row =
                from_corners(kWeaponX + 28, l.list + kWeaponFirstRow, kWeaponX + 598, l.list + kWeaponFirstRow + 12),
            .pitch = kWeaponPitch,
            .up = {kWeaponX + 604, l.list + 1},
            .down = {kWeaponX + 604, l.low - 14},
            .track = {kWeaponX + 605, l.list + 20, 9, kWeaponTrack}};
}
ListLayout part_layout(int rows, bool own) {
    if (own) {
        return own_layout(rows);
    }
    const int height = kSystemTop + kPartMiddle + kSystemBottom;
    const int top = box_top(height);
    return {.box = {kSystemX, top, kSystemWidth + 1, height + 1},
            .list = top + kSystemTop,
            .low = top + kSystemTop + kPartMiddle,
            .cancel = system_cancel_at(top, height),
            .first_row = {kSystemX + 10, top + kPartFirstRow, 591, kPartPitch},
            .pitch = kPartPitch};
}
// The original's box of the special systems grows with its rows, up to the visible limit.
ListLayout special_layout(int rows, bool own) {
    if (own) {
        return own_layout(rows);
    }
    const int middle = std::min(rows, DesignListScroll::kVisible) * kSpecialPitch + 53;
    const int height = kSystemTop + middle + kSystemBottom;
    const int top = box_top(height);
    return {.box = {kSystemX, top, kSystemWidth + 1, height + 1},
            .list = top + kSystemTop,
            .low = top + kSystemTop + middle,
            .cancel = system_cancel_at(top, height),
            .first_row = {kSystemX + 25, top + kSpecialFirstRow, 560, kSpecialPitch},
            .pitch = kSpecialPitch,
            .up = {kSpecialArrowX, top + kSpecialUp},
            .down = {kSpecialArrowX, top + kSpecialDown},
            .track = {kSpecialArrowX, top + 93, 9, kSpecialTrack}};
}
// The line `line` places below the first one in sight.
Rect row_at(const ListLayout& l, int line) {
    return {l.first_row.x, l.first_row.y + l.pitch * line, l.first_row.w, l.first_row.h};
}

// The headings a click sorts by (#2988): where each column begins, counted from the left edge of the box, in the order
// of DesignColumn; the special systems have no damage and the two others in turn.
constexpr int kHeadingTop = 1, kHeadingHeight = 17, kHeadingsEnd = 600;
constexpr std::array<int, kDesignColumns> kWeaponColumns{30, 172, 229, 271, 324};
constexpr std::array<int, kDesignColumns> kSpecialColumns{30, 0, 274, 222, 326};
Rect heading_cell(const std::array<int, kDesignColumns>& columns, DesignColumn column, int list) {
    const int left = columns[static_cast<std::size_t>(column)];
    int right = kHeadingsEnd;
    for (const int other : columns) {
        right = other > left ? std::min(right, other) : right;
    }
    return {kWeaponX + left, list + kHeadingTop, right - left, kHeadingHeight};
}
void add_headings(std::vector<DesignBoxField>& out, const std::array<int, kDesignColumns>& columns, int list) {
    for (std::size_t k = 0; k < kDesignColumns; ++k) {
        if (columns[k] > 0) {
            out.push_back({heading_cell(columns, static_cast<DesignColumn>(k), list),
                           {.kind = Kind::heading, .index = static_cast<int>(k)}});
        }
    }
}

// The picture of a modification by its bit; bits 5, 8, 10 and 13 have a second picture for missiles.
std::size_t mod_picture(int bit, int kind) {
    constexpr std::array<std::size_t, 15> kBeam{0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 16, 9, 10, 15, 17};
    if (kind != 0) {
        switch (bit) {
            case 5:
                return 13;
            case 8:
                return 14;
            case 10:
                return kind == 1 ? 12 : 16;
            case 13:
                return kind == 1 ? 11 : 15;
            default:
                break;
        }
    }
    return kBeam[static_cast<std::size_t>(bit)];
}

// Where the offered modifications stand: two columns, in bit order.
std::vector<std::pair<int, Point>> mod_places(const DesignWeaponBox& box, int low) {
    std::vector<std::pair<int, Point>> out;
    if (box.choice.weapon <= 0) {
        return out;
    }
    int k = 0;
    for (int bit = 1; bit < 15; ++bit) {
        if (((box.allowed_mods >> bit) & 1) != 0) {
            out.push_back(
                {bit, {kWeaponX + (k % 2 == 0 ? 233 : 386), low + 70 + (box.kind == 1 ? 21 : 17) + 17 * (k / 2)}});
            ++k;
        }
    }
    return out;
}

// Sprites if loaded, optionally only their first rows.
void sprite(Surface& surface, const DesignSprite& s, Point at) {
    if (s) {
        surface.draw(*s, at);
    }
}

// The first `rows` lines of a picture.
void sprite_rows(Surface& surface, const DesignSprite& s, Point at, int rows) {
    if (s) {
        surface.set_clip({at.x, at.y, at.x + s->size.w - 1, at.y + rows - 1});
        surface.draw(*s, at);
        surface.clear_clip();
    }
}

// Text at a point, right-aligned at it or centred on it.
void print(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, Point at,
           std::string_view text) {
    const auto& clip = surface.clip();
    render::draw_text(surface.pixels(), fonts, style, at, text, clip ? &*clip : nullptr);
}
void print_right(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, Point at,
                 std::string_view text) {
    print(surface, fonts, style, {at.x + 1 - render::text_width(fonts, style, text), at.y}, text);
}
void print_centred(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, Point at,
                   std::string_view text) {
    print(surface, fonts, style, {at.x - render::text_width(fonts, style, text) / 2, at.y}, text);
}

// The bar is drawn as nine vertical lines, then its frame over it.
void draw_bar(Surface& surface, const DesignListScroll& scroll, const DesignSprite& frame, int x, int track_top) {
    constexpr std::array<std::uint8_t, 9> kShades{91, 90, 90, 89, 89, 88, 88, 87, 87};
    const int top = track_top + scroll.bar_top() + 1;
    for (std::size_t i = 0; i < kShades.size(); ++i) {
        for (int y = top; y < top + scroll.bar_height(); ++y) {
            surface.pixels().put({x + 6 + static_cast<int>(i), y}, kShades[i]);
        }
    }
    sprite(surface, frame, {x, track_top - 1});
}

// A picture of ours, put together from the player's.
void image(Surface& surface, const PixelImage& picture, Point at) {
    for (std::int32_t y = 0; y < picture.size.h; ++y) {
        for (std::int32_t x = 0; x < picture.size.w; ++x) {
            if (const std::int16_t v = picture.at(x, y); v != PixelImage::kClear) {
                surface.pixels().put({at.x + x, at.y + y}, static_cast<std::uint8_t>(v));
            }
        }
    }
}

// An arrow button, up or pressed.
void draw_arrow(Surface& surface, const std::array<DesignSprite, 2>& arrow, bool pressed, Point at) {
    sprite(surface, arrow[pressed ? 1 : 0], at);
}

// The scroll bar of the weapon box and its two arrows.
void draw_weapon_scroll(Surface& surface, const DesignBoxArt& art, const DesignListScroll& scroll,
                        const DesignBoxLook& look, int list, int low) {
    const int frame_height = art.weapon_bar ? art.weapon_bar->size.h : 0;
    surface.set_clip({0, 0, 639, list + 19 + frame_height - 2});  // the original leaves out the frame's last row
    draw_bar(surface, scroll, art.weapon_bar, kWeaponX + 599, list + 20);
    surface.clear_clip();
    draw_arrow(surface, art.up, look.pressed.kind == Kind::up, {kWeaponX + 604, list + 1});
    draw_arrow(surface, art.down, look.pressed.kind == Kind::down, {kWeaponX + 604, low - 14});
}

// The colours of a line in the weapon box: under the pointer, chosen, one that fits or not.
render::TextStyle weapon_row_style(bool hovered, bool chosen, bool fits, int pulse) {
    const int light = hovered ? 88 : chosen ? 92 : fits ? 90 : 87;
    return design_text_style(2, 85, light, -1, hovered ? pulse : 0);
}
render::TextStyle tight_style(render::TextStyle style) {
    style.hspace = 1;
    return style;
}

// A heading with its left edge at `at`. One that sorts is bright under the pointer and while the list is sorted by it;
// then a small arrow beside it shows the direction.
void draw_heading(Surface& surface, const render::FontSet& fonts, const DesignSort& sort, const DesignBoxLook& look,
                  DesignColumn column, const Rect& cell, Point at, std::string_view text) {
    constexpr int kArrow = 5, kArrowGap = 4, kArrowDown = 4;
    const bool used = sort.column == column;
    const bool lit = used || look.hover == DesignBoxHit{.kind = Kind::heading, .index = static_cast<int>(column)};
    const render::TextStyle style = design_text_style(3, 85, lit ? 92 : 91);
    print(surface, fonts, style, at, text);
    if (!used) {
        return;
    }
    const int width = render::text_width(fonts, style, text);
    int x = at.x + width + kArrowGap;
    if (x + kArrow > cell.x + cell.w) {
        x = at.x - kArrowGap - kArrow;  // no room behind a long word
    }
    for (int row = 0; row < 3; ++row) {
        const int half = sort.rises() ? row : 2 - row;
        for (int k = -half; k <= half; ++k) {
            surface.pixels().put({x + 2 + k, at.y + kArrowDown + row}, style.colours[1]);
        }
    }
}

// A box of the Remake that looks like the weapon box, without its lines.
void draw_own_box(Surface& surface, const DesignBoxArt& art, const ListLayout& l, const DesignBoxLook& look) {
    image(surface, art.own_top, {l.box.x, l.box.y});
    sprite_rows(surface, art.weapon_mid, {l.box.x, l.list}, l.low - l.list);
    image(surface, art.own_strip, {l.box.x, l.low});
    sprite(surface, art.weapon_cancel[look.pressed.kind == Kind::cancel ? 1 : 0], {l.cancel.x, l.cancel.y});
}

// One style for every row: the largest font up to 3 whose widest name, with letters one pixel apart, fits the column.
std::size_t special_font(const render::FontSet& fonts, const ShipDesignTexts& texts) {
    constexpr int kNameWidth = 165;
    std::size_t font = 3;
    for (std::size_t id = 1; id < 39; ++id) {
        render::TextStyle style;
        style.hspace = 1;
        for (style.font = font; style.font > 1; --style.font) {
            if (render::text_width(fonts, style, texts.name(kDesignNameSpecial + id)) <= kNameWidth) {
                break;
            }
        }
        font = std::min(font, style.font);
    }
    return font;
}

}  // namespace

// The boxes' text colours: a ramp from dark to light, pulsing on the hovered row.
render::TextStyle design_text_style(std::size_t font, int dark, int light, std::int32_t spacing, int pulse) {
    render::TextStyle s;
    s.font = font;
    const auto shade = [&](int v) { return static_cast<std::uint8_t>(std::max(v + pulse, dark)); };
    s.colours.fill(shade(light));
    s.colours[0] = static_cast<std::uint8_t>(dark);
    if (font == 2 || font == 3) {
        s.colours[2] = shade(std::min(dark + 1, light));
    } else if (font == 4) {
        s.colours[2] = shade(light - 1);
    }
    s.outline_style = 0;
    s.outline_colour = 0;
    if (spacing >= 0) {
        s.hspace = spacing;
    }
    return s;
}

// Loads the pictures and weapon notes; the first failure is the error.
Expected<DesignBoxArt, std::string> load_design_box_art(Assets& assets) {
    DesignBoxArt art;
    std::string error;
    const auto load = [&](std::size_t entry, std::size_t frame = 0) -> DesignSprite {
        auto s = assets.sprite(kArchive, entry, frame);
        if (!s) {
            error = error.empty() ? s.error() : error;
            return nullptr;
        }
        return *s;
    };
    const auto pair = [&](std::size_t entry) { return std::array<DesignSprite, 2>{load(entry, 0), load(entry, 1)}; };
    art.up = pair(15);
    art.down = pair(16);
    art.weapon_bar = load(21);
    for (std::size_t i = 0; i < art.filters.size(); ++i) {
        art.filters[i] = pair(22 + i);
    }
    art.weapon_cancel = pair(26);
    art.accept = pair(27);
    art.weapon_top = load(28);
    art.weapon_mid = load(29);
    art.weapon_bottom = load(30);
    art.marker = load(31);
    art.arc_box = load(32);
    for (std::size_t i = 0; i < 5; ++i) {
        art.arc_pictures[i] = load(33 + i);
        art.arc_texts[i] = pair(38 + i);
        art.rack_texts[i] = {load(43 + i, 1), load(43 + i, 2)};  // frame 0 is never shown
    }
    art.no_mods = load(48);
    for (std::size_t i = 0; i < art.mods.size(); ++i) {
        art.mods[i] = {load(49 + i, 1), load(49 + i, 2)};
    }
    art.system_bar = load(67);
    art.system_top = load(68);
    art.system_mid = load(69);
    art.system_bottom = load(70);
    art.system_cancel = pair(71);
    if (error.empty()) {
        art.own_top = make_design_top(*art.weapon_top, *art.system_top);
        art.own_strip = make_design_strip(*art.weapon_top, *art.weapon_bottom);
    }
    if (auto notes = assets.weapon_notes()) {
        art.weapon_notes = *notes;
    } else if (error.empty()) {
        error = notes.error();
    }
    if (!error.empty()) {
        OPENMOO2_LOG_WARN("ui", "design boxes: not loaded: {}", error);
        return Unexpected<std::string>{error};
    }
    return art;
}

// ---- the list scrolling ----

// See the header; the bar's height follows the share of rows in sight.
DesignListScroll::DesignListScroll(int rows, int track)
    : rows_(rows),
      track_(track),
      height_(rows < kVisible ? track : (kVisible - 1 + track * kVisible) / std::max(rows, 1)),
      pos_(track - height_ / 2),
      committed_(pos_) {}

// Keeps the bar inside its track.
void DesignListScroll::clamp() {
    pos_ = std::clamp(pos_, height_ / 2, std::max(height_ / 2, track_ - height_ / 2));
}

// Sets the first row and moves the bar to it.
void DesignListScroll::show(int row) {
    first_ = row;
    place_bar(row);
}

// New rows: places the bar, then lets the list follow it.
void DesignListScroll::refill(int rows, int chosen) {
    rows_ = rows;
    place_bar(chosen);  // still with the height of the bar before, as in the original
    height_ = DesignListScroll(rows, track_).height_;
    // Drawing the bar moves it back into the track, and then the list follows the bar.
    const int placed = pos_;
    clamp();
    if (pos_ != placed) {
        committed_ = -track_;  // whatever was placed there before
        drag_to(pos_);
    }
    committed_ = pos_;
}

// The first row stays as long as ten rows follow it; the bar goes to the chosen row.
void DesignListScroll::place_bar(int chosen) {
    if (rows_ < kVisible) {
        first_ = 0;
        pos_ = track_;
    } else {
        const int per = (track_ * 10 / rows_ + 9) / 10;
        if (rows_ < kVisible + first_) {
            first_ = rows_ - kVisible;
            pos_ = per * kVisible;
        } else {
            pos_ = std::clamp(std::max(track_ - chosen * per, per * kVisible), 0, track_);
        }
    }
    pos_ -= height_ / 2;
    if (pos_ < 0) {
        pos_ = height_ / 2;
    }
    committed_ = pos_;
}

// One row down or up.
void DesignListScroll::down() {
    if (!scrolls()) {
        return;
    }
    if (first_ + kVisible < rows_) {
        ++first_;
        pos_ -= track_ / rows_;
    }
    if (first_ + kVisible >= rows_) {
        pos_ = height_ / 2;
    }
    clamp();
    committed_ = pos_;
}

void DesignListScroll::up() {
    if (!scrolls()) {
        return;
    }
    if (first_ > 0) {
        --first_;
        pos_ += track_ / rows_;
    }
    if (first_ == 0) {
        pos_ = track_ - height_ / 2;
    }
    clamp();
    committed_ = pos_;
}

// Dragging the bar: the first row follows.
void DesignListScroll::drag_to(int from_bottom) {
    if (!scrolls()) {
        return;
    }
    ScrollBar bar{.visible = kVisible,
                  .track = track_,
                  .total = rows_,
                  .first = first_,
                  .position = pos_,
                  .previous = committed_,
                  .committed = committed_};
    bar.hold(track_ - from_bottom);
    first_ = bar.first;
    pos_ = bar.position;
    committed_ = bar.committed;
}

// ---- shield and computer ----

namespace {
// What the first field with this point does; the box itself does nothing.
DesignBoxHit hit_of(const std::vector<DesignBoxField>& fields, Point at) {
    const auto found = std::ranges::find_if(fields, [at](const DesignBoxField& f) { return f.rect.contains(at); });
    return found == fields.end() ? DesignBoxHit{} : found->hit;
}
}  // namespace

// CANCEL and the lines of the shield or computer box.
std::vector<DesignBoxField> DesignPartBox::fields() const {
    const auto rows = static_cast<int>(options.size());
    const ListLayout l = part_layout(rows, own);
    std::vector<DesignBoxField> out{{l.cancel, {.kind = Kind::cancel}}};
    for (int k = 0; k < rows; ++k) {
        out.push_back({row_at(l, k), {.kind = Kind::row, .index = k}});
    }
    return out;
}

// What a point of the shield or computer box hits.
DesignBoxHit DesignPartBox::hit(Point at) const {
    if (!part_layout(static_cast<int>(options.size()), own).box.contains(at)) {
        return {.kind = Kind::outside};
    }
    return hit_of(fields(), at);
}

// The help fields.
ScreenHelp DesignPartBox::help() const {
    const ListLayout l = part_layout(static_cast<int>(options.size()), own);
    const int components = std::max(static_cast<int>(options.size()) - 1, 0);
    Rect below = row_at(l, 1);
    below.h = l.pitch * components;
    return help::design_part_box(computer, l.box, l.cancel, l.first_row, below);
}

// The shield or computer box with its options.
void DesignPartBox::draw(Surface& surface, const DesignBoxArt& art, const render::FontSet& fonts,
                         const ShipDesignTexts& texts, const DesignBoxLook& look) const {
    const ListLayout l = part_layout(static_cast<int>(options.size()), own);
    const std::string first = computer ? texts.computer_heads[0] : texts.h_string(kHShieldType);
    const std::string second = computer ? texts.computer_heads[1] : texts.shield_heads[0];
    const std::string third = computer ? texts.computer_heads[2] : texts.shield_heads[1];
    const auto name_of = [&](const sim::DesignPartOption& o) {
        const std::size_t base = computer ? kDesignNameComputer : kDesignNameShield;
        return o.type == 0 ? texts.h_string(computer ? kHComputerNone : kHShieldNone)
                           : texts.name(base + static_cast<std::size_t>(o.type));
    };
    const auto figures_of = [&](const sim::DesignPartOption& o) {
        return computer
                   ? std::pair{o.type == 0 ? std::string{"0"} : std::format("+{}", o.attack), std::format("{}", o.cost)}
                   : std::pair{std::format("{}", o.cost), std::format("{}", o.space)};
    };
    if (own) {
        draw_own_box(surface, art, l, look);
        const render::TextStyle heading = design_text_style(3, 85, 91);
        print(surface, fonts, heading, {kListX + kOwnNameHeading, l.list + 3}, first);
        print_centred(surface, fonts, heading, {kListX + kPartFirst, l.list + 3}, second);
        print_centred(surface, fonts, heading, {kListX + kPartSecond, l.list + 3}, third);
        for (std::size_t k = 0; k < options.size(); ++k) {
            const sim::DesignPartOption& o = options[k];
            const int y = row_at(l, static_cast<int>(k)).y;
            const bool hovered = look.hover == DesignBoxHit{.kind = Kind::row, .index = static_cast<int>(k)};
            const render::TextStyle style = weapon_row_style(hovered, o.type == current, true, look.pulse);
            if (o.type == current) {
                sprite(surface, art.marker, {kListX, y + 1});
            }
            const auto [one, two] = figures_of(o);
            print(surface, fonts, tight_style(style), {kListX + 12, y}, name_of(o));
            print_centred(surface, fonts, style, {kListX + kPartFirst, y}, one);
            print_centred(surface, fonts, style, {kListX + kPartSecond, y}, two);
        }
        return;
    }
    sprite(surface, art.system_top, {kSystemX, l.box.y});
    sprite_rows(surface, art.system_mid, {kSystemX, l.list}, kPartMiddle);
    sprite(surface, art.system_bottom, {kSystemX, l.low});
    sprite(surface, art.system_cancel[look.pressed.kind == Kind::cancel ? 1 : 0], {l.cancel.x, l.cancel.y});

    const render::TextStyle heading = design_text_style(4, 85, 91);
    const std::array<int, 3> x =
        computer ? std::array<int, 3>{23, 245, 425} : std::array<int, 3>{20, 240, 370};  // of the headings
    print(surface, fonts, heading, {kSystemX + x[0], l.list}, first);
    print(surface, fonts, heading, {kSystemX + x[1], l.list}, second);
    print(surface, fonts, heading, {kSystemX + x[2], l.list}, third);
    // The original centres with the widths of other headings: the first one's, or the two of the shield box exchanged.
    const int c2 = kSystemX + x[1] + render::text_width(fonts, heading, computer ? first : third) / 2;
    const int c3 = kSystemX + x[2] + render::text_width(fonts, heading, computer ? third : second) / 2;
    for (std::size_t k = 0; k < options.size(); ++k) {
        const sim::DesignPartOption& o = options[k];
        const int y = row_at(l, static_cast<int>(k)).y;
        const bool hovered = look.hover == DesignBoxHit{.kind = Kind::row, .index = static_cast<int>(k)};
        const int light = !hovered && o.type == current ? 91 : 89;
        const render::TextStyle style = design_text_style(3, 85, light, -1, hovered ? look.pulse : 0);
        const auto [one, two] = figures_of(o);
        print(surface, fonts, style, {kSystemX + 23, y}, name_of(o));
        print_centred(surface, fonts, style, {c2, y}, one);
        print_centred(surface, fonts, style, {c3, y}, two);
    }
}

// ---- special systems ----

// CANCEL, the arrows and the lines in sight of the special box.
std::vector<DesignBoxField> DesignSpecialBox::fields() const {
    const auto rows = static_cast<int>(options.size());
    const ListLayout l = special_layout(rows, own);
    std::vector<DesignBoxField> out{{l.cancel, {.kind = Kind::cancel}}};
    if (scroll.scrolls()) {
        out.push_back({{l.up.x, l.up.y, 10, 15}, {.kind = Kind::up}});
        out.push_back({{l.down.x, l.down.y, 10, 15}, {.kind = Kind::down}});
    }
    for (int k = 0; k < DesignListScroll::kVisible && scroll.first() + k < rows; ++k) {
        out.push_back({row_at(l, k), {.kind = Kind::row, .index = scroll.first() + k}});
    }
    if (own) {
        add_headings(out, kSpecialColumns, l.list);
    }
    return out;
}

// What a point of the special box hits.
DesignBoxHit DesignSpecialBox::hit(Point at) const {
    const ListLayout l = special_layout(static_cast<int>(options.size()), own);
    if (!l.box.contains(at)) {
        return {.kind = Kind::outside};
    }
    const DesignBoxHit on = hit_of(fields(), at);
    if (on.kind == Kind::none && scroll.scrolls() && l.track.contains(at)) {
        return {.kind = Kind::bar, .index = l.track.y + l.track.h - at.y};
    }
    return on;
}

// The help fields.
ScreenHelp DesignSpecialBox::help() const {
    const ListLayout l = special_layout(static_cast<int>(options.size()), own);
    std::optional<Rect> none;  // the row without a system, while it is in sight
    if (const int row = fill_line() ? 1 : 0; scroll.first() <= row) {
        none = row_at(l, row - scroll.first());
    }
    return help::design_special_box(l.box, l.cancel, none);
}

// The same list in the look of the weapon box.
void DesignSpecialBox::draw_own(Surface& surface, const DesignBoxArt& art, const render::FontSet& fonts,
                                const ShipDesignTexts& texts, const DesignBoxLook& look) const {
    const auto rows = static_cast<int>(options.size());
    const ListLayout l = special_layout(rows, true);
    draw_own_box(surface, art, l, look);
    if (scroll.scrolls()) {
        draw_weapon_scroll(surface, art, scroll, look, l.list, l.low);
    }
    const auto heading = [&](DesignColumn column, int x, bool centred, const std::string& text) {
        const int left = centred ? x - render::text_width(fonts, design_text_style(3, 85, 91), text) / 2 : x;
        draw_heading(surface, fonts, sort, look, column, heading_cell(kSpecialColumns, column, l.list),
                     {kListX + left, l.list + 3}, text);
    };
    heading(DesignColumn::name, kOwnNameHeading, false, texts.h_string(kHSystem));
    heading(DesignColumn::space, kOwnFirst, true, texts.h_string(kHSpace));
    heading(DesignColumn::cost, kOwnSecond, true, texts.h_string(kHCost));
    heading(DesignColumn::text, kOwnText + kOwnNameHeading - 12, false, texts.h_string(kHDescription));
    for (int k = 0; k < DesignListScroll::kVisible && scroll.first() + k < rows; ++k) {
        const int index = scroll.first() + k;
        const sim::DesignSpecialOption& o = options[static_cast<std::size_t>(index)];
        const bool open = o.special <= 0 || (o.fits && !o.taken && o.excluded_by == 0);
        const bool hovered = look.hover == DesignBoxHit{.kind = Kind::row, .index = index};
        const bool chosen = o.special == current;
        const render::TextStyle style = weapon_row_style(hovered, chosen, open, look.pulse);
        const render::TextStyle tight = tight_style(style);
        const int y = row_at(l, k).y;
        if (chosen) {
            sprite(surface, art.marker, {kListX, y + 1});
        }
        if (o.special == kDesignFillLine) {
            print(surface, fonts, tight, {kListX + 12, y}, fill_words(kFillLine, texts));
            print(surface, fonts, tight, {kListX + kOwnText, y}, fill_words(kFillAbout, texts));
            continue;
        }
        const auto id = static_cast<std::size_t>(o.special);
        print(surface, fonts, tight, {kListX + 12, y},
              o.special == 0 ? texts.h_string(kHSpecialNone) : texts.name(kDesignNameSpecial + id));
        print_right(surface, fonts, style, {kListX + kOwnFirst + 9, y}, std::format("{}", o.space));
        print_right(surface, fonts, style, {kListX + kOwnSecond + 9, y}, std::format("{}", o.cost));
        if (o.special > 0) {
            surface.set_clip({kListX, l.list, kWeaponX + 598, l.low - 1});  // a long one ends before the scroll bar
            print(surface, fonts, tight, {kListX + kOwnText, y}, texts.description(id));
            surface.clear_clip();
        }
    }
}

// The special systems with space, cost and description; taken or unfitting ones dimmed.
void DesignSpecialBox::draw(Surface& surface, const DesignBoxArt& art, const render::FontSet& fonts,
                            const ShipDesignTexts& texts, const DesignBoxLook& look) const {
    if (own) {
        draw_own(surface, art, fonts, texts, look);
        return;
    }
    const ListLayout l = special_layout(static_cast<int>(options.size()), false);
    const int middle = l.low - l.list;
    const int top = l.box.y;
    sprite(surface, art.system_top, {kSystemX, top});
    sprite_rows(surface, art.system_mid, {kSystemX, l.list}, middle);
    sprite(surface, art.system_bottom, {kSystemX, l.low});
    sprite(surface, art.system_cancel[look.pressed.kind == Kind::cancel ? 1 : 0], {l.cancel.x, l.cancel.y});
    if (scroll.scrolls()) {
        draw_bar(surface, scroll, art.system_bar, kSystemX + 596, l.track.y);
        draw_arrow(surface, art.up, look.pressed.kind == Kind::up, l.up);
        draw_arrow(surface, art.down, look.pressed.kind == Kind::down, l.down);
    }
    const render::TextStyle heading = design_text_style(4, 85, 92);
    const int y0 = top + 70;
    print(surface, fonts, heading, {kSystemX + 68, y0}, texts.h_string(kHSystem));
    print(surface, fonts, heading, {kSystemX + 190, y0}, texts.h_string(kHSpace));
    print(surface, fonts, heading, {kSystemX + 262, y0}, texts.h_string(kHCost));
    print(surface, fonts, heading, {kSystemX + 342, y0}, texts.h_string(kHDescription));
    const std::size_t font = special_font(fonts, texts);
    surface.set_clip({kSystemX + 25, top + 64, kSystemX + 583, std::min(479, top + 69 + middle)});
    for (int k = 0; k < DesignListScroll::kVisible && scroll.first() + k < static_cast<int>(options.size()); ++k) {
        const int index = scroll.first() + k;
        const sim::DesignSpecialOption& o = options[static_cast<std::size_t>(index)];
        const bool open = o.special <= 0 || (o.fits && !o.taken && o.excluded_by == 0);
        const bool hovered = look.hover == DesignBoxHit{.kind = Kind::row, .index = index};
        render::TextStyle style = design_text_style(2, 85, hovered ? 88 : open ? 90 : 87, -1, hovered ? look.pulse : 0);
        style.font = font;
        render::TextStyle tight = style;
        tight.hspace = 1;
        const int y = top + kSpecialFirstRow + kSpecialPitch * k;
        if (o.special == kDesignFillLine) {
            print(surface, fonts, tight, {kSystemX + 32, y}, fill_words(kFillLine, texts));
            print(surface, fonts, tight, {kSystemX + 318, y}, fill_words(kFillAbout, texts));
            continue;
        }
        const auto id = static_cast<std::size_t>(o.special);
        if (o.special == 0) {
            print(surface, fonts, style, {kSystemX + 32, y}, texts.h_string(kHSpecialNone));
            print_right(surface, fonts, style, {kSystemX + 227, y}, "0");
            print_right(surface, fonts, style, {kSystemX + 292, y}, "0");
            continue;
        }
        print(surface, fonts, tight, {kSystemX + 32, y}, texts.name(kDesignNameSpecial + id));
        print_right(surface, fonts, style, {kSystemX + 227, y}, std::format("{}", o.space));
        print_right(surface, fonts, style, {kSystemX + 292, y}, std::format("{}", o.cost));
        print(surface, fonts, tight, {kSystemX + 318, y}, texts.description(id));
    }
    surface.clear_clip();
}

DesignBoxPlace own_box_place(const DesignSpecialBox& box) {
    const ListLayout l = own_layout(static_cast<int>(box.options.size()));
    return {.box = l.box, .list = {l.first_row.x, l.list, l.first_row.w, l.low - l.list}};
}

// ---- weapons ----

// The buttons, filters, lines in sight, arcs or racks and modifications of the weapon box.
std::vector<DesignBoxField> DesignWeaponBox::fields() const {
    const auto n = static_cast<int>(rows.size());
    const WeaponLayout l = weapon_layout(n);
    // CANCEL and ACCEPT keep their distance to the lower picture.
    std::vector<DesignBoxField> out{{{539, l.low + 82, 73, 23}, {.kind = Kind::cancel}},
                                    {{540, l.low + 130, 72, 23}, {.kind = Kind::accept}}};
    for (int k = 0; k < 4; ++k) {
        const auto i = static_cast<std::size_t>(k);
        out.push_back({from_corners(kWeaponX + kFilterLeft[i], l.low + 10, kWeaponX + kFilterRight[i], l.low + 34),
                       {.kind = Kind::filter, .index = k}});
    }
    if (scroll.scrolls()) {
        out.push_back({{kWeaponX + 604, l.list + 1, 10, 15}, {.kind = Kind::up}});
        out.push_back({{kWeaponX + 604, l.low - 14, 10, 15}, {.kind = Kind::down}});
    }
    for (int k = 0; k < DesignListScroll::kVisible && scroll.first() + k < n; ++k) {
        const int y = l.list + kWeaponFirstRow + kWeaponPitch * k;
        out.push_back(
            {from_corners(kWeaponX + 28, y, kWeaponX + 598, y + 12), {.kind = Kind::row, .index = scroll.first() + k}});
    }
    const bool rack = racks();
    for (int k = 0; k < 5; ++k) {
        const Rect field = rack
                               ? from_corners(kWeaponX + 119, l.low + 84 + 15 * k, kWeaponX + 204, l.low + 99 + 15 * k)
                               : from_corners(kWeaponX + 119, l.low + 84 + 16 * k, kWeaponX + 211, l.low + 97 + 16 * k);
        if (rack || kind == 0) {
            out.push_back({field, {.kind = Kind::rack, .index = k}});
        }
    }
    for (const auto& [bit, place] : mod_places(*this, l.low)) {
        out.push_back({{place.x, place.y, 140, 13}, {.kind = Kind::mod, .index = bit}});
    }
    if (own) {
        add_headings(out, kWeaponColumns, l.list);
    }
    return out;
}

// What a point of the weapon box hits.
DesignBoxHit DesignWeaponBox::hit(Point at) const {
    const WeaponLayout l = weapon_layout(static_cast<int>(rows.size()));
    if (!from_corners(kWeaponX, l.top, kWeaponX + kWeaponWidth, l.low + kWeaponBottom).contains(at)) {
        return {.kind = Kind::outside};
    }
    if (const DesignBoxHit on = hit_of(fields(), at); on.kind != Kind::none) {
        return on;
    }
    if (scroll.scrolls() && Rect{kWeaponX + 605, l.list + 20, 9, kWeaponTrack}.contains(at)) {
        return {.kind = Kind::bar, .index = l.list + 20 + kWeaponTrack - at.y};
    }
    if (Rect{kWeaponX + 29, l.low + 70, 185, 101}.contains(at)) {
        return {.kind = Kind::panel};
    }
    if (Rect{kWeaponX + 224, l.low + 70, 297, 102}.contains(at)) {
        return {.kind = Kind::panel, .index = 1};
    }
    return {};
}

// The help fields.
ScreenHelp DesignWeaponBox::help() const {
    const WeaponLayout l = weapon_layout(static_cast<int>(rows.size()));
    const Rect box = from_corners(kWeaponX, l.top, kWeaponX + kWeaponWidth, l.low + kWeaponBottom);
    std::optional<Rect> none;
    if (const int row = fill_line() ? 1 : 0; scroll.first() <= row) {
        none = Rect{kWeaponX + 28, l.list + kWeaponFirstRow + kWeaponPitch * (row - scroll.first()), 571, 13};
    }
    return help::design_weapon_box(box, l.low, racks(), none);
}

DesignBoxPlace own_box_place(const DesignWeaponBox& box) {
    const WeaponLayout l = weapon_layout(static_cast<int>(box.rows.size()));
    return {.box = from_corners(kWeaponX, l.top, kWeaponX + kWeaponWidth, l.low + kWeaponBottom),
            .list = {kWeaponX + 28, l.list, 571, l.low - l.list}};
}

// The weapon box: arcs or racks, modifications, filters and the weapon list.
void DesignWeaponBox::draw(Surface& surface, const DesignBoxArt& art, const render::FontSet& fonts,
                           const ShipDesignTexts& texts, const DesignBoxLook& look) const {
    const auto n = static_cast<int>(rows.size());
    const WeaponLayout l = weapon_layout(n);
    sprite(surface, art.weapon_top, {kWeaponX, l.top});
    sprite_rows(surface, art.weapon_mid, {kWeaponX, l.list}, l.low - l.list);
    sprite(surface, art.weapon_bottom, {kWeaponX, l.low});
    if (scroll.scrolls()) {
        draw_weapon_scroll(surface, art, scroll, look, l.list, l.low);
    }
    sprite(surface, art.arc_box, {kWeaponX + 29, l.low + 70});
    if (racks()) {
        sprite(surface, art.arc_pictures[4], {kWeaponX + 33, l.low + 73});
        for (std::size_t k = 0; k < rack_shots.size(); ++k) {
            const bool selected = static_cast<int>(k) == choice.rack;
            const Point at{kWeaponX + 127, l.low + 88 + 15 * static_cast<int>(k)};
            if (rack_shots[k] == sim::kDesignRacks[k]) {
                sprite(surface, art.rack_texts[k][selected ? 1 : 0], at);
            } else {
                print(surface, fonts, design_text_style(2, 85, selected ? 91 : 87), at, std::to_string(rack_shots[k]));
            }
        }
    } else {
        // The arc whose bit is set; its picture stays from the weapon before when none is chosen.
        const auto chosen =
            static_cast<std::size_t>(std::min(4, std::countr_zero(static_cast<unsigned>(choice.arc | 16))));
        for (std::size_t k = 0; k < 5; ++k) {
            sprite(surface, art.arc_texts[k][k == chosen ? 1 : 0],
                   {kWeaponX + 119, l.low + 84 + 16 * static_cast<int>(k)});
        }
        sprite(surface, art.arc_pictures[chosen], {kWeaponX + 33, l.low + 73});
    }
    sprite(surface, art.no_mods, {kWeaponX + 224, l.low + 70});
    for (const auto& [bit, place] : mod_places(*this, l.low)) {
        sprite(surface, art.mods[mod_picture(bit, kind)][(choice.mods >> bit) & 1], place);
    }
    const std::array<bool, 4> on{filter.beams, filter.missiles, filter.bombs, filter.specials};
    for (std::size_t k = 0; k < 4; ++k) {
        sprite(surface, art.filters[k][on[k] ? 1 : 0], {kWeaponX + kFilterLeft[k], l.low + 10});
    }
    sprite(surface, art.weapon_cancel[look.pressed.kind == Kind::cancel ? 1 : 0], {539, l.low + 82});
    sprite(surface, art.accept[look.pressed.kind == Kind::accept ? 1 : 0], {540, l.low + 130});

    const auto heading = [&](DesignColumn column, int x, const std::string& text) {
        draw_heading(surface, fonts, sort, look, column, heading_cell(kWeaponColumns, column, l.list),
                     {kListX + x, l.list + 3}, text);
    };
    const std::string damage = texts.h_string(kHDamage);
    heading(DesignColumn::name, 28, texts.h_string(kHWeaponName));
    heading(DesignColumn::damage, 199 - render::text_width(fonts, design_text_style(3, 85, 91), damage), damage);
    heading(DesignColumn::space, 253, texts.h_string(kHSpace));
    heading(DesignColumn::cost, 211, texts.h_string(kHCost));
    heading(DesignColumn::text, 387, texts.h_string(kHNotes));
    for (int k = 0; k < DesignListScroll::kVisible && scroll.first() + k < n; ++k) {
        const int index = scroll.first() + k;
        const DesignWeaponRow& row = rows[static_cast<std::size_t>(index)];
        const bool hovered = look.hover == DesignBoxHit{.kind = Kind::row, .index = index};
        const bool chosen = row.weapon == choice.weapon;
        const render::TextStyle style = weapon_row_style(hovered, chosen, row.fits, look.pulse);
        const render::TextStyle tight = tight_style(style);
        const int y = l.list + kWeaponFirstRow + kWeaponPitch * k;
        if (chosen) {
            sprite(surface, art.marker, {kListX, y + 1});
        }
        if (row.weapon == kDesignFillLine) {
            print(surface, fonts, tight, {kListX + 12, y}, fill_words(kFillLine, texts));
            print(surface, fonts, tight, {kListX + 305, y}, fill_words(kFillAbout, texts));
            continue;
        }
        const auto id = static_cast<std::size_t>(row.weapon);
        // The original divides a wrong number here, so the bracket only says whether one of them fits.
        print(surface, fonts, tight, {kListX + 12, y},
              row.weapon == 0 ? texts.h_string(kHWeaponNone)
                              : std::format("{} ({})", texts.name(kDesignNameWeapon + id), row.fits ? 1 : 0));
        if (row.damage.text) {
            render::TextStyle small = style;
            small.font = 1;
            print_right(surface, fonts, small, {kListX + 198, y + 2}, texts.h_string(kHSpecialWord));
        } else {
            print_right(surface, fonts, style, {kListX + 198, y},
                        row.damage.low == row.damage.high ? std::format("{}", row.damage.high)
                                                          : std::format("{}-{}", row.damage.low, row.damage.high));
        }
        print_right(surface, fonts, style, {kListX + 233, y}, std::format("{}", row.cost));
        print_right(surface, fonts, style, {kListX + 287, y}, std::format("{}", row.space));
        if (row.weapon > 0 && art.weapon_notes && id < art.weapon_notes->size()) {
            print(surface, fonts, tight, {kListX + 305, y}, (*art.weapon_notes)[id]);
        }
    }
}

}  // namespace openmoo2::ui
