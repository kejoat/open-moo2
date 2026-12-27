// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Rules window of the new-game flow (issues #156, #165, docs/design/rule-options.md, docs/design/ui-screens.md
// "Remake-only screens"): presets, a "Bug fixes" page, a "Rule changes" page (Remake only) and an explanation per
// option. In the Remake the list has the whole height and one line below it says what the rule under the pointer does
// (S150); the whole explanation is a help box (right click or E). The window looks the same before a game and in one.
// It uses the whole width of the canvas (#1448): the presets at the left edge, the list up to the right one, in two
// columns where both have room.
// Classic keeps the shorter list with the explanation below it. Rules are chosen here before a game starts; in a
// running game of the Remake those that do no harm can be changed here, too (#1094). The original has no such screen;
// it is drawn like the custom race screen, which belongs to the same steps (#233, ui/native_look.hpp).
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
#include "openmoo2/sim/new_game.hpp"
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
    std::optional<RulesPage> at_page{};          // the same for a page
    std::string note{};                          // why a click did nothing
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

// The rules window before a new game: presets, bug fixes and rule changes.
class RulesScreen final : public Screen {
public:
    using Accept = std::function<Transition(const std::vector<std::string>&)>;
    // `registry` must outlive the screen (the built-in one is static). `initial` is validated by the caller. Without
    // `art` (no game data) the screen works but draws nothing.
    RulesScreen(std::shared_ptr<const ConsoleArt> art, std::span<const sim::RuleOptionDef> registry, sim::RuleMode mode,
                std::vector<std::string> initial, Accept accept, Language language = Language::english);
    [[nodiscard]] std::string_view name() const noexcept override { return "rules"; }
    // The line Space changes.
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override { return state_.cursor; }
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
        return !preset_at(at) && !page_at(at) && !row_at(at);  // on one of these: its help box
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
    // with more than two ways (sim::RuleChoice) stands there once, by its first option.
    [[nodiscard]] const std::vector<const sim::RuleOptionDef*>& page_rows() const noexcept { return rows_; }
    // The line shown at `visible_line`, or null below the end of the list. With two columns the second one goes on
    // counting below the first; a heading that would end the first column stands on top of the second instead, and its
    // place stays empty.
    [[nodiscard]] const RulesLine* line_at(std::size_t visible_line) const noexcept;
    void set_preset(sim::RulePreset preset);
    void toggle(const sim::RuleOptionDef& def);
    void show_page(RulesPage page);
    // Remake, new game only: a third button (key G) opens the window of the generator's stepped settings (#169).
    void offer_galaxy_settings();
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
    void set_newer(std::vector<std::string> ids) { newer_ = std::move(ids); }
    [[nodiscard]] std::string newer_note() const;
    // The mods whose numbers the new game begins with (#158): a note at the left names them; empty = none.
    void set_mods(std::string names) { mods_ = std::move(names); }
    [[nodiscard]] Language language() const noexcept { return language_; }
    // The language of our windows as it is now: F10 leads to the page that changes it while this window is open.
    void follow_language(std::function<Language()> now) { language_now_ = std::move(now); }
    // As GalaxySettingsScreen::follow_dimensions, for the window opened from here.
    void follow_dimensions(sim::DimensionsOf of) { dimensions_ = std::move(of); }
    void no_council() { council_ = false; }  // as GalaxySettingsScreen::no_council
    // Before a campaign (#994): which rules the player may switch. The others stand as they are and say who has set
    // them; a preset changes the open ones only. The list begins at the first open one when there are few.
    void set_open(std::function<bool(std::string_view id)> open);

protected:
    void canvas_changed() override;

private:
    Transition click(render::Point p);
    Transition key(const InputEvent& event);
    Transition help_at(render::Point p) const;
    Transition open_help() const;  // about what is pointed at
    Transition accept() const;
    Transition open_galaxy_settings();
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
    // What the pointer was on last: a preset, a page or a rule.
    using Pointed = std::tuple<std::optional<sim::RulePreset>, std::optional<RulesPage>, std::optional<std::size_t>>;
    Pointed pointed_{};
    // What is under a screen pixel.
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point p) const noexcept;
    [[nodiscard]] std::optional<sim::RulePreset> preset_at(render::Point p) const noexcept;
    [[nodiscard]] std::optional<RulesPage> page_at(render::Point p) const noexcept;
    // A line with the text that explains it.
    struct Explained {
        std::string_view title{};
        std::string_view text{};
    };
    [[nodiscard]] Explained explained() const;
    [[nodiscard]] bool locked(const sim::RuleOptionDef& def) const noexcept;
    [[nodiscard]] std::string reading_note() const;
    // The remark behind an option in the list: planned, new since the player's own choice, or (Classic) a correction
    // that changes how the game plays.
    // For a rule with more than two ways: the way that is chosen.
    [[nodiscard]] std::string_view tag_of(const sim::RuleOptionDef& def) const;
    // Has a line in the list: an ordinary option, or the wide galaxy of before in a game that has it (#1430).
    [[nodiscard]] bool listed(const sim::RuleOptionDef& def) const;
    [[nodiscard]] bool switched_on(const sim::RuleOptionDef& def) const;
    [[nodiscard]] bool is_open(std::string_view id) const { return !open_ || open_(id); }
    void draw_choices(NativePainter& painter) const;
    void draw_list(NativePainter& painter) const;
    void draw_explanation(NativePainter& painter) const;  // Classic
    void draw_bottom_line(NativePainter& painter) const;  // Remake, with the notes at the left

    std::shared_ptr<const ConsoleArt> art_;
    std::span<const sim::RuleOptionDef> registry_;
    Accept accept_;
    LiveLanguage language_{};  // unless language_now_ says it
    std::function<Language()> language_now_{};
    sim::DimensionsOf dimensions_{};
    bool council_ = true;
    RulesState state_{};
    std::vector<std::string> newer_{};
    std::string mods_{};
    std::vector<const sim::RuleOptionDef*> rows_{};
    std::vector<RulesLine> lines_{};
    ListScroller scroller_;
    ButtonRow buttons_;
    FrameSides sides_;
    bool galaxy_offered_ = false;
    std::function<bool(std::string_view)> open_{};  // unset = every rule
    bool few_open_ = false;                         // most are set by a campaign: the open ones have a remark
    RulesUse use_ = RulesUse::new_game;
    sim::MarkOf mark_ = sim::running_mark;
    std::function<bool()> done_{};
    Bilingual why_reading_{};
    std::shared_ptr<sim::EmpireRoom> room_{};  // a new game of the Remake only
    std::uint8_t size_ = 0;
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
// 0 bug fixes, 1 rule changes
[[nodiscard]] render::Rect rules_page_rect(std::size_t index, std::int32_t columns = kScreenSize.w) noexcept;
// How many columns of entries stand beside each other: two from kRulesTwoColumns on.
inline constexpr std::int32_t kRulesTwoColumns = 942;
[[nodiscard]] std::size_t rules_list_columns(std::int32_t columns) noexcept;
[[nodiscard]] render::Rect rules_line_rect(std::size_t visible_line, render::Size canvas = kScreenSize) noexcept;
// 0 back, 1 accept
[[nodiscard]] render::Rect rules_button_rect(std::size_t index, render::Size canvas = kScreenSize) noexcept;
// the bar with its arrows
[[nodiscard]] render::Rect rules_scroll_rect(render::Size canvas, sim::RuleMode mode) noexcept;
// the button of the galaxy settings
[[nodiscard]] render::Rect rules_galaxy_rect(render::Size canvas = kScreenSize) noexcept;

// The text looks of the console windows (the greens of the custom race screen).
[[nodiscard]] TextLook rules_option_look(const formats::Vga6Palette& palette, bool taken, bool pointed);
[[nodiscard]] TextLook rules_heading_look(const formats::Vga6Palette& palette);

}  // namespace openmoo2::ui
