// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The import screen (issue #292): the first thing a new player sees. It needs nothing of the game (no picture, no font:
// the game's own files are what it fetches), so it has its own simple look and the program's own small font. English
// and German, mouse and keys, the same in Remake and Classic. Logic and texts: import_flow.hpp, import_texts.hpp.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

#include "openmoo2/app/import_flow.hpp"
#include "openmoo2/app/import_texts.hpp"
#include "openmoo2/core/access_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// What the screen needs from its surroundings; every function may be empty (tests).
struct ImportScreenHost {
    std::function<void()>
        choose_folder{};                   // opens the system dialog for a folder; the answer comes through poll_dialog
    std::function<void()> choose_image{};  // the same for a disc image (or a patch archive)
    std::function<std::optional<std::filesystem::path>()> poll_dialog{};  // the chosen path once, else nothing
    std::function<ui::Transition()> start_game{};  // after a successful import; empty = the screen ends (started())
    // Set when the screen was opened again from the settings of the running program: leaving (Cancel, Esc) goes back to
    // the game with nothing changed, and after a successful import the only way on is `start_game` (a restart).
    std::function<ui::Transition()> leave{};
    std::string warning{};    // takes the place of the first sentences, UTF-8
    bool game_saved = false;  // opened again: the running game was saved before, and the page after the import says so
    // Accessibility (#297), offered on the first start: with `keep_access` set, the page after the import shows the
    // switches (starting at `access`) and hands every change over.
    AccessSettings access{};
    // The language of the game's texts: with `keep_data_language` set, the page after the import has a button for it
    // when the copy has several, and hands every choice over (#1565).
    DataLanguage data_language = DataLanguage::automatic;
    std::function<void(DataLanguage)> keep_data_language{};
    std::function<void(const AccessSettings&)> keep_access{};
};

// The buttons of the screen.
enum class ImportButton : std::uint8_t {
    folder,
    image,
    drive,
    patch,  // while a copy older than 1.31 is selected: the official patch for it
    remove,
    import_now,
    quit,
    start,
    texts,  // after the import, when the copy has several languages: the next one
    back,
    cancel,
    stop_check  // while a copy is being checked: stops the check
};

// Where things stand on the 640x480 picture; the tests check that the German texts fit these boxes.
namespace import_layout {
inline constexpr std::int32_t kRight = 624;  // everything ends here, 16 pixels from the edge as at the left
inline constexpr render::Rect kList{16, 114, 416, 132};
inline constexpr std::int32_t kRowHeight = 26;
inline constexpr std::int32_t kRows = 5;  // rows that fit into kList
inline constexpr render::Rect kDetail{16, 258, 608, 144};
inline constexpr render::Rect kProgressBox{16, 128, 608, 284};  // the explanation while importing
inline constexpr render::Rect kPageBox{16, 56, 608, 356};       // the explanation after the import, or after an error
inline constexpr std::int32_t kBodyScale = 1;
inline constexpr std::int32_t kHeadScale = 2;
inline constexpr std::int32_t kBodyLine = 13;     // pixels per line of body text
inline constexpr std::int32_t kDetailLines = 10;  // lines of body text that fit into kDetail
inline constexpr render::Size kSideButton{176, 30};
inline constexpr render::Size kMainButton{200, 36};
inline constexpr render::Size kPatchButton{192, 36};  // between the two main buttons
inline constexpr std::int32_t kButtonPad = 8;         // space left and right of a label inside a button
// Where a button stands.
[[nodiscard]] render::Rect button_rect(ImportButton button) noexcept;
// Accessibility under the result of the first start: the box and its lines, 0 = the choice for colour blindness, then
// the switches.
inline constexpr render::Rect kAccessBox{16, 252, 608, 160};
inline constexpr std::int32_t kAccessPitch = 19;
[[nodiscard]] render::Rect access_rect(std::size_t i) noexcept;
}  // namespace import_layout

// The import screen: draws the flow's state and passes the player's input to it.
class ImportScreen final : public ui::Screen {
public:
    ImportScreen(ImportFlow& flow, Language language, ImportScreenHost host);

    [[nodiscard]] std::string_view name() const noexcept override { return "import"; }
    // The import comes to its end by itself.
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(view_.phase); }
    // True while a copy is being looked at or the list is being searched (the Stop button is shown).
    [[nodiscard]] bool checking() const noexcept { return view_.searching || !view_.busy.empty(); }
    ui::Transition handle(const ui::InputEvent& event) override;
    ui::Transition tick() override;
    void draw(ui::Surface& surface) override;
    [[nodiscard]] ui::ClickSound click_sound(render::Point) const override { return ui::ClickSound::none; }

    // The player pressed "Start the game" (or Enter on that page) and no start_game function took over.
    [[nodiscard]] bool started() const noexcept { return started_; }
    // Opened from the settings of the running program (host.leave is set).
    [[nodiscard]] bool reopened() const noexcept { return static_cast<bool>(host_.leave); }
    // The buttons that are shown (and enabled) on the current page, for tests and the drawing.
    struct ShownButton {
        ImportButton id{};
        render::Rect rect{};
        std::string label{};
        bool enabled = true;
    };
    [[nodiscard]] std::vector<ShownButton> buttons() const;
    // The text the detail box shows at the moment, as it is wrapped.
    [[nodiscard]] std::vector<std::string> detail_lines() const;
    // The language the game's texts will have (only after an import).
    [[nodiscard]] DataLanguage texts_language() const;
    // True on the page that shows the accessibility switches.
    [[nodiscard]] bool offers_access() const noexcept;

private:
    // What a button or key does.
    ui::Transition press(ImportButton button);
    ui::Transition leave();
    // Takes the next language of the game's texts and keeps it.
    void next_texts_language();
    // Line 0 goes to the next kind of colour blindness, the others flip a switch.
    void flip_access(std::size_t line);
    [[nodiscard]] std::string detail_text() const;
    [[nodiscard]] std::string restart_text() const;
    [[nodiscard]] bool unplayable() const;
    [[nodiscard]] std::string unplayable_text() const;
    // The patches for entry `index`, as the last snapshot has them.
    [[nodiscard]] EntryUpgrade upgrade_of(std::size_t index) const;

    ImportFlow& flow_;
    Language language_;
    ImportScreenHost host_;
    FlowSnapshot view_{};
    std::optional<ImportButton> hover_{};
    std::size_t first_row_ = 0;  // first visible list row
    std::int32_t clock_ = 0;
    bool started_ = false;
};

}  // namespace openmoo2::app
