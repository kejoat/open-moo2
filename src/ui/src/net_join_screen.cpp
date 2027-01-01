// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page to join a network game (net_join_screen.hpp).
#include "openmoo2/ui/net_join_screen.hpp"

#include <algorithm>
#include <utility>

#include "net_box.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

using namespace net_box;

// Where its parts stand, 640 x 480.
constexpr std::int32_t kLeft = 62, kRight = 584;
constexpr std::int32_t kAddressTop = 96, kFieldLeft = 214;
constexpr std::int32_t kLastTop = 130, kPlacesTop = 148, kPlacePitch = 26;
constexpr std::int32_t kAboutTop = 292, kMessageTop = 334, kLinePitch = 14;
constexpr std::int32_t kButtonsTop = 410, kButtonWidth = 150, kButtonsGap = 24;

// The address as it is typed, and a place under the pointer: bright silver; what is only to be read: as the room's.
constexpr TextLook kTyped{.font = 3, .shade = {12, 12, 11}, .body = {58, 58, 54}};

FieldPlace typed_place() noexcept {
    return {{kFieldLeft, kAddressTop}, kRight - kFieldLeft - 8};
}

}  // namespace

NetJoinScreen::NetJoinScreen(std::shared_ptr<const NetRoomArt> art, std::string address, Look look, Acts acts)
    : art_(std::move(art)),
      typed_(std::move(address)),
      look_(std::move(look)),
      acts_(std::move(acts)),
      view_(look_ ? look_() : NetJoinView{}),
      sides_(pipe_frame_sides(art_->base.console)) {}

render::Rect NetJoinScreen::field() noexcept {
    return typed_place().field();
}

render::Rect NetJoinScreen::join_rect() noexcept {
    return {kMiddle - kButtonsGap / 2 - kButtonWidth, kButtonsTop, kButtonWidth, kButtonHeight};
}

render::Rect NetJoinScreen::cancel_rect() noexcept {
    return {kMiddle + kButtonsGap / 2, kButtonsTop, kButtonWidth, kButtonHeight};
}

render::Rect NetJoinScreen::place_rect(std::size_t place) noexcept {
    return {kLeft - 6, kPlacesTop + static_cast<std::int32_t>(place) * kPlacePitch, kRight - kLeft + 12,
            kPlacePitch - 2};
}

render::Rect NetJoinScreen::rect_of(const Spot& spot) noexcept {
    return spot.what == What::join ? join_rect() : spot.what == What::cancel ? cancel_rect() : place_rect(spot.place);
}

void NetJoinScreen::type(std::string address) {
    typed_ = std::move(address);
    edit_ = TextEdit{};
}

std::vector<NetJoinScreen::Spot> NetJoinScreen::spots() const {
    std::vector<Spot> out;
    for (std::size_t n = 0; !view_.busy && n < std::min(view_.places.size(), kMostPlaces); ++n) {
        out.push_back({.what = What::place, .place = n});
    }
    if (!view_.busy && !typed_.empty()) {
        out.push_back({.what = What::join});
    }
    out.push_back({.what = What::cancel});
    return out;
}

std::optional<NetJoinScreen::Spot> NetJoinScreen::at(render::Point p) const {
    for (const Spot& spot : spots()) {
        if (rect_of(spot).contains(p)) {
            return spot;
        }
    }
    return std::nullopt;
}

std::vector<HeldButton> NetJoinScreen::held_buttons() const {
    std::vector<HeldButton> out;
    for (const Spot& spot : spots()) {
        out.push_back({.field = rect_of(spot), .own = true});
    }
    return out;
}

MarkFields NetJoinScreen::mark_fields() const {
    MarkFields out;
    for (const Spot& spot : spots()) {
        out.add(rect_of(spot), static_cast<std::int64_t>(spot.what) * 16 + static_cast<std::int64_t>(spot.place));
        if (spot.what == What::join) {
            out.first = out.places.size() - 1;
        }
    }
    return out;
}

ClickSound NetJoinScreen::click_sound(render::Point p) const {
    return at(p) ? ClickSound::button : field().contains(p) && !view_.busy ? ClickSound::field : ClickSound::none;
}

bool NetJoinScreen::drag_from(render::Point press) const {
    return !view_.busy && field().contains(press);
}

Transition NetJoinScreen::press(const Spot& spot) {
    OPENMOO2_LOG_DEBUG("ui", "page to join: button {}, place {}", static_cast<int>(spot.what), spot.place);
    switch (spot.what) {
        case What::join:
            return acts_.join ? acts_.join(typed_) : Transition::stay();
        case What::cancel:
            return acts_.cancel ? acts_.cancel() : Transition::pop();
        case What::place:
            return acts_.again ? acts_.again(spot.place) : Transition::stay();
    }
    return Transition::stay();
}

