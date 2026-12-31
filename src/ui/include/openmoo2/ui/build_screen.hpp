// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The build screen behind CHANGE (the original's screen 0x19, docs/re/build-screen.md, issue #193), Classic
// presentation: the colony's landscape under the COLBLDG frame, the building list at the left, the ship list at the
// right, the seven queue slots at the bottom, the selection panel at the top (title, cost lines, description) and the
// buttons. The screen edits a working copy of the queue (BuildQueueEditor); OK sends it as a SetBuildQueue command,
// CANCEL drops it.
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/build_screen_view.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/build_queue_editor.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/wide_build.hpp"
#include "openmoo2/ui/wide_landscape.hpp"

namespace openmoo2::ui {

// Positions of the 640 x 480 screen, the original's coordinates.
inline constexpr std::int32_t kBuildListTop = 20;
inline constexpr std::int32_t kBuildListPitch = 19;
// The pitch shrinks so that a long list ends here: the buildings, the ships.
inline constexpr std::int32_t kBuildListBottom = 469;
inline constexpr std::int32_t kBuildShipListBottom = 308;
inline constexpr std::int32_t kBuildLeftX = 13;
inline constexpr std::int32_t kBuildLeftWidth = 171;
inline constexpr std::int32_t kBuildRightX = 485;
inline constexpr std::int32_t kBuildRightWidth = 138;
// The ground of the lists between their rails: its first column, and the one behind its last.
inline constexpr std::int32_t kBuildLeftEdge = 9;
inline constexpr std::int32_t kBuildRightEdge = 482;
inline constexpr std::int32_t kBuildRightEnd = 630;
inline constexpr std::int32_t kBuildFieldMore = 1;  // a row's field is that much wider than its text may be (#1651)
inline constexpr std::int32_t kBuildQueueSlotX = 207;
inline constexpr std::int32_t kBuildQueueSlotWidth = 252;
inline constexpr std::int32_t kBuildQueueSlotTop = 329;  // mouse field of slot 0: 22 high, 20 apart
inline constexpr std::int32_t kBuildQueueSlotPitch = 20;
inline constexpr render::Rect kBuildQueueGround{206, 331, 254, 17};  // of slot 0, between its rails
inline constexpr std::int32_t kBuildQueueTextTop = 335;
inline constexpr std::int32_t kBuildQueueCentreX = 332;
inline constexpr std::int32_t kBuildQueueTextWidth = 251;
inline constexpr render::Point kBuildCancelAt{493, 447};
inline constexpr render::Point kBuildOkAt{560, 447};
inline constexpr render::Point kBuildAutoAt{490, 342};
inline constexpr render::Point kBuildRepeatAt{503, 411};
inline constexpr render::Point kBuildRefitAt{492, 379};
inline constexpr render::Point kBuildDesignAt{561, 379};
inline constexpr render::Rect kBuildDarkRect{202, 304, 262, 167};  // x 202..463, y 304..470 darkened to 50 %
inline constexpr render::Point kBuildItemPictureAt{235, 54};
inline constexpr std::int32_t kBuildPanelX = 306;   // title and cost lines
inline constexpr std::int32_t kBuildPanelTop = 21;  // first line; 13 pixels apart
inline constexpr std::int32_t kBuildPanelTitleWidth = 156;
inline constexpr render::Point kBuildDescriptionAt{209, 119};
inline constexpr std::int32_t kBuildDescriptionWidth = 248;
inline constexpr std::int32_t kBuildTitleCentreX = 332;
inline constexpr std::int32_t kBuildTitleTop = 311;
inline constexpr std::int32_t kBuildTitleWidth = 194;

// Texts the screen needs from the player's data.
struct BuildScreenTexts {
    std::shared_ptr<const formats::StringTable> e{};
    std::shared_ptr<const formats::StringTable> h{};
    std::shared_ptr<const std::vector<std::string>> tech{};
    Assets::SupportShipNames support{};  // what the records of these ships are called
    std::string largest_class{};         // and that of the largest hull: always the name of the data, `tech` is shown
    Assets::QueuedShipNames queued{};    // what a mod calls the support ships in the lists and in the queue

