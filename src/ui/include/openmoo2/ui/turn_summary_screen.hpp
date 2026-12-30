// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The turn summary window (docs/re/turn-reports.md section 4, issue #225): the list of what the turn tells the player,
// in pages over the galaxy map. The row last under the pointer is drawn brighter; a click on a row opens what it is
// about.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Pictures and fonts of the turn summary.
struct TurnSummaryArt {
    std::shared_ptr<const render::Sprite> window{};                     // TURNSUM.LBX 0
    std::array<std::shared_ptr<const render::Sprite>, 2> arrow_up{};    // 1: normal, pressed
    std::array<std::shared_ptr<const render::Sprite>, 2> arrow_down{};  // 2
    std::array<std::shared_ptr<const render::Sprite>, 2> close{};       // 3
    std::shared_ptr<const render::FontSet> fonts{};
};
[[nodiscard]] Expected<std::shared_ptr<const TurnSummaryArt>, std::string> load_turn_summary_art(Assets& assets);

// Page, top and height of one row.
struct SummaryRowPlace {
    int page = 0;
    std::int32_t y = 0;
    std::int32_t height = 0;  // of the field, without the gap to the next row
};
// The pages of rows with these numbers of text lines.
[[nodiscard]] std::vector<SummaryRowPlace> place_summary_rows(const std::vector<std::size_t>& line_counts);

// The row about colonists on their way (#702, the Remake's own words): `turns` turn ends from `stardate` (x 10) on. The
// planet's name comes in the game's letters, `date_separator` as the map writes the date. Without a colony there the
// colonists would be lost, so the row says it.
[[nodiscard]] std::string settler_row(const std::string& planet, int count, int turns, std::int64_t stardate,
                                      char date_separator, bool colony_there, Language language);

// The list of what happened in the last turn.
class TurnSummaryScreen final : public Screen {
public:
    // `open_row` answers a click on a row (a stay when the row opens nothing).
    using RowHandler = std::function<Transition(std::size_t row)>;
    TurnSummaryScreen(std::shared_ptr<const TurnSummaryArt> art, std::vector<std::string> rows, RowHandler open_row);

    [[nodiscard]] std::string_view name() const noexcept override { return "turn-summary"; }
    // The original's field has no sound (docs/re/game-audio.md).
    [[nodiscard]] ClickSound click_sound(render::Point /*at*/) const override { return ClickSound::none; }
    [[nodiscard]] ScreenHelp help() const override { return help::whole_screen(help::kTurnSummary); }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return original_letters(key, ""); }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // The lines of the page, the arrows that have a page, CLOSE.
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;

    [[nodiscard]] int page() const noexcept { return page_; }
    [[nodiscard]] int pages() const noexcept { return places_.empty() ? 1 : places_.back().page + 1; }
    [[nodiscard]] std::size_t chosen() const noexcept { return chosen_; }
    [[nodiscard]] const std::vector<std::string>& rows() const noexcept { return rows_; }

private:
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const;
    void turn_page(int step);

    std::shared_ptr<const TurnSummaryArt> art_;
    std::vector<std::string> rows_;
    RowHandler open_row_;
    std::vector<SummaryRowPlace> places_{};
    int page_ = 0;
    std::size_t chosen_ = 0;
};

}  // namespace openmoo2::ui
