// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Rules window of the new-game flow (issues #156, #165, docs/design/rule-options.md, docs/design/ui-screens.md
// "Remake-only screens"): presets, a "Bug fixes" page, a "Rule changes" page (Remake only) and an explanation per
// option. In the Remake the list has the whole height and one line below it says what the rule under the pointer does
// (S150); the whole explanation is a help box (right click or E). The window looks the same before a game and in one.
// It uses the whole width of the canvas (#1448): the presets at the left edge, the list up to the right one, in two
// columns where both have room.
// Remake: it and the Galaxy window are two views of one choice (#1690): one takes the place of the other and hands the
// working copy over; Accept and Cancel count for both.
// Classic keeps the shorter list with the explanation below it. Rules are chosen here before a game starts; in a
// running game of the Remake those that do no harm can be changed here, too (#1094). The original has no such screen;
// it is drawn like the custom race screen, which belongs to the same steps (#233, ui/native_look.hpp).
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/mod_switches.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The two pages of the rules window.
enum class RulesPage : std::uint8_t { fixes, changes };

// Mode, page, chosen options and what the pointer is on.
struct RulesState {
    sim::RuleMode mode = sim::RuleMode::remake;
    std::vector<std::string> enabled{};  // sorted ids
    RulesPage page = RulesPage::fixes;
    std::optional<std::size_t> cursor{};         // row (index into the page's options) that is explained
    std::optional<sim::RulePreset> at_preset{};  // the preset under the pointer, explained instead
    std::optional<std::size_t> at_place{};       // the same for a place of the player's own (#1687)
    std::optional<RulesPage> at_page{};          // the same for a page
    std::optional<std::size_t> at_button{};      // the same for a button in the middle (RulesButton)
    bool in_choices = false;                     // the keys are at the left: on a preset, a place or a page
    std::string note{};                          // why a click did nothing

    // Nothing at the left and no button is pointed at any more.
    void leave_choices() noexcept {
        in_choices = false;
        at_preset.reset();
        at_place.reset();
        at_page.reset();
        at_button.reset();
    }
};

// A line of the list: the heading of a group or an option (index into page_rows()).
struct RulesLine {
    std::optional<std::size_t> heading{};  // group number, see rules_group_title
    std::size_t row = 0;
};
// The group an option is listed in, from the area in its id, and the groups' titles.
[[nodiscard]] std::size_t rules_group(std::string_view id) noexcept;
[[nodiscard]] Bilingual rules_group_title(std::size_t group) noexcept;
[[nodiscard]] Bilingual rules_preset_title(sim::RulePreset preset) noexcept;

// Where the rules window stands: a step before a new game, on the page Gameplay of the settings for the next new game,
// or there in a running game: the open switches can be changed (#1094), or everything can only be read (#540).
enum class RulesUse : std::uint8_t { new_game, settings, running, reading };
// What the grey line of a switch says that cannot change in a running game.
[[nodiscard]] Bilingual running_mark_text(sim::RunningMark mark) noexcept;

// The buttons by number: two at the edges, and in the Remake two in the middle.
enum RulesButton : std::uint8_t { kRulesLeave, kRulesAccept, kRulesGalaxy, kRulesOriginal };
// What the left and the right button say, in the Rules window and in the Galaxy window.
[[nodiscard]] Bilingual rules_leave_word(RulesUse use) noexcept;

// Who has set a line that is as a mod wants it (#2942), for the notes and the help of both windows.
[[nodiscard]] std::string set_by_mod(const sim::ModLine& line, Language language);

// Why nothing leads to the Galaxy window from a running game.
inline constexpr Bilingual kGalaxyMade{
    "This game has its galaxy already. It can be chosen only before a game.",
    "Dieses Spiel hat seine Galaxie schon. Wählen kannst du sie nur vor einem Spiel."};

// What the Rules window and the Galaxy window work on: it goes from the one to the other and back.
struct RulesWindowParts {
    using Accept = std::function<Transition(const std::vector<std::string>&)>;
    // A selection of the player's own: what it means today, and its words for the settings file.
    struct OwnSet {
        sim::RememberedRules rules{};
        std::vector<std::string> words{};
    };

