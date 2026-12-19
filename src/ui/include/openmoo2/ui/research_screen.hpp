// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The research screen, read-only (issue #126, milestone M3): the "change current research" box of the galaxy map's
// research readout, Classic presentation, drawn over the map (docs/re/research-screen.md, verified pixel for pixel
// against DOSBox captures 2026-12-15). Eight slots (one per research branch) with the first researchable field of the
// branch, its remaining cost and its selectable apps; the target field and app are highlighted; hovering a slot shows
// the outline and the bracket of the current line. Texts come from the player's data with the original's fonts.
// The pick sends the ChooseResearch command through the handler the app installs (#184). The advisor dialog of a turn
// (#257) is the same box 81 pixels further right over the empire's scientist: opaque, other pictures and colours, no
// CANCEL, so a field has to be picked. Not done: the detail screen of a header click, the help box of a right click,
// the pressed frames of the header and cancel pictures.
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
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Positions of the box (640x480 screen pixels, the original's coordinates).
inline constexpr render::Point kResearchBoxAt{80, 0};
inline constexpr render::Point kResearchCancelAt{269, 452};
inline constexpr render::Rect kResearchCancelRect{269, 452, 92, 19};
// Slot origins by screen position 0..7; the header picture sits at +6 in x.
inline constexpr std::array<render::Point, sim::kResearchColumns> kResearchSlotOrigin{
    {{95, 30}, {322, 31}, {95, 135}, {322, 135}, {95, 240}, {322, 240}, {95, 347}, {322, 347}}};
inline constexpr std::int32_t kResearchAdvisorDx = 81;         // the advisor dialog's box is further right
inline constexpr std::uint8_t kResearchAdvisorColours = 0x10;  // ... and its colours are 16 entries higher
inline constexpr std::int32_t kResearchHeaderDx = 6;
inline constexpr std::int32_t kResearchTitleDy = 21;
inline constexpr std::int32_t kResearchCostRight = 212;  // right edge of the cost text, relative to the slot x
inline constexpr std::int32_t kResearchCostDy = 2;
inline constexpr std::int32_t kResearchLineDx = 10;
inline constexpr std::int32_t kResearchLineDy = 40;
inline constexpr std::int32_t kResearchLinePitch = 15;
inline constexpr std::size_t kResearchTitleFont = 4;
inline constexpr std::size_t kResearchTextFont = 3;
inline constexpr std::uint8_t kResearchHighlightColour = 0xEF;  // palette index of the hover outline and brackets

// The three colour sets of the box's fonts (palette indices of the box's palette part, one per font colour slot).
using ResearchColours = std::array<std::uint8_t, 8>;
inline constexpr ResearchColours kResearchNormal{0xE1, 0xE4, 0xE4, 0xE4, 0xE3, 0xE3, 0xE4, 0xE5};
inline constexpr ResearchColours kResearchHover{0xE1, 0xE7, 0xE7, 0xE7, 0xE5, 0xE6, 0xE7, 0xE8};
inline constexpr ResearchColours kResearchTarget{0xE1, 0xE8, 0xE8, 0xE8, 0xE7, 0xE8, 0xE8, 0xE8};
inline constexpr ResearchColours kResearchAdvisorTarget{0xE1, 0xE8, 0xE8, 0xE8, 0xE7, 0xE8, 0xE8, 0xE9};

struct ResearchLineArt {
    std::string text{};
    bool bright = false;
};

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
    std::optional<formats::PalettePart> palette{};  // TECHSEL.LBX 14: colours 224..239
    std::shared_ptr<const render::Sprite> background{};
    std::array<std::shared_ptr<const render::Sprite>, sim::kResearchColumns> headers{};
    std::shared_ptr<const render::Sprite> cancel{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::array<ResearchSlotArt, sim::kResearchColumns> slots{};
    // The advisor dialog: the scientist's whole-screen picture with its palette parts; null = the box over the map.
    std::shared_ptr<const render::Framebuffer8> advisor{};
    std::vector<formats::PalettePart> advisor_palettes{};
    [[nodiscard]] std::int32_t dx() const noexcept { return advisor ? kResearchAdvisorDx : 0; }
};

// The unit after the cost number by language number (0 English .. 4 Italian): the original keeps it in its EXE, not in
// a data archive (docs/re/research-screen.md section 3).
[[nodiscard]] std::string_view research_unit_text(unsigned language) noexcept;
// The Roman numeral the box appends to a repeatable field's line: counters 1..20 only, "" otherwise.
[[nodiscard]] std::string_view research_roman_numeral(std::uint32_t counter) noexcept;

// Loads pictures, fonts and texts for `view`. Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const ResearchBoxArt>, std::string> load_research_box_art(
    Assets& assets, const sim::ResearchBoxView& view);
