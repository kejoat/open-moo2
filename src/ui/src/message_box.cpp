// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/message_box.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/picture_remap.hpp"
#include "openmoo2/ui/wrapped_text.hpp"

namespace openmoo2::ui {
namespace {

// Archives and places of the three boxes.
constexpr std::string_view kWarningArchive = "WARNING.LBX";
constexpr std::int32_t kTextLeft = 210;  // the paragraph's box: x 208, 226 wide
constexpr std::int32_t kTextWidth = 226;
constexpr std::int32_t kOneLineTop = 232;  // of the glyphs; more lines stand around it
constexpr std::int32_t kTextHeightMost = 120;
constexpr std::size_t kTextFont = 4;
constexpr std::size_t kLongTextFont = 3;

constexpr std::string_view kConfirmArchive = "CONFIRM.LBX";
constexpr std::string_view kTextBoxArchive = "TEXTBOX.LBX";
constexpr std::int32_t kNoticeTopHeight = 42;
constexpr std::int32_t kConfirmColumnShift = 2;  // rows of two columns stand in x 204 .. 428
constexpr std::int32_t kConfirmLineHeight = 15;
constexpr std::int32_t kNoticeTextInset = 8;
constexpr std::int32_t kNoticeInner = 362;
constexpr std::int32_t kNoticeCloseX = 158;
constexpr std::int32_t kNoticeCloseDown = 58;  // CLOSE: box top + text height + 58

using Remap = PictureRemap;

// The three colours of a text ramp in the box's palette.
std::array<std::uint8_t, formats::kFontColourSlots> text_ramp(const Remap& remap, std::uint8_t base) {
    const std::uint8_t light = remap[static_cast<std::uint8_t>(base + 2)];
    return {remap[base], light, remap[static_cast<std::uint8_t>(base + 1)], light, light, light, light, light};
}

// Prints a laid-out text, centred line by line; rows of two columns keep their places.
void draw_centred_lines(Surface& surface, const render::FontSet& fonts, const render::ParagraphLayout& layout,
                        std::int32_t left, std::int32_t width, std::int32_t top,
                        const std::array<std::uint8_t, formats::kFontColourSlots>& colours) {
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        // A line with a right-aligned part is a row of two columns and keeps its places (the figures of a new colony).
        const bool columns = std::ranges::any_of(layout.lines[i].runs, &render::ParagraphRun::right);
        for (const render::ParagraphRun& run : layout.lines[i].runs) {
            render::TextStyle ts;
            ts.font = layout.style.font;
            ts.hspace = layout.style.hspace;
            ts.colours = colours;
            ts.outline_style = 0;
            const std::int32_t w = render::text_width(fonts, ts, run.text);
            render::draw_text(surface.pixels(), fonts, ts,
                              {left + (columns ? run.x - kConfirmColumnShift : (width - w - 1) >> 1),
                               top + static_cast<std::int32_t>(i) * layout.pitch},
                              run.text, nullptr);
        }
    }
}

}  // namespace

NoticeLayout notice_layout(std::int32_t text_height) noexcept {
    const std::int32_t total = text_height + kNoticeExtra;
    NoticeLayout out;
    out.at = {kNoticeBoxX, (kScreenSize.h - total) / 2};
    out.close_at = {kNoticeBoxX + kNoticeCloseX, out.at.y + text_height + kNoticeCloseDown};
    out.body_height = text_height;
    return out;
}

NoticeLayout map_box_layout(std::int32_t text_height) noexcept {
    constexpr std::int32_t kMapBoxX = 84;
    constexpr std::int32_t kMapTop = 21;
    constexpr std::int32_t kMapHeight = 400;
    constexpr std::int32_t kTopMost = 5;
    const std::int32_t y = std::max((kMapHeight - (text_height + kNoticeExtra)) / 2 + kMapTop, kTopMost);
    NoticeLayout out;
    out.at = {kMapBoxX, y};
    out.close_at = {kMapBoxX + kNoticeCloseX, y + text_height + kNoticeCloseDown};
    out.body_height = text_height;
    return out;
}

