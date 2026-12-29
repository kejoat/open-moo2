// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The leaders screen (issues #151, #154, #247), Classic presentation: what the original draws, in its order
// (docs/re/leaders-screen.md): the viewer's ship officers or colony leaders as four panels (portrait, name, hire cost
// or upkeep, status line, skills with their values), the two page tabs, the system display or the ship grid, the star
// map and the buttons. Hire, pool, dismiss and assign are steps of one visit ("Actions" there): the host shows the
// leaders after each step and sends the steps as one order when the player leaves. Without a host it only shows.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/leader_orders.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/leaders_screen_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/leader_skill_help.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/running_frames.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/scroll_bar.hpp"
#include "openmoo2/ui/star_system_popup.hpp"
#include "openmoo2/ui/wide_leaders.hpp"

namespace openmoo2::ui {

// Positions of the Classic leaders screen (640x480), the original's coordinates.
inline constexpr std::size_t kLeadersSmallFrames = 8;   // frames of the map's small fleet icons
inline constexpr std::int32_t kLeaderPanelPitch = 109;  // panel s starts at 34 + 109 s
inline constexpr std::int32_t kLeaderPanelTop = 34;
inline constexpr render::Point kLeaderBoxAt{300, 12};  // the page's box picture (ship icon grid / star system display)
inline constexpr render::Rect kLeaderMapBox{306, 235, 318, 169};  // the small star map
inline constexpr FleetsMapLayout kLeaderFleetMap{kLeaderMapBox, 506000 / 318, 400000 / 169};
inline constexpr render::Point kLeaderGridAt{302,
                                             19};  // top-left of the first grid cell (5 columns of 62, 3 rows of 60)
inline constexpr std::int32_t kLeaderGridColumns = 5;
inline constexpr std::int32_t kLeaderGridRows = 3;
inline constexpr render::Point kLeaderColonyTabAt{7, 10};
inline constexpr render::Point kLeaderShipTabAt{160, 10};
inline constexpr render::Rect kLeaderColonyTabField{9, 11, 151, 24};  // their mouse fields
inline constexpr render::Rect kLeaderShipTabField{156, 11, 141, 24};
inline constexpr render::Point kLeaderHireAt{313, 441};
inline constexpr render::Point kLeaderPoolAt{388, 441};
inline constexpr render::Point kLeaderDismissAt{463, 441};
// The fields of POOL and DISMISS: one pixel wider and higher than their pictures, so they touch (#1649).
inline constexpr render::Size kLeaderPoolField{75, 28};
inline constexpr render::Point kLeaderReturnAt{538, 441};
inline constexpr render::Point kLeaderHireBarAt{300, 441};  // HIRE mode: the price bar over HIRE, POOL and DISMISS
inline constexpr render::Point kLeaderCancelAt{460, 439};
inline constexpr render::Point kLeaderScrollUpAt{613, 22};
inline constexpr render::Point kLeaderScrollDownAt{613, 170};
inline constexpr render::Rect kLeaderScrollBar{612, 45, 10, 121};
inline constexpr render::Rect kLeaderBarField{612, 45, 11, 122};  // its mouse field
inline constexpr int kPointerWho = 19;                            // the pointer image while a mode waits for a leader
inline constexpr render::Point kLeaderPrevAt{327, 205};
inline constexpr render::Point kLeaderNextAt{568, 205};
inline constexpr render::Point kLeaderStarLineAt{466, 210};  // centre x and top of the star line of the colony page
inline constexpr render::Point kLeaderScanLineAt{466,
                                                 418};  // centre x and top of the scanned star's line under the map

// Texts the screen needs from the player's data: the E and H string tables.
struct LeadersTexts {
    std::shared_ptr<const formats::StringTable> e{};
    std::shared_ptr<const formats::StringTable> h{};
    std::shared_ptr<const std::vector<std::string>> tech_names{};  // may be missing: then nothing names a technology
    std::string money_unit{"BC"};                                  // by the language of the data
    unsigned language = 0;                                         // Assets::language()