    // A string of the E or H table, empty when missing.
    [[nodiscard]] std::string e_string(std::size_t number) const;
    [[nodiscard]] std::string h_string(std::size_t number) const;
    // Name of a queue code: a building (tech name table), a special item (E strings), a design (the player's design
    // name) or a ship under construction (the ship record's name, or that of a mod for its kind).
    [[nodiscard]] std::string item_name(const sim::BuildScreenView& view, std::int16_t code) const;
    // The text of a queue slot: like item_name, a ship being refitted reads "refit ship <name>".
    [[nodiscard]] std::string queue_name(const sim::BuildScreenView& view, std::int16_t code) const;
    // The same for slot `slot` of an edited queue: a new ship item reads as the ship record it becomes (the support
    // ships' short names, a number behind the name when the combat is strategic: it counts the new ships before this
    // one in the list, or those in `made_before`, the clicks of a visit in Classic).
    [[nodiscard]] std::string queue_name(
        const sim::BuildScreenView& view, const BuildQueueEditor::Queue& queue, std::size_t slot,
        const std::optional<std::vector<std::int16_t>>& made_before = std::nullopt) const;
    // The name the record of a new ship gets, without its number.
    [[nodiscard]] std::string record_name(const sim::QueueShip& ship) const;
    // The planet name of the title: the star's name and the numeral, "I" shown as the word of H string 160.
    [[nodiscard]] std::string planet_name(const sim::BuildScreenView& view) const;
};

// E string number of the name of special queue codes (0 = none).
[[nodiscard]] std::size_t build_item_name_string(std::int16_t code) noexcept;
// The help record of the description of an item (building: its record, special items: their record), or -1.
[[nodiscard]] int build_item_help_record(std::int16_t code) noexcept;

// Turns the original shows for a new item: cost / industry + 1, 1 when the industry covers the cost, "never" (10000)
// without industry (docs/re/build-screen.md "Selection panel").
[[nodiscard]] std::int32_t build_time_turns(std::int32_t cost, std::int32_t industry) noexcept;
// The two times of the panel: a new item from nothing (that number, or with fix.ui.build_time the real one), and what
// is left of the item the colony builds now.
[[nodiscard]] std::int32_t shown_build_time(const sim::BuildScreenView& view, std::int32_t cost) noexcept;
[[nodiscard]] std::int32_t shown_turns_left(const sim::BuildScreenView& view, std::int32_t cost) noexcept;

// The art of the REFIT popups (ui/refit_popup.hpp).
struct RefitPopupArt;

// Everything the build screen draws with, loaded once.
struct BuildScreenArt {
    std::shared_ptr<const ColonyScreenArt> colony{};  // the landscape layers under the frame
    std::optional<formats::PalettePart> frame_palette{};
    // The palette of the screen this one was opened from, when it is not the colony screen: until the landscape is
    // drawn again its blend tables are still in use (BuildScreenState::redrawn).
    std::optional<formats::PalettePart> opener_palette{};
    std::shared_ptr<const render::Sprite> frame{};  // COLBLDG.LBX 0
    std::shared_ptr<const render::Sprite> cancel{};
    std::shared_ptr<const render::Sprite> cancel_pressed{};
    std::shared_ptr<const render::Sprite> auto_build{};  // two frames: off, on
    std::shared_ptr<const render::Sprite> auto_build_on{};
    std::shared_ptr<const render::Sprite> ok{};
    std::shared_ptr<const render::Sprite> ok_pressed{};
    std::shared_ptr<const render::Sprite> refit{};
    std::shared_ptr<const render::Sprite> refit_pressed{};
    std::shared_ptr<const render::Sprite> design{};
    std::shared_ptr<const render::Sprite> design_pressed{};
    std::shared_ptr<const render::Sprite> fill{}, fill_pressed{};  // that button with the word FILL (#1053, Remake)
    std::shared_ptr<const render::Sprite> repeat{};
    std::shared_ptr<const render::Sprite> repeat_on{};
    std::shared_ptr<const render::Sprite> trade_goods_picture{};  // COLONY2.LBX 7
    std::shared_ptr<const render::Sprite> spy_picture{};          // RACEICON.LBX race * 13 + 11, centred at (244, 56)
    std::shared_ptr<const render::FontSet> fonts{};
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    BuildScreenTexts texts{};
    std::map<std::int16_t, std::string> descriptions{};  // by queue code: the item descriptions, preloaded
    std::shared_ptr<const ConfirmBoxArt> confirm{};
    std::shared_ptr<const NoticeBoxArt> notice{};
    std::map<std::int16_t, std::shared_ptr<const render::Sprite>> item_buildings{};  // by queue code (-3 = housing)
    // Pictures centred in the item window: the satellites and the three special pops.
    std::map<std::int16_t, std::shared_ptr<const render::Sprite>> item_pictures{};
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> ship_icons{};  // SHIPS.LBX entries, remapped gray
    std::shared_ptr<const RefitPopupArt> refit_popups{};  // the REFIT popups (loaded when the screen has the buttons)
};

// Loads the art and the texts for `view` over the colony `colony_view` (its landscape). Errors name the archive, the
// entry and the problem. `from_colonies_list`: the screen opens from that list and not from the colony screen
// (BuildScreenArt::opener_palette).
[[nodiscard]] Expected<std::shared_ptr<const BuildScreenArt>, std::string> load_build_screen_art(
    Assets& assets, const sim::ColonyView& colony_view, const sim::BuildScreenView& view,
    bool from_colonies_list = false);

// The buttons of the screen: pressed on the mouse button, they act when it is let go on them.
enum class BuildButton : std::uint8_t { none, ok, cancel, autobuild, repeat, refit, design };

// What changes while the screen is open (presentation state).
struct BuildScreenState {
    static constexpr std::int32_t kNoHover = 0x7FFF;
    std::int32_t hover_code = kNoHover;  // item under the pointer; kNoHover = none (the selection shows queue slot 0)
    bool design_mode = false;  // DESIGN was clicked: the design slots of the ship list show in the bright colours
    // A REFIT popup is open over the screen: REFIT and DESIGN show as the frame's dimmed pictures (verified 2026-12-18
    // in the original, both popups; #224).
    bool popup_open = false;
    int queue_slot = -1;  // the queue slot under the pointer, -1 none: a click on the picked item would delete it
    BuildButton pressed = BuildButton::none;  // held down with the pointer on it
    // A window was open over the screen since it opened: the original then drew the landscape again with the blend
    // tables of this screen's palette, not the colony's, so a few translucent pixels look different from then on.
    bool redrawn = false;
    bool after_design = false;  // it came back from the design screen: the blend tables are the colony's (#2127)
    std::uint32_t frame = 0;    // screen ticks (60 Hz): the design under the pointer blinks in DESIGN mode
    bool fill = false;          // DESIGN shows FILL and fills the free designs (#1053, Remake)
    // The queue code of the colony, outpost or transport ship that stands in the sixth design slot since its click, 0 =
    // the largest warship: what the line of that class builds, and what the panel tells about it (#2071, #2346).
    std::int16_t slot_holds = 0;
    std::string fill_line{};  // the quiet line below the ship list while the pointer is on DESIGN; empty = none
};

// The sorted building list of the screen: trade goods, housing, then the ids sorted by name.
[[nodiscard]] std::vector<std::int16_t> build_building_list(const BuildScreenTexts& texts,
                                                            const sim::BuildScreenView& view);
// The ship list: building 11 first while fewer are queued than there are free planets, then the view's list.
[[nodiscard]] std::vector<sim::BuildListEntry> build_ship_list(const sim::BuildScreenView& view,
                                                               const BuildQueueEditor& editor);

// The place of the quiet line below `rows` lines of the ship list: the panel's middle, from the last ship down to the
// rail; the line stands kFillLineLift rows above it where there is room (#1053, Remake).
inline constexpr std::int32_t kFillLineLift = 5;
[[nodiscard]] render::Rect fill_line_place(const BuildLayout& layout, std::size_t rows) noexcept;

// Draws the whole screen (separate from the screen class so tests and the comparison with captures can call it).
// `wide_frame`: the frame in the layout's size; null = the original's. `wide_ground`: the colony's layers for the
// layout (colony_landscape_art); made here when it is null and the layout is larger than the original.
void draw_build_screen(Surface& surface, const BuildScreenArt& art, const sim::BuildScreenView& view,
                       const BuildQueueEditor& editor, const BuildScreenState& state, const BuildLayout& layout = {},
                       const render::Sprite* wide_frame = nullptr, const ColonyScreenArt* wide_ground = nullptr);

class BuildScreen final : public Screen {
public:
    // OK: the app sends the command and the screen closes. A refused command returns the number of the E string of
    // the notice to show; the screen then stays open with the edits (issue #198).
    using Commit = std::function<std::optional<std::size_t>(const sim::SetBuildQueue&)>;
    // BUY (the hot key 'b'): commits the queue and runs the checked buy; returns the box to show, if any. The screen
    // stays, as in the original, and shows what the refresh (set_refresh) gives it when the box is gone.
    using Buy = std::function<Transition(std::uint16_t colony)>;
    // BUY of a refit that waits for OK (BuildScreenView::refit_kept, #996): the same question and notices, but `queue`
    // is sent only with the YES that pays for it.
    using BuyWith = std::function<Transition(const sim::SetBuildQueue& queue)>;
    // Reads the colony anew and calls bought() with it.
    using Refresh = std::function<void(BuildScreen&)>;
    // The hot keys '<' and '>' (docs/re/build-screen.md "Other colony"): the queue is committed like OK without the
    // question, then the screen is replaced by the one of another colony of the owner; `forward` = the next index.
    using Switch = std::function<Transition(std::uint16_t colony, bool forward)>;
    // DESIGN, then a design slot of the ship list: the ship design screen opens on that slot (0..4) over this screen,
    // the edits stay.
    using OpenDesign = std::function<Transition(int slot)>;
    // The design screen for a ship to refit (#246): `chosen` takes the design BUILD was pressed on and its price.
    using DesignChosen = std::function<void(const sim::DesignEditor& design)>;
    using OpenRefitDesign = std::function<Transition(std::uint16_t ship, DesignChosen chosen)>;
    BuildScreen(sim::BuildScreenView view, std::shared_ptr<const BuildScreenArt> art, Commit commit, Buy buy = {},
                Switch other_colony = {}, OpenDesign open_design = {});

