// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The research dialog (issues #126, #253), Classic presentation (docs/re/research-screen.md, verified pixel for pixel
// against DOSBox captures): the "change current research" box of the galaxy map's research readout, drawn over the map,
// and the dialog that asks for a new project at the start of a turn, beside a scientist of the player's race. Eight
// slots (one per research branch) with the first researchable field of the branch, its remaining cost and its
// selectable apps; the target field and app are highlighted; hovering a slot shows the outline and the bracket of the
// current line. A click on a branch header opens the branch's field list (ui/research_list.hpp). Texts come from the
// player's data with the original's fonts. The pick sends the ChooseResearch command through the handler the app
// installs (#184).
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/research_advisor.hpp"
#include "openmoo2/ui/research_help.hpp"
#include "openmoo2/ui/research_list.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Positions of the box (640x480 screen pixels, the original's coordinates).
inline constexpr render::Point kResearchBoxAt{80, 0};
inline constexpr render::Point kResearchCancelAt{269, 452};
inline constexpr render::Rect kResearchCancelRect{269, 452, 92, 19};
// Slot origins by screen position 0..7; the header picture sits at +6 in x.
inline constexpr std::array<render::Point, sim::kResearchColumns> kResearchSlotOrigin{
    {{95, 30}, {322, 31}, {95, 135}, {322, 135}, {95, 240}, {322, 240}, {95, 347}, {322, 347}}};
// The same of the dialog's two forms: the advisor dialog stands further right.
[[nodiscard]] constexpr render::Point research_slot_origin(ResearchMode mode, std::size_t slot) noexcept {
    const render::Point o = kResearchSlotOrigin[slot];
    return {o.x + research_dialog_x(mode) - kResearchBoxAt.x, o.y};
}
inline constexpr std::int32_t kResearchHeaderDx = 6;
inline constexpr std::int32_t kResearchTitleDy = 21;
inline constexpr std::int32_t kResearchCostRight = 212;   // right edge of the cost text, relative to the slot x
inline constexpr std::int32_t kResearchChanceLeft = 126;  // the dark field begins at 121 to 124 (#703)
inline constexpr std::int32_t kResearchCostDy = 2;
inline constexpr std::int32_t kResearchLineDx = 10;
inline constexpr std::int32_t kResearchLineDy = 40;
inline constexpr std::int32_t kResearchLinePitch = 15;
inline constexpr std::size_t kResearchTitleFont = 4;
inline constexpr std::size_t kResearchTextFont = 3;
inline constexpr std::int32_t kResearchTitleWidth = 218;  // longer texts are squeezed (render::squeezed_style)
inline constexpr std::int32_t kResearchLineWidth = 208;

// One application line of a slot.
struct ResearchLineArt {
    std::string text{};
    bool bright = false;
};

// One of the eight research slots as shown.
struct ResearchSlotArt {
    bool present = false;
    bool target = false;
    bool all_lines = false;  // the hover bracket goes to every line
    std::string title{};
    std::string cost{};  // "<remaining> <unit>"
    std::vector<ResearchLineArt> lines{};
};

// Everything the box draws, loaded once.
struct ResearchBoxArt {
    std::optional<formats::PalettePart> palette{};  // the background's: colours 224..239, advisor 240..255
    std::shared_ptr<const render::Sprite> background{};
    // Plain and pressed.
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, sim::kResearchColumns> headers{};
    std::array<std::shared_ptr<const render::Sprite>, 2> cancel{};  // the advisor dialog has none
    ResearchListPictures list_pictures{};
    std::array<ResearchListArt, sim::kResearchColumns> lists{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::array<ResearchSlotArt, sim::kResearchColumns> slots{};
    std::shared_ptr<const ResearchHelpArt> help{};        // null = the player's data has no help
    std::shared_ptr<const ResearchAdvisorArt> advisor{};  // the advisor dialog; null = the box over the map
    [[nodiscard]] ResearchMode mode() const noexcept { return advisor ? ResearchMode::advisor : ResearchMode::box; }
};

// The unit after the cost number by language number (0 English .. 4 Italian): the original keeps it in its EXE, not in
// a data archive (docs/re/research-screen.md section 3).
[[nodiscard]] std::string_view research_unit_text(unsigned language) noexcept;
// The Roman numeral the box appends to a repeatable field's line: counters 1..20 only, "" otherwise.
[[nodiscard]] std::string_view research_roman_numeral(std::uint32_t counter) noexcept;

// Loads pictures, fonts and texts for `view`. Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const ResearchBoxArt>, std::string> load_research_box_art(
    Assets& assets, const sim::ResearchBoxView& view, std::shared_ptr<const ResearchAdvisorArt> advisor = nullptr);

// What changes while the box is open: the hovered slot, its current line per slot, the pulse of the highlight, the
// pressed button and the open field list.
struct ResearchBoxState {
    std::optional<std::size_t> slot{};                      // hovered slot (screen position)
    std::array<std::size_t, sim::kResearchColumns> line{};  // current line of every slot
    std::uint32_t frame = 0;                                // screen clock ticks, drives the pulse
    bool marks = true;  // the brackets of the highlighted slot; the blink of a picked one has none
    bool cancel_pressed = false;
    std::optional<std::size_t> header_pressed{};  // stays so while the header's list is open
    std::optional<ResearchListState> list{};
};