    [[nodiscard]] std::string e_string(std::size_t number) const;
    [[nodiscard]] std::string h_string(std::size_t number) const;
};

// Everything the leaders screen draws, loaded once.
struct LeadersArt {
    std::shared_ptr<RunningFrames> running = std::make_shared<RunningFrames>();  // shared by every window
    formats::Vga6Palette base_palette{};
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::shared_ptr<const render::Sprite> background{};                 // OFFICER.LBX 0
    std::shared_ptr<const render::Sprite> fleet_box{};                  // 1
    std::shared_ptr<const render::Sprite> colony_box{};                 // 2
    std::array<std::shared_ptr<const render::Sprite>, 2> colony_tab{};  // frames: normal, chosen
    std::array<std::shared_ptr<const render::Sprite>, 2> ship_tab{};
    std::shared_ptr<const render::Sprite> prev{};
    std::shared_ptr<const render::Sprite> next{};
    std::shared_ptr<const render::Sprite> hire{};
    std::shared_ptr<const render::Sprite> pool{};
    std::shared_ptr<const render::Sprite> dismiss{};
    std::shared_ptr<const render::Sprite> return_button{};
    std::shared_ptr<const render::Sprite> scroll_up{};
    std::shared_ptr<const render::Sprite> scroll_down{};
    std::shared_ptr<const render::Sprite> cancel{};
    std::shared_ptr<const render::Sprite> hire_bar{};
    std::shared_ptr<const render::Sprite> pool_on{};  // the second frames: the mode is on
    std::shared_ptr<const render::Sprite> dismiss_on{};
    // The second frames of OFFICER.LBX 5..13 (entry - 5): the buttons held down.
    std::array<std::shared_ptr<const render::Sprite>, 9> pressed{};
    std::shared_ptr<const render::Sprite> selected_box{};
    std::shared_ptr<const render::Sprite> thumb{};
    std::shared_ptr<const render::Sprite> dull_hire{};
    std::shared_ptr<const render::Sprite> dull_pool{};
    std::shared_ptr<const render::Sprite> dull_dismiss{};
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> portraits{};       // by record
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> dark_portraits{};  // by record
    std::array<std::shared_ptr<const render::Sprite>, 27> skill_icons{};
    std::array<std::shared_ptr<const render::Sprite>, sim::kPictureNumbers> map_stars{};
    // The system displays of the colony page by star number (docs/re/leaders-screen.md "System display").
    std::map<std::uint16_t, std::shared_ptr<const StarSystemPopupArt>> systems{};
    std::shared_ptr<const FleetsArt> fleets{};  // the ship page: ship pictures and small fleet icons
    std::shared_ptr<const render::FontSet> fonts{};
    LeadersTexts texts{};
    sim::LeaderRules rules{};
};

// Loads the art for `view`. Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const LeadersArt>, std::string> load_leaders_art(Assets& assets,
                                                                                        const sim::LeadersView& view,
                                                                                        const sim::LeaderRules& rules);

// The mode of the three buttons: the next click on a leader hires, pools or dismisses it.
enum class LeadersMode : std::uint8_t { none, hire, pool, dismiss };

// What changes while the screen is open (presentation state, not simulation).
struct LeadersState {
    LeadersMode mode = LeadersMode::none;
    std::int32_t selected = -1;       // the record of the selected leader, -1 none
    std::int32_t selected_ship = -1;  // the ship slot chosen in the grid, -1 none
    std::int32_t hover_ship = -1;     // the ship of the grid under the pointer (index in the fleet), -1 none
    bool drop_selection = false;      // the selection lasts until the open box is closed
    bool popup_open = false;          // the hire popup is open (CANCEL is drawn 2 pixels lower then)
    std::size_t page = 1;             // 0 ship officers, 1 colony leaders (the original starts on the colony page)
    std::int16_t star = -1;           // the star the colony page shows
    std::int32_t hover = -1;          // the panel under the pointer, -1 none
    std::int16_t chosen = -1;         // the chosen star (its box flashes while it is also the displayed one), -1 none
    std::int32_t scanned = -1;        // the star the pointer was last on (it keeps it when the pointer leaves), -1 none
    std::int32_t scanned_icon = -1;   // the fleet icon of the map the pointer was last on instead of a star, -1 none
    std::int32_t fleet_icon = -1;     // the ship page: the fleet icon whose ships the grid shows, -1 none
    std::int32_t first_row = 0;       // the ship page: first visible row of the grid
    ScrollBar bar{.visible = kLeaderGridRows, .track = kLeaderScrollBar.h};
    bool bar_dead = false;     // the original after a click on a fleet of the small map: the grid does not scroll
    bool bar_visible = false;  // the thumb in colours that stand out (fix.ui.fleet_scroll_bar), else the original's
    std::uint32_t fleet_flash = 0;   // frame of the shown fleet's blinking icon on the map
    std::uint32_t line_phase = 0;    // the moving pattern of the fleets' courses on the map (0..7)
    std::int32_t flash = 2;          // the chosen star box's colour step (the original's flash value, 2 on entering)
    std::int32_t flash_incr = 0;     // passes since the last change of direction (0..24)
    std::int32_t flash_dir = 1;      // +1 or -1
    std::uint32_t system_frame = 0;  // the system display's planet rotation counter (the original's global counter)
    PopupHover system_hover{};       // the planet under the pointer and the bracket frame
    // The star line of the colony page names the star shown last also when the player does not know it, as the original
    // does; off in the Remake.
    bool names_unknown_star = true;
    // Classic: the original's first pass after another system was loaded has no planets yet; under a notice that pass
    // stays, with the fleet icons, or on the ship page the grid, of what was shown before.
    bool first_pass = false;
    std::int16_t fleets_of = -1;      // the star whose fleet icons still stand in the system display, -1 the shown one
    std::int32_t grid_of = -1;        // the fleet icon whose ships still stand in the grid, -1 the shown one
    std::int32_t grid_first_row = 0;  // ... and its first row
    // The Remake's parts of a wide canvas (#469).
    std::int32_t first_post = 0;  // the first visible row of the list of posts
    ScrollBar post_bar{.track = kLeaderScrollBar.h};
    std::int32_t last_leader = -1;  // the record of the leader the pointer was on last: its card stays, -1 none
};

