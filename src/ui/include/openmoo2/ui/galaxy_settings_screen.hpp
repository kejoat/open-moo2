// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake's window for the stepped settings of the map generator (issue #169,
// docs/design/map-generator-options.md). It and the Rules window are two views of one choice (#1690): the button Rules
// leads there with everything that was changed, Accept and Cancel count for both. One row per setting with its
// name and the chosen step between two arrows at the right (#1693 to #1698); the choice is a list of rule option ids.
// Drawn like the Rules window (the console look, ui/native_look.hpp).
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/mod_switches.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Remake: galaxy settings of a new game.
class GalaxySettingsScreen final : public Screen {
public:
    // Gets the whole list of enabled ids (the ones that are no galaxy setting unchanged).
    using Accept = std::function<Transition(const std::vector<std::string>&)>;
    GalaxySettingsScreen(std::shared_ptr<const ConsoleArt> art, std::vector<std::string> enabled, Accept accept,
                         Language language = Language::english);
    [[nodiscard]] std::string_view name() const noexcept override { return "galaxy-settings"; }
    // The line Space changes.
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override { return cursor_; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override { buttons_.let_go(); }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] MarkFields mark_fields() const override;  // the line its keys stand on
    void draw(Surface& surface) override;
    // As the Rules window it draws on the whole canvas: the rows go from edge to edge of the frame (#2464).
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }
    [[nodiscard]] FrameRows frame_rows() const noexcept override { return {.all = true}; }
    [[nodiscard]] const std::vector<std::string>& enabled() const noexcept { return enabled_; }
    [[nodiscard]] std::size_t cursor() const noexcept { return cursor_; }
    void set_step(std::size_t setting, std::size_t step);  // nothing while the setting is idle
    void reset();                                          // every setting as in the original
    // A new game (#647): one more row, the number of empires, whose end follows the settings above it. `size` = the
    // galaxy's; ACCEPT hands the number to `keep` first.
    void offer_empires(const sim::EmpireRoom& room, std::uint8_t size,
                       std::function<void(const sim::EmpireRoom&)> keep);
    [[nodiscard]] const std::optional<sim::EmpireRoom>& empires() const noexcept { return room_; }
    // The button Rules (key R): `rules` gets the enabled ids and gives the Rules window, which takes the place of this
    // one. `leave_word` = what the left button says there. `changed` hears of every change at once. Without it the
    // button is dark.
    void offer_rules(Accept rules, Bilingual leave_word,
                     std::function<void(const std::vector<std::string>&)> changed = {});
    // As RulesScreen::follow_language.
    void follow_language(std::function<Language()> now) { language_now_ = std::move(now); }
    [[nodiscard]] Language language() const noexcept { return language_; }
    // How large the galaxy gets with the tables of the game (#1430); without it the window names no number of stars.
    void follow_dimensions(sim::DimensionsOf of) { dimensions_ = std::move(of); }
    // Before a campaign: which steps may be chosen, by their ids (RulesScreen::set_open). The others are stepped over.
    void set_open(std::function<bool(std::string_view id)> open) { open_ = std::move(open); }
    // The switches mods set (RulesScreen::set_mod_switches): the text of a setting says who has set it, and Original
    // lays them over the original's values; `reset` hears of it, for the player's own choice below them.
    void set_mod_switches(std::shared_ptr<const sim::ModSwitches> by_mods,
                          std::function<void(const std::vector<std::string>&)> reset = {}) {
        by_mods_ = std::move(by_mods);
        was_reset_ = std::move(reset);
    }
    // `look` is called while this window is on top and gives it other mods by take_mods() (F10 leads to them).
    void follow_mods(std::function<void(GalaxySettingsScreen&)> look) { look_at_mods_ = std::move(look); }
    void take_mods(std::vector<std::string> enabled, std::shared_ptr<const sim::ModSwitches> by_mods,
                   sim::DimensionsOf dimensions);
    Transition tick() override;
    // Before the text about a setting that is as a mod wants it: who has set it. Empty = nobody.
    [[nodiscard]] std::string mod_note() const;
    // The number of stars: "110 stars", or of all four sizes where none is chosen yet (the settings).
    [[nodiscard]] std::string stars_words() const;
    // Behind the text about the shape: what a 32:9 galaxy is like. Empty = nothing.
    [[nodiscard]] std::string shape_note() const;
    // Behind the texts about the stars and the shape: that the galaxy cannot hold as many stars as the settings ask
    // for.
    [[nodiscard]] std::string full_note() const;
    // Behind the same two texts: how many settled stars the council waits for (#1430). Empty after no_council().
    [[nodiscard]] std::string council_note() const;
    // The new game is one of several people at one computer, where no council meets.
    void no_council() { council_ = false; }