Expected<std::shared_ptr<const ConfirmBoxArt>, std::string> load_confirm_box_art(Assets& assets) {
    auto art = std::make_shared<ConfirmBoxArt>();
    auto picture = assets.picture(kConfirmArchive, 0);
    if (!picture) {
        return Unexpected<std::string>{picture.error()};
    }
    art->palette = (*picture)->palette;
    const auto load = [&](std::size_t entry,
                          std::size_t frame) -> Expected<std::shared_ptr<const render::Sprite>, std::string> {
        return assets.sprite(kConfirmArchive, entry, frame);
    };
    // The box and both frames of yes and no.
    for (std::size_t entry = 0; entry < 3; ++entry) {
        for (std::size_t frame = 0; frame < (entry == 0 ? 1U : 2U); ++frame) {
            auto s = load(entry, frame);
            if (!s) {
                return Unexpected<std::string>{s.error()};
            }
            if (entry == 0) {
                art->box = *s;
            } else if (entry == 1) {
                art->yes[frame] = *s;
            } else {
                art->no[frame] = *s;
            }
        }
    }
    return std::shared_ptr<const ConfirmBoxArt>{std::move(art)};
}

Expected<std::shared_ptr<const NoticeBoxArt>, std::string> load_notice_box_art(Assets& assets) {
    auto art = std::make_shared<NoticeBoxArt>();
    auto picture = assets.picture(kTextBoxArchive, 0);
    if (!picture) {
        return Unexpected<std::string>{picture.error()};
    }
    art->palette = (*picture)->palette;
    const auto load = [&](std::size_t entry,
                          std::size_t frame) -> Expected<std::shared_ptr<const render::Sprite>, std::string> {
        return assets.sprite(kTextBoxArchive, entry, frame);
    };
    // The notice box: top, body, bottom and the two frames of its button.
    auto top = load(0, 0);
    auto body = load(1, 0);
    auto bottom = load(2, 0);
    auto close0 = load(3, 0);
    auto close1 = load(3, 1);
    for (const auto* r : {&top, &body, &bottom, &close0, &close1}) {
        if (!*r) {
            return Unexpected<std::string>{r->error()};
        }
    }
    art->top = *top;
    art->body = *body;
    art->bottom = *bottom;
    art->close = {*close0, *close1};
    return std::shared_ptr<const NoticeBoxArt>{std::move(art)};
}

std::shared_ptr<const NoticeBoxArt> plain_notice_box_art() {
    // Every colour is that of light letters but the three of the box's inside (draw_notice_frame_at).
    constexpr std::size_t kColours = 256, kFirstInside = 2, kInside = 3;
    constexpr formats::Vga6 kLetters{52, 54, 60}, kDark{5, 6, 9};
    formats::PalettePart palette{.start = 0};
    palette.colours.assign(kColours, kLetters);
    std::fill_n(palette.colours.begin() + kFirstInside, kInside, kDark);
    auto art = std::make_shared<NoticeBoxArt>();
    art->palette = std::move(palette);
    return art;
}

void draw_confirm_box(Surface& surface, const ConfirmBoxArt& art, const render::FontSet& fonts, std::string_view text,
                      std::uint8_t text_base) {
    surface.clear_clip();
    const Remap remap = make_picture_remap(art.palette, surface.palette());
    if (art.box) {
        surface.draw(remapped_sprite(*art.box, remap), kConfirmBoxAt);
    }
    if (art.yes[0]) {
        surface.draw(remapped_sprite(*art.yes[0], remap), kConfirmYesAt);
    }
    if (art.no[0]) {
        surface.draw(remapped_sprite(*art.no[0], remap), kConfirmNoAt);
    }
    // The text: font 4 (17 pixels apart), each line centred in a 224 wide column, the block centred in the text area.
    render::ParagraphStyle style;
    style.font = 4;
    style.colours[0] = text_ramp(remap, text_base);
    style.outline_style = 0;
    // A text taller than the area is squeezed: narrower letters, then the next smaller font (the figures of a colony).
    const render::ParagraphLayout layout =
        render::squeeze_paragraph(fonts, style, text, kConfirmTextWidth, kConfirmTextMaxHeight);
    // The last line counts with the height of font 4 also when a smaller font is used (measured, as in the original).
    const std::int32_t height =
        (static_cast<std::int32_t>(layout.lines.size()) - 1) * layout.pitch + kConfirmLineHeight;
    draw_centred_lines(surface, fonts, layout, kConfirmTextX, kConfirmTextWidth,
                       kConfirmTextArea + kConfirmTextMaxHeight / 2 - height / 2, style.colours[0]);
}

