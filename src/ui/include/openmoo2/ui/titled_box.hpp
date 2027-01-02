// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's message box with a title (docs/re/colonies-list.md "Box with a title"): the notice box's pictures, the
// title centred in the top bar, a formatted text under it, left aligned. The colonies list reports sent colonists in
// it, the star system popup the facts of a planet.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/field_mark.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// Where the box stands: in the middle of a full screen, or over the map part of the galaxy map.
enum class BoxPlace : std::uint8_t { screen, map };

[[nodiscard]] NoticeLayout titled_box_layout(std::int32_t text_height, BoxPlace place) noexcept;

// A title of an author or of the program, in the fonts' codes: with "..." at its end when draw_own_box_title() has no
// room for it (#2001). No title of the game goes through here.
[[nodiscard]] std::string fitting_box_title(const render::FontSet& fonts, std::string title);
// The title in the middle of the top bar of a box that stands at `box`, in the largest font that fits; `ramp` = the
// colours of the text below it (notice_text_ramp).
void draw_box_title(Surface& surface, const render::FontSet& fonts,
                    const std::array<std::uint8_t, formats::kFontColourSlots>& ramp, render::Point box,
                    std::string_view title);
// The same for a title of an author or of the program (#3037): it never touches the frame. In the large letters as long
// as they fit, else in those of the text below it, in one line or in two.
void draw_own_box_title(Surface& surface, const render::FontSet& fonts,
                        const std::array<std::uint8_t, formats::kFontColourSlots>& ramp, render::Point box,
                        std::string_view title);

// A line with a label at the left and a value at the right; `right` = the value's right edge, from the box's corner.
struct BoxRow {
    std::string label{};
    std::string value{};
    std::int32_t right = 0;
};

void draw_titled_box(Surface& surface, const NoticeBoxArt& art, const render::FontSet& fonts, std::string_view title,
                     std::string_view text, std::uint8_t text_base, BoxPlace place, std::span<const BoxRow> rows = {},
                     std::int32_t right = 0,   // `right`: moved by so many columns (a wide canvas)
                     bool cut_names = false,   // of the news' ranking, as draw_ranking does (Remake)
                     bool own_title = false);  // the title is none of the game: draw_own_box_title()

// A long text in pieces that a titled box can hold on the screen, broken where the box breaks its lines; a line `---`
// begins a new piece. At least one piece.
inline constexpr std::size_t kTitledBoxLines = 20;
[[nodiscard]] std::vector<std::string> titled_box_pages(const render::FontSet& fonts, std::string_view text,
                                                        std::size_t lines = kTitledBoxLines);
// The same for a message that begins with `head`, which says who speaks: every further piece begins with it, too, on
// lines of its own, and still fits the box.
[[nodiscard]] std::vector<std::string> spoken_box_pages(const render::FontSet& fonts, std::string_view text,
                                                        std::string_view head, std::size_t lines = kTitledBoxLines);

// What a window that is one of several does when it is over: a further one takes its place, another game begins as it
// is, everything else only closes it.
[[nodiscard]] Transition in_my_place(Transition next);

// Any click or key closes it.
class TitledBoxScreen final : public Screen {
public:
    TitledBoxScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                    std::string title, std::string text, std::uint8_t text_base = kNoticeTextBase,
                    BoxPlace place = BoxPlace::screen);
    [[nodiscard]] std::string_view name() const noexcept override { return "titled-box"; }
    [[nodiscard]] bool reads_on() const noexcept override { return true; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    // For boxes of the Remake that follow each other: a click this soon was the second one of a double click on the
    // window before, and nobody has read this one yet. Keys rest in the stack (ScreenStack).
    void rest_clicks() noexcept { rest_ = kMarkRestTicks; }
    // A click counts where and when the button is let go, as in the original.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return one_field_key(key); }
    void draw(Surface& surface) override;

    // What the program does when the box closes (a further box, for instance); a `push` replaces this box, a `restart`
    // happens as it is, everything else only closes the box.
    // Lines with two columns instead of the text.
    void set_rows(std::vector<BoxRow> rows) { rows_ = std::move(rows); }
    [[nodiscard]] const std::vector<BoxRow>& rows() const noexcept { return rows_; }
    // Names of the news' ranking that are too wide are cut (Remake).
    void set_cut_names(bool on) noexcept { cut_names_ = on; }
    // The title is none of the game: draw_own_box_title().
    void set_own_title() noexcept { own_title_ = true; }
    void set_follow_up(std::function<Transition()> follow_up) { follow_up_ = std::move(follow_up); }
    // The same with Escape, which else does what every key does: out of a story with more boxes behind this one.
    void set_leave(std::function<Transition()> leave) { leave_ = std::move(leave); }
    void set_details(std::function<Transition()> details) { details_ = std::move(details); }
    [[nodiscard]] const std::string& title() const noexcept { return title_; }
    [[nodiscard]] const std::string& text() const noexcept { return text_; }

private:
    std::shared_ptr<const NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::string title_;
    std::string text_;
    std::vector<BoxRow> rows_{};
    std::uint8_t text_base_ = kNoticeTextBase;
    BoxPlace place_ = BoxPlace::screen;
    bool cut_names_ = false;
    bool own_title_ = false;
    std::int32_t rest_ = 0;  // ticks in which no click counts
    std::function<Transition()> follow_up_{};
    std::function<Transition()> leave_{};
    std::function<Transition()> details_{};
};

}  // namespace openmoo2::ui
