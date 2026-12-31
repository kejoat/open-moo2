// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The room of a network game at the computer that opens it (net_room_screen.hpp).
#include "openmoo2/ui/net_room_screen.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/wrapped_text.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kArchive = "MULTIGM.LBX";
constexpr std::size_t kBoxEntry = 11, kButtonEntry = 13, kFirstBanner = 46, kBannerColours = 8;
constexpr render::Size kBoxSize{408, 245};  // the original's, before it is made larger

// Colours of the console's palette (hotseat_screens.cpp has the same): six entries for each banner.
constexpr int kSeatColours = 0x70, kBright = 4, kDim = 3;
constexpr std::uint8_t kPlainShade = kSeatColours + 6 * 3,
                       kPlain = kPlainShade + kDim;  // the silver of the fourth banner
constexpr std::uint8_t kWordShade = 0x9A, kWord = 0x9F;

constexpr std::int32_t kButtonHeight = 24, kSeatButtonWidth = 86, kButtonGap = 6;
constexpr std::array<std::int32_t, 3> kWidths{128, 128, 176};  // begin, settings, close
constexpr std::int32_t kBelowGap = 16;
constexpr std::int32_t kMiddle = kScreenSize.w / 2, kWide = 520;  // of the lines about the whole game
constexpr std::int32_t kMostPitch = 36, kLeastPitch = 27;         // from one seat to the next
constexpr std::int32_t kRoomyPitch = 30;                          // from here on a seat has the large letters

// The metal box, larger than the original's, and the dark field in it.
constexpr render::Rect kBoxAt{16, 25, 608, 430};
constexpr render::Rect kField{26, 54, 556, 318};  // in the box

// Where the parts of the room stand, 640 x 480.
struct Plan {
    std::int32_t title = 0, place = 0;
    std::int32_t seats = 0, seats_end = 0;
    std::int32_t banner = 0, name = 0, state = 0, right = 0;
    std::int32_t players = 0, battles = 0, refused = 0;
    std::int32_t buttons = 0;
};
constexpr Plan kConsolePlan{.title = 48,
                            .place = 72,
                            .seats = 96,
                            .seats_end = 342,
                            .banner = 58,
                            .name = 92,
                            .state = 262,
                            .right = 596,
                            .players = 346,
                            .battles = 362,
                            .refused = 377,
                            .buttons = 404};
constexpr Plan kBoxPlan{.title = 53,
                        .place = 91,
                        .seats = 111,
                        .seats_end = 330,
                        .banner = 62,
                        .name = 96,
                        .state = 262,
                        .right = 584,
                        .players = 332,
                        .battles = 346,
                        .refused = 359,
                        .buttons = 410};
constexpr const Plan& plan_of(NetRoomLook skin) noexcept {
    return skin == NetRoomLook::box ? kBoxPlan : kConsolePlan;
}

// The capitals of the box's painted title, in our own drawing.
constexpr LetterStyle kBoxTitle{.height = 15,
                                .width = 15,
                                .stem = {20, 20, 18, 16, 14},
                                .shrink = {0, 1, 3, 4, 6},
                                .gap = {2, 2, 2, 1, 1},
                                .bar = 13,
                                .thin = 14,
                                .round = 6,
                                .space = 9};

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

// A line of the room in the console's letters.
struct Line {
    std::size_t font = 2;
    std::uint8_t shade = kWordShade, body = kWord;
};
render::TextStyle style_of(const Line& line) {
    render::TextStyle style;
    style.font = line.font;
    style.colours.fill(line.body);
    style.colours[0] = line.shade;
    return style;
}

