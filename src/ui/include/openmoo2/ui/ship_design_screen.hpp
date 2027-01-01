// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The ship design screen (docs/re/ship-design-screen.md, issues #175 and #246), Classic presentation: the background
// picture, the hull size list, the ship picture and the hull space, the three text panels (drive and armour, shield and
// computer, the combat bonuses), the weapon table with its counts, costs and modifications, the special systems with
// their descriptions and the cost and free space read-outs. The player edits a working copy (sim::DesignEditor) with
// the size list, the picture arrows, the count buttons, the name field, CLEAR and the replacement boxes
// (design_boxes.hpp); BUILD hands the finished design over, CANCEL drops it.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/sim/ship_design_screen_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/design_boxes.hpp"
#include "openmoo2/ui/design_picture.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/text_edit.hpp"
#include "openmoo2/ui/wide_design.hpp"

namespace openmoo2::ui {

// Positions of the Classic ship design screen (640x480), the original's coordinates.
inline constexpr std::int32_t kDesignSizeListX = 118;
inline constexpr std::array<std::int32_t, 6> kDesignSizeListY{54, 70, 85, 103, 118, 133};
inline constexpr render::Point kDesignCancelAt{461, 443};
inline constexpr render::Point kDesignClearAt{374, 443};
inline constexpr render::Point kDesignBuildAt{547, 443};
inline constexpr render::Point kDesignDarkBuildAt{544, 439};  // the darkened BUILD picture (74 x 29)

// Entries of the technology name list the screen names its parts by (docs/re/rule-tables.md 2.1b).
inline constexpr std::size_t kDesignNameSpecial = 344;  // + special id
inline constexpr std::size_t kDesignNameArmour = 384;   // + armour type
inline constexpr std::size_t kDesignNameShield = 391;   // + shield type
inline constexpr std::size_t kDesignNameWeapon = 397;   // + weapon id
inline constexpr std::size_t kDesignNameComputer = 443;
inline constexpr std::size_t kDesignNameDrive = 449;
inline constexpr std::size_t kDesignNameMod = 481;           // + modifier bit: the short name
inline constexpr std::size_t kDesignNameWeaponPlural = 496;  // + weapon id

// Texts the screen needs from the player's data.
struct ShipDesignTexts {
    std::shared_ptr<const formats::StringTable> h{};
    std::shared_ptr<const std::vector<std::string>> names{};         // the technology name list
    std::shared_ptr<const std::vector<std::string>> descriptions{};  // special system descriptions by special id
    std::array<std::string, 4> arcs{};            // arc texts of arc bits 1, 2, 8 and 4 (messages 3..6)
    std::array<std::string, 3> computer_heads{};  // headings of the computer box (messages 41..43)
    std::array<std::string, 2> shield_heads{};    // second and third heading of the shield box (messages 52, 53)
    std::string refit_size{};                     // a refit keeps its hull (message 13)
    std::string special_taken{};                  // format with the system's name (message 65)
    std::string special_taken_short{};            // the same for two systems of one name (message 66)
    std::string special_excluded{};               // format: article, name, article, name (message 67)
    bool german = false;                          // the language of our own two headings
    DataLanguage data = DataLanguage::english;    // of the names, for their order
    bool small_word = true;                       // English data: the word for a damage of its own stands in font 1
    std::string no_arc{};                         // format: weapons of this kind have no arc (message 79)