// The slot box (the outline rectangle) of a slot origin, and the line of a slot with `lines` lines that answers the
// pointer at a place inside the box: the last one wherever there is no line.
[[nodiscard]] render::Rect research_slot_box(render::Point origin) noexcept;
[[nodiscard]] std::size_t research_line_at(render::Point origin, std::size_t lines, render::Point at) noexcept;
// The 6-bit colour of the pulsing highlight at screen clock tick `frame`: eight steps of two timer ticks (0.11 s).
[[nodiscard]] formats::Vga6 research_pulse(std::uint32_t frame) noexcept;

// Draws the box over whatever is on the surface (the screen below): palette part, background, headers, texts, cancel
// button, for the hovered slot the highlight, and the open list. The advisor dialog paints the whole screen.
void draw_research_box(Surface& surface, const ResearchBoxArt& art, const ResearchBoxState& state);

// Expected turns of the projects by slot; nullopt = no figure (no research at all).
using ResearchTurns = std::array<std::optional<int>, sim::kResearchColumns>;

// Percent that a project is finished at the end of this turn, by slot; nullopt = an empty slot.
using ResearchChances = std::array<std::optional<int>, sim::kResearchColumns>;

// The research choice: eight slots, their lists and the pick.
class ResearchBoxScreen final : public Screen {
public:
    // Called with the slot's field and the chosen app when a slot was clicked and has blinked; returns the transition
    // (the app pops the box). Without a handler a click on a slot does nothing (read-only game).
    using PickHandler = std::function<Transition(std::uint8_t field, std::uint16_t app)>;
    ResearchBoxScreen(std::shared_ptr<const ResearchBoxArt> art, sim::ResearchBoxView view);

    [[nodiscard]] std::string_view name() const noexcept override {
        return advisor() ? "research-advisor" : "research-box";
    }
    [[nodiscard]] ScreenHelp help() const override { return advisor() ? help::research_advisor() : help::research(); }
    [[nodiscard]] bool opaque() const noexcept override { return advisor(); }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    // Escape and the CANCEL button close the box (the advisor dialog wants an answer); moving over a slot highlights
    // it; a left click on a slot picks its current line, one on a header opens the branch's field list;
    // a right click on a line of either opens the help of its technology.
    Transition handle(const InputEvent& event) override;
    // Classic: what is held is drawn here and changes with the pointer; it acts at the release.
    [[nodiscard]] PressUse press_use(render::Point /*at*/, MouseButton button) const override {
        return button == MouseButton::left ? PressUse::own : PressUse::waits;
    }
    void press_lost() override;
    // The advisor wants an answer and takes it at once; the box can be left and opened again.
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        // A list that closes is over with the click that closes it, so nothing changes by itself (#2479).
        return advisor() ? std::optional<std::int64_t>{state_.list && list_close_ticks_ == 0 ? 1 : 0} : std::nullopt;
    }
    Transition tick() override;
    // Classic: a key pressed while the picked line blinks or the list closes counts afterwards, in the window that is
    // open then (#2603).
    [[nodiscard]] bool only_works() const override { return pick_ticks_ > 0 || list_close_ticks_ > 0; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    // The lines that can be chosen, the heads of the columns, CANCEL; with an open list its two arrows.
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;

    void set_pick_handler(PickHandler handler) { pick_ = std::move(handler); }
    // The overlay `research_turns` (Modern comfort setting, read at every drawing; null = none).
    void set_overlays(const OverlaySettings* settings, const ResearchTurns& turns, Language language) {
        overlays_ = settings;
        turns_ = turns;
        language_ = language;
    }
    // The chance of a breakthrough beside the points (Remake's comfort `research_chance`, read at every drawing, #703).
    void set_chances(const bool* shown, const ResearchChances& chances) {
        chances_shown_ = shown;
        chances_ = chances;
    }
    [[nodiscard]] const ResearchBoxState& state() const noexcept { return state_; }

private:
    // The place the letters of a line fill, for the guide (#2501); empty without the fonts.
    [[nodiscard]] render::Rect line_words(std::size_t slot, std::size_t line) const;
    [[nodiscard]] bool advisor() const noexcept { return art_ && art_->advisor; }
    [[nodiscard]] ResearchMode mode() const noexcept { return advisor() ? ResearchMode::advisor : ResearchMode::box; }
    [[nodiscard]] std::optional<std::size_t> header_at(render::Point at) const noexcept;
    void hover(render::Point at) noexcept;
    void let_go() noexcept;  // nothing is held any more, the list or the box stays
    void press(render::Point at) noexcept;
    Transition release(render::Point at);
    void press_list(render::Point at) noexcept;
    Transition open_help(render::Point at);
    void release_list(render::Point at) noexcept;
    void close_list() noexcept;

    std::shared_ptr<const ResearchBoxArt> art_;
    sim::ResearchBoxView view_;
    ResearchBoxState state_{};
    render::Point pointer_{-1, -1};
    std::int32_t pick_ticks_ = 0;  // > 0: the picked slot blinks
    std::size_t picked_ = 0;
    bool left_down_ = false;
    bool pick_armed_ = false;  // the button went down on a line; letting it go picks
    bool half_tick_ = false;
    std::int32_t list_close_ticks_ = 0;       // > 0: the list shows RETURN pressed and closes
    bool list_outside_ = false;               // the mouse button went down on nothing
    std::optional<std::size_t> head_mark_{};  // where the mark stood when the list opened (field_mark.hpp)
    PickHandler pick_{};
    const OverlaySettings* overlays_ = nullptr;
    ResearchTurns turns_{};
    const bool* chances_shown_ = nullptr;
    ResearchChances chances_{};
    LiveLanguage language_{};
};

}  // namespace openmoo2::ui
