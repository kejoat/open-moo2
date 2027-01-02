// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The room of a network game at the computer that opens it (net_room_screen.hpp).
#include "openmoo2/ui/net_room_screen.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "net_box.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"

namespace openmoo2::ui {
namespace {

using namespace net_box;

constexpr std::string_view kArchive = "MULTIGM.LBX";
constexpr std::size_t kBoxEntry = 11, kButtonEntry = 13, kFirstBanner = 46, kBannerColours = 8;
constexpr render::Size kBoxSize{408, 245};  // the original's, before it is made larger

// A seat of a new game that nobody has can have three buttons beside its code.
constexpr std::int32_t kSeatButtonWidth = 86, kNarrowButton = 72, kButtonGap = 4;
constexpr std::int32_t kBelowGap = 16, kBelowGapOfMany = 6;  // between the buttons of the game: up to three, and more
constexpr std::int32_t kMostPitch = 36, kLeastPitch = 27;    // from one seat to the next
constexpr std::int32_t kRoomyPitch = 30;                     // from here on a seat has the large letters

// Where the parts of the room stand, 640 x 480.
constexpr std::int32_t kPlaceTop = 91, kPlaceButtonTop = 84;
constexpr std::int32_t kSeatsTop = 111, kSeatsEnd = 330;
constexpr std::int32_t kBannerLeft = 62, kNameLeft = 96, kStateLeft = 262, kRight = 584;
static_assert(kRight - 3 * (kNarrowButton + kButtonGap) - NetRoomScreen::kCodeLeft == NetRoomScreen::kCodeRoom);
constexpr std::int32_t kPlayersTop = 332, kBattlesTop = 346, kRefusedTop = 359, kButtonsTop = 410;

// Of a button of the game; with more than three of them each is a little smaller.
std::int32_t width_of(NetRoomAction action, std::size_t buttons) {
    const bool close = action == NetRoomAction::close, add = action == NetRoomAction::add;
    return buttons > 3 ? (close ? 156 : add ? 140 : 120) : (close ? 176 : 128);
}

// The metal box of the original without its words and buttons, as large as the room needs it.
PixelImage room_box(PixelImage box) {
    fill_with_tile(box, {80, 19, 248, 25}, {78, 19, 2, 25});      // the title
    fill_with_tile(box, {111, 195, 188, 36}, {60, 195, 40, 36});  // CANCEL and what holds it
    PixelImage field = cropped(box, {62, 78, 282, 102});
    fill_with_tile(field, {56, 16, 168, 72}, {16, 16, 38, 72});  // its two buttons
    fill_with_tile(box, {58, 74, 290, 110}, {26, 74, 32, 110});  // the metal behind the field
    PixelImage out = stretched(box, {kBoxAt.w - kBoxSize.w, kBoxAt.h - kBoxSize.h}, {204, 150}, {164, 100});
    const PixelImage large = stretched(field, {kField.w - field.size.w, kField.h - field.size.h}, {130, 60}, {60, 24});
    for (std::int32_t y = 0; y < large.size.h; ++y) {
        for (std::int32_t x = 0; x < large.size.w; ++x) {
            out.set(kField.x + x, kField.y + y, large.at(x, y));
        }
    }
    return out;
}

// The buttons of the box in which the people of a game at one computer are collected, without their word.
ButtonArt room_buttons(const PixelImage& up, const PixelImage& held, const formats::Vga6Palette& palette) {
    constexpr formats::Vga6 kInk{2, 2, 2}, kLit{63, 34, 0};
    ButtonArt b;
    b.faces[0] = blank_face(up, {33, 7, 87, 11}, palette);
    b.faces[1] = blank_face(held, {34, 8, 87, 11}, palette);
    b.faces[2] = dimmed(b.faces[0], palette, 55);
    b.letters = kMetalLetters;
    b.looks[0] = {.body = kInk};
    b.looks[1] = {.body = kLit, .lit = formats::Vga6{63, 41, 10}};
    b.looks[2] = {.body = kInk};
    b.letters_top = {8, 9};
    b.margin = 6;
    b.label_top = {5, 6};
    b.label = {.font = 3, .shade = {12, 11, 8}, .body = kInk, .bold = true};
    b.pressed_label = {.font = 3, .shade = {42, 25, 10}, .body = kLit, .bold = true};
    b.dim_label = {.font = 3, .shade = {8, 7, 5}, .body = kInk, .bold = true};
    return b;
}

}  // namespace

const render::Sprite* NetRoomArt::banner(std::uint8_t race, std::uint8_t colour) const noexcept {
    for (const auto& [key, picture] : banners) {
        if (key == std::pair{race, colour}) {
            return picture.get();
        }
    }
    return nullptr;
}

Expected<std::shared_ptr<const NetRoomArt>, std::string> load_net_room_art(
    Assets& assets, const std::vector<NetRoomView::Seat>& seats) {
    const auto fresh = std::ranges::find_if(seats, [](const auto& seat) { return is_new_colour(seat.banner); });
    auto base = load_multiplayer_art(assets, fresh != seats.end() ? fresh->banner : std::uint8_t{0});
    if (!base) {
        return Unexpected<std::string>{base.error()};
    }
    auto art = std::make_shared<NetRoomArt>();
    art->base = std::move(*base);
    const auto button = load_net_button_art(assets, art->base.palette);
    if (!button) {
        return Unexpected<std::string>{button.error()};
    }
    art->button = **button;
    const auto box = assets.sprite(kArchive, kBoxEntry, 0);
    if (!box) {
        return Unexpected<std::string>{box.error()};
    }
    const PixelImage picture = to_pixels(**box);
    if (!(picture.size == kBoxSize)) {  // the cuts are made for it
        return Unexpected<std::string>{std::format("{} entry {}: picture is {}x{}, expected {}x{}", kArchive, kBoxEntry,
                                                   picture.size.w, picture.size.h, kBoxSize.w, kBoxSize.h)};
    }
    art->box = room_box(picture);
    for (const NetRoomView::Seat& seat : seats) {
        if (seat.no_banner || art->banner(seat.race, seat.banner) != nullptr) {
            continue;
        }
        auto banner = empire_sprite(assets, kArchive, kFirstBanner + kBannerColours * seat.race, 1, seat.banner, 0,
                                    art->base.palette, kSeatEmpires);
        if (!banner) {
            return Unexpected<std::string>{banner.error()};
        }
        art->banners.emplace_back(std::pair{seat.race, seat.banner}, std::move(*banner));
    }
    return std::shared_ptr<const NetRoomArt>{std::move(art)};
}

Expected<std::shared_ptr<const ButtonArt>, std::string> load_net_button_art(Assets& assets,
                                                                            const formats::Vga6Palette& palette) {
    std::array<PixelImage, 2> faces;
    for (std::size_t f = 0; f < faces.size(); ++f) {
        const auto face = assets.sprite(kArchive, kButtonEntry, f);
        if (!face) {
            return Unexpected<std::string>{face.error()};
        }
        faces[f] = to_pixels(**face);
    }
    return std::make_shared<const ButtonArt>(room_buttons(faces[0], faces[1], palette));
}

std::vector<std::string> net_room_lines(const render::FontSet& fonts, std::string_view utf8) {
    return box_lines(fonts, 2, utf8, kWide, 2);  // both versions named need two
}

NetRoomScreen::NetRoomScreen(std::shared_ptr<const NetRoomArt> art, Look look, Act act)
    : art_(std::move(art)),
      look_(std::move(look)),
      act_(std::move(act)),
      view_(look_ ? look_() : NetRoomView{}),
      sides_(pipe_frame_sides(art_->base.console)) {}

std::int32_t NetRoomScreen::place_middle(bool button) noexcept {
    constexpr std::int32_t kFromButton = 8;
    static_assert(kRight - kNarrowButton - kFromButton - kBannerLeft == kPlaceRoom);
    return button ? kBannerLeft + kPlaceRoom / 2 : kMiddle;
}

std::int32_t NetRoomScreen::pitch() const noexcept {
    const auto count = static_cast<std::int32_t>(std::max<std::size_t>(view_.seats.size(), 1));
    return std::clamp((kSeatsEnd - kSeatsTop) / count, kLeastPitch, kMostPitch);
}

// The same in all rows, so that the buttons stand below each other.
std::int32_t NetRoomScreen::seat_button_width() const noexcept {
    const bool three = std::ranges::any_of(view_.seats, [](const auto& seat) { return seat.buttons.size() > 2; });
    return three ? kNarrowButton : kSeatButtonWidth;
}

std::size_t NetRoomScreen::seats_in_sight() const noexcept {
    return std::min(view_.seats.size(), static_cast<std::size_t>((kSeatsEnd - kSeatsTop) / pitch()));
}

// The buttons in sight, in the order of the keyboard: the one of the address, those of the seats from left to right,
// then the three below.
std::vector<NetRoomScreen::Place> NetRoomScreen::places() const {
    std::vector<Place> out;
    if (view_.place_button) {
        out.push_back({.action = view_.place_button->action,
                       .empire = std::nullopt,
                       .rect = {kRight - kNarrowButton, kPlaceButtonTop, kNarrowButton, kButtonHeight},
                       .button = &*view_.place_button});
    }
    const std::int32_t wide_button = seat_button_width();
    for (std::size_t n = 0; n < seats_in_sight(); ++n) {
        const NetRoomView::Seat& seat = view_.seats[first_ + n];
        const std::int32_t top = kSeatsTop + static_cast<std::int32_t>(n) * pitch();
        auto left = kRight + kButtonGap - static_cast<std::int32_t>(seat.buttons.size()) * (wide_button + kButtonGap);
        for (const NetRoomView::Button& button : seat.buttons) {
            out.push_back({.action = button.action,
                           .empire = seat.empire,
                           .rect = {left, top + (pitch() - kButtonHeight) / 2, wide_button, kButtonHeight},
                           .button = &button});
            left += wide_button + kButtonGap;
        }
    }
    const std::size_t many = view_.buttons.size();
    const std::int32_t gap = many > 3 ? kBelowGapOfMany : kBelowGap;
    std::int32_t wide = -gap;
    for (const NetRoomView::Button& button : view_.buttons) {
        wide += width_of(button.action, many) + gap;
    }
    std::int32_t left = (kScreenSize.w - wide) / 2;
    for (const NetRoomView::Button& button : view_.buttons) {
        const std::int32_t width = width_of(button.action, many);
        out.push_back({.action = button.action,
                       .empire = std::nullopt,
                       .rect = {left, kButtonsTop, width, kButtonHeight},
                       .button = &button});
        left += width + gap;
    }
    return out;
}

std::optional<NetRoomScreen::Place> NetRoomScreen::at(render::Point p) const {
    for (const Place& place : places()) {
        if (place.rect.contains(p)) {
            return place;
        }
    }
    return std::nullopt;
}

std::optional<render::Rect> NetRoomScreen::place_of(NetRoomAction action, std::optional<std::uint16_t> empire) const {
    for (const Place& place : places()) {
        if (place.action == action && place.empire == empire) {
            return place.rect;
        }
    }
    return std::nullopt;
}

std::vector<HeldButton> NetRoomScreen::held_buttons() const {
    std::vector<HeldButton> out;
    for (const Place& place : places()) {
        out.push_back({.field = place.rect, .own = true});
    }
    return out;
}

MarkFields NetRoomScreen::mark_fields() const {
    MarkFields out;
    for (const Place& place : places()) {
        if (place.button->enabled) {
            // By seat and button: the lines move when somebody falls or another game is loaded.
            const std::int64_t seat = place.empire ? std::int64_t{*place.empire} + 1 : 0;
            out.add(place.rect, seat * 16 + static_cast<std::int64_t>(place.action));
        }
    }
    return out;
}

ClickSound NetRoomScreen::click_sound(render::Point p) const {
    const auto place = at(p);
    return place && place->button->enabled ? ClickSound::button : ClickSound::none;
}

// A button counts when it is let go where it was pressed, and only if it is still the same one: a person who comes
// back in that moment changes the buttons of the line.
Transition NetRoomScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return e.key == Key::escape && act_ ? act_(view_.escape, std::nullopt) : Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_wheel) {
        const auto most = static_cast<std::int32_t>(view_.seats.size() - seats_in_sight());
        first_ = static_cast<std::size_t>(std::clamp(static_cast<std::int32_t>(first_) - e.wheel, 0, most));
        return Transition::stay();
    }
    const auto place = at(e.pos);
    const bool same = place && place->button->enabled && pressed_ && place->action == pressed_->action &&
                      place->empire == pressed_->empire;
    if (e.type == InputEvent::Type::mouse_move) {
        if (pressed_) {
            pressed_->inside = same;
        }
        return Transition::stay();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_down) {
        pressed_.reset();
        if (place && place->button->enabled) {
            pressed_ = Pressed{.action = place->action, .empire = place->empire};
        }
        return Transition::stay();
    }
    pressed_.reset();
    if (!same || !act_) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "network room: button {}, seat {}", static_cast<int>(place->action),
                       place->empire ? int{*place->empire} : -1);
    return act_(place->action, place->empire);
}