    std::shared_ptr<const ConsoleArt> art_{};
    std::span<const sim::RuleOptionDef> registry_{};
    Accept accept_{};
    LiveLanguage language_{};  // unless language_now_ says it
    std::function<Language()> language_now_{};
    sim::DimensionsOf dimensions_{};
    bool council_ = true;
    RulesState state_{};
    std::size_t first_line_ = 0;  // of the list, while the Galaxy window is shown
    std::vector<std::string> newer_{};
    std::string mods_{};
    std::shared_ptr<sim::ModSwitches> by_mods_{};  // null = no mod sets a switch; the Galaxy window has the same one
    // The mods as they are after a visit to the window Mods (F10), nothing while they are the same.
    struct ModsNow {
        std::string names{};
        std::vector<sim::ModLine> lines{};
        sim::DimensionsOf dimensions{};
    };
    std::function<std::optional<ModsNow>()> mods_now_{};
    std::shared_ptr<sim::ModSwitches> mod_layer_{};  // whoever accepts has it, too; by_mods_ while it has lines
    std::vector<std::string> against_mods_{};        // where the player has decided otherwise, here and before
    bool galaxy_offered_ = false;
    std::function<bool(std::string_view)> open_{};  // unset = every rule
    bool few_open_ = false;                         // most are set by a campaign: the open ones have a remark
    RulesUse use_ = RulesUse::new_game;
    sim::MarkOf mark_ = sim::running_mark;
    std::function<bool()> done_{};
    Bilingual why_reading_{};
    std::shared_ptr<sim::EmpireRoom> room_{};  // a new game of the Remake only
    std::uint8_t size_ = 0;
    std::optional<OwnSet> custom_{};         // the last own choice (#1686)
    std::optional<OwnSet> custom_opened_{};  // what it is while neither the settings nor the player say another
    std::array<std::optional<OwnSet>, kOwnRulePlaces> places_{};
    // What this window has changed itself; everything else follows the settings (F10 opens them over this window).
    bool custom_made_ = false;
    std::array<bool, kOwnRulePlaces> place_changed_{};
    std::function<const OwnRuleSets*()> own_now_{};  // the settings' ones as they are now
    OwnRuleSets own_known_{};                        // as they were at the last look
    bool keeps_custom_ = false;
    std::function<void(const OwnRuleSets&)> keep_own_{};

    // What is on without the switches of mods: what presets, the own sets and the settings are about.
    [[nodiscard]] std::vector<std::string> own_rules() const {
        return by_mods_ ? by_mods_->own(state_.enabled) : state_.enabled;
    }
    // The player has switched something; `before` = own_rules() of then. Against a mod it is no choice of his own set.
    void own_choice_changed(const std::vector<std::string>& before);
    // The player has switched something: from now on "Custom" is this.
    void own_choice_changed();
    // Something was changed in the Galaxy window: everything that is on now.
    void galaxy_chosen(const std::vector<std::string>& enabled);
    // Original there: the same for the player's own choice below the mods.
    void galaxy_reset(const std::vector<std::string>& enabled);
    // Takes the mods anew when they are others now. True = they were.
    bool look_at_mods();
    // ACCEPT of either window. The player's own sets are kept when it was taken: a box or a question is no yes yet.
    Transition accepted();
    void keep_own_sets();
    void look_at_own_sets();
    [[nodiscard]] std::optional<OwnSet> read_own(const std::optional<std::vector<std::string>>& words) const;
    [[nodiscard]] bool is_own_choice(const std::vector<std::string>& enabled) const;  // no preset
};

