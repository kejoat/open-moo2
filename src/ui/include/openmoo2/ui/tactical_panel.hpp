// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The bottom panel of the tactical combat screen with its contents (issue #187, docs/re/tactical-combat-screen.md
// "Panel contents"): ship name, portrait, damage bars and crew stars, the weapon or specials list, the systems list,
// the switched buttons, the radar, and the missile and fighter stacks of the map. The view is made from the battle
// state; every text comes from the player's data.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// Message numbers of the battle's texts (the player's data; docs/re/tactical-combat-screen.md "Panel contents").
namespace tm {
inline constexpr int arc_first = 3;  // the four arc names 3, 4, 5, 6
inline constexpr int no_specials = 7, drive = 0x0E, structure = 0x10, armour = 0x12, computer = 0x15, systems = 0x24,
                     no_drive = 0x25, no_shields = 0x26, shields = 0x27, max_speed = 0x28, board_question = 0x29,
                     planet_self_destruct = 0x38, self_destruct = 0x39, retreat_blocked = 0x3A, retreat_no_drive = 0x3B,
                     board_already = 0x3C, release_stasis = 0x3D, board_monster = 0x3E, board_planet = 0x3F,
                     board_own_ship = 0x40, board_captured = 0x41, board_range = 0x42, board_moving = 0x43,
                     board_no_marines = 0x44, board_shield = 0x45, board_hard_shield = 0x46, retreat_no_speed = 0x4F,
                     target_cloaked = 0x50, turns = 0x55, officer = 0x56, remaining_speed = 0x5A, stack_target = 0x34,
                     missile = 0x35, torpedo = 0x36, missiles = 0x6B, torpedoes = 0x6C;
}  // namespace tm

// The panel's messages by number and the technology names, from the player's data.
struct TacticalTexts {
    std::map<int, std::string> messages{};
    std::shared_ptr<const std::vector<std::string>> names{};  // the technology name list
    [[nodiscard]] std::string message(int number) const;
    [[nodiscard]] std::string name(std::size_t index) const;
};
// The remake's own words for a reason only its bug fixes know (docs/re/original-bugs.md 2.6); empty for all others.
[[nodiscard]] std::string_view own_refusal_text(sim::TacticalRefusal refusal, Language language) noexcept;
// Why a click in the list of ships still to move chooses none with ship initiative (#1154). Only for that list, which
// the Remake alone has: a click on the map stays silent, as in the original.
[[nodiscard]] std::string_view fixed_order_text(Language language) noexcept;
// The message shown for a refused order, -1 = none (sim::tactical_refusal_shown).
[[nodiscard]] int tactical_refusal_message(sim::TacticalRefusal refusal) noexcept;

enum class TacticalButton : std::uint8_t { auto_play, scan, board, retreat, wait, done, options };
inline constexpr std::size_t kTacticalButtonCount = 7;
// A panel button's picture place and click field.
struct TacticalButtonPlace {
    render::Point at{};      // the picture
    render::ClipRect hit{};  // the clickable rectangle
};
// The fields as the original registers them (docs/re/input-fields.md "Battle").
inline constexpr std::array<TacticalButtonPlace, kTacticalButtonCount> kTacticalButtons{{
    {{273, 364}, {273, 364, 328, 383}},
    {{337, 364}, {337, 364, 392, 383}},
    {{273, 392}, {273, 392, 328, 411}},
    {{337, 392}, {337, 392, 392, 411}},
    {{273, 420}, {273, 420, 328, 439}},
    {{337, 420}, {337, 420, 392, 439}},
    {{298, 448}, {298, 448, 365, 466}},
}};
inline constexpr std::array<render::Point, 2> kTacticalTabs{{{114, 361}, {187, 361}}};  // weapons, specials
inline constexpr render::ClipRect kTacticalList{114, 378, 263, 466};                    // the list below them
inline constexpr std::array<render::ClipRect, 2> kTacticalTabFields{{{114, 361, 187, 374}, {187, 361, 262, 374}}};
inline constexpr std::int32_t kTacticalRowX1 = 120, kTacticalRowX2 = 255, kTacticalRowY = 379, kTacticalRowH = 11;
inline constexpr render::Point kTacticalRadarAt{500, 364};  // the radar's cell (0, 0); a cell is 1.5 pixels
inline constexpr render::ClipRect kTacticalRadar{500, 364, 620, 465};
inline constexpr render::ClipRect kTacticalWarning{505, 370, 622, 464};  // the missile warning in its place
inline constexpr render::ClipRect kTacticalPortrait{15, 379, 100, 460};  // shows the current ship on the map
inline constexpr std::int32_t kTacticalMapFieldH = 360;  // the map's field goes on under the panel's edge