Transition NetRoomScreen::tick() {
    if (look_) {
        view_ = look_();
        first_ = std::min(first_, view_.seats.size() - seats_in_sight());
        look_for_banners();
    }
    return next_ ? next_() : Transition::stay();
}

// Once for each banner: one whose picture is missing in the data stays away.
void NetRoomScreen::look_for_banners() {
    bool fresh = false;
    for (const NetRoomView::Seat& seat : view_.seats) {
        fresh = (!seat.no_banner && art_->banner(seat.race, seat.banner) == nullptr &&
                 asked_.emplace(seat.race, seat.banner).second) ||
                fresh;
    }
    if (auto art = fresh && art_for_ ? art_for_(view_.seats) : nullptr) {
        art_ = std::move(art);
    }
}

// The banner, the name over the race, what is known of the person over the rest of it, and room for the buttons.
void NetRoomScreen::draw_seat(NativePainter& painter, const NetRoomView::Seat& seat, std::int32_t top) const {
    Surface& surface = painter.surface();
    const render::FontSet& fonts = *art_->base.fonts;
    if (const render::Sprite* banner = seat.no_banner ? nullptr : art_->banner(seat.race, seat.banner)) {
        const std::int32_t y = top + (pitch() - banner->size.h) / 2;
        surface.draw(*banner, {kBannerLeft, y});
        draw_empire_sign(surface, {kBannerLeft - kSignBox, y + banner->size.h / 2}, seat.banner);
    }
    const EmpireInk ink(surface.palette(), kSeatEmpires, seat.banner);
    const int base = kSeatColours + 6 * static_cast<int>(ink.row());
    const bool roomy = pitch() >= kRoomyPitch;
    Line first{.font = roomy ? std::size_t{4} : std::size_t{3},
               .shade = ink(base),
               .body = ink(base + (seat.there ? kBright : kDim))};
    if (seat.no_banner) {
        first.shade = kPlainShade;
        first.body = kPlain;
    }
    // Below it silver for everybody: the darker shades of the banners cannot be read.
    const Line second{.font = roomy ? std::size_t{2} : std::size_t{1}, .shade = kPlainShade, .body = kPlain};
    Line state = first;
    state.body = seat.no_banner ? kPlain : ink(base + kBright);
    const std::int32_t high = fonts.faces[first.font].height + 1;
    const std::int32_t y = top + (pitch() - high - fonts.faces[second.font].height) / 2;
    const std::int32_t end =
        kRight - static_cast<std::int32_t>(seat.buttons.size()) * (seat_button_width() + kButtonGap);
    // With three buttons in a row the codes need the place; the same in all rows.
    const bool narrow = seat_button_width() == kNarrowButton;
    const std::int32_t state_left = narrow ? kCodeLeft : kStateLeft;
    const std::int32_t name_room = state_left - kNameLeft - (narrow ? 5 : 8);
    write(surface, fonts, first, {kNameLeft, y}, seat.name, name_room);
    write(surface, fonts, second, {kNameLeft, y + high}, seat.race_name, name_room);
    write(surface, fonts, state, {state_left, y}, render::utf8_to_font_text(seat.state), end - state_left);
    write(surface, fonts, second, {state_left, y + high}, render::utf8_to_font_text(seat.more), end - state_left);
}