// The state on entering the screen.
[[nodiscard]] LeadersState leaders_initial_state(const sim::LeadersView& view);

// The flash of the chosen star's box after one drawn pass (docs/re/leaders-screen.md "Flash"): the counter grows by
// one; at 25 it turns the direction round and starts again from 0; the value steps by the direction at every fifth.
void leaders_advance_flash(LeadersState& state) noexcept;

// A name on the star map of a wide canvas: the star and, if there is room, its leader.
struct LeadersMapLabel {
    std::int16_t star = -1;
    std::string text{};
    render::Rect box{};   // with the outline
    bool linked = false;  // farther from its star: a thin line leads `from` it `to` the name
    render::Point from{};
    render::Point to{};
};
// The names of the stars with an own colony at the places of `place_map_names`; none at the original's map size.
[[nodiscard]] std::vector<LeadersMapLabel> leaders_map_labels(const sim::LeadersView& view, const LeadersArt& art,
                                                              const LeadersLayout& layout);

// The list of posts: the stars with an own colony, first those with a leader there, then those with one on the way,
// then the free ones, each group by name.
[[nodiscard]] std::vector<std::int16_t> leader_posts(const sim::LeadersView& view);
// Where the rows of the list stand; `visible` 0 = no room for the list.
struct PostsPlaces {
    render::Rect rows{};
    std::int32_t pitch = 0;
    std::int32_t visible = 0;
    bool two_lines = false;  // a narrow list: the leader stands below the star
    bool bar = false;        // more posts than rows
    [[nodiscard]] render::Rect row(std::int32_t shown) const noexcept;
};
[[nodiscard]] PostsPlaces posts_places(const LeadersLayout& layout, std::size_t posts) noexcept;

// The leader of the card: the one under the pointer, else the selected one, the one the pointer was on last, the one of
// the shown star, the first one. Null without a leader on the page.
[[nodiscard]] const sim::LeaderRow* leaders_card_row(const sim::LeadersView& view, const LeadersState& state) noexcept;

// Draws the whole screen (separate from the screen class so tests and the comparison with captures can call it).
// `wide_background`: the picture of the shown page in the layout's width; null = the original's. `labels`: the names
// on the star map. `gifts`: a sign on the portrait of a leader on offer who brings a technology
// (#1009), and the card names what he brings along (#704).
void draw_leaders(Surface& surface, const LeadersArt& art, const sim::LeadersView& view, const LeadersState& state,
                  const LeadersLayout& given = {}, const render::Framebuffer8* wide_background = nullptr,
                  Language language = Language::english, std::span<const LeadersMapLabel> labels = {},
                  bool gifts = false);

// The marker centre of star `index` on the small map.
[[nodiscard]] render::Point leaders_star_at(const sim::LeadersView& view, std::size_t index,
                                            const LeadersLayout& layout = {});