struct TacticalOptionsArt;
struct BattlePortraitArt;
struct TacticalPanelArt {
    std::shared_ptr<const render::FontSet> fonts{};
    TacticalTexts texts{};
    using Pair = std::array<std::shared_ptr<const render::Sprite>, 2>;  // normal, pressed
    std::array<Pair, kTacticalButtonCount> buttons{};
    std::array<Pair, 2> tabs{};  // dark, lit
    std::shared_ptr<const render::Sprite> portrait{};
    std::shared_ptr<const render::Sprite> star{};
    std::shared_ptr<const render::Sprite> bar_line{};
    std::shared_ptr<const render::Sprite> bars{};
    std::shared_ptr<const render::Sprite> bar_full{};     // the lower bar of a monster or planet
    std::shared_ptr<const render::Sprite> bar_monster{};  // the upper bar of a monster
    std::shared_ptr<const render::Sprite> bar_lost{};
    std::array<std::shared_ptr<const render::Sprite>, 5> warning{};  // missile impact: in the radar's place
    std::shared_ptr<const render::Sprite> warning_word{};
    std::vector<std::shared_ptr<const render::Sprite>> radar_planets{};  // [colour * 4 + size - 1], sizes 1..4
    std::shared_ptr<const render::Sprite> board_box{};
    std::array<Pair, 4> board_buttons{};  // raid, capture, less, more
    // Stack pictures: [defender][type * 16 + facing][frame]; fighters have the sides' colours.
    using Burning = std::vector<std::shared_ptr<const render::Sprite>>;
    std::array<std::vector<Burning>, 2> missiles{};
    std::array<std::vector<Burning>, 2> fighters{};
    std::array<std::vector<Burning>, 2> raiders{};  // the fighters of side 8
    std::shared_ptr<const NoticeBoxArt> notice{};
    std::shared_ptr<const ConfirmBoxArt> confirm{};
    std::shared_ptr<const BattlePortraitArt> portraits{};  // shield outlines, the colony's lines
    std::shared_ptr<const TacticalOptionsArt> options{};   // the options panel (tactical_options.hpp)
};
// Loads pictures and texts of the panel, its options, portraits and boxes.
[[nodiscard]] Expected<std::shared_ptr<const TacticalPanelArt>, std::string> load_tactical_panel_art(Assets& assets);

