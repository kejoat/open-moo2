// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The list of the campaigns (#620, docs/design/campaign.md section 2; Remake only) in the look of the original's
// dialogs (native-look.md): name and description of each, the choice of the difficulty, START and BACK. A campaign that
// cannot be played stands dimmed in the list with the reason as its description.
#include <array>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// One campaign as the list shows it (UTF-8).
struct CampaignRow {
    std::string title{};
    std::string about{};    // author and version
    std::string summary{};  // or why it cannot be played
    bool playable = true;
    std::array<bool, 3> levels{true, true, true};  // easy, normal, hard: those that can be chosen (#994)
    bool level_later = false;                      // the difficulty is chosen in the windows behind the list
    bool own = false;                              // the player has made it with the editor (#1638)
    std::string check{};  // SHA-256 of its files (64 digits), empty when it could not be read (#1713)
    // What is wrong in the words for who writes the files, for the box behind DETAILS (#2035); empty = no such box.
    std::string details{};
    std::string stands{};   // where the player stands in it: "Map 2: The second sun"; empty = nothing to go on with
    bool stations = false;  // he has reached some (#2103)
};

inline constexpr MetalPanel kCampaignPanel{{62, 22}, {236, 58}};
inline constexpr std::size_t kCampaignRowsVisible = 9;
inline constexpr std::size_t kCampaignLevels = 3;  // easy, normal, hard

// Where the parts are (screen pixels).
[[nodiscard]] render::Rect campaign_row_rect(std::size_t visible_row) noexcept;
[[nodiscard]] render::Rect campaign_level_rect(std::size_t level) noexcept;
// The short check number of the chosen campaign, at the right of the line with author and version (#1713).
[[nodiscard]] render::Rect campaign_check_rect() noexcept;
// The description of the chosen campaign; a click on a cut one opens it (#1843).
[[nodiscard]] render::Rect campaign_summary_rect() noexcept;
// A check number cut to its first `digits` signs, in groups of four, as two people read it to each other (#1713).
[[nodiscard]] std::string grouped_check_number(std::string_view number, std::size_t digits = std::string_view::npos);
// 0 start, 1 back, 2 make an own one, 3 change an own one; within the list field 4 go on, 5 the stations (#2103).
[[nodiscard]] render::Rect campaign_button_rect(std::size_t index) noexcept;

class CampaignListScreen final : public Screen {
public:
    // Starts the campaign with this number at this level; a stay leaves the list open.
    using Start = std::function<Transition(std::size_t campaign, std::size_t level)>;
    // `nothing` is shown instead of the list when it is empty (where campaigns are looked for).
    CampaignListScreen(std::shared_ptr<const MetalArt> art, std::vector<CampaignRow> rows, std::string nothing,
                       Language language, Start start);

    // The editor of campaigns (#1638): two more buttons. `change` gets the number of an own campaign.
    struct Editor {
        std::function<Transition()> make{};
        std::function<Transition(std::size_t campaign)> change{};
    };
    void offer_editor(Editor editor);
    // What the player has begun (#2103): two buttons under the difficulty. Both get the number of the campaign.
    struct Runs {
        std::function<Transition(std::size_t campaign)> go_on{};
        std::function<Transition(std::size_t campaign)> stations{};
    };
    void offer_runs(Runs runs);
    // The box with the whole check number of the campaign with this number (#1713): a click on the short one, or D.
    using Details = std::function<Transition(std::size_t campaign)>;
    void offer_check(Details details) { details_ = std::move(details); }
    // The box with the whole description, or reason, of the chosen one (#1843): a description that does not fit ends
    // in "..." over a line that says so; a click on it, or R, opens the box.
    using Read = std::function<Transition(const std::string& title, const std::string& text)>;
    void offer_read(Read read) { read_ = std::move(read); }
    // Look again when a file was added while the list was covered.
    void on_return(std::function<Transition()> refresh) { refresh_ = std::move(refresh); }
    Transition tick() override { return refresh_ ? refresh_() : Transition::stay(); }
    [[nodiscard]] bool cut() const noexcept { return cut_; }  // the description shown does not fit (known once drawn)
    [[nodiscard]] std::string_view name() const noexcept override { return "campaign-list"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    [[nodiscard]] MarkFields mark_fields() const override;  // the line or the button its keys stand on
    void draw(Surface& surface) override;

    [[nodiscard]] std::optional<std::size_t> chosen() const noexcept { return chosen_; }
    [[nodiscard]] std::size_t level() const noexcept { return level_; }
    [[nodiscard]] const std::vector<CampaignRow>& rows() const noexcept { return rows_; }

private:
    Transition key(const InputEvent& event);
    [[nodiscard]] Transition start() const;
    [[nodiscard]] Transition press(std::size_t button) const;
    void choose(std::size_t row);
    void enable_buttons();
    void take_level(std::size_t level);
    [[nodiscard]] bool has_button(std::size_t button) const noexcept;  // it is there for the player
    [[nodiscard]] bool level_open(std::size_t level) const noexcept;
    // The chosen one has a check number or what is wrong to tell; both stand at the same place and open with D.
    [[nodiscard]] bool has_check() const noexcept;
    [[nodiscard]] Transition read_all() const;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;

    std::shared_ptr<const MetalArt> art_;
    std::vector<CampaignRow> rows_;
    std::string nothing_;
    LiveLanguage language_;
    Start start_;
    Editor editor_{};
    Runs runs_{};
    Details details_{};
    Read read_{};
    std::function<Transition()> refresh_{};
    bool cut_ = false;
    std::optional<std::size_t> tab_button_{};  // Tab is at this button: it has the light, and Enter presses it
    ListScroller scroller_;
    ButtonRow buttons_;
    std::optional<std::size_t> chosen_{};
    std::size_t level_ = 1;
};

}  // namespace openmoo2::ui