protected:
    void canvas_changed() override;

private:
    [[nodiscard]] render::Size place() const noexcept { return {canvas_width(), canvas_height()}; }
    struct Place {
        std::size_t setting = 0;
        int by = 0;  // one step on or back; 0 = the next one, after the last the first
    };
    void step_by(std::size_t setting, int by);
    void next_step(std::size_t setting);
    [[nodiscard]] bool goes_on(std::size_t setting, std::size_t direction) const;
    [[nodiscard]] std::optional<Place> place_at(render::Point p) const;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point p) const noexcept;
    Transition answer(const InputEvent& event);
    Transition key(const InputEvent& event);
    Transition help_at(std::size_t setting) const;
    Transition done() const;
    Transition to_rules() const;
    void step_empires(int by);
    void look_at_language() {
        if (language_now_) {
            language_ = language_now_();
        }
    }
    void fit_empires();  // after a change of the galaxy
    [[nodiscard]] std::size_t rows() const noexcept;
    [[nodiscard]] std::vector<sim::GalaxyDimensions> galaxies() const;  // of the chosen size, or of all four
    void draw_value(NativePainter& painter, const TextLook& look, std::size_t row, std::int32_t from,
                    std::string_view value) const;
    void draw_setting(NativePainter& painter, std::size_t row) const;
    void draw_empires(NativePainter& painter) const;

    std::shared_ptr<const ConsoleArt> art_;
    std::vector<std::string> enabled_;
    Accept accept_;
    LiveLanguage language_{};  // unless language_now_ says it
    std::function<Language()> language_now_{};
    sim::DimensionsOf dimensions_{};
    std::function<bool(std::string_view)> open_{};       // unset = every step
    std::shared_ptr<const sim::ModSwitches> by_mods_{};  // null = no mod sets a switch
    std::function<void(const std::vector<std::string>&)> was_reset_{};
    std::function<void(GalaxySettingsScreen&)> look_at_mods_{};
    std::size_t cursor_ = 0;  // the setting that is explained
    ButtonRow buttons_;       // left, original, accept, rules; with the number of empires its two arrows
    FrameSides sides_;
    std::optional<sim::EmpireRoom> room_{};
    std::uint8_t size_ = 0;  // with room_
    bool council_ = true;
    std::function<void(const sim::EmpireRoom&)> keep_{};
    Accept rules_{};
    Bilingual leave_word_{};
    std::function<void(const std::vector<std::string>&)> changed_{};
};

// Layout (pixels of the canvas), shared by the screen and the tests. The rows take the whole width and stand in the
// middle of the height, the buttons where the Rules window has them.
[[nodiscard]] render::Rect galaxy_row_rect(std::size_t setting, render::Size canvas = kScreenSize) noexcept;
// 0 back, 1 on
[[nodiscard]] render::Rect galaxy_row_arrow_rect(std::size_t setting, std::size_t index,
                                                 render::Size canvas = kScreenSize) noexcept;
[[nodiscard]] render::Rect galaxy_value_rect(std::size_t setting,
                                             render::Size canvas = kScreenSize) noexcept;  // between them
// 0 left, 1 original, 2 accept, 3 rules
[[nodiscard]] render::Rect galaxy_button_rect(std::size_t index, render::Size canvas = kScreenSize) noexcept;
// The arrows of the number of empires: 0 fewer, 1 more. Its row is the one after the last setting.
[[nodiscard]] render::Rect galaxy_arrow_rect(std::size_t index, render::Size canvas = kScreenSize) noexcept;
// The text below the rows, from its heading on.
[[nodiscard]] render::Rect galaxy_help_rect(render::Size canvas = kScreenSize) noexcept;

}  // namespace openmoo2::ui
