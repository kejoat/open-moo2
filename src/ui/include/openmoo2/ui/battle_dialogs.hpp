// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The dialogs of a human attacker in the turn's battle step (issue #187, docs/re/turn-sequence.md section 9 "Dialogs of
// a human attacker"): the choice of the fleet or colony to attack (the star system box with a title of its own) and the
// popup over a beaten colony with its bombing. Both lie over the galaxy map and only report what was chosen.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/colony_popup.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/star_system_popup.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// ---- the popup that names an attacker (issue #226)
// --------------------------------------------------------------------- The red-lit warning box over the galaxy map
// before a battle in which the human is the defender; any click or key closes it.
class AttackNoticeScreen final : public Screen {
public:
    // The box picture is remapped to the palette of the screen it is drawn on, so it is loaded at the first draw.
    AttackNoticeScreen(Assets* assets, std::shared_ptr<const render::FontSet> fonts, std::string text);
    [[nodiscard]] std::string_view name() const noexcept override { return "battle-attacked"; }
    [[nodiscard]] ScreenHelp help() const override { return help::whole_screen(help::kPlayerAttacked); }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // The original's box is one field over the whole screen with the key Escape; F1 to F10 close it, too (#1672).
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return one_field_key(key, true); }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    Transition tick() override;
    void draw(Surface& surface) override;

private:
    Assets* assets_ = nullptr;  // the session's, outlives the screen
    std::shared_ptr<const WarningBoxArt> art_{};
    std::shared_ptr<const render::FontSet> fonts_;
    std::string text_;
    PassClock lights_{PassClock::kHalfTimerPasses};
    std::uint32_t light_passes_ = 0;
    bool failed_ = false;
};

// ---- the report after an auto-resolve battle
// ----------------------------------------------------------------------------
struct CombatReportRow {
    std::string name{};  // the hull class (plural) or the colony defence / base
    std::string attacker_start{}, attacker_killed{}, defender_start{}, defender_killed{};  // a number or the dash
};
// What the report after a fought battle shows.
struct CombatReport {
    std::string title{};  // "Combat at <place>"
    std::string attacker{}, defender{};
    std::string start{}, killed{};  // the column headings
    std::vector<CombatReportRow> rows{};
    std::string result{};
    // The title's outline is the true black: after the target window the original's palette still holds it, after the
    // window "attacked" it does not (the nearest dark colour is used; #272).
    bool black_outline = false;
    // Classic: the palette of the target window shown before. Its planets' colours stay in the original's palette, and
    // the box takes its nearest colours from them too (#291). Null: no such window, or the Remake.
    std::shared_ptr<const formats::Vga6Palette> screen_before{};
};

// The lines of the box in the original's layout: each text with its x offset (from the text area's left edge, 150) or
// an advance behind the previous text of the line, and its line (pitch 15).
struct CombatReportText {
    std::string text{};
    int line = 0;
    int x = 0;
    bool relative = false;  // x is added to the end of the previous text of the line
    bool centred = false;   // the result line
};
// The report's texts with their places.
[[nodiscard]] std::vector<CombatReportText> combat_report_texts(const CombatReport& report);

inline constexpr std::int32_t kCombatReportLinePitch = 15;
inline constexpr std::int32_t kCombatReportTextLeft = 150;

// The report box; a click closes it.
class CombatReportScreen final : public Screen {
public:
    CombatReportScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                       CombatReport report);
    [[nodiscard]] std::string_view name() const noexcept override { return "combat-report"; }
    [[nodiscard]] const CombatReport& report() const noexcept { return report_; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // The original's box is one field over the whole screen with the key Escape; F1 to F10 close it, too (#1672).
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return one_field_key(key, true); }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    void draw(Surface& surface) override;

private:
    std::shared_ptr<const NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    CombatReport report_;
};

// ---- which fleet or colony to attack ----------------------------------------------------------------------------
struct TargetPick {
    enum class Kind : std::uint8_t { none, planet, fleet };
    Kind kind = Kind::none;  // none: CLOSE or Escape
    int value = 0;           // planet: its orbit 0..4; fleet: its owner 0..14
};

// Remake comforts: something of our own under the window (the battle forecast, #303).
struct TargetFooter {
    std::function<void(Surface&)> draw{};
    std::shared_ptr<const render::Rect> place{};  // where it was drawn last
    std::string tip{};                            // the tooltip there, "" none
};

// The box that asks which ship or colony of the other side to attack.
class TargetDialog final : public Screen {
public:
    // Returns what follows: the dialog closes (pop), or a notice opens over it and it stays.
    using Pick = std::function<Transition(const TargetPick&)>;
    TargetDialog(std::shared_ptr<const StarSystemPopupArt> art, Pick pick);
    void set_footer(TargetFooter footer) { footer_ = std::move(footer); }
    // Classic: the facts and the corners of a planet stay when the pointer goes on to an empty place (#1775).
    void set_original(bool on) { original_ = on; }
    // The tooltip of the footer at a point of the screen, "" elsewhere.
    [[nodiscard]] std::string tooltip(render::Point at) const;