// The texts of a leader: the rank word and the name; with ", the <title>" when the record has a title (`kind` 0 ship
// officer, 1 colony leader).
[[nodiscard]] std::string leader_rank_name(const LeadersTexts& texts, const sim::LeaderRow& row, std::size_t kind);
[[nodiscard]] std::string leader_full_name(const LeadersTexts& texts, const sim::LeaderRow& row, std::size_t kind);

// The value of a skill line as every screen prints it, in the format of its table row (docs/re/leaders-screen.md "Skill
// lines"). The fifth and the sixth skill lose the percent sign of their format: in the original it stands alone at the
// end, which prints nothing (#1012). The table keeps the format, because recordings play only with the same table.
[[nodiscard]] std::string leader_skill_value(const sim::LeaderRules& rules, std::size_t skill, std::int32_t value);

// The skill lines of a panel or of the hire popup: icon, name and value, 17 pixels apart, the first text line at `at`.
inline constexpr std::int32_t kLeaderSkillPitch = 17;
// The sign for a new technology in the portrait field of a panel: its left edge and its lower one.
inline constexpr render::Point kGiftSignAt{8, 89};
inline constexpr std::array<std::uint8_t, formats::kFontColourSlots> kLeaderTextNormal{0x3D, 0x44, 0x43, 0x44,
                                                                                       0x44, 0x44, 0x44, 0x44};
void draw_leader_skill_lines(Surface& surface, const render::FontSet& fonts, const LeadersTexts& texts,
                             const sim::LeaderRules& rules,
                             const std::array<std::shared_ptr<const render::Sprite>, 27>& icons,
                             const std::vector<sim::LeaderSkillLine>& skills, render::Point at, std::int32_t width,
                             const std::array<std::uint8_t, formats::kFontColourSlots>& colours,
                             std::int32_t pitch = kLeaderSkillPitch);

// Who carries out the steps of a visit.
struct LeadersHost {
    // The view after all steps of this visit, or nothing when the last one is not possible (logged by the host).
    std::function<std::optional<sim::LeadersView>(const std::vector<sim::LeaderStep>& steps)> preview{};
    // Leaving the screen with at least one step: send them as one order.
    std::function<void(const std::vector<sim::LeaderStep>& steps)> commit{};
    // A right click on a ship: the window with its data after the steps of this visit.
    std::function<Transition(std::uint16_t ship, const std::vector<sim::LeaderStep>& steps)> ship_window{};
    std::function<void(std::int16_t star)> star_shown{};  // the colony page shows this star's system
    Assets* assets = nullptr;                             // for the popups; outlives the screen
    // Classic: every opening of the box "hire him?" is a step of the visit, for the draws of the original (#1399).
    bool note_box = false;
    // What of the wide canvas is switched on (the Remake's settings; asked again and again), and storing a change.
    std::function<LeadersExtras()> extras{};
    std::function<void(const LeadersExtras&)> keep_extras{};
    // Remake: a right click on a skill line explains it (#1872); Classic sets none.
    SkillHelp skill_help{};
};

// The leaders screen: hire, assign, pool and dismiss leaders of ships and colonies.
class LeadersScreen final : public Screen {
public:
    LeadersScreen(sim::LeadersView view, std::shared_ptr<const LeadersArt> art);

    void set_host(LeadersHost host);
    // Opens on the colony page with the system of `star` (the LEADERS button of the colony screen).
    void open_at_star(std::int16_t star);
    [[nodiscard]] const std::vector<sim::LeaderStep>& steps() const noexcept { return steps_; }
    // Classic: opens on the page shown last and writes every change of the page back (0 ship officers, 1 colony
    // leaders).
    void keep_page(std::shared_ptr<std::size_t> kept);
    // The game changed while the screen was open (a ship got a new name in its window): the same steps on the new
    // state.
    void refresh();
    [[nodiscard]] const sim::LeadersView& view() const noexcept { return view_; }

