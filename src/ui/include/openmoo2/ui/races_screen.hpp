// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The diplomacy screen (the original's "race relations" screen of the RACES button), read-only (issue #186, milestone
// M8), Classic presentation: what the original draws, in its order (docs/re/diplomacy-screen.md): per listed empire a
// panel with its portrait in the empire's colour, the mood slider, the treaty lines, the viewer's spies at it and the
// spy mode strip, the viewer's spy values at the bottom right and the buttons. AUDIENCE, REPORT, DECLARE WAR, IGNORE
// and the spy modes work through the handlers the app installs (#188 to #190).
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/races_screen_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/wide_races.hpp"

namespace openmoo2::ui {

// The player's own texts the screen prints (BILLTEXT.LBX messages, six languages interleaved; the numbers are in
// docs/re/diplomacy-screen.md "Texts").
struct RacesTexts {
    std::array<std::string, 17> moods{};    // message 0x21 .. 0x31
    std::string ignored{};                  // 0x32
    std::string no_contact{};               // 0x33, with the diamond marks (control bytes) of the data
    std::string spy{};                      // 0x34
    std::string agent{};                    // 0x35
    std::string research{};                 // 0x39
    std::string trade{};                    // 0x3A
    std::string giving{};                   // 0x3B, with the number code 0x82
    std::string receiving{};                // 0x3C
    std::array<std::string, 6> treaties{};  // the treaty words (H strings of the treaty line)
};

// Pictures and texts of the races screen.
struct RacesArt {
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the mouse pointer in this screen's colours
    std::optional<formats::PalettePart> palette{};
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::shared_ptr<const render::Sprite> background{};                 // RACES.LBX 0
    std::shared_ptr<const render::Sprite> mood_bar{};                   // 3
    std::shared_ptr<const render::Sprite> mood_knob{};                  // 2
    std::shared_ptr<const render::Sprite> cross{};                      // 31
    std::array<std::shared_ptr<const render::Sprite>, 14> portraits{};  // 32 + race
    std::array<std::shared_ptr<const render::Sprite>, 14> spy_icons{};  // 46 + race
    std::array<std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 3>, 7>
        mode_buttons{};  // [panel][mode][normal, chosen]
    // The chosen frames of the four buttons at the bottom right (RACES.LBX 8, 7, 60, 6: AUDIENCE, REPORT, DECLARE WAR,
    // IGNORE); the normal frames are part of the background.
    std::array<std::shared_ptr<const render::Sprite>, 4> chosen_buttons{};
    std::shared_ptr<const render::Sprite> return_pressed{};  // 9, second frame
    std::shared_ptr<const render::Sprite> carry_mark{};      // 1: takes the pointer's place while spies are carried
    std::shared_ptr<const render::Sprite> who{};  // 5, 61, 62, 63 by language: the pointer while a button is lit
    // More than seven listed empires: the buttons that turn the page, put together from the REPORT button and its place
    // in the background. [back, on][RacesPageLook]; null when the pictures are not there.
    std::array<std::array<std::shared_ptr<const render::Sprite>, 3>, 2> page_buttons{};
    std::shared_ptr<const render::FontSet> fonts{};
    RacesTexts texts{};
    unsigned language = 0;
};

[[nodiscard]] Expected<std::shared_ptr<const RacesArt>, std::string> load_races_art(Assets& assets);

// The treaty text of a panel (docs/re/diplomacy-screen.md "Treaty text"): the treaty word in capitals, then on their
// own lines the research treaty, the trade treaty and the tribute; "no treaty" when nothing applies. A line break comes
// before every part but the treaty word, so a missing word leaves an empty first line. `language`: 0 English, 1 German,
// 4 Italian change the units.
[[nodiscard]] std::string races_treaty_text(const RacesTexts& texts, const sim::RaceRow& row, unsigned language);

// What changes while the screen is open (presentation state, not simulation).
// How a page button looks: ready, held, no further page in its direction.
enum class RacesPageLook : std::uint8_t { ready, held, end };

// The button chosen at the bottom right: a click on a portrait then acts on that empire (docs/re/diplomacy-screen.md).
enum class RacesMode : std::uint8_t { none, audience, report, declare_war, ignore };

// Spies on the pointer: taken from an empire's row or from those at home (the viewer's own number), where they still
// belong until they are put down somewhere else.
struct CarriedSpies {
    std::uint8_t from = 0;
    std::uint8_t count = 0;
};

// What the screen shows besides the view: mode, pointed panel, places.
struct RacesState {
    std::optional<CarriedSpies> carried{};
    render::Point pointer{-1, -1};
    int pointer_size = 100;   // of the question a lit button hangs there, in percent of its 24 dots
    int pulse = 0;            // step of the colour of the frames that follow the pointer
    std::int32_t hover = -1;  // the panel under the pointer, -1 none
    std::size_t page = 0;     // of the listed empires, seven on each
    bool spy_points = false;  // fix.ui.spy_points: "+49" for the viewer's spy values, the original writes "49%"
    RacesMode mode = RacesMode::none;
    // A canvas larger than 640x480: where the parts stand, and the background in that size.
    RacesPlaces places{};
    std::shared_ptr<const render::Sprite> wide_background{};
};

inline constexpr render::Point kRacesReturnAt{535, 433};  // the RETURN button, 73 x 18 (the original's mouse field)
// The bottom right buttons (their pictures' rectangles) in the order of RacesMode without `none`.
inline constexpr std::array<render::Rect, 4> kRacesButtons{
    render::Rect{334, 423, 87, 17}, render::Rect{429, 423, 87, 17}, render::Rect{334, 444, 88, 17},
    render::Rect{429, 444, 87, 17}};
// The portrait picture of panel k (76 x 88).
[[nodiscard]] render::Rect races_portrait_rect(std::size_t panel, const RacesPlaces& places = {}) noexcept;
// The whole field of panel k: portrait, mood bar, treaty text and spy strip.
[[nodiscard]] render::Rect races_field_rect(std::size_t panel, const RacesPlaces& places = {}) noexcept;

// The rows of spy icons: the panels' and the one of the spies at home. `places`: where the icons stand; `fields`: what
// takes a click, a little larger (the original's mouse fields). With more than one page the page buttons take the right
// end of the row at home.
inline constexpr std::size_t kHomeRow = sim::kRacePanels;
[[nodiscard]] render::Rect races_spy_row(std::size_t row, const RacesPlaces& places = {}, bool pages = false) noexcept;
[[nodiscard]] render::Rect races_spy_field(std::size_t row, const RacesPlaces& places = {},
                                           bool pages = false) noexcept;
// The distance of two icons when `count` stand in `width` pixels, and how many a click at column `x` takes: the icon
// there and all to its right.
[[nodiscard]] std::int32_t spy_icon_step(std::int32_t width, std::int32_t count) noexcept;
[[nodiscard]] std::int32_t spies_from(const render::Rect& row, std::int32_t count, std::int32_t x) noexcept;
// While one of the four buttons is lit an empire's panel is one field, from the edge to the middle of the screen: it
// lies over the spy buttons and the icons, which take no click then.
[[nodiscard]] render::Rect races_lit_field(std::size_t panel, const RacesPlaces& places = {}) noexcept;
// The frames' colour: twelve steps, one a pass of the original's loop.
inline constexpr int kRacesPulseSteps = 12;
[[nodiscard]] formats::Vga6 races_pulse(int step) noexcept;

// The pages of a list of empires (one also when it is empty) and the places of the two buttons that turn them (0 back,
// 1 on). A list with one page has no buttons, so up to 8 empires the screen is the original's.
[[nodiscard]] std::size_t races_pages(std::size_t rows) noexcept;
[[nodiscard]] render::Rect races_page_button(std::size_t direction, const RacesPlaces& places = {}) noexcept;

void draw_races(Surface& surface, const RacesArt& art, const sim::RacesView& view, const RacesState& state);

// The races screen: one panel per met empire, spy orders and the four actions.
class RacesScreen final : public Screen {
public:
    RacesScreen(sim::RacesView view, std::shared_ptr<const RacesArt> art);