    // The settings' switch (GameOptions::drop_endless_items): OK deletes endless orders that stand before another item
    // without asking.
    void set_drop_endless(bool drop) noexcept { drop_endless_ = drop; }
    // The program runs as the Remake: the refusal of the largest hull class names the yard that is missing (#2128).
    void set_remake(bool remake) noexcept { remake_ = remake; }

    [[nodiscard]] std::string_view name() const noexcept override { return "build"; }
    [[nodiscard]] ScreenHelp help() const override { return layout_.help(); }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kLandscapeLargest; }
    [[nodiscard]] const BuildLayout& layout() const noexcept { return layout_; }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool has_field_at(render::Point at) const override { return button_field_at(at); }
    // The items of both lists, the build queue and the buttons; in DESIGN mode only what can be designed anew.
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const override;
    Transition handle(const InputEvent& event) override;
    void press_lost() override { held_ = state_.pressed = BuildButton::none; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    Transition tick() override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    [[nodiscard]] bool left_by_right_click(render::Point /*at*/) const override { return true; }
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;

    void set_refit_design(OpenRefitDesign open) { open_refit_design_ = std::move(open); }
    // The second use of DESIGN (#1053, Remake): `fill` puts ships into the free designs; none = there is no second use.
    void set_fill(std::function<void()> fill) { fill_ = std::move(fill); }
    [[nodiscard]] bool fills() const noexcept { return static_cast<bool>(fill_); }
    // `now`: the button shows FILL and does it. `line`: what the quiet line says about it while the pointer is there.
    void offer_fill(bool now, std::string line);
    // The key for it; false = not now.
    bool press_fill();
    // The designs were changed while this screen is on top: `read` reads the lists anew (designs_changed).
    void set_designs_reader(std::function<void()> read) { read_designs_ = std::move(read); }
    void show_designs() {
        if (read_designs_) {
            read_designs_();
        }
    }
    // A design was stored while the screen was open: the lists, prices and pictures of `view` replace the old ones, the
    // edited queue stays.
    void designs_changed(sim::BuildScreenView view, std::shared_ptr<const BuildScreenArt> art);
    void set_refresh(Refresh refresh) { refresh_ = std::move(refresh); }
    void set_buy_with(BuyWith buy) { buy_with_ = std::move(buy); }
    // After BUY (#719): the colony as it is now; the picked line and the modes stay.
    void bought(sim::BuildScreenView view, std::shared_ptr<const BuildScreenArt> art);
    // The game has another queue for the colony now (a build list was put on it, #295): the edits start again from it.
    void queue_changed(sim::BuildScreenView view);
    // For a window over this screen that takes the edits over as OK does (USE of a build list, #1711): endless orders
    // before other items are asked about, or deleted by the setting; then `done` sends them. The answer closes the
    // window, or puts the question in its place.
    [[nodiscard]] Transition settle_endless(std::function<void()> done);
    // The number of the E string that says why the edits were refused: its box opens once the screen is on top again.
    void tell_refused(std::size_t e_string) noexcept { pending_notice_ = e_string; }

    [[nodiscard]] const BuildQueueEditor& editor() const noexcept { return editor_; }
    [[nodiscard]] const sim::BuildScreenView& view() const noexcept { return view_; }
    [[nodiscard]] const BuildScreenArt& art() const noexcept { return *art_; }
    [[nodiscard]] const BuildScreenState& state() const noexcept { return state_; }
    // The original looks in every pass at what lies under the pointer, moved or not (#2127).
    void first_look(render::Point pointer) override { hover(pointer); }
    void look_back(render::Point pointer) override { hover(pointer); }
    [[nodiscard]] bool design_mode() const noexcept { return state_.design_mode; }

private:
    // The place the letters of an item in a list fill, for the guide (#2501); empty without the fonts.
    [[nodiscard]] render::Rect line_words(const BuildListPlace& list, render::Point at, std::int16_t code) const;
    Transition react(const InputEvent& event);  // what handle() does with it
    // Input: OK and its question, button releases, list and queue clicks, the pointer.
    void canvas_changed() override;
    Transition on_ok();
    // Settles the endless orders before other items, then calls `done`; the question to show first, null = done.
    [[nodiscard]] std::unique_ptr<Screen> settle_markers(std::function<void()> done);
    [[nodiscard]] std::unique_ptr<Screen> marker_question(int marker, std::function<void()> done);
    Transition release_button(BuildButton button);
    Transition click_ship_list(const sim::BuildListEntry& entry);
    Transition click_queue(int slot);
    BuildNotice slot_clicked(int slot);
    void hover(render::Point at);
    [[nodiscard]] BuildButton button_at(render::Point at) const noexcept;
    [[nodiscard]] bool refit_item(std::int16_t code) const noexcept;
    [[nodiscard]] std::size_t unbuildable_notice(std::int16_t code) const noexcept;
    // Windows and boxes over the screen.
    Transition open_over(std::unique_ptr<Screen> window);
    [[nodiscard]] Transition placed(Transition t) const;
    void uncover();
    Transition ask(std::size_t e_string, std::function<void(bool)> answer);
    // REFIT: the two popups, or the design screen.
    Transition open_refit();
    Transition refit_chosen(std::size_t ship, bool officer_to_pool);
    Transition design_chosen(std::size_t ship, bool officer_to_pool, int slot);
    Transition own_design(std::size_t ship, bool officer_to_pool);
    bool add_refit(const sim::RefitOrder& order, const std::string& name, const std::array<std::uint8_t, 99>& record,
                   std::int32_t price);
    // The notice of a refused edit; `finish` sends the queue.
    Transition notice(BuildNotice notice);
    bool finish(bool commit);  // false: the command was refused, the screen stays open
    Transition buy();
    bool send(const sim::SetBuildQueue& order);  // false: refused, the notice waits
    // CANCEL, Escape and a right click: first leave a mode (design / repeat / picked slot), then the screen.
    Transition cancel();

    sim::BuildScreenView view_;
    void give_back_refits();
    void keep_designs(const sim::BuildScreenView& view);
    // An item of the queue gets a code and a design of its own: its picture and price come from the item's.
    void add_kept(std::int16_t code, std::int16_t item, const sim::DesignRecordBytes& design);
    // A colony, outpost or transport ship was clicked: it stands in the sixth design slot now (#2071).
    void support_in_slot(std::int16_t code);
    // While it does, the line of the largest class can be clicked without a yard.
    void brighten_largest(sim::BuildScreenView& view) const;
    void keep_refits(sim::BuildScreenView& view);
    std::vector<sim::RefitShip> refitted_{};  // the ships whose refit waits for OK, as the popup listed them
    std::shared_ptr<const sim::BuildScreenView> popup_view_{};  // the view the REFIT popups read (a copy)
    std::shared_ptr<const BuildScreenArt> art_;
    Commit commit_;
    Buy buy_;
    BuyWith buy_with_{};
    Refresh refresh_{};
    Switch other_colony_;
    OpenDesign open_design_;
    OpenRefitDesign open_refit_design_{};
    std::function<void()> fill_{};
    std::function<void()> read_designs_{};
    std::string fill_line_{};
    bool on_design_ = false;  // the pointer is on DESIGN
    bool drop_endless_ = false;
    bool remake_ = false;
    BuildQueueEditor editor_;

    bool covered_ = false;  // a window opened over this screen
    // Classic: the notice about a ship that was not added is closing. The original goes on as if it had been: the
    // picked line is put down, REPEAT BUILD leaves its marker (0xB1715, #2128).
    bool let_go_ = false;
    // Classic: 1.31 ends REPEAT BUILD without a free ship record but leaves its pointer, until a line of the list is
    // picked or another mode begins (0xB1715, #2348).
    bool pointer_stays_ = false;
    bool refresh_due_ = false;  // BUY was answered: the colony is read anew
    BuildScreenState state_{};
    BuildButton held_ = BuildButton::none;  // the button the mouse went down on
    bool leaving_ = false;
    std::optional<std::size_t> pending_notice_{};
    BuildLayout layout_{};
    render::Sprite wide_frame_{};
    std::shared_ptr<const ColonyScreenArt> ground_{};  // the colony's layers at this canvas, made from `ground_from_`
    std::shared_ptr<const ColonyScreenArt> ground_from_{};
};

}  // namespace openmoo2::ui