    [[nodiscard]] std::string h_string(std::size_t number) const;
    [[nodiscard]] std::string name(std::size_t index) const;
    [[nodiscard]] std::string description(std::size_t id) const;
};

// Pictures and texts of the ship design screen.
struct ShipDesignArt {
    formats::Vga6Palette base_palette{};
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::shared_ptr<const render::Sprite> background{};                                  // DESIGN.LBX 0
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 6> size_buttons{};  // 6..11, frames normal, chosen
    std::shared_ptr<const render::Sprite> plus{}, minus{}, dull_plus{}, dull_minus{};
    std::shared_ptr<const render::Sprite> dark_build{};
    // frames: pressed (the background shows the buttons at rest)
    std::shared_ptr<const render::Sprite> arrow_left{}, arrow_right{}, clear{}, cancel{}, build{}, plus_down{},
        minus_down{};
    std::shared_ptr<const render::Sprite> preset{}, preset_down{};  // CLEAR as DEFAULT, and held (#2991, Remake)
    DesignBoxArt boxes{};
    std::shared_ptr<const WarningBoxArt> warning{};
    std::shared_ptr<const NoticeBoxArt> notice{};
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> ships{};  // by SHIPS.LBX entry
    std::array<std::optional<formats::PalettePart>, sim::kEmpireColours> ship_palettes{};
    std::shared_ptr<const render::FontSet> fonts{};
    ShipDesignTexts texts{};
};

// Loads the art for a player's colour; every ship picture of the six hull classes comes with it. Errors name the
// archive, entry and problem.
[[nodiscard]] Expected<std::shared_ptr<const ShipDesignArt>, std::string> load_ship_design_art(
    Assets& assets, const std::vector<sim::ShipDesignView>& views);

// How the screen is drawn besides the numbers of the design.
struct ShipDesignLook {
    bool behind_box = false;              // under a box: no chosen size, an empty name field
    std::optional<std::string> typing{};  // the text in the name field while it has the keyboard
    bool cursor = true;
    TextEdit edit{};        // Remake: where the cursor stands, and what is marked
    int hover_weapon = -1;  // row under the pointer: a filled one pulses, an empty one shows the "add" line
    int hover_special = -1;
    bool hover_shield = false;  // the names of shield and computer pulse, too
    bool hover_computer = false;
    bool weapon_fits = true;  // something fits: the "add" line in the bright colours
    bool special_fits = true;
    int pulse = 0;  // added to the pulsing colours (-2..3)
    // What the screen showed before: the original never clears the few pixels its background leaves open, so they keep
    // the darkened screen after a box was open.
    const render::Framebuffer8* under = nullptr;
    std::shared_ptr<const render::Sprite> pressed{};  // a button held down
    render::Point pressed_at{};
    int held_size = -1;  // the hull size chosen while the button is held; the design changes when it is let go
    // A canvas larger than 640x480: where the parts stand, and the background in that size.
    DesignPlaces places{};
    const render::Sprite* wide_background = nullptr;
    bool preset = false;  // Remake: the button CLEAR reads DEFAULT (#2991)
};

// Draws the whole screen for one view (separate from the screen class so tests and the comparison with captures can
// call it).
void draw_ship_design(Surface& surface, const ShipDesignArt& art, const sim::ShipDesignView& view,
                      const ShipDesignLook& look = {});

// What the original keeps between two openings of the screen.
struct DesignScreenMemory {
    sim::DesignWeaponFilter filter{};  // the switches of the weapon box
    // The name differed from the stored one when the screen was left: the picture arrows leave the name alone until a
    // box or a click on a size resets it (a forgotten reset of the original).
    bool name_changed = false;
    // Remake (#2988): how the two lists are sorted.
    DesignSort weapon_sort{};
    DesignSort special_sort{};
};

// The ship design screen: edits one design slot and builds it.
class ShipDesignScreen final : public Screen {
public:
    // The working copy of a design slot (0..4); nothing when the slot does not exist.
    using Open = std::function<std::optional<sim::DesignEditor>(int slot)>;
    // BUILD: takes the design and answers with what follows (normally Transition::pop()).
    using Store = std::function<Transition(const sim::DesignEditor& design)>;

    // Without `open` the number keys do not change the slot, without `store` there is no BUILD button (the game designs
    // the ships itself).
    ShipDesignScreen(sim::DesignEditor design, std::shared_ptr<const ShipDesignArt> art, Open open = {},
                     Store store = {});

