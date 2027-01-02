// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The colonies list screen (issues #114, #251), Classic presentation: what the original draws, in its order
// (docs/re/colonies-list.md): the background picture (which carries the column headings, the panels and the dimmed BUY
// buttons), per row the colony's pop icons by job, its name and its queue item, the scroll thumb, the sort buttons,
// RETURN, the selected colony's scan text, production icon rows and morale faces, the small star map and the empire
// readout. A click on a name opens the colony, on the queue text the build screen; BUY buys; a click on a colonist
// picks it and its like up, the next click on a job cell or a name puts them down there, also in another colony; a
// right click on a name shows the planet's facts.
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
#include "openmoo2/ui/colony_bar.hpp"
#include "openmoo2/ui/colony_scroll.hpp"
#include "openmoo2/ui/list_map_box.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/planet_note.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/scroll_bar.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

// Positions of the Classic colonies list (640x480), the original's coordinates.
inline constexpr std::size_t kListRows = 10;
inline constexpr std::int32_t kListRowTop = 38;                  // top of the text and icons of row 0
inline constexpr std::int32_t kListRowPitch = 31;                // rows are 31 pixels apart
inline constexpr std::int32_t kListFieldTop = 35;                // mouse field of row 0: y 35..65, 30 pixels high
inline constexpr render::Rect kListNameField{12, 35, 90, 31};    // x 12..101
inline constexpr render::Rect kListQueueField{512, 35, 86, 31};  // x 512..597
inline constexpr render::Point kListReturnAt{531, 445};
inline constexpr render::Point kListScrollUpAt{619, 15};
inline constexpr render::Point kListScrollDownAt{619, 316};
inline constexpr std::int32_t kListBarHeight = 271;                           // the scroll thumb's track
inline constexpr render::Rect kListBarField{621, 40, 6, kListBarHeight + 1};  // its mouse field
inline constexpr std::array<std::int32_t, kListRows> kListBuyY{35, 65, 96, 128, 159, 190, 221, 251, 283, 314};
inline constexpr std::int32_t kListBuyX = 599;
inline constexpr std::array<std::int32_t, 7> kListSortX{89, 140, 219, 262, 326, 393, 480};
inline constexpr std::int32_t kListSortY = 446;
inline constexpr std::array<std::int32_t, 3> kListPopX{101, 236, 378};      // columns: farmers, workers, scientists
inline constexpr std::array<std::int32_t, 3> kListPopLimit{236, 378, 512};  // start of the next column

// The sort buttons in their order; `producing` sorts by the queue's first item.
// The last four exist in the Remake only (#436, #466, ui/colony_sorts.hpp).
enum class ColoniesSort : std::uint8_t {
    name,
    population,
    food,
    industry,
    science,
    producing,
    bc,
    morale,
    growth,
    distance,
    people
};
inline constexpr std::size_t kSortCount = 7;      // the original's buttons
inline constexpr std::size_t kAllSortCount = 11;  // with the Remake's

// The mouse fields of visible row `row` (0..9, more on a tall canvas), inclusive corners as in the original.
[[nodiscard]] render::Rect list_name_field(std::size_t row, const ColoniesListLayout& layout = {}) noexcept;
[[nodiscard]] render::Rect list_queue_field(std::size_t row, const ColoniesListLayout& layout = {}) noexcept;
// The visible row at a screen point, nullopt above the first one; it may lie behind the last colony. The fields of the
// job columns begin one pixel higher than those of the names and the build items, BUY's at their pictures (#2424).
[[nodiscard]] std::optional<std::size_t> list_row_at(render::Point at, const ColoniesListLayout& layout = {}) noexcept;
[[nodiscard]] render::Rect list_job_field(std::size_t row, std::uint8_t job,
                                          const ColoniesListLayout& layout = {}) noexcept;