// One line of the weapon or specials list.
struct TacticalPanelLine {
    enum class Look : std::uint8_t { normal, lit, used, off };
    int slot = 0;  // weapon slot (or special id)
    int row = 0;   // the line it stands on: an empty weapon slot leaves its line free
    std::string count{};
    std::string text{};
    Look look = Look::normal;
    Look count_look = Look::normal;  // a weapon's number: "used" when nothing is left to fire
    bool shut = false;               // switched off in every way: a line through the words says so
    std::size_t name_end = 0;        // bytes of `text` that are the name; what follows stays when it is shortened
    friend bool operator==(const TacticalPanelLine&, const TacticalPanelLine&) = default;
};
// One ship as the panel shows it: name, portrait and damage bars (left: the current ship; right: the ship under the
// pointer instead of the systems list).
struct TacticalPanelShip {
    int ship = -1;  // record, -1 = nothing
    std::string name{};
    int stars = 0;
    bool officer = false;
    // The two bars. A ship: armour; structure at the left and systems at the right. A monster: systems; structure. The
    // planet: an empty one; its defences.
    enum class Bars : std::uint8_t { ship, monster, planet };
    Bars bars = Bars::ship;
    int upper_lost =
        -1;              // hidden pixels from both ends of the upper bar (44 = all); 0: the frame's edge only, -1: none
    int lower_lost = 0;  // the same of the lower bar of a monster or planet
    int structure_lost = 0;  // hidden pixels from the left end of a ship's lower bar (44 = all)
    int systems_lost = 0;    // hidden pixels from its right end (44 = all)
    friend bool operator==(const TacticalPanelShip&, const TacticalPanelShip&) = default;
};
// A missile, torpedo or fighter stack under the pointer.
struct TacticalPanelStack {
    int stack = -1;
    std::string title{};  // its target
    std::string count{};
    friend bool operator==(const TacticalPanelStack&, const TacticalPanelStack&) = default;
};
// Everything the panel shows at one moment.
struct TacticalPanel {
    TacticalPanelShip left{};
    std::string instead{};       // without a left ship: a word where its name would stand
    TacticalPanelShip right{};   // ship >= 0: drawn in place of the systems
    TacticalPanelStack stack{};  // stack >= 0: the same
    bool tabs = true;            // not drawn over the panel picture while the computer plays a ship of its own
    bool specials = false;       // the list is the specials one
    bool tab_specials = false;   // the SPECIALS tab is lit (the list may be older than the tab)
    // The Remake: a line too wide for the list loses the end of its name (#1840), and a ship's name stays in its
    // window.
    bool shorten_names = false;
    std::vector<TacticalPanelLine> lines{};
    // Systems list: label, value (empty = label only), y offset from the first line.
    struct System {
        std::string label{};
        std::string value{};
        int y = 0;
        friend bool operator==(const System&, const System&) = default;
    };
    std::vector<System> systems{};
    std::array<bool, kTacticalButtonCount> pressed{};
    int viewer = -1;  // the side of the player at the screen: the radar's signs (#297); -1 = not known
    // The cells of the map the radar frames: the battle's own view (no value) or the one of a larger canvas.
    std::optional<render::Point> view{};
    render::Size view_cells{32, 18};
};
// What is under the pointer: a record, a stack or nothing.
struct TacticalTarget {
    int ship = -1;
    int stack = -1;
    bool list_only = false;  // the ship lights the weapon lines that bear on it, but the target window stays empty
    bool look_only = false;  // the other way round: the target's tiles tell about it, no weapon line is lit
};
// The ship window of one record; `combat` is needed for the planet's bar.
[[nodiscard]] TacticalPanelShip tactical_panel_ship(const sim::TacticalState& state, int ship,
                                                    const sim::DesignRules* design,
                                                    const sim::CombatRules* combat = nullptr);
// `ship`: the record the panel shows (the current ship, or a scanned one). `battle` (null before the battle has begun)
// tells which weapon slots of the current ship would fire at `target`.
[[nodiscard]] TacticalPanel tactical_panel(const sim::TacticalState& state, const sim::TacticalBattle* battle,
                                           const sim::CombatRules& rules, const sim::DesignRules* design,
                                           const TacticalTexts& texts, int ship, bool specials, TacticalTarget target);

// The two lists of any ship, one line per filled slot. `mounts`: how many it has, not how many can still fire.
[[nodiscard]] std::vector<TacticalPanelLine> tactical_weapon_lines(const sim::TacticalState& state,
                                                                   const sim::TacticalBattle* battle,
                                                                   const sim::CombatRules& rules,
                                                                   const TacticalTexts& texts, int ship,
                                                                   TacticalTarget target, bool mounts = false);
[[nodiscard]] std::vector<TacticalPanelLine> tactical_special_lines(const sim::TacticalState& state,
                                                                    const TacticalTexts& texts, int ship);
// How many mounts of a slot would fire now; 0 when nothing is left to fire.
[[nodiscard]] int tactical_slot_shots(const sim::TacticalState& state, const sim::CombatRules& rules, int ship,
                                      int slot);

// The missile and fighter stacks over the map (clip: the map). `clock` seeds the random tremble of fighters (the
// original's time of day, in hundredths of a second). `without`: the record whose attackers are left out. `corner`
// here and below: the cell in the corner of the screen; none: the battle's own view.
void draw_tactical_stacks(Surface& surface, const TacticalPanelArt& art, const sim::TacticalState& state,
                          const sim::CombatRules& rules, std::int32_t tick, int without = -1, std::int32_t clock = 0,
                          std::optional<render::Point> corner = std::nullopt);