    [[nodiscard]] std::string_view name() const noexcept override { return "ship-design"; }
    // A refusal lies over the design, or a box is open.
    [[nodiscard]] std::int64_t shown_page() const override {
        return !warning_.empty() || !notice_.empty() ? 1 : picture_ ? 3 : box_open() ? 2 : 0;
    }
    // Five areas: hull, shield and computer, weapons, special systems, buttons; an open box has areas of its own.
    [[nodiscard]] MarkFields mark_fields() const override;
    std::int32_t scroll_list(std::int32_t lines) override;  // of an open box
    [[nodiscard]] bool takes_text() const noexcept override { return typing_.has_value(); }
    [[nodiscard]] ScreenHelp help() const override {
        if (!notice_.empty() || !warning_.empty() || picture_) {
            return {};  // any click closes the message, and the window with the picture
        }
        if (box_open()) {
            return places_.box_help(weapon_ ? weapon_->help() : special_ ? special_->help() : part_->help());
        }
        const sim::ShipDesignView v = design_.view();
        ScreenHelp out = places_.help(v.weapons.size(), v.specials.size());
        if (default_help_ && presets()) {
            constexpr std::size_t kClear = 8;  // of the original's table
            const HelpArea& a = out.areas.at(kClear);
            out.own.push_back({a.x1, a.y1, a.x2 - a.x1 + 1, a.y2 - a.y1 + 1});
        }
        return out;
    }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kDesignLargest; }
    [[nodiscard]] const DesignPlaces& places() const noexcept { return places_; }
    Transition handle(const InputEvent& event) override;
    // Classic: the count buttons act at the press and repeat, the rest is let go in handle().
    [[nodiscard]] PressUse press_use(render::Point /*at*/, MouseButton button) const override {
        return button == MouseButton::left ? PressUse::own : PressUse::waits;
    }
    void press_lost() override;
    // A message over the screen goes when the button is let go; the rest follows the button itself.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override {
        return warning_.empty() && notice_.empty() ? std::vector<HeldButton>{} : std::vector{held_everywhere()};
    }
    [[nodiscard]] bool drag_from(render::Point press) const override;  // marking letters of the name
    Transition tick() override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const override;
    // The page has L (CLEAR) and B (BUILD); the weapons' box its four filters, A (ACCEPT) and the arrows, that of the
    // special systems the arrows alone.
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        if (typing_) {
            return KeyUse::own;
        }
        if (!warning_.empty() || !notice_.empty()) {
            return one_field_key(key, !warning_.empty());
        }
        return original_letters(key, weapon_ ? "bmosa+-" : special_ ? "+-" : box_open() ? "" : "lb");
    }
    void draw(Surface& surface) override;
    [[nodiscard]] std::function<void(Surface&)> inner_box() const override;

    void other_opens() override { edit_.end_drag(); }
    [[nodiscard]] const sim::DesignEditor& design() const noexcept { return design_; }
    [[nodiscard]] const std::string& warning() const noexcept { return warning_; }
    [[nodiscard]] const std::string& notice() const noexcept { return notice_; }
    [[nodiscard]] const std::optional<std::string>& typing() const noexcept { return typing_; }
    [[nodiscard]] const DesignPartBox* part_box() const noexcept { return part_ ? &*part_ : nullptr; }
    [[nodiscard]] const DesignSpecialBox* special_box() const noexcept { return special_ ? &*special_ : nullptr; }
    [[nodiscard]] const DesignWeaponBox* weapon_box() const noexcept { return weapon_ ? &*weapon_ : nullptr; }
    // What the working copy points into (the rules, the name list): held as long as the screen lives.
    void keep_alive(std::shared_ptr<const void> source) { source_ = std::move(source); }
    // It shows a design slot with nothing open over it and no name being typed.
    [[nodiscard]] bool shows_slot() const;
    // Filling the rest of this ship (#1053, Remake): the first line of the weapon and of the system window, and the
    // button CLEAR, which reads DEFAULT while the ship is cleared (#2991). `fill` changes the working copy and tells
    // the player what it did; none = neither is there.
    using Fill = std::function<void(sim::DesignEditor& design)>;
    void set_fill(Fill fill) { fill_ = store_ ? std::move(fill) : Fill{}; }
    [[nodiscard]] bool fills() const noexcept { return static_cast<bool>(fill_); }
    // The key for it: false = not now (a name is typed, a window is open, nothing offers it).
    bool press_fill();
    [[nodiscard]] bool presets() const { return fills() && design_.cleared(); }
    [[nodiscard]] bool on_default_button(render::Point at) const {
        return presets() && !box_open() && hit(at).part == Part::clear;
    }
    // What a right click on DEFAULT opens: the help of the player's data speaks of CLEAR.
    void set_default_help(std::function<Transition()> help) { default_help_ = std::move(help); }
    // False: the game designs the ships itself, the screen only shows them.
    [[nodiscard]] bool builds() const noexcept { return static_cast<bool>(store_); }
    // Remake: the boxes for shields, computers and special systems look like the weapon box (#2989), and the headings
    // of weapons and special systems sort (#2988). Without the call they are the original's.
    void set_own_boxes(bool on) noexcept { own_boxes_ = on; }
    // Remake (#2990): a right click on a line of the weapons or the special systems opens a window with the turning
    // picture of its technology. `source`: the picture, nothing = there is none and nothing opens; `moves`: whether the
    // pictures turn now. Only with set_own_boxes(true).
    using PictureSource = std::function<std::optional<DesignPicture>(int tech)>;
    void set_pictures(PictureSource source, std::function<bool()> moves) {
        picture_source_ = std::move(source);
        pictures_move_ = std::move(moves);
    }
    [[nodiscard]] const DesignPictureWindow* picture_window() const noexcept { return picture_ ? &*picture_ : nullptr; }
    // Shared with the program, which keeps it for the next opening; call it before the first input.
    void set_memory(std::shared_ptr<DesignScreenMemory> memory);

protected:
    void canvas_changed() override;

