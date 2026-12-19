// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The colonies list screen, read-only (issue #114, milestone M3), Classic presentation: what the original draws, in its
// order, verified against DOSBox captures (docs/re/colonies-list.md): the background picture (which carries the column
// headings, the panels and the dimmed BUY buttons), per row the colony's pop icons by job, its name and its queue
// item, the scroll thumb, the sort buttons, RETURN, the selected colony's scan text and production icon rows, and the
// empire readout. Not drawn yet: the star map box, morale faces, colony events, the planet summary of a right click.
// BUY on a row and a click on the queue text (the build screen) work; the colonist moves of the original are not
// offered.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Positions of the Classic colonies list (640x480), the original's coordinates.
inline constexpr std::size_t kListRows = 10;
inline constexpr std::int32_t kListRowTop = 38;    // top of the text and icons of row 0
inline constexpr std::int32_t kListRowPitch = 31;  // rows are 31 pixels apart
inline constexpr std::int32_t kListFieldTop = 35;  // mouse field of row 0: y 35..65, 30 pixels high
inline constexpr std::int32_t kListFieldHeight = 31;
inline constexpr render::Rect kListNameField{12, 35, 90, 31};    // x 12..101
inline constexpr render::Rect kListQueueField{512, 35, 86, 31};  // x 512..597
inline constexpr render::Point kListReturnAt{531, 445};
inline constexpr render::Point kListScrollUpAt{619, 15};
inline constexpr render::Point kListScrollDownAt{619, 316};
inline constexpr std::array<std::int32_t, kListRows> kListBuyY{35, 65, 96, 128, 159, 190, 221, 251, 283, 314};
inline constexpr std::int32_t kListBuyX = 599;
inline constexpr std::array<std::int32_t, 7> kListSortX{89, 140, 219, 262, 326, 393, 480};
inline constexpr std::int32_t kListSortY = 446;
inline constexpr std::array<std::int32_t, 3> kListPopX{101, 236, 378};      // columns: farmers, workers, scientists
inline constexpr std::array<std::int32_t, 3> kListPopLimit{236, 378, 512};  // start of the next column

enum class ColoniesSort : std::uint8_t { name, population, food, industry, science, producing, bc };
inline constexpr std::size_t kSortCount = 7;

// Texts the screen needs from the player's data: string numbers of the E table, tech names.
struct ColoniesListTexts {
    std::shared_ptr<const formats::StringTable> e{};
    std::shared_ptr<const std::vector<std::string>> tech{};

    [[nodiscard]] std::string e_string(std::size_t number) const;
    // The name of a queue item: a building (tech name table), a special item (E strings), a ship or design (the save).
    [[nodiscard]] std::string item_name(const sim::ColoniesListRow& row) const;
};

// The production text of a row (empty when the row shows none), the name paragraph, the scan text and the readout
// paragraph, as the original builds them from the E string formats.
[[nodiscard]] std::string colonies_list_queue_text(const ColoniesListTexts& texts, const sim::ColoniesListRow& row);
[[nodiscard]] std::string colonies_list_name_text(const ColoniesListTexts& texts, const sim::ColoniesListRow& row);
[[nodiscard]] std::string colonies_list_scan_text(const ColoniesListTexts& texts, const sim::ColoniesListRow& row);
// The "growth" overlay line under a colony's name (#170): population / maximum, the growth like the scan text writes it
// ("+3k"). Not a game text: it only joins numbers of the row.
[[nodiscard]] std::string colonies_list_growth_text(const sim::ColoniesListRow& row);
[[nodiscard]] std::string colonies_list_empire_text(const ColoniesListTexts& texts, const sim::EmpireReadout& empire);

// Sorts `order` (indices into view.rows; best first) by `sort`: name ascending (case blind), the number columns
// descending, producing by item kind (descending), then item name (descending), then turns (ascending). The sort is
// stable and works on the order it is given, as the original sorts the list it already has: equal rows keep the order
// the previous sort left (docs/re/colonies-list.md "Which colonies, in which order").
void colonies_list_sort(std::vector<std::size_t>& order, const sim::ColoniesListView& view,
                        const ColoniesListTexts& texts, ColoniesSort sort);