    [[nodiscard]] std::string_view name() const noexcept override { return "leaders"; }
    // The skill lines of the leader in panel `s` of the shown page, where they are drawn.
    [[nodiscard]] std::vector<render::Rect> skill_rects(std::size_t s) const;
    [[nodiscard]] ScreenHelp help() const override;
    // The tooltip of a leader on offer at his portrait: the technologies he brings along (UTF-8; #1009). Remake only.
    [[nodiscard]] std::string tooltip(render::Point at) const;
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kLeadersLargest; }
    [[nodiscard]] const LeadersLayout& layout() const noexcept { return layout_; }
    Transition handle(const InputEvent& event) override;
    // Classic: the scroll bar follows the button.
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton button) const override;
    void press_lost() override { bar_hold_.let_go(); }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return original_letters(key, "scphdx,.+-");
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const override;
    // The leaders, the buttons, the ships or posts in sight; the map's stars where no list of posts stands.
    [[nodiscard]] MarkFields mark_fields() const override;
    std::int32_t scroll_list(std::int32_t lines) override;
    [[nodiscard]] render::Point explained_at(render::Point at) const override;
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;
    Transition tick() override;
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override { return bar_hold_.held(); }
    void draw(Surface& surface) override;

    [[nodiscard]] const LeadersState& state() const noexcept { return state_; }
    // For the pixel tests: the rotation counter of the system display (a capture shows any value).
    void set_system_frame(std::uint32_t frame) noexcept {
        state_.system_frame = frame;
        art_->running->system = frame;
        state_.fleet_flash = frame;
    }
    // Classic: a new system is drawn without its planets for one pass, and an asteroid belt answers where the original
    // looks for it, beside its picture (kLeadersBeltShift).
    void set_original(bool on) noexcept {
        original_ = on;
        state_.names_unknown_star = on;
        state_.first_pass = on;  // the first picture after opening
    }
    // fix.ui.fleet_scroll_bar: another fleet is shown from its first row, the bar answers and can be seen.
    void fix_scroll_bar(bool on) noexcept {
        fix_scroll_bar_ = on;
        state_.bar_visible = on;
    }
    // The pass after the first one of a new system: everything is drawn.
    void end_first_pass() noexcept;
    // Shows the system of a star of the viewer (as a click on its marker does; for the pixel tests).
    void show_star(std::int16_t star) noexcept {
        state_.star = star;
        state_.chosen = star;
    }

private:
    PassClock passes_{};
    bool original_ = false;
    bool fix_scroll_bar_ = true;
    void canvas_changed() override;
    [[nodiscard]] std::size_t page() const noexcept { return state_.page == 0 ? 0 : 1; }
    [[nodiscard]] const sim::LeaderRow* row_of(std::int32_t record) const noexcept;
    void show_system(std::int16_t star);
    void track_pointer(render::Point at);
    Transition click(render::Point at);
    Transition key(const InputEvent& event);
    Transition click_panel(std::int32_t record);
    Transition click_ship(std::int32_t slot);
    Transition press_hire();
    Transition press_pool();
    void toggle(LeadersMode mode) noexcept;
    Transition hire(const sim::LeaderRow& row);
    Transition pool(const sim::LeaderRow& row);
    // Asks and assigns: `post` is a ship slot (ship page) or a star.
    Transition assign(const sim::LeaderRow& row, std::int32_t post);
    Transition locate(const sim::LeaderRow& row);
    Transition leave();
    void show_page(std::size_t page);
    void lay_out_page();  // the shown page's own places
    void cycle(std::int32_t direction);
    void scroll(std::int32_t rows) noexcept;
    bool hold_bar(const InputEvent& event);
    bool run(const sim::LeaderStep& step);
    void end_scan() noexcept;
    [[nodiscard]] Transition ask(std::string text, std::function<Transition(bool)> follow_up);
    [[nodiscard]] Transition notice(std::string text);
    [[nodiscard]] Transition warning(std::string text);
    [[nodiscard]] const std::vector<sim::FleetsShip>* shown_ships() const noexcept;
    // The wide canvas (#469): follows the settings, puts the names on the map again after a change.
    void follow_extras();
    void place_names();
    [[nodiscard]] bool toggle_extra(char letter);
    void scroll_posts(std::int32_t rows) noexcept;
    [[nodiscard]] std::int32_t post_at(render::Point at) const;  // the star of the row under the pointer, -1 none
    [[nodiscard]] std::int32_t star_at(render::Point at) const;  // a marker or a name of the map, -1 none
    void choose_star(std::size_t star);

    sim::LeadersView view_;
    std::shared_ptr<const LeadersArt> art_;
    LeadersState state_{};
    BarHold bar_hold_{};
    LeadersHost host_{};
    std::shared_ptr<std::size_t> kept_page_{};  // null: every visit starts on the colony page
    std::vector<sim::LeaderStep> steps_{};
    LeadersLayout layout_{};
    std::array<render::Framebuffer8, 2> wide_backgrounds_{};  // by page, empty = to be made
    LeadersExtras extras_{};
    std::vector<LeadersMapLabel> labels_{};
};

}  // namespace openmoo2::ui
