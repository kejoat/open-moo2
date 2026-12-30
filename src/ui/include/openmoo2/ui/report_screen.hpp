// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The race report screen (the "tech review" of the REPORT button of the diplomacy screen; issue #189, milestone M8),
// read-only, Classic presentation (docs/re/diplomacy-report.md): the empire's portrait with its leader, its title
// (personality and objective), the active spies line, the alliances and wars lists, the four tabs and the RETURN
// button.
// The right half shows the chosen tab's technology list (category headings and names, paged with the arrows) and the
// detail box of the chosen technology (name, picture, description); the list follows the pointer like the original's.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/report_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/wide_info.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kReportTabs = 4;  // achievements, colony, weapons, equipment

// One listed technology: its name, help text and picture, all from the player's own data.
struct ReportEntry {
    std::uint8_t app = 0;
    bool viewer_knows = false;  // the viewing empire knows it too (normal colour; otherwise the brighter one)
    std::string name{};
    std::string help{};
    bool own_help = false;  // the Remake's own words (Assets::own_help), not the data's
    std::shared_ptr<const render::Sprite> picture{};
    std::optional<formats::PalettePart> palette{};  // the picture's own palette part
};
// One group of the technology list: heading and applications.
struct ReportListGroup {
    std::string heading{};
    std::vector<ReportEntry> entries{};
};

// Where the groups of a tab stand (the original's paging, docs/re/diplomacy-report.md "The list"): a group is 16 pixels
// of heading plus 13 per entry plus a gap of 6, from y 64; a group that would end below y 409 starts the next page.
struct ReportGroupPlace {
    int page = 1;
    int y = 64;
};
// Page and top line of every group.
struct ReportPaging {
    std::vector<ReportGroupPlace> groups{};
    int pages = 1;
};
// `down`: rows a page has more than the original's.
[[nodiscard]] ReportPaging page_report_groups(const std::vector<std::size_t>& entry_counts, std::int32_t down = 0);

// Pictures, texts and lists of the race report screen.
struct ReportArt {
    std::optional<formats::PalettePart> palette{};
    std::shared_ptr<const render::Sprite> background{};                    // RACERPRT.LBX 0
    std::shared_ptr<const render::Sprite> portrait{};                      // RACES.LBX 32 + race
    std::shared_ptr<const render::Sprite> spy_icon{};                      // 46 + race; null without spies
    std::shared_ptr<const render::Sprite> arrow_up{};                      // RACERPRT.LBX 2
    std::shared_ptr<const render::Sprite> arrow_down{};                    // 3
    std::array<std::shared_ptr<const render::Sprite>, 2> arrow_buttons{};  // over them while the list has a page there
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, kReportTabs> tabs{};  // 6..9: normal, chosen
    std::array<std::shared_ptr<const render::Sprite>, kReportTabs> tabs_released{};        // set_released_tabs
    std::array<std::shared_ptr<const render::Sprite>, kReportTabs> tabs_held{};            // the same, chosen
    std::shared_ptr<const render::Sprite> return_pressed{};                                // 1, second frame
    std::shared_ptr<const render::FontSet> fonts{};
    std::string header{};                  // the screen's title
    std::string title{};                   // "<personality> <objective>" (the human has the objective only)
    std::string spies{};                   // the active spies line, with their number
    std::string allies{};                  // "<label>\r<races>\r\r<label>\r<races>" block at the bottom left
    std::vector<std::string> relations{};  // its lines, when it has so many names that it is a list to scroll
    std::array<std::shared_ptr<const render::Sprite>, 2> relation_arrows{};  // for it: RACERPRT.LBX 4 and 5
    std::array<std::vector<ReportListGroup>, kReportTabs> lists{};           // the four tabs' technology lists
    std::shared_ptr<const render::Sprite> grid{};  // APP_PICS.LBX 0: the grid behind the pictures
};

// Loads the pictures and texts for the report described by `view`; `viewer_race` is unused for now.
[[nodiscard]] Expected<std::shared_ptr<const ReportArt>, std::string> load_report_art(Assets& assets,
                                                                                      const sim::ReportView& view);

// Tab, page and chosen entry per tab.
struct ReportState {
    std::size_t tab = 0;  // the chosen tab
    std::array<int, kReportTabs> chosen{-1, -1, -1,
                                        -1};        // per tab: the chosen entry counted over all groups; -1 = the first
    std::array<int, kReportTabs> page{1, 1, 1, 1};  // per tab: the shown page of the list
    std::int32_t relation = 0;                      // the first shown line of ReportArt::relations
    TechnologyPlaces places{};                      // on a canvas larger than 640x480
    std::shared_ptr<const render::Sprite> wide_background{};  // the race report's frame in that size
};

