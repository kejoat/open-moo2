// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's warning box (a picture of the player's own data with a centred paragraph, drawn over a screen): the
// picture is remapped to the screen palette with the original's colour search, the text uses colours of the remapped
// ramp (docs/re/planets-list.md "Warning box"). The remake draws it for a map star without listed planets; the notice
// box with CLOSE and the question box with YES / NO of the colony screens follow below.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/menu_colours.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr render::Point kWarningBoxAt{154, 144};  // the picture's top-left corner (331 x 191)
inline constexpr std::size_t kWarningBoxFrames = 7;      // the lights step 0..6 and back, one frame per pass

// Frames and text colours of the warning box.
struct WarningBoxArt {
    std::vector<std::shared_ptr<const render::Sprite>> frames{};  // remapped to the screen palette
    std::array<std::uint8_t, formats::kFontColourSlots> text_colours{};
};

// `screen_palette` is the palette the box is drawn on; `base_colour` the first colour of the text ramp in the picture's
// own palette (the original takes it from a table by the screen; 0xC0 on the planets list).
[[nodiscard]] Expected<std::shared_ptr<const WarningBoxArt>, std::string> load_warning_box_art(
    Assets& assets, const formats::Vga6Palette& screen_palette, std::uint8_t base_colour = 0xC0);

// Draws the box at kWarningBoxAt in light frame `frame` with `text` centred in it. `colours` (following the surface's
// palette): for a box remapped to another palette than the one it is drawn on.
void draw_warning_box(Surface& surface, const WarningBoxArt& art, const render::FontSet& fonts, std::string_view text,
                      std::size_t frame, MenuColours* colours = nullptr);

}  // namespace openmoo2::ui