std::array<std::uint8_t, formats::kFontColourSlots> notice_title_ramp(const NoticeBoxArt& art, const Surface& surface,
                                                                      std::uint8_t text_base) {
    const Remap remap = make_picture_remap(art.palette, surface.palette());
    const std::uint8_t dark = remap[text_base];
    const std::uint8_t middle = remap[static_cast<std::uint8_t>(text_base + 1)];
    const std::uint8_t light = remap[static_cast<std::uint8_t>(text_base + 2)];
    const std::uint8_t darkest = ColourFinder(surface.palette()).closest({0, 0, 0});
    return {darkest, dark, middle, middle, middle, light, light, light};
}

std::array<std::uint8_t, formats::kFontColourSlots> notice_text_ramp(const NoticeBoxArt& art, const Surface& surface,
                                                                     std::uint8_t text_base) {
    return text_ramp(make_picture_remap(art.palette, surface.palette()), text_base);
}

NoticeLayout draw_notice_frame(Surface& surface, const NoticeBoxArt& art, std::int32_t text_height,
                               std::int32_t close_shift, render::Point shift) {
    NoticeLayout geo = notice_layout(text_height);
    geo.at = {geo.at.x + shift.x, geo.at.y + shift.y};
    geo.close_at = {geo.close_at.x + shift.x, geo.close_at.y + shift.y + close_shift};
    return draw_notice_frame_at(surface, art, geo);
}

NoticeLayout draw_notice_frame_at(Surface& surface, const NoticeBoxArt& art, const NoticeLayout& geo) {
    surface.clear_clip();
    const Remap remap = make_picture_remap(art.palette, surface.palette());
    // The interior is a three-row pattern of dark greys: three colours of the box's own palette.
    {
        const std::int32_t total = geo.body_height + kNoticeExtra;
        for (std::int32_t y = geo.at.y + 5; y <= geo.at.y + total - 5; ++y) {
            for (std::int32_t x = geo.at.x + 5; x <= geo.at.x + 375; ++x) {
                surface.pixels().put({x, y}, remap[2 + static_cast<std::size_t>((y - (geo.at.y + 5)) % 3)]);
            }
        }
    }
    if (art.top) {
        surface.draw(remapped_sprite(*art.top, remap), geo.at);
    }
    if (art.body) {
        surface.set_clip(
            {geo.at.x, geo.at.y + kNoticeTopHeight, geo.at.x + 379, geo.at.y + kNoticeTopHeight + geo.body_height - 1});
        surface.draw(remapped_sprite(*art.body, remap), {geo.at.x, geo.at.y + kNoticeTopHeight});
        surface.clear_clip();
    }
    if (art.bottom) {
        surface.draw(remapped_sprite(*art.bottom, remap), {geo.at.x, geo.at.y + kNoticeTopHeight + geo.body_height});
    }
    if (art.close[0]) {
        surface.draw(remapped_sprite(*art.close[0], remap), geo.close_at);
    }
    return geo;
}

void draw_notice_box(Surface& surface, const NoticeBoxArt& art, const render::FontSet& fonts, std::string_view text,
                     std::uint8_t text_base, render::Point shift) {
    surface.clear_clip();
    const Remap remap = make_picture_remap(art.palette, surface.palette());
    render::ParagraphStyle style;
    style.font = kNoticeFont;
    style.colours[0] = text_ramp(remap, text_base);
    style.outline_style = 0;
    // Standard printing of font 3 (spacing 2 after every glyph, the space included), lines centred in the box.
    const render::ParagraphLayout layout = render::fitted_paragraph(fonts, style, text, kNoticeTextWidth);
    const std::int32_t pitch = layout.pitch;
    // The box is sized for lines x pitch - 1 pixels of text.
    const std::int32_t text_height = static_cast<std::int32_t>(layout.lines.size()) * pitch - 1;
    const NoticeLayout geo = draw_notice_frame(surface, art, text_height, 0, shift);
    // The lines are left aligned; the block sits centred (by its widest line) in the box's 362 pixels from x + 8.
    std::int32_t widest = 0;
    render::TextStyle ts;
    ts.font = style.font;
    ts.colours = style.colours[0];
    ts.outline_style = 0;
    for (const render::ParagraphLine& line : layout.lines) {
        for (const render::ParagraphRun& run : line.runs) {
            widest = std::max(widest, run.x + render::text_width(fonts, ts, run.text));
        }
    }
    const std::int32_t left = geo.at.x + kNoticeTextInset + (kNoticeInner - widest + 1) / 2;
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        for (const render::ParagraphRun& run : layout.lines[i].runs) {
            render::draw_text(surface.pixels(), fonts, ts,
                              {left + run.x, geo.at.y + 33 + static_cast<std::int32_t>(i) * layout.pitch}, run.text,
                              nullptr);
        }
    }
}