// The chosen entry of tab `tab` as (group, entry), or nullopt when the tab lists nothing.
[[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> chosen_entry(const ReportArt& art,
                                                                              const ReportState& state,
                                                                              std::size_t tab);
// The entry under the pointer in the list (the original chooses on pointer movement), as a counted index, or -1.
[[nodiscard]] int entry_at(const ReportArt& art, const ReportState& state, render::Point pos);

// An entry of the chosen tab: the page of the screen it is on and where its text stands there.
struct ReportEntryPlace {
    int page = 1;
    render::Rect field{};
    bool first = false;  // of its group: the heading above belongs to its click field
};
[[nodiscard]] std::vector<ReportEntryPlace> entry_places(const ReportArt& art, const ReportState& state);

void draw_report(Surface& surface, const ReportArt& art, const sim::ReportView& view, const ReportState& state);

// More allies and enemies than this (only with more than eight empires) are a list that scrolls line by line.
inline constexpr std::size_t kReportNames = 8;
// How many lines of it are in sight, and its two arrows (`down`: rows more than 480).
[[nodiscard]] std::int32_t shown_relations(std::int32_t down) noexcept;
[[nodiscard]] std::array<render::Rect, 2> relation_arrows(std::int32_t down) noexcept;
// Scrolls by `lines`; false when there is no list or nothing further there.
bool scroll_relations(const ReportArt& art, ReportState& state, std::int32_t lines);

// The right half (tabs, list and detail box) is the same on the technology page of the information screen
// (ui/info_screen.hpp), which uses these parts with a ReportArt of its own pictures.
// Fills `art.lists` and `art.grid`; returns the first error or an empty text.
[[nodiscard]] std::string load_technology_lists(Assets& assets,
                                                const std::array<std::vector<sim::ReportGroup>, kReportTabs>& tabs,
                                                const std::array<bool, 256>& viewer_knows, ReportArt& art);
// The lists on a canvas of another size: the chosen entries stay, each tab shows the page with its own.
void place_technology_lists(const ReportArt& art, ReportState& state, render::Size canvas);
void draw_technology_lists(Surface& surface, const ReportArt& art, const ReportState& state);
// A left click on a tab, an arrow or an entry; true when a tab was clicked.
// One page forwards or back (`step` 1 or -1) when there is one; the new page starts with its first entry chosen.
void turn_technology_page(const ReportArt& art, ReportState& state, int step);
// The normal tabs with the background under them: a tab that is held shows the chosen one released, and a tab's picture
// alone (letters with holes between them) would leave the chosen look around its own. `down`: they stand so many rows
// lower, on other lines of the field.
void set_released_tabs(ReportArt& art, const render::Sprite& background, std::int32_t down = 0);
// The four tabs of the lists as buttons (HeldButton), added to `out`.
void add_technology_buttons(const ReportArt& art, const ReportState& state, std::vector<HeldButton>& out);
bool click_technology_lists(const ReportArt& art, ReportState& state, render::Point at);
// The places of the keyboard: the entries in sight as an area of their own (none when the tab lists nothing), with
// what turns the page, and the four tabs, added to the area that is open.
void add_technology_entries(const ReportArt& art, const ReportState& state, MarkFields& out);
void add_technology_tabs(const ReportArt& art, const ReportState& state, MarkFields& out);
// Up or down from the marked entry: the name of the next one, whose page is shown then. None = `name` is no entry.
std::optional<std::int64_t> next_technology_entry(const ReportArt& art, ReportState& state, std::int64_t name,
                                                  MarkStep step);
// One of the four tabs lies there, or an arrow of the list that leads to another page; without one an arrow has no
// field in the original either.
[[nodiscard]] bool technology_button_at(const ReportArt& art, const ReportState& state, render::Point at);
// The pulsing colour of the chosen entry: a round of kListPulseSteps steps, one step a pass of the original's loop (two
// timer ticks, so a round takes 0.88 s; measured on the information screen, #277). `list_pulse_red` is the red part of
// the colour at `step` (measured 39, 31, 23, 15, 9, 17, 25, 33, the ends cut at 9 and 39).
inline constexpr int kListPulseSteps = 8;
[[nodiscard]] int list_pulse_red(int step) noexcept;
void apply_list_pulse(Surface& surface, int step);

// The race report: one race's portrait, relations and known technology.
class ReportScreen final : public Screen {
public:
    // `remembered` (optional) holds the tab the screen opens on and gets the chosen tab (the original keeps it between
    // openings).
    ReportScreen(sim::ReportView view, std::shared_ptr<const ReportArt> art,
                 std::shared_ptr<std::size_t> remembered = nullptr);

    [[nodiscard]] std::string_view name() const noexcept override { return "report"; }
    [[nodiscard]] ScreenHelp help() const override;
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kInfoLargest; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return original_letters(key, ""); }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    // Three areas: the list, the arrows of a long list of allies, the tabs with RETURN.
    [[nodiscard]] MarkFields mark_fields() const override;
    bool walk_mark(MarkStep step) override;
    void draw(Surface& surface) override;
    Transition tick() override;

    [[nodiscard]] const ReportState& state() const noexcept { return state_; }

protected:
    void canvas_changed() override;

private:
    sim::ReportView view_;
    std::shared_ptr<const ReportArt> art_;
    ReportState state_{};
    std::shared_ptr<std::size_t> remembered_{};
    int pulse_ = 0;  // position in the pulse of the chosen entry's colour
    PassClock pulse_clock_{PassClock::kHalfTimerPasses};
};

}  // namespace openmoo2::ui
