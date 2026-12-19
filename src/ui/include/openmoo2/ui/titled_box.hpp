// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's message box with a title (docs/re/colonies-list.md "Box with a title"): the notice box's pictures, the
// title centred in the top bar, a formatted text under it, left aligned. The colonies list reports sent colonists in
// it, the star system popup the facts of a planet.
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// Where the box stands: in the middle of a full screen, or over the map part of the galaxy map.
enum class BoxPlace : std::uint8_t { screen, map };

[[nodiscard]] NoticeLayout titled_box_layout(std::int32_t text_height, BoxPlace place) noexcept;

void draw_titled_box(Surface& surface, const NoticeBoxArt& art, const render::FontSet& fonts, std::string_view title,
                     std::string_view text, std::uint8_t text_base, BoxPlace place);

// Any click or key closes it.
class TitledBoxScreen final : public Screen {
public:
    TitledBoxScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                    std::string title, std::string text, std::uint8_t text_base = kNoticeTextBase,
                    BoxPlace place = BoxPlace::screen);
    [[nodiscard]] std::string_view name() const noexcept override { return "titled-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

    // What the program does when the box closes (a further box, for instance); a `push` replaces this box.
    void set_follow_up(std::function<Transition()> follow_up) { follow_up_ = std::move(follow_up); }
    [[nodiscard]] const std::string& title() const noexcept { return title_; }
    [[nodiscard]] const std::string& text() const noexcept { return text_; }

private:
    std::shared_ptr<const NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::string title_;
    std::string text_;
    std::uint8_t text_base_ = kNoticeTextBase;
    BoxPlace place_ = BoxPlace::screen;
    std::function<Transition()> follow_up_{};
};

}  // namespace openmoo2::ui
