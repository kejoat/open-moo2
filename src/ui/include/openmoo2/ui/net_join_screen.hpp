// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The page to join a network game (#2877, docs/design/network-step-5.md section 1; Remake only): the address, the
// places joined last, what the other computer can see, and why it did not work. The screen knows no lines: it says what
// was pressed, asks for its words again in every tick, and keeps only what somebody types.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/net_room_screen.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::ui {

// Its words, all in UTF-8.
struct NetJoinView {
    struct Place {
        std::string address{};
        std::string more{};  // whose game it is, and when he was there last
        friend bool operator==(const Place&, const Place&) = default;
    };
    std::string title{}, address{}, code{}, last{}, none{};  // the headings; `none`: what stands there without a place
    std::vector<Place> places{};                             // the one used last first
    std::string about{};                                     // what the other computer can see
    std::string message{};                                   // what happens now, or why it did not work
    std::string join{}, cancel{};
    bool busy = false;  // somebody is called: nothing but CANCEL can be pressed
    friend bool operator==(const NetJoinView&, const NetJoinView&) = default;
};

class NetJoinScreen final : public Screen {
public:
    static constexpr std::size_t kMostPlaces = 5, kMostAddress = 64, kMostCode = 16;
    struct Acts {
        std::function<Transition(const std::string& address, const std::string& code)> join{};
        std::function<Transition(std::size_t place)> again{};  // one of the places joined last
        std::function<Transition()> cancel{};
        std::function<Transition()> next{};  // in every tick: what comes in the place of the page
    };
    using Look = std::function<NetJoinView()>;
    // `art`: load_net_room_art() without seats. `address`: what stands in the field first.
    NetJoinScreen(std::shared_ptr<const NetRoomArt> art, std::string address, Look look, Acts acts);

    [[nodiscard]] std::string_view name() const noexcept override { return "net-join"; }
    [[nodiscard]] bool scales_with_animation_speed() const noexcept override { return false; }
    [[nodiscard]] bool takes_text() const noexcept override { return !view_.busy; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void press_lost() override {
        pressed_.reset();
        end_drag();
    }
    void other_opens() override { end_drag(); }
    [[nodiscard]] bool drag_from(render::Point press) const override;  // marking letters
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }

    [[nodiscard]] const NetJoinView& view() const noexcept { return view_; }
    [[nodiscard]] const std::string& typed() const noexcept { return typed_; }
    void type(std::string address);  // the field gets this, as if somebody had typed it
    // The code in capital letters, whatever was typed.
    [[nodiscard]] const std::string& typed_code() const noexcept { return code_; }
    void type_code(std::string code);
    void ask_code() { types_code_ = true; }  // what is typed from now on is the code
    [[nodiscard]] bool types_code() const noexcept { return types_code_; }
    // Where things are, for clicks.
    [[nodiscard]] static render::Rect field() noexcept;
    [[nodiscard]] static render::Rect code_field() noexcept;
    [[nodiscard]] static render::Rect join_rect() noexcept;
    [[nodiscard]] static render::Rect cancel_rect() noexcept;
    [[nodiscard]] static render::Rect place_rect(std::size_t place) noexcept;

private:
    enum class What : std::uint8_t { join, cancel, place };
    struct Spot {
        What what = What::join;
        std::size_t place = 0;
        friend bool operator==(const Spot&, const Spot&) = default;
    };
    [[nodiscard]] static render::Rect rect_of(const Spot& spot) noexcept;
    [[nodiscard]] std::vector<Spot> spots() const;  // what can be pressed now, in the order of Tab
    [[nodiscard]] std::optional<Spot> at(render::Point p) const;
    Transition press(const Spot& spot);
    Transition key(const InputEvent& e);
    void end_drag() {
        edit_.end_drag();
        code_edit_.end_drag();
    }

    std::shared_ptr<const NetRoomArt> art_;
    std::string typed_, code_{};
    TextEdit edit_{}, code_edit_{};
    bool types_code_ = false;
    Look look_;
    Acts acts_;
    NetJoinView view_;
    std::optional<Spot> pressed_{}, pointed_{};
    bool inside_ = true;
    FrameSides sides_;
};

}  // namespace openmoo2::ui
