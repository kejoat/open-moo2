// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The box over the colony screen in which the player picks the colony that the idle colonists go to
// (docs/re/colony-screen.md "Orders on the screen", issue #245).
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/colony_panel.hpp"
#include "openmoo2/ui/colony_scroll.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/scroll_bar.hpp"
#include "openmoo2/ui/wide_landscape.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kSendRows = 6;
inline constexpr std::int32_t kSendRowPitch = 38;
inline constexpr render::Rect kSendRowField{15, 52, 427, 32};  // the first row; the others kSendRowPitch apart
inline constexpr render::Point kSendUpAt{448, 52};
inline constexpr render::Point kSendDownAt{447, 243};
inline constexpr render::Point kSendCancelAt{352, 285};
inline constexpr render::Rect kSendTrack{449, 75, 9, 165};      // of the scroll bar
inline constexpr render::Rect kSendBarField{449, 75, 15, 165};  // its mouse field

// One colony in the list of the send box.
struct SendRow {
    std::uint16_t colony = 0;
    std::string name{};
    bool alarm = false;  // blockaded or with the plague: the name is red
    std::vector<sim::PopSight> pops{};
};

// Pictures of the send box.
struct ColonySendArt {
    std::shared_ptr<const render::Sprite> box{};
    std::shared_ptr<const render::Sprite> up{};
    std::shared_ptr<const render::Sprite> down{};
    std::shared_ptr<const render::Sprite> cancel_pressed{}, up_pressed{}, down_pressed{};
    std::shared_ptr<const render::Sprite> cancel{};
    std::vector<std::vector<ColonyPanelSprite>> pops{};  // the colonists of every row; y counts from the row's top
    std::shared_ptr<const ColonyPanelArt> panel{};       // the fonts and the carried colonists
};

[[nodiscard]] Expected<std::shared_ptr<const ColonySendArt>, std::string> load_colony_send_art(
    Assets& assets, const std::vector<SendRow>& rows, std::shared_ptr<const ColonyPanelArt> panel);

// `first` = the row shown at the top; the carried colonists hang at `pointer`. `left` = the box's column on a wide
// canvas.
void draw_colony_send_box(Surface& surface, const ColonySendArt& art, const std::vector<SendRow>& rows,
                          std::size_t first, std::optional<render::Point> pointer, std::int32_t left = 0);

// Box that lists colonies to send the carried colonists to.
class ColonySendBox final : public Screen {
public:
    // `pick` gets the chosen colony; a screen it pushes takes the box's place, otherwise the box just closes.
    using Pick = std::function<Transition(std::uint16_t colony)>;
    ColonySendBox(std::shared_ptr<const ColonySendArt> art, std::vector<SendRow> rows, Pick pick,
                  std::optional<render::Point> pointer = {}, std::shared_ptr<ColonyScroll> scroll = {});
    [[nodiscard]] std::string_view name() const noexcept override { return "colony-send-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    // Wide, because the colonists hang at the pointer wherever it is; the box itself keeps its size.
    [[nodiscard]] bool wide() const noexcept override { return true; }
    // The colony screen's: both share one frame of the picture.
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kLandscapeLargest; }
    [[nodiscard]] ScreenHelp help() const override;
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;
    Transition handle(const InputEvent& event) override;
    // Classic: the scroll bar follows the button.
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton button) const override;
    void press_lost() override { bar_hold_.let_go(); }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return original_letters(key, "", false);
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] MarkFields mark_fields() const override;  // the colonies in sight, then CANCEL
    std::int32_t scroll_list(std::int32_t lines) override;
    bool show_entry(std::int64_t name) override;
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override { return bar_hold_.held(); }
    void draw(Surface& surface) override;
    void draw_over_held(Surface& surface) override;
    [[nodiscard]] std::size_t first() const noexcept { return first_; }

private:
    [[nodiscard]] std::int32_t left() const;
    void scroll(std::int64_t rows);
    std::shared_ptr<const ColonySendArt> art_;
    std::vector<SendRow> rows_;
    Pick pick_;
    std::optional<render::Point> pointer_;
    std::shared_ptr<ColonyScroll> shared_;  // the colonies list's
    BarHold bar_hold_{};
    std::size_t first_ = 0;
};

}  // namespace openmoo2::ui
