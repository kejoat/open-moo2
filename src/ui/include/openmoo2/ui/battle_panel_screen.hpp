// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The page for the tiles of a battle's panel (#1015, S120, docs/design/menus.md): for each side its tiles in their
// order, every one "own tile", "as a tab" or "hidden", with two arrows that move it. Every change is told at once, so a
// battle has it when the menu is left; a small picture below the lists shows the panel as it is now (#1099). The three
// buttons are those of every page (page_buttons.hpp).
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "openmoo2/core/battle_panel.hpp"
#include "openmoo2/ui/battle_panel_preview.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/page_buttons.hpp"

namespace openmoo2::ui {

// The lines of the page: a heading above the tiles of each side.
inline constexpr std::size_t kPanelPageLines = 12;
[[nodiscard]] render::Rect panel_page_line_rect(std::size_t line) noexcept;
[[nodiscard]] render::Rect panel_page_arrow_rect(std::size_t line, bool later) noexcept;
// The room for the picture of the panel, between the lists and the note.
[[nodiscard]] render::Rect panel_page_picture_room() noexcept;

class BattlePanelScreen final : public Screen {
public:
    using Handler = std::function<void(const BattlePanelTiles&)>;
    // `width`, `numbers`: the picture a battle has now and whether its weapons may have numbers, for what the page says
    // about tiles that have no room.
    BattlePanelScreen(std::shared_ptr<const MetalArt> art, const BattlePanelTiles& tiles, std::int32_t width,
                      bool numbers, Language language, Handler handler);
    [[nodiscard]] std::string_view name() const noexcept override { return "battle-panel-page"; }
    // The line Space and Enter change.
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override { return focus_; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override { buttons_.let_go(); }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_); }
    [[nodiscard]] MarkFields mark_fields() const override;  // the line its keys stand on
    void draw(Surface& surface) override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;

    // The picture of the panel; without one the page is as it was before.
    void set_preview(std::shared_ptr<BattlePanelPreview> preview) { preview_ = std::move(preview); }
    // The width a battle would have now, asked at every drawing: the window may change while the page is open.
    void set_width_now(std::function<std::int32_t()> width) { width_now_ = std::move(width); }

    [[nodiscard]] const BattlePanelTiles& tiles() const noexcept { return tiles_; }
    // What stands under the list: how the page works, or that the tile in focus has no room now.
    [[nodiscard]] std::string note() const;

private:
    // A tile of the lists by its line.
    struct Row {
        bool own = true;
        std::size_t at = 0;
    };
    [[nodiscard]] static std::optional<Row> row_of(std::size_t line) noexcept;
    [[nodiscard]] static std::size_t line_of(const Row& row) noexcept;
    [[nodiscard]] std::span<BattleTile> side(bool own) noexcept;
    [[nodiscard]] std::span<const BattleTile> side(bool own) const noexcept;
    [[nodiscard]] std::optional<std::size_t> line_at(render::Point at) const noexcept;
    [[nodiscard]] std::optional<std::string> no_room(const Row& row) const;
    void step(std::size_t line, int direction);
    void move(std::size_t line, int direction);
    void changed();
    Transition key(const InputEvent& event);
    Transition press(PageButton button);
    Transition cancel();

    std::shared_ptr<const MetalArt> art_;
    BattlePanelTiles tiles_;
    BattlePanelTiles opened_;
    std::int32_t width_;
    std::shared_ptr<BattlePanelPreview> preview_{};
    std::function<std::int32_t()> width_now_{};
    bool numbers_;
    LiveLanguage language_;
    Handler handler_;
    ButtonRow buttons_;
    std::optional<std::size_t> focus_{};  // the line
};

}  // namespace openmoo2::ui