// Enter joins, Escape is CANCEL, all else is typed.
Transition NetJoinScreen::key(const InputEvent& e) {
    if (e.key == Key::escape) {
        return press({.what = What::cancel});
    }
    if (view_.busy) {
        return Transition::stay();
    }
    if (e.key == Key::enter) {
        return typed_.empty() ? Transition::stay() : press({.what = What::join});
    }
    (void)edit_.key(typed_, e, own_text_rule(text_tools(), kMostAddress), text_tools());
    return Transition::stay();
}

// A button counts when it is let go where it was pressed.
Transition NetJoinScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    if (!view_.busy && !pressed_ && edit_.mouse(e, field(), typed_, [this](render::Point p) {
            return typed_line_at(typed_place(), typed_, edit_, look_width(art_->base.fonts.get(), kTyped), p);
        })) {
        return Transition::stay();
    }
    const auto spot = at(e.pos);
    if (e.type == InputEvent::Type::mouse_move) {
        pointed_ = spot;
        inside_ = spot && spot == pressed_;
        return Transition::stay();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_down) {
        pressed_ = spot;
        inside_ = true;
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_up) {
        return Transition::stay();
    }
    const auto pressed = std::exchange(pressed_, std::nullopt);
    return pressed && pressed == spot ? press(*pressed) : Transition::stay();
}

Transition NetJoinScreen::tick() {
    if (look_) {
        view_ = look_();
    }
    return acts_.next ? acts_.next() : Transition::stay();
}

void NetJoinScreen::draw(Surface& surface) {
    const NetRoomArt& art = *art_;
    surface.set_palette(art.base.palette);
    surface.set_pointer_images(art.base.pointer_images);
    surface.clear_clip();
    sides_.paint(surface);
    NativePainter painter(surface, art.base.palette, art.base.fonts.get());
    const render::FontSet& fonts = *art.base.fonts;
    draw_box(painter, art, view_.title);
    const auto line = [&](std::size_t font, render::Point place, const std::string& utf8, std::int32_t room) {
        write(surface, fonts, {.font = font}, place, render::utf8_to_font_text(utf8), room);
    };
    line(3, {kLeft, kAddressTop}, view_.address, kFieldLeft - kLeft - 12);
    // The field: a dark place in the metal with an edge, lit while somebody can type.
    const render::Rect field_rect = field();
    const std::uint8_t edge = painter.colour(view_.busy ? formats::Vga6{18, 18, 17} : formats::Vga6{36, 36, 33});
    surface.pixels().fill_rect({field_rect.x - 1, field_rect.y - 1, field_rect.w + 2, field_rect.h + 2}, edge);
    surface.pixels().fill_rect(field_rect, painter.colour({3, 3, 4}));
    if (view_.busy) {
        painter.text(kTyped, typed_place().at, typed_);
    } else {
        draw_typed_line(painter, kTyped, typed_place(), typed_, edit_);
    }
    line(3, {kLeft, kLastTop}, view_.places.empty() ? view_.none : view_.last, kRight - kLeft);
    for (std::size_t n = 0; n < std::min(view_.places.size(), kMostPlaces); ++n) {
        const render::Rect row = place_rect(n);
        const Spot spot{.what = What::place, .place = n};
        const bool lit = !view_.busy && (pressed_ ? pressed_ == spot && inside_ : pointed_ == spot);
        const Line look{
            .font = 3, .shade = kPlainShade, .body = static_cast<std::uint8_t>(kPlainShade + (lit ? kBright : kDim))};
        constexpr std::int32_t kMoreLeft = 250, kDown = 7;
        write(surface, fonts, look, {row.x + 18, row.y + kDown}, render::utf8_to_font_text(view_.places[n].address),
              kMoreLeft - 30);
        write(surface, fonts, look, {row.x + kMoreLeft, row.y + kDown}, render::utf8_to_font_text(view_.places[n].more),
              row.w - kMoreLeft - 8);
    }
    const auto wrapped = [&](std::int32_t top, std::size_t font, const std::string& utf8, std::size_t most) {
        std::int32_t y = top;
        const auto lines = box_lines(fonts, font, utf8, kRight - kLeft, most);
        for (const std::string& words : lines) {
            write(surface, fonts, {.font = font}, {kMiddle, y}, words, kRight - kLeft, TextPlace::centre);
            y += kLinePitch;
        }
    };
    wrapped(kAboutTop, 2, view_.about, 2);
    wrapped(kMessageTop, 3, view_.message, 4);
    for (const What what : {What::join, What::cancel}) {
        const Spot spot{.what = what};
        const bool enabled = what == What::cancel || (!view_.busy && !typed_.empty());
        draw_button(painter, art.button, rect_of(spot), what == What::join ? view_.join : view_.cancel,
                    pressed_ == spot && inside_, enabled);
    }
}

}  // namespace openmoo2::ui