    [[nodiscard]] std::string_view name() const noexcept override { return "battle-target"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] MarkFields mark_fields() const override;
    // Whether a target can be attacked: the mark begins on the first one that can.
    void set_attackable(std::function<bool(const TargetPick&)> attackable) { attackable_ = std::move(attackable); }
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override { return 0; }
    Transition tick() override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;

private:
    std::function<bool(const TargetPick&)> attackable_{};
    std::shared_ptr<const StarSystemPopupArt> art_;
    Pick pick_;
    TargetFooter footer_{};
    PassClock passes_{};
    bool original_ = false;
    PopupHover hover_{};
};

// ---- the popup over a beaten colony -----------------------------------------------------------------------------
inline constexpr render::Rect kColonyPopupBox{152, 107, 337, 266};
inline constexpr render::Point kColonyPopupButtonAt{373, 334};  // the lowest button; the others stand 25 higher each
inline constexpr std::int32_t kColonyPopupButtonPitch = 25;

// The pictures of the colony popup.
struct ColonyPopupArt {
    std::shared_ptr<const render::FontSet> fonts{};
    std::shared_ptr<const render::Sprite> box{};
    std::shared_ptr<const render::Sprite> planet{};
    std::optional<formats::PalettePart> planet_part{};
    std::optional<formats::PalettePart> icon_palette{};  // the palette the icons were made for
    std::shared_ptr<const render::Sprite> building{};
    std::shared_ptr<const render::Sprite> shield{};
    std::shared_ptr<const render::Sprite> bomb{};
    std::array<std::shared_ptr<const render::Sprite>, 3> colonists{};  // by job
    std::array<std::shared_ptr<const render::Sprite>, 4> defenders{};  // by troop class
    std::shared_ptr<const render::Sprite> attacker{};
    std::map<sim::ColonyPopupButton, std::array<std::shared_ptr<const render::Sprite>, 2>> buttons{};  // up, pressed
    std::array<std::shared_ptr<const render::Sprite>, 2> no_mind_control{};
    std::vector<std::shared_ptr<const render::Sprite>> explosion{};
    std::vector<std::shared_ptr<const render::Sprite>> bio_cloud{};
    std::shared_ptr<const NoticeBoxArt> notice{};

    // Texts of the player's own data.
    std::string title{};
    std::string buildings{};           // "%d"
    std::string colonists_text{};      // "%d"
    std::string troops{};              // "%d %s"
    bool defender_name_first = false;  // Italian data: "name: number" for the defenders, as in the original (#1565)
    std::string estimate{};            // "%d": hits before the bombing
    std::string strikes{};             // "%d": hits left
    std::string shield_name{};
    std::array<std::string, 4> defender_names{};
    std::string attacker_name{};
    std::map<sim::ColonyPopupButton, char> keys{};
    std::map<sim::ColonyPopupButton, std::string> help{};  // the box of a right click
    std::map<sim::MindControlRefusal, std::string> refusals{};
};

// `planet_name` = star name and numeral as the game prints it.
[[nodiscard]] Expected<std::shared_ptr<const ColonyPopupArt>, std::string> load_colony_popup_art(
    Assets& assets, const sim::ColonyPopupView& view, const std::string& planet_name);

// An explosion that plays over the planet.
struct PopupFlash {
    render::Point at{};
    std::uint32_t frame = 0;
    bool bio = false;
};
// Draws the popup of a colony under attack.
void draw_colony_popup(Surface& surface, const ColonyPopupArt& art, const sim::ColonyPopupView& view,
                       const sim::BombingState* bombing, const std::vector<PopupFlash>& flashes = {},
                       std::optional<sim::ColonyPopupButton> pressed = {});

// The colony popup: bomb, destroy or invade, with the hits shown one by one.
class ColonyPopup final : public Screen {
public:
    struct Model {
        std::function<sim::ColonyPopupView()> view{};  // the tables as they are now
        std::function<int()> drop{};        // the next hit: hits left, -1 = nothing to hit; empty = first popup
        std::function<void(int)> answer{};  // -1 leave, 1 destroy, 2 bomb, 3 invade, 4 mind control
        bool halted = false;                // the bombing opens as after HALT
    };
    ColonyPopup(std::shared_ptr<const ColonyPopupArt> art, Model model);

    [[nodiscard]] std::string_view name() const noexcept override { return "colony-popup"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] MarkFields mark_fields() const override;  // its buttons; the mark begins on the one that leaves
    // Other buttons are another question: they close up, so another one comes under the pointer (#2272).
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override;
    Transition tick() override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;

    [[nodiscard]] sim::BombingState bombing() const noexcept { return bombing_; }

private:
    [[nodiscard]] sim::ColonyPopupButtons buttons() const;
    [[nodiscard]] std::optional<sim::ColonyPopupButton> button_at(render::Point at) const;
    Transition press(sim::ColonyPopupButton button);
    Transition notice(const std::string& text) const;
    void drop_one();

    // A pass of the original's loop takes one tick of its 18.2 Hz clock (measured, #277); a hit falls on every fifth
    // pass.
    static constexpr std::uint32_t kPassesPerHit = 5;
    std::shared_ptr<const ColonyPopupArt> art_;
    Model model_;
    sim::ColonyPopupView view_;
    sim::BombingState bombing_;
    std::vector<PopupFlash> flashes_{};
    PassClock passes_{};
    std::uint32_t pass_count_ = 0;
    std::uint32_t scatter_ = 1;  // places of the explosions (picture only, never the game's generator)
};

}  // namespace openmoo2::ui