// The rules window before a new game: presets, bug fixes and rule changes.
class RulesScreen final : public Screen, private RulesWindowParts {
public:
    using Accept = RulesWindowParts::Accept;
    // `registry` must outlive the screen (the built-in one is static). `initial` is validated by the caller. Without
    // `art` (no game data) the screen works but draws nothing.
    RulesScreen(std::shared_ptr<const ConsoleArt> art, std::span<const sim::RuleOptionDef> registry, sim::RuleMode mode,
                std::vector<std::string> initial, Accept accept, Language language = Language::english);
    [[nodiscard]] std::string_view name() const noexcept override { return "rules"; }
    // The line Space changes.
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override {
        return state_.in_choices ? std::nullopt : state_.cursor;
    }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    // A row or line counts where the button is let go (docs/re/input-fields.md): the whole screen is one field.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    [[nodiscard]] bool left_by_right_click(render::Point at) const override {
        return !preset_at(at) && !place_at(at) && !page_at(at) && !row_at(at);  // on one of these: its help box
    }
    [[nodiscard]] MarkFields mark_fields() const override;  // the line its keys stand on
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    // The Remake draws on the whole canvas; Classic at 640 columns in the middle, with the frame around it.
    [[nodiscard]] bool wide() const noexcept override { return whole_height(); }
    [[nodiscard]] const FrameSides* sides() const noexcept override { return whole_height() ? nullptr : &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }
    // The option list gets the new rows, so the screen draws them all.
    [[nodiscard]] FrameRows frame_rows() const noexcept override { return {.all = true}; }
    [[nodiscard]] const RulesState& state() const noexcept { return state_; }
    [[nodiscard]] const ListScroller& scroller() const noexcept { return scroller_; }

    // The registry entries listed on the current page, in the order of the list (by group, then as registered). A rule
    // with more than two ways (sim::RuleChoice) and a setting of the galaxy (sim::GalaxySetting) stand there once, by
    // their first option; the settings of the galaxy come first, in the order of their own window.
    [[nodiscard]] const std::vector<const sim::RuleOptionDef*>& page_rows() const noexcept { return rows_; }
    // The line shown at `visible_line`, or null below the end of the list. With two columns the second one goes on
    // counting below the first; a heading that would end the first column stands on top of the second instead, and its
    // place stays empty.
    [[nodiscard]] const RulesLine* line_at(std::size_t visible_line) const noexcept;
    void set_preset(sim::RulePreset preset);
    // Remake (#1687): a click on a place stores what is set now, or takes what it holds; empty_place() empties it.
    void use_place(std::size_t place);
    void empty_place(std::size_t place);
    // Remake: `now` gives the player's own selections as the settings have them at any moment. ACCEPT gives them to
    // `keep` with what this window has changed. `keeps_custom` = "Custom" of this window is remembered, too (not that
    // of a running game or a campaign).
    void offer_own_sets(std::function<const OwnRuleSets*()> now, bool keeps_custom,
                        std::function<void(const OwnRuleSets&)> keep);
    [[nodiscard]] const std::optional<OwnSet>& custom() const noexcept { return custom_; }
    [[nodiscard]] const std::optional<OwnSet>& own_place(std::size_t place) const { return places_.at(place); }
    // What is lit at the left: exactly what is set now.
    [[nodiscard]] bool preset_lit(sim::RulePreset preset) const;
    [[nodiscard]] bool place_lit(std::size_t place) const;
    [[nodiscard]] bool is_set(const std::vector<std::string>& wanted) const;
    void toggle(const sim::RuleOptionDef& def);
    void show_page(RulesPage page);
    // Remake, before a game only: the button Galaxy (key G) leads to the window of the generator's settings (#169).
    void offer_galaxy_settings();
    // That window with everything of this one, to be opened in its place; null when it is not offered.
    [[nodiscard]] std::unique_ptr<Screen> as_galaxy() const;
    // Opened from the settings: another word on the button, or nothing can be switched and only Back is there.
    void set_use(RulesUse use);
    // A running game (#1094): what `mark` calls open can be switched both ways, the rest is grey and says why. `done`
    // is asked at every tick: true = the change was made in the window above, this one closes.
    void set_running(std::function<bool()> done, sim::MarkOf mark = sim::running_mark);
    // Why nothing can be switched now, for RulesUse::reading.
    void set_reading_note(Bilingual why) { why_reading_ = why; }
    [[nodiscard]] RulesUse use() const noexcept { return use_; }
    [[nodiscard]] std::vector<render::Rect> button_places() const;
    [[nodiscard]] std::string explained_text() const;  // the whole one; the reason of a locked one before it
    // The Remake's line at the bottom: the answer to a click, else what is pointed at in one sentence, else how to
    // get more. And what stands below the pages at the left, a paragraph each.
    [[nodiscard]] std::string bottom_line() const;
    [[nodiscard]] std::vector<std::string> side_notes() const;
    Transition tick() override;
    // The same with the number of empires (#647): `room` follows every change of the galaxy's settings; `size` = the
    // chosen size.
    void offer_galaxy_settings(std::shared_ptr<sim::EmpireRoom> room, std::uint8_t size);
    // The recommended options that came after the player's own choice (#1027): marked in the list, and a line says how
    // to get them until they are all on.
    void set_newer(std::vector<std::string> ids);
    [[nodiscard]] std::string newer_note() const;
    // The mods whose numbers the new game begins with (#158): a note at the left names them; empty = none.
    void set_mods(std::string names) { mods_ = std::move(names); }
    // The switches these mods set (#2942), laid over what the window was opened with, which stays the player's own
    // choice; `against` = where he has decided otherwise before. A line says who has set it, a click changes it for
    // him, and a preset lays the mods over itself. Nothing in Classic.
    void set_mod_switches(std::shared_ptr<sim::ModSwitches> by_mods, const std::vector<std::string>& against);
    // `now` is asked whenever this window or the Galaxy window is on top: F10 leads to the window Mods from both.
    void follow_mods(std::function<std::optional<ModsNow>()> now) { mods_now_ = std::move(now); }
    [[nodiscard]] Language language() const noexcept { return language_; }
    // The language of our windows as it is now: F10 leads to the page that changes it while this window is open.
    void follow_language(std::function<Language()> now) { language_now_ = std::move(now); }
    // As GalaxySettingsScreen::follow_dimensions, for the window opened from here.
    void follow_dimensions(sim::DimensionsOf of) { dimensions_ = std::move(of); }
    void no_council() { council_ = false; }  // as GalaxySettingsScreen::no_council
    // Before a campaign (#994): which rules the player may switch. The others stand as they are and say who has set
    // them; a preset changes the open ones only. The list begins at the first open one when there are few.
    void set_open(std::function<bool(std::string_view id)> open);
    // What stands behind a rule in the list. When a campaign leaves few rules open, a row with a value says "your
    // choice" before it.
    [[nodiscard]] std::string remark(const sim::RuleOptionDef& def) const;