ConfirmBoxScreen::ConfirmBoxScreen(std::shared_ptr<const ConfirmBoxArt> art,
                                   std::shared_ptr<const render::FontSet> fonts, std::string text, Answer answer,
                                   std::uint8_t text_base)
    : art_(std::move(art)),
      fonts_(std::move(fonts)),
      text_(std::move(text)),
      answer_(std::move(answer)),
      text_base_(text_base) {}

// Hands the answer on; a follow-up may put another screen in the box's place.
Transition ConfirmBoxScreen::answer(bool yes) {
    OPENMOO2_LOG_DEBUG("ui", "confirm box: answered {}", yes);
    if (answer_) {
        answer_(yes);
    }
    if (follow_up_) {
        Transition next = follow_up_(yes);
        if (next.kind == Transition::Kind::push && next.next) {
            return Transition::replace(std::move(next.next));
        }
        if (next.kind == Transition::Kind::restart || next.kind == Transition::Kind::quit) {
            return next;  // the answer leaves the game under the box
        }
    }
    return Transition::pop();
}

std::vector<HeldButton> ConfirmBoxScreen::held_buttons() const {
    return {HeldButton{.field = kConfirmYesField, .picture = held_[0].get(), .at = kConfirmYesAt},
            HeldButton{.field = kConfirmNoField, .picture = held_[1].get(), .at = kConfirmNoAt}};
}

MarkFields ConfirmBoxScreen::mark_fields() const {
    MarkFields out;
    if (weighs_) {
        out.add_button(kConfirmYesField);
        out.add_button(kConfirmNoField);
        out.first = 1;
    }
    return out;
}

// y or Enter and n or Escape answer, as does a click on a button.
Transition ConfirmBoxScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down) {
        if ((event.key == Key::enter && enter_counts_) || (event.key == Key::character && event.character == 'y')) {
            return answer(true);
        }
        if (event.key == Key::escape || (event.key == Key::character && event.character == 'n')) {
            return answer(false);
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        if (kConfirmYesField.contains(event.pos)) {
            return answer(true);
        }
        if (kConfirmNoField.contains(event.pos)) {
            return answer(false);
        }
        OPENMOO2_LOG_DEBUG("ui", "confirm box: the click at {},{} is beside YES and NO and ignored", event.pos.x,
                           event.pos.y);
    }
    return Transition::stay();
}

// Also keeps the pressed buttons in the colours of the screen below.
void ConfirmBoxScreen::draw(Surface& surface) {
    if (art_ && fonts_) {
        draw_confirm_box(surface, *art_, *fonts_, text_, text_base_);
        const Remap remap = make_picture_remap(art_->palette, surface.palette());
        const std::array pressed{art_->yes[1], art_->no[1]};
        for (std::size_t k = 0; k < pressed.size(); ++k) {
            held_[k] =
                pressed[k] ? std::make_shared<const render::Sprite>(remapped_sprite(*pressed[k], remap)) : nullptr;
        }
    }
}

NoticeBoxScreen::NoticeBoxScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                                 std::string text, std::uint8_t text_base, render::Point shift)
    : art_(std::move(art)), fonts_(std::move(fonts)), text_(std::move(text)), text_base_(text_base), shift_(shift) {
    // The text itself is the game's: the line before this one tells what the box is about (#446).
    OPENMOO2_LOG_DEBUG("ui", "message box opens ({} characters of the game's text)", text_.size());
}

// Any key or left click closes; in Classic the right button as well (seen in the original on both kinds, #2437).
Transition NoticeBoxScreen::handle(const InputEvent& event) {
    const bool button = event.button == MouseButton::left || (event.button == MouseButton::right && !remake_input());
    if (event.type == InputEvent::Type::key_down || (event.type == InputEvent::Type::mouse_down && button)) {
        OPENMOO2_LOG_DEBUG("ui", "notice box: closed");
        if (const auto on_close = std::exchange(on_close_, nullptr)) {
            on_close();
        }
        return Transition::pop();
    }
    return Transition::stay();
}