// Texts the screen needs from the player's data: string numbers of the E table, tech names.
struct ColoniesListTexts {
    std::shared_ptr<const formats::StringTable> e{};
    std::shared_ptr<const std::vector<std::string>> tech{};
    Assets::QueuedShipNames queued{};  // what a mod calls the support ships in the queue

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
// descending, producing by item kind (descending), then item name (descending), then turns (ascending). The Remake's
// morale (all equal under a government without morale) and growth are descending, distance (parsecs from the capital)
// ascending; people puts the own people's
// colonies first, then the others' by the people's name, each group by colony name (ui/colony_sorts.hpp). The sort is
// stable and works on the order it is given, as the original sorts the list it already has: equal rows keep the order
// the previous sort left (docs/re/colonies-list.md "Which colonies, in which order"). `by_column` (Remake, #2208):
// food, industry, science and BC go by what the wide list's columns show, the output after its upkeep
// (colony_left_over); else by the whole output, as in the original.
void colonies_list_sort(std::vector<std::size_t>& order, const sim::ColoniesListView& view,
                        const ColoniesListTexts& texts, ColoniesSort sort, bool by_column = false);
// The order on entering: the slot order sorted once, by the order chosen last.
[[nodiscard]] std::vector<std::size_t> colonies_list_order(const sim::ColoniesListView& view,
                                                           const ColoniesListTexts& texts,
                                                           ColoniesSort sort = ColoniesSort::name,
                                                           bool by_column = false);

// Everything the list draws with, loaded once.
struct ColoniesListArt {
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the mouse pointer in this screen's colours
    std::optional<formats::PalettePart> palette{};                  // part of the background picture: all 256 colours
    bool new_colours = false;  // shows an empire beyond the eighth: the palette gets its colours
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::shared_ptr<const render::Sprite> background{};  // COLSUM.LBX 0
    std::shared_ptr<const render::Sprite> return_button{};
    std::shared_ptr<const render::Sprite> scroll_up{};
    std::shared_ptr<const render::Sprite> scroll_down{};
    std::shared_ptr<const render::Sprite> return_pressed{}, up_pressed{}, down_pressed{};
    std::shared_ptr<const ColonyBarArt> bar{};  // Remake: the tidied bar, whose arrows are then those above
    std::array<std::shared_ptr<const render::Sprite>, kAllSortCount> sort_normal{};  // 7..10 are made, not loaded
    std::array<std::shared_ptr<const render::Sprite>, kAllSortCount> sort_selected{};
    // For ten buttons in one row (#436): the original's words without the field behind them, and the last one's lit
    // picture without the field's frame.
    std::array<std::shared_ptr<const render::Sprite>, kSortCount> sort_words{};
    std::shared_ptr<const render::Sprite> sort_last_lit{};
    // The further buttons at their widths in one row: wide, and narrow (ui/colony_sorts.hpp).
    std::array<std::shared_ptr<const render::Sprite>, kAllSortCount - kSortCount> row_normal{}, row_selected{};
    std::array<std::shared_ptr<const render::Sprite>, kAllSortCount - kSortCount> narrow_normal{}, narrow_selected{};
    std::array<std::shared_ptr<const render::Sprite>, kListRows> buy{};         // frame 0: BUY can be used
    std::array<std::shared_ptr<const render::Sprite>, kListRows> buy_locked{};  // frame 1: bought this turn
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> race_icons{};  // RACEICON.LBX entries used by the rows
    std::array<std::shared_ptr<const render::Sprite>, 16> wee_icons{};          // COLONY2.LBX 27..42
    std::array<std::shared_ptr<const render::Sprite>, 2> faces{};               // COLONY2.LBX 43 good, 44 bad morale
    std::shared_ptr<const render::Sprite> carry_cursor{};                       // COLONY2.LBX 52
    ListMapArt map{};
    PlanetNoteArt summary{};
    std::shared_ptr<const render::FontSet> fonts{};
    ColoniesListTexts texts{};
    bool german = false;  // the German program places the text of a colony without farming elsewhere
};

// The scroll bar of the list: the original's (Classic), or the tidied one (Remake, #2987).
enum class ColoniesBarLook : std::uint8_t { original, tidied };

// Loads the art for `view`. Errors name the archive, the entry and the problem. Where a mod has painted the background
// with the bar in it anew (#2945), the bar is shown as it is painted.
[[nodiscard]] Expected<std::shared_ptr<const ColoniesListArt>, std::string> load_colonies_list_art(
    Assets& assets, const sim::ColoniesListView& view, ColoniesBarLook bar = ColoniesBarLook::original);

// Colonists that were picked up with a click and not put down yet: the colony and the clicked colonist (index in the
// colony's list); its identical ones after it belong to them (pops_picked_up).
struct CarriedColonists {
    std::uint16_t colony = 0;
    std::uint8_t pop = 0;
    friend bool operator==(const CarriedColonists&, const CarriedColonists&) = default;
};

// What changes while the screen is open (presentation state, not simulation).
struct ColoniesListState {
    std::vector<std::size_t> order{};  // row indices, best first
    std::size_t first = 0;             // index into `order` of the first visible row
    ColoniesSort sort = ColoniesSort::name;
    std::int32_t selected = -1;          // colony slot of the selected (hovered) colony, -1 none
    std::int32_t scanned_star = -1;      // the star the small map names, -1 none
    std::int32_t pointed_colonist = -1;  // the colonist of the selected colony under the pointer, -1 none
    bool pop_lit = false;                // the phase in which that colonist is drawn darker
    bool summary = false;                // the planet summary of the selected colony is open
    BoxScale boxes{};                    // how it stands on the picture (#454)
    bool more_sorts = false;             // Remake at a narrow width: the bar shows the second set of sort buttons
    std::optional<CarriedColonists> carried{};
    // What lies over the list: under a question the carried colonists stay where they were put down, without the
    // pointer picture; under a message they are not drawn.
    enum class Box : std::uint8_t { none, question, message };
    Box box = Box::none;
    render::Point pointer{};  // where the carried colonists are drawn
    std::uint32_t pass = 0;   // drawing passes: the scanned star and the line to it move with them
    // Classic under a question or the box about a departure: the list in which `carried` are still in hand. They hang
    // where they were put down, with the arrow, and the lines are drawn over them. Null = nobody hangs.
    const sim::ColoniesListView* hanging = nullptr;
    // Classic, after a drop on a job without a question: the list of before stays and the new lines, icons and growth
    // are drawn over it without a clean background (#1755). Null = a clean background.
    const sim::ColoniesListView* under = nullptr;
};

// Draws the whole screen (separate from the screen class so tests and the comparison with captures can call it).
// `overlays` null = the original's picture. `background` = the background picture at the layout's size, needed only
// when that is not the original's.
void draw_colonies_list(Surface& surface, const ColoniesListArt& art, const sim::ColoniesListView& view,
                        const ColoniesListState& state, const OverlaySettings* overlays = nullptr,
                        const ColoniesListLayout& layout = {}, const render::Framebuffer8* background = nullptr);

// The list screen: scrolls, sorts, carries colonists and opens colonies, the build screen and BUY.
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
    // Carried colonists: `pick_up` answers with the list as it is while they do not work (their colony produces less);
    // nullopt = they cannot be picked up. `drop` puts them down in colony `to` (its own one too) with `job`, or
    // sim::kKeepJob for a click on a name, and calls `done` with those that are still carried afterwards and `told`
    // before a refusal that follows a question opens. `notice`
    // shows a notice with an E string. `leave`: the list closes, or the build screen opens, with colonists in hand.
    struct ColonistHandlers {
        using Done = std::function<void(std::optional<CarriedColonists>)>;
        std::function<std::optional<Update>(CarriedColonists)> pick_up{};
        using Told = std::function<void()>;
        std::function<Transition(CarriedColonists, std::uint16_t to, std::int8_t job, Done done, Told told)> drop{};
        std::function<Transition(std::size_t e_string)> notice{};
        std::function<void(CarriedColonists)> leave{};
    };
    void set_colonist_handlers(ColonistHandlers handlers) { colonists_ = std::move(handlers); }