protected:
    void canvas_changed() override;

private:
    explicit RulesScreen(RulesWindowParts parts);  // back from the Galaxy window
    void enable_buttons();
    void list_page();
    void take(std::vector<std::string> wanted);  // a preset or a set of the player's own
    void take_own(const OwnSet& own);
    [[nodiscard]] std::vector<std::string> with_fixed_ones(std::vector<std::string> wanted) const;
    Transition click(render::Point p);
    Transition right_click(render::Point p);
    Transition key(const InputEvent& event);
    Transition open_help() const;  // about what is pointed at
    Transition accept();
    Transition open_galaxy_settings();
    Transition middle_button(std::size_t button);
    bool choice_key(const InputEvent& event);  // while the keys are at the left
    void enter_choices();
    void mark_choice(std::size_t choice);
    [[nodiscard]] std::size_t marked_choice() const noexcept;
    void point_at(render::Point p);
    void move_cursor(std::int32_t step);
    void cursor_in_sight();
    void show_cursor();
    void to_other_column(bool right);
    // The part of the canvas the window is laid out on: Classic keeps 640 columns.
    [[nodiscard]] render::Size place() const noexcept {
        return {whole_height() ? canvas_width() : kScreenSize.w, canvas_height()};
    }
    void lay_out();
    // The number of the line at a visible place, and the last line that can be seen now.
    [[nodiscard]] std::optional<std::size_t> line_number(std::size_t visible_line) const noexcept;
    [[nodiscard]] std::size_t last_seen() const noexcept;
    [[nodiscard]] bool heading_moves() const noexcept;  // the one that would end the first column
    void show_line(std::size_t number);                 // scrolls as far as needed
    void fit_empires();
    [[nodiscard]] bool whole_height() const noexcept { return state_.mode == sim::RuleMode::remake; }
    void look_at_language() {
        if (language_now_) {
            language_ = language_now_();
        }
    }
    // What the pointer was on last: a preset, a place, a page, a button or a rule.
    using Pointed = std::tuple<std::optional<sim::RulePreset>, std::optional<std::size_t>, std::optional<RulesPage>,
                               std::optional<std::size_t>, std::optional<std::size_t>>;
    Pointed pointed_{};
    // What is under a screen pixel.
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point p) const noexcept;
    [[nodiscard]] std::optional<sim::RulePreset> preset_at(render::Point p) const noexcept;
    [[nodiscard]] std::optional<std::size_t> place_at(render::Point p) const noexcept;
    [[nodiscard]] std::optional<RulesPage> page_at(render::Point p) const noexcept;
    [[nodiscard]] std::optional<std::size_t> middle_button_at(render::Point p) const noexcept;
    [[nodiscard]] bool at_choice() const noexcept {  // something else than a rule is explained
        return state_.at_preset || state_.at_place || state_.at_page || state_.at_button;
    }
    [[nodiscard]] Bilingual galaxy_note() const noexcept;
    // The line of a mod that the option stands on, null when no mod sets it.
    [[nodiscard]] const sim::ModLine* mod_line(const sim::RuleOptionDef& def) const noexcept {
        return by_mods_ ? by_mods_->line_of(def.id) : nullptr;
    }
    [[nodiscard]] std::string mods_note() const;
    // A line with the text that explains it.
    struct Explained {
        std::string_view title{};
        std::string_view text{};
    };
    [[nodiscard]] Explained explained() const;
    [[nodiscard]] bool locked(const sim::RuleOptionDef& def) const noexcept;
    [[nodiscard]] bool idle(const sim::RuleOptionDef& def) const noexcept;  // sim::galaxy_setting_idle
    // The option that is on behind a line: a setting of the galaxy has one for each step. Null = the original's step.
    [[nodiscard]] const sim::RuleOptionDef* chosen_step(const sim::GalaxySetting& setting) const noexcept;
    [[nodiscard]] std::string reading_note() const;
    // The remark behind an option in the list: planned, new since the player's own choice, or (Classic) a correction
    // that changes how the game plays.
    // For a rule with more than two ways and a setting of the galaxy: what is chosen.
    [[nodiscard]] std::string_view tag_of(const sim::RuleOptionDef& def) const;
    [[nodiscard]] static bool listed(const sim::RuleOptionDef& def);  // has a line in the list
    [[nodiscard]] bool switched_on(const sim::RuleOptionDef& def) const;
    [[nodiscard]] bool is_open(std::string_view id) const { return !open_ || open_(id); }
    [[nodiscard]] bool row_is_open(const sim::RuleOptionDef& def) const;  // the row an option stands for
    void draw_choices(NativePainter& painter) const;
    void draw_list(NativePainter& painter) const;
    void draw_explanation(NativePainter& painter) const;  // Classic
    void draw_bottom_line(NativePainter& painter) const;  // Remake, with the notes at the left

    std::vector<const sim::RuleOptionDef*> rows_{};
    std::vector<RulesLine> lines_{};
    ListScroller scroller_;
    ButtonRow buttons_;
    FrameSides sides_;
};

