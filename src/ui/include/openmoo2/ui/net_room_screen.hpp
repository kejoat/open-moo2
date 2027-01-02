// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The room of a network game at the computer that opens it (#2766, docs/design/network-step-5.md section 1; Remake
// only): a line for each seat with its person, what is known of them and what can be done, and below it the buttons of
// the game. The screen knows no lines and no game: it draws what it is given, asks for it again in every tick, and says
// which button was pressed.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The buttons below the seats, then those of a seat. `who`: who may join, beside the address.
enum class NetRoomAction : std::uint8_t { begin, settings, close, remove, new_code, mine, add, choose, who };

// What the room shows. The names out of the game are in the codes of its fonts, all other words in UTF-8.
struct NetRoomView {
    struct Button {
        NetRoomAction action = NetRoomAction::begin;
        std::string word{};
        bool enabled = true;
        friend bool operator==(const Button&, const Button&) = default;
    };
    struct Seat {
        std::uint16_t empire = 0;
        std::uint8_t race = 0;    // the number of its picture
        std::uint8_t banner = 0;  // the colour
        std::string name{};
        std::string race_name{};
        std::string state{};            // here, gone ..., or the code of a free seat
        std::string more{};             // below it: free, since when, a warning
        bool there = false;             // somebody plays it now: a bright line
        bool no_banner = false;         // nothing is chosen yet: no banner, and the line is silver
        std::vector<Button> buttons{};  // three at most
        friend bool operator==(const Seat&, const Seat&) = default;
    };
    std::string title{};
    std::string place{};  // what the others need
    std::optional<Button> place_button{};
    std::vector<Seat> seats{};
    std::string players{};                        // how many computer players there are
    std::string battles{};                        // how battles are fought
    std::string refused{};                        // why somebody was sent away, "" = nobody was
    NetRoomAction escape = NetRoomAction::close;  // what Escape does
    std::vector<Button> buttons{};                // of the whole game, from left to right
    friend bool operator==(const NetRoomView&, const NetRoomView&) = default;
};

// Its pictures, all out of the player's data: the metal box in which the people of a game at one computer are collected
// (S207), made larger.
struct NetRoomArt {
    MultiplayerArt base{};
    ButtonArt button{};
    PixelImage box{};  // the whole metal box without words
    // By race picture and colour, for the seats it was loaded with.
    std::vector<std::pair<std::pair<std::uint8_t, std::uint8_t>, std::shared_ptr<const render::Sprite>>> banners{};
    [[nodiscard]] const render::Sprite* banner(std::uint8_t race, std::uint8_t colour) const noexcept;
};
[[nodiscard]] Expected<std::shared_ptr<const NetRoomArt>, std::string> load_net_room_art(
    Assets& assets, const std::vector<NetRoomView::Seat>& seats);

// Its button alone, for the console (HandOverScreen::offer).
[[nodiscard]] Expected<std::shared_ptr<const ButtonArt>, std::string> load_net_button_art(
    Assets& assets, const formats::Vga6Palette& palette);

// The sentence about the last refusal as the room prints it: two lines at most, "..." where it is longer.
[[nodiscard]] std::vector<std::string> net_room_lines(const render::FontSet& fonts, std::string_view utf8);

class NetRoomScreen final : public Screen {
public:
    using Look = std::function<NetRoomView()>;
    // `empire`: whose seat the button belongs to; none for those below.
    using Act = std::function<Transition(NetRoomAction action, std::optional<std::uint16_t> empire)>;
    NetRoomScreen(std::shared_ptr<const NetRoomArt> art, Look look, Act act);

    // The room that the code of a free seat has beside three buttons: for the widest one there can be, so that none is
    // ever shortened (somebody reads it out).
    static constexpr std::int32_t kCodeLeft = 232, kCodeRoom = 124;

    // The line with the address: in the middle of the box, or of what CHANGE leaves of it.
    static constexpr std::int32_t kPlaceRoom = 442;
    [[nodiscard]] static std::int32_t place_middle(bool button) noexcept;

    // Pictures for other seats, asked for when somebody chooses a banner the room does not have yet; null = it stays
    // without.
    using ArtFor = std::function<std::shared_ptr<const NetRoomArt>(const std::vector<NetRoomView::Seat>& seats)>;
    void set_art_source(ArtFor source) { art_for_ = std::move(source); }

    // Asked in every tick: what comes in the place of the room, `stay` as long as the people gather.
    void watch(std::function<Transition()> next) { next_ = std::move(next); }

    [[nodiscard]] std::string_view name() const noexcept override { return "net-room"; }
    // The people in it come and go in real time.
    [[nodiscard]] bool scales_with_animation_speed() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void press_lost() override { pressed_.reset(); }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // The buttons that can be pressed, those of the seats first.
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }

    [[nodiscard]] const NetRoomView& view() const noexcept { return view_; }
    // Where a button is: `empire` as in Act. None when it is not there, or its seat is scrolled out of sight.
    [[nodiscard]] std::optional<render::Rect> place_of(NetRoomAction action,
                                                       std::optional<std::uint16_t> empire = {}) const;
    // The seats in sight begin with this one; the wheel moves them when there are more than have room.
    [[nodiscard]] std::size_t first_seat() const noexcept { return first_; }
    [[nodiscard]] std::size_t seats_in_sight() const noexcept;

private:
    // One button as it stands on the screen now.
    struct Place {
        NetRoomAction action = NetRoomAction::begin;
        std::optional<std::uint16_t> empire{};
        render::Rect rect{};
        const NetRoomView::Button* button = nullptr;
    };
    struct Pressed {
        NetRoomAction action = NetRoomAction::begin;
        std::optional<std::uint16_t> empire{};
        bool inside = true;
        friend bool operator==(const Pressed&, const Pressed&) = default;
    };
    [[nodiscard]] std::vector<Place> places() const;
    [[nodiscard]] std::optional<Place> at(render::Point p) const;
    [[nodiscard]] std::int32_t pitch() const noexcept;
    [[nodiscard]] std::int32_t seat_button_width() const noexcept;
    void look_for_banners();
    void draw_seat(NativePainter& painter, const NetRoomView::Seat& seat, std::int32_t top) const;

    std::shared_ptr<const NetRoomArt> art_;
    Look look_;
    Act act_;
    ArtFor art_for_{};
    std::function<Transition()> next_{};
    std::set<std::pair<std::uint8_t, std::uint8_t>> asked_{};  // the banners that art_for_ was asked for
    NetRoomView view_;
    std::size_t first_ = 0;
    std::optional<Pressed> pressed_{};
    FrameSides sides_;
};

}  // namespace openmoo2::ui