void NetRoomScreen::draw(Surface& surface) {
    const NetRoomArt& art = *art_;
    surface.set_palette(art.base.palette);
    surface.set_pointer_images(art.base.pointer_images);
    surface.clear_clip();
    sides_.paint(surface);
    NativePainter painter(surface, art.base.palette, art.base.fonts.get());
    const render::FontSet& fonts = *art.base.fonts;
    const auto middle = [&](std::size_t font, std::int32_t y, const std::string& font_text, std::int32_t room = kWide) {
        write(surface, fonts, {.font = font}, {kMiddle, y}, font_text, room, TextPlace::centre);
    };
    draw_box(painter, art, view_.title);
    write(surface, fonts, {.font = 3}, {place_middle(view_.place_button.has_value()), kPlaceTop},
          render::utf8_to_font_text(view_.place), view_.place_button ? kPlaceRoom : kWide, TextPlace::centre);
    for (std::size_t n = 0; n < seats_in_sight(); ++n) {
        draw_seat(painter, view_.seats[first_ + n], kSeatsTop + static_cast<std::int32_t>(n) * pitch());
    }
    if (seats_in_sight() < view_.seats.size()) {  // the wheel shows the others
        write(surface, fonts, {.font = 1}, {kRight, kPlayersTop + 2},
              std::format("{}-{} / {}", first_ + 1, first_ + seats_in_sight(), view_.seats.size()), kWide,
              TextPlace::right);
    }
    middle(3, kPlayersTop, render::utf8_to_font_text(view_.players));
    middle(2, kBattlesTop, render::utf8_to_font_text(view_.battles));
    std::int32_t y = kRefusedTop;
    for (const std::string& line : net_room_lines(fonts, view_.refused)) {
        constexpr std::int32_t kLinePitch = 12;
        middle(2, y, line);
        y += kLinePitch;
    }
    for (const Place& place : places()) {
        const bool held =
            pressed_ && pressed_->inside && pressed_->action == place.action && pressed_->empire == place.empire;
        draw_button(painter, art.button, place.rect, place.button->word, held, place.button->enabled);
    }
}

}  // namespace openmoo2::ui