void NoticeBoxScreen::draw(Surface& surface) {
    if (art_ && fonts_) {
        draw_notice_box(surface, *art_, *fonts_, text_, text_base_, shift_);
    }
}

Expected<std::shared_ptr<const WarningBoxArt>, std::string> load_warning_box_art(
    Assets& assets, const formats::Vga6Palette& screen_palette, std::uint8_t base_colour) {
    auto picture = assets.picture(kWarningArchive, 0);
    if (!picture) {
        return Unexpected<std::string>{picture.error()};
    }
    if (!(*picture)->palette) {
        return Unexpected<std::string>{std::format("{} entry 0 has no palette part to remap", kWarningArchive)};
    }
    // The picture's colours (its palette part) are looked up in the screen palette; the other values stay as they are.
    std::array<std::uint8_t, 256> remap{};
    for (std::size_t i = 0; i < remap.size(); ++i) {
        remap[i] = static_cast<std::uint8_t>(i);
    }
    const ColourFinder finder(screen_palette);
    const formats::PalettePart& part = *(*picture)->palette;
    for (std::size_t i = 0; i < part.colours.size() && part.start + i < remap.size(); ++i) {
        remap[part.start + i] = finder.closest(part.colours[i]);
    }
    // The animation's frames, recoloured.
    auto art = std::make_shared<WarningBoxArt>();
    for (std::size_t frame = 0; frame < kWarningBoxFrames; ++frame) {
        auto sprite = assets.sprite(kWarningArchive, 0, frame);
        if (!sprite) {
            return Unexpected<std::string>{sprite.error()};
        }
        render::Sprite copy = **sprite;
        for (std::uint8_t& value : copy.bytes) {
            value = remap[value];
        }
        art->frames.push_back(std::make_shared<const render::Sprite>(std::move(copy)));
    }
    // Slots of the text style: the ramp's first colour, then its third for the body, the second for slot 2.
    const std::uint8_t light = remap[static_cast<std::uint8_t>(base_colour + 2)];
    art->text_colours = {remap[base_colour],
                         light,
                         remap[static_cast<std::uint8_t>(base_colour + 1)],
                         light,
                         light,
                         light,
                         light,
                         light};
    return std::shared_ptr<const WarningBoxArt>{std::move(art)};
}

void draw_warning_box(Surface& surface, const WarningBoxArt& art, const render::FontSet& fonts, std::string_view text,
                      std::size_t frame, MenuColours* colours) {
    if (access_look().calm) {
        frame = kWarningBoxFrames - 1;  // held; the red light stands in the middle of both sides
    }
    surface.clear_clip();
    if (frame < art.frames.size() && colours != nullptr) {
        colours->draw(surface, art.frames[frame], kWarningBoxAt);
    } else if (frame < art.frames.size()) {
        surface.draw(*art.frames[frame], kWarningBoxAt);
    }
    render::ParagraphStyle style;
    style.font = kTextFont;
    style.colours[0] = art.text_colours;
    if (colours != nullptr) {
        for (std::uint8_t& c : style.colours[0]) {
            c = colours->colour(c);
        }
    }
    const auto ramp = style.colours[0];
    style.outline_style = 0;
    render::ParagraphLayout layout = render::layout_paragraph(fonts, style, text, kTextWidth);
    if (layout.height() + 1 > kTextHeightMost) {  // seven lines or more; the smaller font whether it fits then or not
        style.font = kLongTextFont;
        layout = render::layout_paragraph(fonts, style, text, kTextWidth);
    }
    const std::int32_t top =
        kOneLineTop - (layout.pitch * (static_cast<std::int32_t>(layout.lines.size()) - 1) + 1) / 2;
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        for (const render::ParagraphRun& run : layout.lines[i].runs) {
            render::TextStyle ts;
            ts.font = style.font;
            ts.colours = ramp;
            ts.outline_style = 0;
            const std::int32_t w = render::text_width(fonts, ts, run.text);
            render::draw_text(
                surface.pixels(), fonts, ts,
                {kTextLeft + ((kTextWidth - w - 1) >> 1), top + static_cast<std::int32_t>(i) * layout.pitch}, run.text,
                nullptr);
        }
    }
}

}  // namespace openmoo2::ui