// `words` in the codes of the fonts, shortened with "..." where the room ends.
void write(Surface& surface, const render::FontSet& fonts, const Line& line, render::Point at, std::string words,
           std::int32_t room, TextPlace place = TextPlace::left) {
    const render::TextStyle style = style_of(line);
    std::int32_t width = render::text_width(fonts, style, words);
    for (std::string whole = words; width > room && !whole.empty();) {
        whole.pop_back();
        words = whole + "...";
        width = render::text_width(fonts, style, words);
    }
    const std::int32_t left = place == TextPlace::centre  ? at.x - width / 2
                              : place == TextPlace::right ? at.x - width
                                                          : at.x;
    render::draw_text(surface.pixels(), fonts, style, {left, at.y}, words, nullptr);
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

Expected<std::shared_ptr<const NetRoomArt>, std::string> load_net_room_art(Assets& assets,
                                                                           const std::vector<NetRoomView::Seat>& seats,
                                                                           NetRoomLook look) {
    const auto fresh = std::ranges::find_if(seats, [](const auto& seat) { return is_new_colour(seat.banner); });
    auto base = load_multiplayer_art(assets, fresh != seats.end() ? fresh->banner : std::uint8_t{0});
    if (!base) {
        return Unexpected<std::string>{base.error()};
    }
    auto art = std::make_shared<NetRoomArt>();
    art->base = std::move(*base);
    std::array<PixelImage, 2> faces;
    for (std::size_t f = 0; f < faces.size(); ++f) {
        const auto face = assets.sprite(kArchive, kButtonEntry, f);
        if (!face) {
            return Unexpected<std::string>{face.error()};
        }
        faces[f] = to_pixels(**face);
    }
    art->button = room_buttons(faces[0], faces[1], art->base.palette);
    if (look == NetRoomLook::box) {
        const auto box = assets.sprite(kArchive, kBoxEntry, 0);
        if (!box) {
            return Unexpected<std::string>{box.error()};
        }
        const PixelImage picture = to_pixels(**box);
        if (!(picture.size == kBoxSize)) {  // the cuts are made for it
            return Unexpected<std::string>{std::format("{} entry {}: picture is {}x{}, expected {}x{}", kArchive,
                                                       kBoxEntry, picture.size.w, picture.size.h, kBoxSize.w,
                                                       kBoxSize.h)};
        }
        art->box = room_box(picture);
    }
    for (const NetRoomView::Seat& seat : seats) {
        if (art->banner(seat.race, seat.banner) != nullptr) {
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

std::vector<std::string> net_room_lines(const render::FontSet& fonts, std::string_view utf8) {
    constexpr std::size_t kLines = 2;  // both versions named need two
    const render::TextStyle style = style_of({.font = 2});
    const auto wrapped = [&](const std::string& text) { return wrap_text(fonts, style, text, kWide); };
    const auto words = [](const WrappedLine& line) {
        std::string out;
        for (const std::string& word : line.words) {
            out += (out.empty() ? "" : " ") + word;
        }
        return out;
    };
    std::vector<std::string> out;
    const std::vector<WrappedLine> lines = wrapped(render::utf8_to_font_text(utf8));
    for (std::size_t n = 0; n < lines.size() && n < kLines; ++n) {
        out.push_back(words(lines[n]));
    }
    if (lines.size() > kLines) {  // whole words give way to the dots
        std::string& last = out.back();
        while (!last.empty() && wrapped(last + "...").size() > 1) {
            const std::size_t blank = last.find_last_of(' ');
            last.erase(blank == std::string::npos ? 0 : blank);
        }
        last += "...";
    }
    return out;
}

NetRoomScreen::NetRoomScreen(std::shared_ptr<const NetRoomArt> art, NetRoomLook skin, Look look, Act act)
    : art_(std::move(art)),
      skin_(skin),
      look_(std::move(look)),
      act_(std::move(act)),
      view_(look_ ? look_() : NetRoomView{}),
      sides_(pipe_frame_sides(art_->base.console)) {}

std::int32_t NetRoomScreen::pitch() const noexcept {
    const Plan& plan = plan_of(skin_);
    const auto count = static_cast<std::int32_t>(std::max<std::size_t>(view_.seats.size(), 1));
    return std::clamp((plan.seats_end - plan.seats) / count, kLeastPitch, kMostPitch);
}

std::size_t NetRoomScreen::seats_in_sight() const noexcept {
    const Plan& plan = plan_of(skin_);
    return std::min(view_.seats.size(), static_cast<std::size_t>((plan.seats_end - plan.seats) / pitch()));
}

// The buttons in sight, in the order of the keyboard: those of the seats from left to right, then the three below.
std::vector<NetRoomScreen::Place> NetRoomScreen::places() const {
    const Plan& plan = plan_of(skin_);
    std::vector<Place> out;
    for (std::size_t n = 0; n < seats_in_sight(); ++n) {
        const NetRoomView::Seat& seat = view_.seats[first_ + n];
        const std::int32_t top = plan.seats + static_cast<std::int32_t>(n) * pitch();
        auto left =
            plan.right + kButtonGap - static_cast<std::int32_t>(seat.buttons.size()) * (kSeatButtonWidth + kButtonGap);
        for (const NetRoomView::Button& button : seat.buttons) {
            out.push_back({.action = button.action,
                           .empire = seat.empire,
                           .rect = {left, top + (pitch() - kButtonHeight) / 2, kSeatButtonWidth, kButtonHeight},
                           .button = &button});
            left += kSeatButtonWidth + kButtonGap;
        }
    }
    std::int32_t left = (kScreenSize.w - kWidths[0] - kWidths[1] - kWidths[2] - 2 * kBelowGap) / 2;
    for (std::size_t b = 0; b < view_.buttons.size(); ++b) {
        out.push_back({.action = view_.buttons[b].action,
                       .empire = std::nullopt,
                       .rect = {left, plan.buttons, kWidths[b], kButtonHeight},
                       .button = &view_.buttons[b]});
        left += kWidths[b] + kBelowGap;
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
// back in that moment changes the buttons of the line. Escape closes the game, which asks first.
Transition NetRoomScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return e.key == Key::escape && act_ && view_.buttons[2].enabled ? act_(NetRoomAction::close, std::nullopt)
                                                                        : Transition::stay();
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
    }
    return Transition::stay();
}

// The banner, the name over the race, what is known of the person over the rest of it, and room for the buttons.
void NetRoomScreen::draw_seat(NativePainter& painter, const NetRoomView::Seat& seat, std::int32_t top) const {
    Surface& surface = painter.surface();
    const render::FontSet& fonts = *art_->base.fonts;
    const Plan& plan = plan_of(skin_);
    if (const render::Sprite* banner = art_->banner(seat.race, seat.banner)) {
        const std::int32_t y = top + (pitch() - banner->size.h) / 2;
        surface.draw(*banner, {plan.banner, y});
        draw_empire_sign(surface, {plan.banner - kSignBox, y + banner->size.h / 2}, seat.banner);
    }
    const EmpireInk ink(surface.palette(), kSeatEmpires, seat.banner);
    const int base = kSeatColours + 6 * static_cast<int>(ink.row());
    const bool roomy = pitch() >= kRoomyPitch;
    const Line first{.font = roomy ? std::size_t{4} : std::size_t{3},
                     .shade = ink(base),
                     .body = ink(base + (seat.there ? kBright : kDim))};
    // Below it silver for everybody: the darker shades of the banners cannot be read.
    const Line second{.font = roomy ? std::size_t{2} : std::size_t{1}, .shade = kPlainShade, .body = kPlain};
    Line state = first;
    state.body = ink(base + kBright);
    const std::int32_t high = fonts.faces[first.font].height + 1;
    const std::int32_t y = top + (pitch() - high - fonts.faces[second.font].height) / 2;
    const std::int32_t end =
        plan.right - static_cast<std::int32_t>(seat.buttons.size()) * (kSeatButtonWidth + kButtonGap);
    constexpr std::int32_t kGap = 8;
    write(surface, fonts, first, {plan.name, y}, seat.name, plan.state - plan.name - kGap);
    write(surface, fonts, second, {plan.name, y + high}, seat.race_name, plan.state - plan.name - kGap);
    write(surface, fonts, state, {plan.state, y}, render::utf8_to_font_text(seat.state), end - plan.state);
    write(surface, fonts, second, {plan.state, y + high}, render::utf8_to_font_text(seat.more), end - plan.state);
}

void NetRoomScreen::draw(Surface& surface) {
    const NetRoomArt& art = *art_;
    surface.set_palette(art.base.palette);
    surface.set_pointer_images(art.base.pointer_images);
    surface.clear_clip();
    sides_.paint(surface);
    NativePainter painter(surface, art.base.palette, art.base.fonts.get());
    const render::FontSet& fonts = *art.base.fonts;
    const Plan& plan = plan_of(skin_);
    const auto middle = [&](std::size_t font, std::int32_t y, const std::string& font_text, std::int32_t room = kWide) {
        write(surface, fonts, {.font = font}, {kMiddle, y}, font_text, room, TextPlace::centre);
    };
    if (skin_ == NetRoomLook::box) {
        painter.image(art.box, {kBoxAt.x, kBoxAt.y});
        constexpr std::int32_t kPlate = 440;
        const std::string title = upper_utf8(view_.title);
        if (can_letter(title)) {
            const LetterWord word = fitted_word(title, kBoxTitle, kPlate);
            draw_word(painter, word, {.body = {30, 29, 25}, .shadow = formats::Vga6{4, 4, 3}},
                      {kMiddle - word.size.w / 2, plan.title - 4});
        } else {
            middle(4, plan.title - 4, render::utf8_to_font_text(title), kPlate);
        }
    } else {
        middle(4, plan.title, render::utf8_to_font_text(view_.title));
    }
    middle(3, plan.place, render::utf8_to_font_text(view_.place));
    for (std::size_t n = 0; n < seats_in_sight(); ++n) {
        draw_seat(painter, view_.seats[first_ + n], plan.seats + static_cast<std::int32_t>(n) * pitch());
    }
    if (seats_in_sight() < view_.seats.size()) {  // the wheel shows the others
        write(surface, fonts, {.font = 1}, {plan.right, plan.players + 2},
              std::format("{}-{} / {}", first_ + 1, first_ + seats_in_sight(), view_.seats.size()), kWide,
              TextPlace::right);
    }
    middle(3, plan.players, render::utf8_to_font_text(view_.players));
    middle(2, plan.battles, render::utf8_to_font_text(view_.battles));
    std::int32_t y = plan.refused;
    for (const std::string& line : net_room_lines(fonts, view_.refused)) {
        constexpr std::int32_t kLinePitch = 12;
        draw_wrapped_text(surface, fonts, style_of({.font = 2}), {kMiddle - kWide / 2, y}, kWide, kLinePitch, line,
                          TextAlign::centred);
        y += kLinePitch;
    }
    for (const Place& place : places()) {
        const bool held =
            pressed_ && pressed_->inside && pressed_->action == place.action && pressed_->empire == place.empire;
        draw_button(painter, art.button, place.rect, place.button->word, held, place.button->enabled);
    }
}

}  // namespace openmoo2::ui