    [[nodiscard]] std::string_view name() const noexcept override { return "races"; }
    [[nodiscard]] ScreenHelp help() const override;
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kRacesLargest; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override { mode_held_ = mode_spent_ = false; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return original_letters(key, "ardi");
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const override;
    // Spies and spy buttons of the empires, or their panels while a button is lit; the buttons at the bottom.
    [[nodiscard]] MarkFields mark_fields() const override;
    // Spies carried on the pointer, or a spy mode held: it is ordered for each mode the pointer crosses.
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override {
        return state_.carried.has_value() || mode_held_ || mode_spent_;
    }
    void draw(Surface& surface) override;
    void draw_over_held(Surface& surface) override;
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;

    [[nodiscard]] const RacesState& state() const noexcept { return state_; }
    [[nodiscard]] bool carrying() const noexcept { return state_.carried.has_value(); }  // spies on the pointer
    [[nodiscard]] const sim::RacesView& view() const noexcept { return view_; }

    // A portrait click in the AUDIENCE / REPORT mode opens the scene of that listed empire (row of the view); the app
    // supplies the screens. No handler: the click does nothing.
    using EmpireHandler = std::function<Transition(const sim::RaceRow&)>;
    void set_audience_handler(EmpireHandler handler) { audience_handler_ = std::move(handler); }
    void set_report_handler(EmpireHandler handler) { report_handler_ = std::move(handler); }
    // A portrait click in the DECLARE WAR / IGNORE mode (the app asks for the confirmation and sends the command).
    void set_war_handler(EmpireHandler handler) { war_handler_ = std::move(handler); }
    void set_ignore_handler(EmpireHandler handler) { ignore_handler_ = std::move(handler); }
    void set_spy_points(bool on) noexcept { state_.spy_points = on; }
    // Polled every tick: the view after a command changed the game (nothing when it did not change).
    using Refresh = std::function<std::optional<sim::RacesView>()>;
    void set_refresh(Refresh refresh) { refresh_ = std::move(refresh); }
    // The three spy buttons of a panel and the screen's other mouse fields stay with the original's layout; a click on
    // a spy mode button of a listed empire goes to this handler (empire, mode 0..2); false when the game refuses.
    using SpyModeHandler = std::function<bool(std::uint8_t empire, std::uint8_t mode)>;
    void set_spy_mode_handler(SpyModeHandler handler) { spy_handler_ = std::move(handler); }
    // Spies put down in another row go there: from, to (empires, the viewer's own number = at home) and how many; false
    // when the game refuses. No handler: the icons only show how many there are.
    using SpiesHandler = std::function<bool(std::uint8_t from, std::uint8_t to, std::uint8_t count)>;
    void set_spies_handler(SpiesHandler handler) { spies_handler_ = std::move(handler); }
    Transition tick() override;

protected:
    void canvas_changed() override;

private:
    // The listed empire in a panel of the page, null for an empty panel.
    [[nodiscard]] sim::RaceRow* shown(std::size_t panel);
    [[nodiscard]] const sim::RaceRow* shown(std::size_t panel) const;
    void turn_page(bool on);
    bool choose_spy_mode(render::Point at);
    bool click_spies(render::Point at);
    void drop_spies(std::uint8_t to);
    void put_spies_back();
    void press_button(std::size_t b);  // of kRacesButtons
    bool mode_held_ = false;           // the left button went down on a spy mode button
    bool mode_spent_ = false;          // the same press after a turned page: orders and clicks nothing more
    // Empire and mode the game refused while the button is held: not asked again at every move of the pointer.
    std::optional<std::pair<std::uint8_t, std::uint8_t>> refused_mode_{};
    sim::RacesView view_;
    std::shared_ptr<const RacesArt> art_;
    RacesState state_{};
    EmpireHandler audience_handler_{};
    EmpireHandler report_handler_{};
    EmpireHandler war_handler_{};
    EmpireHandler ignore_handler_{};
    Refresh refresh_{};
    SpyModeHandler spy_handler_{};
    SpiesHandler spies_handler_{};
    PassClock pulse_clock_{PassClock::kHalfTimerPasses};
};

}  // namespace openmoo2::ui