// The stacks aimed at `target` from their own table (a flying ship takes them along).
void draw_tactical_attackers(Surface& surface, const TacticalPanelArt& art, const sim::TacticalState& state,
                             const sim::RecordTable& stacks, const sim::CombatRules& rules, std::int32_t tick,
                             int target, std::int32_t clock = 0, std::optional<render::Point> corner = std::nullopt);
// The units of fighter stack `stack` of `stacks` where it stands, without the tremble of a flight (the attack's
// frames).
void draw_tactical_fighters(Surface& surface, const TacticalPanelArt& art, const sim::TacticalState& state,
                            const sim::RecordTable& stacks, std::int32_t tick, int stack,
                            std::optional<render::Point> corner = std::nullopt);
// Whether the current ship belongs to a human player (also when AUTO plays it).
[[nodiscard]] bool tactical_human_ship(const sim::TacticalState& state);
// The computer plays the ship: its own or one of a player with AUTO.
[[nodiscard]] bool tactical_computer_plays(const sim::TacticalState& state, int ship);
// The panel's contents over the panel picture. `portrait(ship)` gives the picture of a record for the portrait window.
// What the radar of a panel made earlier shows of the battle as it is now (0x2f4ee): the one whose turn it is at its
// new place, or with `all` the ships and stacks once more, and no blob pulses. Without a state all of it is of one
// moment.
struct TacticalRadarNow {
    const sim::TacticalState* state = nullptr;
    bool all = false;
    const sim::TacticalState* still = nullptr;  // the still picture of a flight since then has drawn everything anew
    std::optional<std::int32_t> pulse_kept{};   // the tick whose pulse the blob at the old place kept; none: no pulse
};
using TacticalPortrait = std::function<std::shared_ptr<const render::Sprite>(int ship)>;
// Draws the panel's contents over the screen's frame.
void draw_tactical_panel(Surface& surface, const TacticalPanelArt& art, const TacticalPanel& panel,
                         const sim::TacticalState& state, const sim::CombatRules& rules, std::int32_t tick,
                         const TacticalPortrait& portrait, const TacticalRadarNow& radar_now = {});

// The window of the ship under the pointer (portrait, name, bars) where the panel has it: over the systems.
// `fit_name`: the Remake, a name too wide for its window gets a smaller font (#1871).
void draw_tactical_target(Surface& surface, const TacticalPanelArt& art, const TacticalPanelShip& ship,
                          const sim::TacticalState& state, const sim::CombatRules& rules,
                          const TacticalPortrait& portrait, bool fit_name = false);
// The window of a stack in the same place.
void draw_tactical_stack(Surface& surface, const TacticalPanelArt& art, const TacticalPanelStack& stack,
                         const sim::TacticalState& state, const sim::CombatRules& rules, std::int32_t tick);
// What the colours of a line say, as the mark left of it (with `signs`).
[[nodiscard]] BattleMark tactical_line_mark(const TacticalPanelLine& line) noexcept;

// The boarding popup (0x34fc3): a slider for the number of marines (0..max, max at first), RAID and CAPTURE; Escape
// leaves without an answer.
class TacticalBoardScreen final : public Screen {
public:
    using Answer = std::function<void(bool capture, int marines)>;
    TacticalBoardScreen(std::shared_ptr<const TacticalPanelArt> art, int max, Answer answer);
    [[nodiscard]] std::string_view name() const noexcept override { return "tactical-board"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // Classic: the slider follows the button.
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton button) const override;
    void press_lost() override { sliding_ = false; }
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override { return 0; }  // raid or capture
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : key.key == Key::escape ? KeyUse::own : KeyUse::nothing;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool drag_from(render::Point press) const override;
    // Without a mouse: left and right are the number, as ever; down leads to RAID and CAPTURE. It begins beside the
    // number, so Enter alone sends nobody.
    [[nodiscard]] MarkFields mark_fields() const override;
    bool walk_mark(MarkStep step) override;
    void draw(Surface& surface) override;
    [[nodiscard]] int marines() const noexcept { return value_; }

private:
    std::shared_ptr<const TacticalPanelArt> art_;
    int max_ = 0;
    int value_ = 0;
    bool sliding_ = false;  // the mouse button is held on the slider
    Answer answer_;
};

}  // namespace openmoo2::ui