    // Remake only: two things the original holds but never reaches (docs/re/colonies-list.md "Never reached"): a right
    // click on a name shows the planet's facts instead of the help page, and the stars of the small map react.
    void set_hidden_features(bool on) { hidden_features_ = on; }
    // Classic: every time the list opens, also when a screen opened here closes, the first line in sight is lit, or the
    // one under the pointer (#1754), and under the box that tells of the settlers' departure the empire's figures are
    // still the old ones (#1755). Else the list comes back with the colony it was left with, and all is new at once.
    void set_original(bool on) { original_ = on; }
    // Remake only (#436, #466): sorting by morale, growth, distance and people as well.
    void set_extra_sorts(bool on);
    // The scroll position shared with the colony screen's box; without it the list keeps its own. Once, after
    // set_original() and set_extra_sorts(): it also lights the line the list opens with.
    void share_scroll(std::shared_ptr<ColonyScroll> scroll);
    ColoniesListScreen(sim::ColoniesListView view, std::shared_ptr<const ColoniesListArt> art, OpenColony open_colony,
                       Buy buy = {}, Refresh refresh = {}, OpenBuild open_build = {});

    [[nodiscard]] std::string_view name() const noexcept override { return "colonies-list"; }
    [[nodiscard]] ScreenHelp help() const override;
    // Classic: the line under the resting pointer is lit as soon as the list opens (#1754).
    void first_look(render::Point pointer) override {
        if (original_) {
            state_.pointer = pointer;
            hover(pointer);
        }
    }
    Transition handle(const InputEvent& event) override;
    // Classic: the scroll bar follows the button.
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton button) const override;
    void press_lost() override { bar_hold_.let_go(); }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return original_letters(key, "+-npfisrb");
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    // Name, building line and BUY of every line in sight, the sort buttons, RETURN.
    [[nodiscard]] MarkFields mark_fields() const override;
    std::int32_t scroll_list(std::int32_t lines) override;
    bool show_entry(std::int64_t name) override;
    void look_back(render::Point pointer) override;
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override {
        return bar_hold_.held() || state_.carried.has_value();
    }
    Transition tick() override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    void draw_over_held(Surface& surface) override;
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kLargestListCanvas; }
    [[nodiscard]] bool shows_more(render::Size canvas, render::Size than) const override {
        return entries_.fills(ColoniesListLayout::for_canvas(canvas).rows(),
                              ColoniesListLayout::for_canvas(than).rows(), [this] { return view_.rows.size(); });
    }
    [[nodiscard]] const ColoniesListLayout& layout() const noexcept { return layout_; }

    [[nodiscard]] const ColoniesListState& state() const noexcept { return state_; }
    [[nodiscard]] const sim::ColoniesListView& view() const noexcept { return view_; }
    [[nodiscard]] const ColoniesListArt& art() const noexcept { return *art_; }
    // The overlays to draw (Modern comfort settings, read at every drawing); null = none.
    void set_overlays(const OverlaySettings* settings) noexcept { overlays_ = settings; }