// ---- the notice and confirmation boxes of the colony screens (docs/re/build-screen.md "Boxes", issue #193) ----------
namespace openmoo2::ui {

// CONFIRM.LBX: the question box (entry 0, 313 x 227) with YES (entry 1) and NO (entry 2) buttons of two frames.
struct ConfirmBoxArt {
    std::optional<formats::PalettePart> palette{};
    std::shared_ptr<const render::Sprite> box{};
    std::array<std::shared_ptr<const render::Sprite>, 2> yes{};
    std::array<std::shared_ptr<const render::Sprite>, 2> no{};
};
// TEXTBOX.LBX: the message box of variable height: top (entry 0), body (entry 1, clipped to the text), bottom
// (entry 2) and the CLOSE button (entry 3, two frames).
struct NoticeBoxArt {
    std::optional<formats::PalettePart> palette{};
    std::shared_ptr<const render::Sprite> top{};
    std::shared_ptr<const render::Sprite> body{};
    std::shared_ptr<const render::Sprite> bottom{};
    std::array<std::shared_ptr<const render::Sprite>, 2> close{};
};

[[nodiscard]] Expected<std::shared_ptr<const ConfirmBoxArt>, std::string> load_confirm_box_art(Assets& assets);
[[nodiscard]] Expected<std::shared_ptr<const NoticeBoxArt>, std::string> load_notice_box_art(Assets& assets);
// A plain dark box of our own without pictures, for words that must be read when the player's data have none (#2101).
[[nodiscard]] std::shared_ptr<const NoticeBoxArt> plain_notice_box_art();

// Geometry of the original's boxes (640 x 480), compared with captures (docs/re/build-screen.md "Boxes").
inline constexpr render::Point kConfirmBoxAt{161, 117};
inline constexpr render::Point kConfirmYesAt{235, 302};
inline constexpr render::Point kConfirmNoAt{345, 302};
inline constexpr render::Rect kConfirmYesField{235, 302, 52, 22};
inline constexpr render::Rect kConfirmNoField{345, 302, 52, 22};
// The text ramp of a box: the first of three colours of the box's own palette (box_text_colours 0xa64ab): a base by box
// kind (0xA0 notice, 0xE0 question) plus 3 x the group of the screen under the box: 2 for the colony screen, the
// colonies list, the build-queue popup and the landing scene, 1 for screen 10, 3 for screen 9, 0 for the others (the
// galaxy map, the planets list, ...).
[[nodiscard]] constexpr std::uint8_t box_text_base(std::uint8_t kind_base, std::uint8_t screen_group) noexcept {
    return static_cast<std::uint8_t>(kind_base + 3 * screen_group);
}
inline constexpr std::uint8_t kNoticeKindBase = 0xA0;
inline constexpr std::uint8_t kQuestionKindBase = 0xE0;
inline constexpr std::uint8_t kColonyScreenGroup = 2;
inline constexpr std::uint8_t kConfirmTextBase = box_text_base(kQuestionKindBase, kColonyScreenGroup);  // 0xE6
inline constexpr std::uint8_t kQuestionTextBase = 0xE3;  // the ramp of the colonise / outpost question (R strings)
inline constexpr std::uint8_t kNoticeTextBase = box_text_base(kNoticeKindBase, kColonyScreenGroup);  // 0xA6
// Over the galaxy map and the planets list (group 0): the notice box's dark and light shades there (#205).
inline constexpr std::uint8_t kNoticeTextBaseMap = box_text_base(kNoticeKindBase, 0);  // 0xA0
inline constexpr std::int32_t kConfirmTextX = 206;  // the lines are centred in x 206 .. 429
inline constexpr std::int32_t kConfirmTextWidth = 224;
inline constexpr std::int32_t kConfirmTextArea = 152;  // the text block is centred in 126 pixels from here
inline constexpr std::int32_t kConfirmTextMaxHeight = 126;
inline constexpr std::int32_t kNoticeBoxX = 130;           // over a full-width screen
inline constexpr render::Point kNoticeMapShift{-46, -19};  // over the galaxy map the box is centred in the map
inline constexpr std::int32_t kNoticeBoxWidth = 380;
inline constexpr std::int32_t kNoticeTextWidth = 339;
inline constexpr std::size_t kNoticeFont = 3;     // 13 high, lines 15 apart
inline constexpr std::int32_t kNoticeExtra = 85;  // box height = text height + 85 (top 42 + bottom 43)

// The notice box for a wrapped text of `text_height` pixels: the box's top-left and the position of the CLOSE button.
struct NoticeLayout {
    render::Point at{};
    render::Point close_at{};
    std::int32_t body_height = 0;  // rows of the body picture between the top and the bottom picture
};
[[nodiscard]] NoticeLayout notice_layout(std::int32_t text_height) noexcept;
// The same for a box over the middle of the galaxy map (the original's other place, for its help windows there).
[[nodiscard]] NoticeLayout map_box_layout(std::int32_t text_height) noexcept;

// The question: YES / NO (the hot keys Y and N, Enter = YES, Escape = NO). `answer` is called once with the choice and
// the box closes.
class ConfirmBoxScreen final : public Screen {
public:
    using Answer = std::function<void(bool yes)>;
    ConfirmBoxScreen(std::shared_ptr<const ConfirmBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                     std::string text, Answer answer, std::uint8_t text_base = kConfirmTextBase);
    // After the answer: what the app shows next (a notice or a further question). A `push` it returns replaces the
    // box, so the screen below sees no gap. Without it the box just closes.
    using FollowUp = std::function<Transition(bool yes)>;
    void set_follow_up(FollowUp follow_up) { follow_up_ = std::move(follow_up); }
    // Whether ENTER is a YES; off where he may just have pressed it for something else.
    void set_enter_counts(bool on) noexcept { enter_counts_ = on; }
    // A question whose YES counts for much (a broken treaty): YES and NO are places then, the mark begins on NO, and
    // Enter alone is no YES (docs/design/play-without-mouse.md; Classic has no places).
    void set_weighs() noexcept { weighs_ = true; }
    [[nodiscard]] MarkFields mark_fields() const override;
    // A letter the original's box does not hear ('y' or 'n', #2039); it counts with the original's keys only.
    void lose_key(char letter) noexcept { lost_key_ = letter; }
    [[nodiscard]] const std::string& text() const noexcept { return text_; }  // the question asked
    // The help of a question that has one.
    void set_help(ScreenHelp help) { help_ = std::move(help); }
    // A question of the program (leave, load, another copy of the data, play a map again) and none of the game that is
    // played: the guide of a campaign leaves its answer to the player (#1069).
    void set_beside_game() noexcept { beside_game_ = true; }
    [[nodiscard]] bool beside_game() const noexcept { return beside_game_; }
    [[nodiscard]] ScreenHelp help() const override { return help_; }
    [[nodiscard]] std::string_view name() const noexcept override { return "confirm-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool renews_map() const noexcept override { return true; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        const bool lost = key.key == Key::character && lost_key_ != 0 && key.character == lost_key_;
        return key.key == Key::enter ? KeyUse::click : key.key == Key::escape || lost ? KeyUse::nothing : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool has_field_at(render::Point at) const override { return button_field_at(at); }
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override { return 0; }
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;

private:
    Transition answer(bool yes);
    std::shared_ptr<const ConfirmBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::string text_;
    Answer answer_;
    std::uint8_t text_base_ = kConfirmTextBase;
    std::array<std::shared_ptr<const render::Sprite>, 2> held_{};  // YES and NO pressed, in the screen's colours
    FollowUp follow_up_{};
    bool enter_counts_ = true;
    bool weighs_ = false;
    char lost_key_ = 0;
    ScreenHelp help_{};
    bool beside_game_ = false;
};

// A notice with a CLOSE button (any click or key closes it).
class NoticeBoxScreen final : public Screen {
public:
    NoticeBoxScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                    std::string text, std::uint8_t text_base = kNoticeTextBase, render::Point shift = {});
    // Called once when the box closes: what the original does only then.
    void set_on_close(std::function<void()> on_close) { on_close_ = std::move(on_close); }
    [[nodiscard]] std::string_view name() const noexcept override { return "notice-box"; }
    [[nodiscard]] bool reads_on() const noexcept override { return true; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool renews_map() const noexcept override { return true; }
    Transition handle(const InputEvent& event) override;
    // The original's box is one field over the whole screen with the key Escape.
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter                        ? KeyUse::click
               : key.key == Key::escape && !ignores_escape_ ? KeyUse::own
                                                            : KeyUse::nothing;
    }
    // Where the original's notice does not hear Escape (#409, #2039); it counts with the original's keys only.
    void ignore_escape() noexcept { ignores_escape_ = true; }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    [[nodiscard]] const std::string& text() const noexcept { return text_; }
    void draw(Surface& surface) override;

private:
    std::shared_ptr<const NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::string text_;
    bool ignores_escape_ = false;
    std::uint8_t text_base_ = kNoticeTextBase;
    render::Point shift_{};
    std::function<void()> on_close_{};
};

// The box without text (its frame, the interior pattern and the CLOSE button) for a text of `text_height` pixels, and
// the text ramp of a box on `surface`'s palette: what a screen that prints its own lines in the box needs.
NoticeLayout draw_notice_frame(Surface& surface, const NoticeBoxArt& art, std::int32_t text_height,
                               std::int32_t close_shift = 0, render::Point shift = {});
NoticeLayout draw_notice_frame_at(Surface& surface, const NoticeBoxArt& art, const NoticeLayout& layout);
// The colours of a heading in font 5: the middle shade with light upper edges and dark lower ones.
[[nodiscard]] std::array<std::uint8_t, formats::kFontColourSlots> notice_title_ramp(const NoticeBoxArt& art,
                                                                                    const Surface& surface,
                                                                                    std::uint8_t text_base);
[[nodiscard]] std::array<std::uint8_t, formats::kFontColourSlots> notice_text_ramp(const NoticeBoxArt& art,
                                                                                   const Surface& surface,
                                                                                   std::uint8_t text_base);

// Draws the boxes without a screen (tests, comparison with captures): `palette` is what the box is drawn over.
void draw_confirm_box(Surface& surface, const ConfirmBoxArt& art, const render::FontSet& fonts, std::string_view text,
                      std::uint8_t text_base = kConfirmTextBase);
void draw_notice_box(Surface& surface, const NoticeBoxArt& art, const render::FontSet& fonts, std::string_view text,
                     std::uint8_t text_base = kNoticeTextBase, render::Point shift = {});

}  // namespace openmoo2::ui