// The same for the advisor dialog of the empire with the picture set `race` (player byte +0x25).
[[nodiscard]] Expected<std::shared_ptr<const ResearchBoxArt>, std::string> load_research_advisor_art(
    Assets& assets, const sim::ResearchBoxView& view, int race);

// What changes while the box is open: the hovered slot, its current line per slot and the pulse of the highlight.
struct ResearchBoxState {
    std::optional<std::size_t> slot{};                      // hovered slot (screen position)
    std::array<std::size_t, sim::kResearchColumns> line{};  // current line of every slot
    std::uint32_t frame = 0;                                // screen clock ticks, drives the pulse
};

// The slot box (the outline rectangle) of a slot origin, and the rectangle that answers a hover on line `i`.
[[nodiscard]] render::Rect research_slot_box(render::Point origin) noexcept;
[[nodiscard]] render::Rect research_line_box(render::Point origin, std::size_t line) noexcept;
// The 6-bit colour of the pulsing highlight at screen clock tick `frame` (a triangle wave, hypothesis).
[[nodiscard]] formats::Vga6 research_pulse(std::uint32_t frame) noexcept;

// Draws the box over whatever is on the surface (the screen below): palette part, background, headers, texts, cancel
// button, and for the hovered slot the highlight. Does not clear anything.
void draw_research_box(Surface& surface, const ResearchBoxArt& art, const ResearchBoxState& state);

// Expected turns of the projects by slot; nullopt = no figure (no research at all).
using ResearchTurns = std::array<std::optional<int>, sim::kResearchColumns>;

class ResearchBoxScreen final : public Screen {
public:
    // Called with the slot's field and the chosen app when a line is clicked; returns the transition (the app pops the
    // box). Without a handler a click on a line does nothing (read-only game).
    using PickHandler = std::function<Transition(std::uint8_t field, std::uint16_t app)>;
    ResearchBoxScreen(std::shared_ptr<const ResearchBoxArt> art, sim::ResearchBoxView view);

    [[nodiscard]] std::string_view name() const noexcept override { return "research-box"; }
    [[nodiscard]] ScreenHelp help() const override { return help::research(); }
    [[nodiscard]] bool opaque() const noexcept override { return art_ && art_->advisor; }
    // Escape and the CANCEL button close the box (not the advisor dialog); moving over a slot highlights it; a left
    // click on a line calls the pick handler.
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void draw(Surface& surface) override;

    void set_pick_handler(PickHandler handler) { pick_ = std::move(handler); }
    // The overlay `research_turns` (Modern comfort setting, read at every drawing; null = none).
    void set_overlays(const OverlaySettings* settings, const ResearchTurns& turns, Language language) {
        overlays_ = settings;
        turns_ = turns;
        language_ = language;
    }
    [[nodiscard]] const ResearchBoxState& state() const noexcept { return state_; }

private:
    std::shared_ptr<const ResearchBoxArt> art_;
    sim::ResearchBoxView view_;
    ResearchBoxState state_{};
    PickHandler pick_{};
    const OverlaySettings* overlays_ = nullptr;
    ResearchTurns turns_{};
    Language language_ = Language::english;
};

}  // namespace openmoo2::ui
