// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The boxes behind the five pictures of the galaxy map's right panel (docs/re/galaxy-map.md "The boxes behind the
// panel values", issue #243): the tax rate, the command summary, the scrapping of freighters. Everything is drawn over
// the map with the player's own pictures and texts.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// ---- the tax box ------------------------------------------------------------------------------------------------

inline constexpr std::size_t kTaxChoices = 6;  // 0 to 50 percent
inline constexpr std::array<render::Rect, kTaxChoices> kTaxChoiceFields{{{147, 198, 45, 22},
                                                                         {193, 198, 40, 22},
                                                                         {234, 198, 40, 22},
                                                                         {275, 198, 40, 22},
                                                                         {316, 198, 40, 22},
                                                                         {357, 198, 44, 22}}};
inline constexpr render::Rect kTaxAcceptField{237, 254, 73, 19};

// Pictures and words of the tax box.
struct TaxBoxArt {
    std::shared_ptr<const render::Sprite> frame{};                                          // 640 x 480, with the title
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, kTaxChoices> rates{};  // free / chosen
    std::array<std::shared_ptr<const render::Sprite>, 2> accept{};                          // normal / pressed
};
[[nodiscard]] Expected<std::shared_ptr<const TaxBoxArt>, std::string> load_tax_box_art(Assets& assets);

// Every click on a rate (keys 0 to 5) takes effect at once, so the panel beside the box shows the new income while the
// box is open; ACCEPT and Escape only close it. There is no way back to the old rate but to click it again.
class TaxBoxScreen final : public Screen {
public:
    // Orders the rate and says whether it is in force now.
    using Choose = std::function<bool(int percent)>;
    TaxBoxScreen(std::shared_ptr<const TaxBoxArt> art, int percent, Choose choose);
    [[nodiscard]] std::string_view name() const noexcept override { return "tax-box"; }
    [[nodiscard]] ScreenHelp help() const override { return help::whole_screen(help::kTaxRate, HelpLook::map); }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool disables_map() const noexcept override { return true; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    Transition handle(const InputEvent& event) override;
    void press_lost() override { buttons_.let_go(); }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool has_field_at(render::Point at) const override { return button_field_at(at); }
    [[nodiscard]] MarkFields mark_fields() const override;  // the mark begins on the rate that is in force
    void draw(Surface& surface) override;
    [[nodiscard]] int percent() const noexcept { return percent_; }

private:
    void pick(std::size_t choice);
    std::shared_ptr<const TaxBoxArt> art_;
    int percent_ = 0;
    Choose choose_;
    ButtonRow buttons_;  // the six rates, then ACCEPT
};

// ---- the freighter box ------------------------------------------------------------------------------------------

inline constexpr render::Point kFreighterBoxAt{175, 137};
inline constexpr render::Rect kFreighterTextArea{194, 156, 252, 92};  // the text stands in the middle of it
inline constexpr render::Rect kFreighterSlider{212, 286, 207, 13};

// Picture and buttons of the freighter box.
struct FreighterBoxArt {
    std::shared_ptr<const render::Sprite> box{};  // in the colours of the map's palette
    // less, more, CANCEL, ACCEPT: normal / pressed
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 4> buttons{};
    std::shared_ptr<const render::FontSet> fonts{};
};
[[nodiscard]] Expected<std::shared_ptr<const FreighterBoxArt>, std::string> load_freighter_box_art(
    Assets& assets, const formats::Vga6Palette& screen_palette);

// A number between 0 and `most` with a slider; ACCEPT hands it to `done`, CANCEL and Escape close the box.
class FreighterBoxScreen final : public Screen {
public:
    using Done = std::function<Transition(int count)>;
    // What the box is opened with.
    struct Options {
        std::string text{};              // above the slider
        render::TextStyle text_style{};  // the original prints it in the style the panel was last written in
        int most = 0;
        // The original has the two keys the wrong way round: '+' takes one away, '-' adds one.
        bool swapped_keys = false;
    };
    FreighterBoxScreen(std::shared_ptr<const FreighterBoxArt> art, Options options, Done done);
    [[nodiscard]] std::string_view name() const noexcept override { return "freighter-box"; }
    [[nodiscard]] ScreenHelp help() const override { return help::whole_screen(help::kFreighters, HelpLook::map); }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool disables_map() const noexcept override { return true; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    Transition handle(const InputEvent& event) override;
    // Classic: the slider follows the button.
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton button) const override;
    void press_lost() override {
        sliding_ = false;
        buttons_.let_go();
    }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // Its four buttons; Page Up and Page Down click the bar ten further up or down.
    [[nodiscard]] MarkFields mark_fields() const override;
    // Remake: letting go of the slider clicks no button (docs/re/input-fields.md).
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override { return sliding_; }
    void draw(Surface& surface) override;
    [[nodiscard]] int value() const noexcept { return value_; }
    void set_value(int value) noexcept;

private:
    void slide_to(std::int32_t x) noexcept;
    std::shared_ptr<const FreighterBoxArt> art_;
    Options options_;
    int value_ = 0;
    bool sliding_ = false;
    Done done_;
    ButtonRow buttons_;
};

// ---- text boxes over the map --------------------------------------------------------------------------------------

// A notice box with a heading and lines that start at the left (the command summary; on the colony screen the parts of
// the output and the descriptions of buildings, `text_base` = kNoticeTextBase there).
class SummaryBoxScreen final : public Screen {
public:
    SummaryBoxScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                     std::string title, std::string text, std::uint8_t text_base = kNoticeTextBaseMap);
    [[nodiscard]] std::string_view name() const noexcept override { return "summary-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool disables_map() const noexcept override { return true; }
    Transition handle(const InputEvent& event) override;
    // A row or line counts where the button is let go (docs/re/input-fields.md): the whole screen is one field.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return one_field_key(key); }
    void draw(Surface& surface) override;
    [[nodiscard]] const std::string& text() const noexcept { return text_; }

private:
    std::shared_ptr<const NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::string title_;
    std::string text_;
    std::uint8_t text_base_;
};

}  // namespace openmoo2::ui