private:
    [[nodiscard]] std::size_t light_frame() const noexcept;
    // The things on the main screen a click can hit.
    enum class Part : std::uint8_t {
        none,
        left,
        right,
        size,
        plus,
        minus,
        weapon,
        special,
        shield,
        computer,
        name,
        clear,
        cancel,
        build
    };
    struct Hit {
        Part part = Part::none;
        int index = 0;
        friend bool operator==(const Hit&, const Hit&) = default;
    };
    // The places of the main screen; where two share a pixel the first one counts. A count button that can do nothing
    // now is `dull`: no click hits it, but the mark stays on it when the count has come to its end.
    struct Field {
        render::Rect rect{};
        Hit hit{};
        bool dull = false;
    };
    [[nodiscard]] std::vector<Field> fields() const;
    [[nodiscard]] Hit hit(render::Point at) const;
    [[nodiscard]] MarkFields box_mark_fields() const;
    [[nodiscard]] DesignListScroll* open_list() noexcept {
        return special_ ? &special_->scroll : weapon_ ? &weapon_->scroll : nullptr;
    }
    [[nodiscard]] bool open_list_scrolls() const noexcept {
        return (special_ && special_->scroll.scrolls()) || (weapon_ && weapon_->scroll.scrolls());
    }
    void box_opened();
    [[nodiscard]] bool can_build() const;
    [[nodiscard]] bool box_open() const { return part_ || special_ || weapon_; }
    void close_box();
    void warn(std::string text);
    void stop_typing(bool keep);
    bool show_slot(int slot);
    Transition key(const InputEvent& event);
    [[nodiscard]] render::Rect name_field() const;  // where the mouse reaches the name
    bool edit_name(const InputEvent& event);        // Remake: false = not the field's
    Transition click(render::Point at);
    Transition act(const Hit& hit);
    Transition build();
    void box_click(const DesignBoxHit& hit);
    void box_release(const DesignBoxHit& hit);
    [[nodiscard]] DesignBoxHit box_hit(render::Point at) const;
    void open_part(bool computer);
    void open_special(int slot);
    void open_weapon(int slot);
    void fill_weapon_rows(bool first_time);
    void fill_special_rows();
    void sort_list(DesignColumn column);  // a click on a heading
    bool open_picture(render::Point at);  // false: no line with a picture there
    [[nodiscard]] render::Rect picture_place() const;
    bool picture_input(const InputEvent& event);  // true: it belonged to the open window
    void refresh_weapon_rows();
    void choose_weapon(int row);
    void accept_weapon();
    void leave_out(int cost, int space);
    [[nodiscard]] std::string article(const std::string& word) const;

    std::shared_ptr<const void> source_{};
    sim::DesignEditor design_;
    std::shared_ptr<const ShipDesignArt> art_;
    Open open_;
    Store store_;
    Fill fill_{};
    std::function<Transition()> default_help_{};
    bool own_boxes_ = false;
    PictureSource picture_source_{};
    std::function<bool()> pictures_move_{};
    std::optional<DesignPictureWindow> picture_{};
    sim::DesignSpec start_{};  // what the slot held: the number keys only leave an unchanged design

    DesignPlaces places_{};
    std::shared_ptr<const render::Sprite> wide_background_{};
    std::optional<DesignPartBox> part_{};
    std::optional<DesignSpecialBox> special_{};
    std::optional<DesignWeaponBox> weapon_{};
    ShipDesignLook behind_{};                   // the dark screen behind an open box
    sim::ShipDesignView behind_view_{};         // with the replaced part taken out of the read-outs
    std::optional<std::int64_t> mark_below_{};  // where the mark stood when the box opened: it comes back there
    std::shared_ptr<DesignScreenMemory> memory_ = std::make_shared<DesignScreenMemory>();

    std::optional<std::string> typing_{};
    TextEdit edit_{};            // Remake: its cursor and marking
    bool typing_fresh_ = false;  // nothing typed yet: the first Backspace empties the field
    std::string notice_{};       // the message box with CLOSE
    std::string warning_{};
    int warning_tick_ = 0;
    void hold(render::Point at);
    Hit pressed_{};
    bool holding_ = false;  // the left button is down and the field under the pointer counts when it is let go
    int held_size_ = -1;    // the last hull size it was held on: chosen wherever it is let go
    DesignBoxHit box_pressed_{};
    int held_ = 0;  // passes a count button is down
    render::Point pointer_{-1, -1};
    bool by_mark_ = false;  // the keyboard's mark stands there, not the mouse
    [[nodiscard]] int pulse() const;
    int ticks_ = 0;  // passes of the original's loop (two timer ticks each), see tick()
    PassClock passes_{PassClock::kHalfTimerPasses};
    render::Framebuffer8 under_{};     // the screen before the next picture
    render::Framebuffer8 darkened_{};  // the dark screen under the open box
};

}  // namespace openmoo2::ui