// Layout (screen pixels), shared by the screen and the tests.
// `rows` = rows of the canvas: the list gets the new ones, what is below it and the buttons stay at the bottom.
inline constexpr std::size_t kRulesLinesVisible = 18;        // at 480 rows, in Classic
inline constexpr std::size_t kRulesLinesVisibleRemake = 22;  // the same in the Remake
inline constexpr std::int32_t kRulesTextWidth = 528;         // of the line at the bottom
[[nodiscard]] std::size_t rules_lines_visible(std::int32_t rows, sim::RuleMode mode) noexcept;  // in one column
[[nodiscard]] std::int32_t rules_bottom_line_y(std::int32_t rows) noexcept;                     // of the Remake's line
inline constexpr std::int32_t kRulesLinePitch = 16;
// 0 none, 1 all, 2 recommended, 3 custom. Remake has no "All" (an empty rectangle), the others close up.
// `columns` = those of the canvas; Classic always has 640.
[[nodiscard]] render::Rect rules_preset_rect(std::size_t index, sim::RuleMode mode,
                                             std::int32_t columns = kScreenSize.w) noexcept;
// The places of the player's own below them, Remake only (#1687).
[[nodiscard]] render::Rect rules_place_rect(std::size_t place, std::int32_t columns = kScreenSize.w) noexcept;
// 0 bug fixes, 1 rule changes
[[nodiscard]] render::Rect rules_page_rect(std::size_t index, sim::RuleMode mode,
                                           std::int32_t columns = kScreenSize.w) noexcept;
[[nodiscard]] std::int32_t rules_notes_top() noexcept;  // of the Remake's notes below the pages
// How many columns of entries stand beside each other: two from kRulesTwoColumns on.
inline constexpr std::int32_t kRulesTwoColumns = 942;
[[nodiscard]] std::size_t rules_list_columns(std::int32_t columns) noexcept;
[[nodiscard]] render::Rect rules_line_rect(std::size_t visible_line, render::Size canvas = kScreenSize) noexcept;
// By RulesButton. All stand in the middle 640 columns, where the Galaxy window has them, too (#1690).
[[nodiscard]] render::Rect rules_button_rect(std::size_t index, render::Size canvas = kScreenSize) noexcept;
// the bar with its arrows
[[nodiscard]] render::Rect rules_scroll_rect(render::Size canvas, sim::RuleMode mode) noexcept;

// The text looks of the console windows (the greens of the custom race screen).
[[nodiscard]] TextLook rules_option_look(const formats::Vga6Palette& palette, bool taken, bool pointed);
[[nodiscard]] TextLook rules_dark_look(const formats::Vga6Palette& palette);  // of what cannot be changed
[[nodiscard]] TextLook rules_heading_look(const formats::Vga6Palette& palette);
// Why the space monsters cannot be changed (sim::galaxy_setting_idle), in both windows.
inline constexpr Bilingual kGalaxyIdle{"\"No space monsters\" is on, so this cannot be changed now.",
                                       "\"Keine Weltraummonster\" ist an, darum ist das jetzt nicht änderbar."};

}  // namespace openmoo2::ui