// The order on entering: the slot order sorted by name.
[[nodiscard]] std::vector<std::size_t> colonies_list_order(const sim::ColoniesListView& view,
                                                           const ColoniesListTexts& texts);
// The first visible row on entering: the list scrolled to its end (the original's scroll bar starts at its bottom).
[[nodiscard]] std::size_t colonies_list_first_row(std::size_t colony_count) noexcept;

struct ColoniesListArt {
    std::optional<formats::PalettePart> palette{};  // part of the background picture: all 256 colours
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::shared_ptr<const render::Sprite> background{};  // COLSUM.LBX 0
    std::shared_ptr<const render::Sprite> return_button{};
    std::shared_ptr<const render::Sprite> scroll_up{};
    std::shared_ptr<const render::Sprite> scroll_down{};
    std::array<std::shared_ptr<const render::Sprite>, kSortCount> sort_normal{};
    std::array<std::shared_ptr<const render::Sprite>, kSortCount> sort_selected{};
    std::array<std::shared_ptr<const render::Sprite>, kListRows> buy{};         // frame 0: BUY can be used
    std::array<std::shared_ptr<const render::Sprite>, kListRows> buy_locked{};  // frame 1: bought this turn
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> race_icons{};  // RACEICON.LBX entries used by the rows
    std::array<std::shared_ptr<const render::Sprite>, 16> wee_icons{};          // COLONY2.LBX 27..42
    std::shared_ptr<const render::FontSet> fonts{};
    ColoniesListTexts texts{};
};

// Loads the art for `view`. Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const ColoniesListArt>, std::string> load_colonies_list_art(
    Assets& assets, const sim::ColoniesListView& view);

// What changes while the screen is open (presentation state, not simulation).
struct ColoniesListState {
    std::vector<std::size_t> order{};  // row indices, best first
    std::size_t first = 0;             // index into `order` of the first visible row
    ColoniesSort sort = ColoniesSort::name;
    std::int32_t selected = -1;  // colony slot of the selected (hovered) colony, -1 none
};

// Draws the whole screen (separate from the screen class so tests and the comparison with captures can call it).
// `overlays` null = the original's picture.
void draw_colonies_list(Surface& surface, const ColoniesListArt& art, const sim::ColoniesListView& view,
                        const ColoniesListState& state, const OverlaySettings* overlays = nullptr);

class ColoniesListScreen final : public Screen {
public:
    // `open_colony` is called with the colony slot of a clicked row's name; the app pushes the colony screen.
    using OpenColony = std::function<Transition(std::uint16_t colony)>;
    // `buy` is called with the colony slot of a clicked BUY button; the app checks, asks and sends the buy command
    // (issues #184, #193) and answers with the box to show, if any.
    using Buy = std::function<Transition(std::uint16_t colony)>;
    // A click on a row's queue text opens the build screen of that colony (issue #193).
    using OpenBuild = std::function<Transition(std::uint16_t colony)>;
    // A new view and its pictures when the game changed since the screen's view was made (a command, here or on a
    // colony screen opened over the list); nullopt when nothing changed. Asked before every drawing pass.
    struct Update {
        sim::ColoniesListView view{};
        std::shared_ptr<const ColoniesListArt> art{};
    };
    using Refresh = std::function<std::optional<Update>()>;
    ColoniesListScreen(sim::ColoniesListView view, std::shared_ptr<const ColoniesListArt> art, OpenColony open_colony,
                       Buy buy = {}, Refresh refresh = {}, OpenBuild open_build = {});

    [[nodiscard]] std::string_view name() const noexcept override { return "colonies-list"; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const ColoniesListState& state() const noexcept { return state_; }
    [[nodiscard]] const sim::ColoniesListView& view() const noexcept { return view_; }
    // The overlays to draw (Modern comfort settings, read at every drawing); null = none.
    void set_overlays(const OverlaySettings* settings) noexcept { overlays_ = settings; }

private:
    void sort_by(ColoniesSort sort);
    void scroll(std::int32_t rows);
    void refresh();

    sim::ColoniesListView view_;
    std::shared_ptr<const ColoniesListArt> art_;
    OpenColony open_colony_;
    Buy buy_;
    Refresh refresh_;
    OpenBuild open_build_;
    ColoniesListState state_{};
    const OverlaySettings* overlays_ = nullptr;
};

}  // namespace openmoo2::ui
