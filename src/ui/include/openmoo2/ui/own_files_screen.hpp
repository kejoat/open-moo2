// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The window "Own files" (#2979, #2980, docs/design/own-files.md; Remake only): which music, sounds and pictures of the
// player and of mods are in use, which are not and why. One list in groups in the look of the window Mods, below it
// what there is to say about the chosen line and where the folder is. It only shows: nothing is played or changed.
// Knows no files; whoever opens it hands over finished lines.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The two pages.
enum class OwnFilesPage : std::uint8_t { sounds, pictures };

// A line of the list (UTF-8).
struct OwnFileRow {
    enum class Kind : std::uint8_t {
        heading,  // of a group; cannot be chosen
        used,     // a file of the player or of a mod counts
        unused,   // a file that does not count
        game,     // the game's own
    };
    Kind kind = Kind::game;
    std::string title{};
    std::string side{};  // at the right: the file, or what becomes of it
    std::string text{};  // below the list while the line is chosen
};
struct OwnFileList {
    std::string sum{};     // above the list: how many are in use
    std::string folder{};  // below the list: where the files belong; its end is what counts when it is long
    std::vector<OwnFileRow> rows{};
};

inline constexpr std::size_t kOwnFilesButtons = 3;  // the other page, look again, close

// Where the parts of the window stand on a canvas. Larger letters need higher lines.
struct OwnFilesLayout {
    MetalPanel panel{};
    std::int32_t pitch = kMetalRowPitch;  // from one line of the list to the next
    std::int32_t text_pitch = 14;
    render::Point sum{};
    std::int32_t upper_rule = 0;
    render::Rect rows{};  // the lines of the list
    std::size_t visible = 0;
    render::Rect bar{};
    std::int32_t lower_rule = 0;
    render::Point folder{};
    render::Rect text{};  // about the chosen line
    std::size_t text_lines = 0;
    std::vector<render::Rect> buttons{};
    [[nodiscard]] render::Rect row(std::size_t visible_row) const noexcept;
};
[[nodiscard]] OwnFilesLayout own_files_layout(render::Size canvas, bool large_letters);

class OwnFilesScreen final : public Screen {
public:
    // The lines of a page in the language of now. `again`: the folders are looked at anew, else what was found at the
    // last look is only worded.
    using Source = std::function<OwnFileList(OwnFilesPage page, bool again)>;
    // Boxes with the whole text of a line whose text is too long for the window.
    using Read = std::function<Transition(const std::string& title, const std::string& text)>;
    OwnFilesScreen(std::shared_ptr<const MetalArt> art, OwnFilesPage page, Language language, Source source);
    void offer_read(Read read) { read_ = std::move(read); }

    [[nodiscard]] std::string_view name() const noexcept override { return "own-files"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override;
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool left_by_right_click(render::Point /*at*/) const override { return true; }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    [[nodiscard]] MarkFields mark_fields() const override;  // the line its keys stand on
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(page_); }
    void draw(Surface& surface) override;

    [[nodiscard]] OwnFilesPage page() const noexcept { return page_; }
    [[nodiscard]] const OwnFileList& list() const noexcept { return list_; }
    [[nodiscard]] const OwnFilesLayout& layout() const noexcept { return layout_; }
    [[nodiscard]] const ListScroller& scroller() const noexcept { return scroller_; }
    [[nodiscard]] std::optional<std::size_t> chosen() const noexcept { return chosen_; }
    [[nodiscard]] bool cut() const noexcept { return cut_; }  // the text shown does not fit (known once drawn)

private:
    void canvas_changed() override;
    void place_parts();
    void look_at_access();
    void take(OwnFileList list);
    void choose(std::size_t row);
    void step(std::int32_t lines);
    Transition key(const InputEvent& event);
    Transition press(std::size_t button);
    [[nodiscard]] Transition read_all() const;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;
    void draw_rows(NativePainter& painter) const;
    void draw_text(NativePainter& painter);

    std::shared_ptr<const MetalArt> art_;
    OwnFilesPage page_;
    LiveLanguage language_;
    Language shown_language_ = language_;  // that of `list_`
    Source source_;
    Read read_{};
    OwnFileList list_{};
    bool large_ = false;
    OwnFilesLayout layout_;
    ListScroller scroller_;
    ButtonRow buttons_;
    std::optional<std::size_t> chosen_{};
    bool cut_ = false;
};

}  // namespace openmoo2::ui