protected:
    void canvas_changed() override;

private:
    void mark_first(std::size_t top);
    OpeningCount entries_{};
    // Sorting, scrolling and taking new numbers from the game.
    void sort_by(ColoniesSort sort);
    // The outputs have columns of their own here, whose numbers the list is sorted by (#2208). Never in Classic.
    [[nodiscard]] bool sorts_by_column() const noexcept {
        return !original_ && layout_.column(ColonyColumn::food) != nullptr;
    }
    void enter_again();
    void show_from(std::size_t first);
    void scroll(std::int32_t rows);
    bool refresh();  // true when the game had something new
    void show(Update update);
    // Colonists in hand: put back, or taken and dropped.
    void leave_carried();
    // The mark goes to the last colonist of a job of that colony, where those that were carried stand now; on its name
    // when they keep their jobs.
    void mark_colonists(std::uint16_t colony, std::int8_t job);
    void carry(std::optional<CarriedColonists> colonists);
    // The pointer and clicks on the rows.
    void hover(render::Point at);
    Transition click(render::Point at);
    Transition click_row(std::size_t row, render::Point at);
    [[nodiscard]] const sim::ColoniesListRow* row_at(std::size_t row) const;
    [[nodiscard]] std::optional<std::uint8_t> pop_at(std::size_t row, std::uint8_t job, std::int32_t x) const;

    sim::ColoniesListView view_;  // what is drawn: the game's list, or the one without the carried colonists' work
    std::shared_ptr<const ColoniesListArt> art_;
    Update real_{};
    OpenColony open_colony_;
    Buy buy_;
    Refresh refresh_;
    OpenBuild open_build_;
    ColonistHandlers colonists_{};
    bool hidden_features_ = false;
    bool extra_sorts_ = false;
    std::shared_ptr<ColonyScroll> scroll_ = std::make_shared<ColonyScroll>();
    BarHold bar_hold_{};
    ColoniesListState state_{};
    bool by_column_ = false;  // sorts_by_column() when the list was sorted last
    bool away_ = false;       // another screen was opened from here
    // The field of BUY has the size of the row's button, whether it is shown or not.
    [[nodiscard]] render::Rect buy_field(std::size_t row) const;
    // A field of the original's in this row lies there; between them nothing is pointed at.
    [[nodiscard]] bool on_field(std::size_t row, render::Point at) const;
    bool original_ = false;
    std::optional<render::Point> pointer_back_{};  // where the mouse stood when that screen closed
    // While the box about the departure stands over the list (Classic): the list before it, for the empire's old
    // figures and the colonists who still hang where they were put down. After a question the original has drawn all
    // of that anew, and only their way on the small map stays.
    struct Departing {
        sim::ColoniesListView before{};
        std::optional<CarriedColonists> carried{};
        bool asked = false;
    };
    std::optional<Departing> departing_{};
    std::uint32_t ticks_ = 0;
    PassClock passes_{};  // the loop of the original runs one pass a timer tick (measured, #277)
    std::uint32_t pass_count_ = 0;
    const OverlaySettings* overlays_ = nullptr;
    ColoniesListLayout layout_{};
    render::Framebuffer8 wide_background_{};  // made when first needed; only on a larger canvas
};

}  // namespace openmoo2::ui
