// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's help box (docs/re/help-areas.md "The box"): a record of the player's help archive with the records it
// is chained to, one below the other, each with a title, a text and sometimes the picture of the button it explains.
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kHelpMaxPages = 9;

struct HelpPage {
    std::string title{};  // empty = no title row
    std::string text{};
    std::shared_ptr<const render::Sprite> picture{};
    render::Rect shown{};          // the part of the picture that has pixels
    bool new_game_button = false;  // the picture is a switch or button of the new game screen, the one just clicked
};

struct HelpWindowArt {
    std::shared_ptr<const NoticeBoxArt> box{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::vector<HelpPage> pages{};
    // Remake: the lines of a table text that use no column are wrapped to the box's width (#312); Classic prints them
    // in one line as the original does, even where that runs out of the box.
    bool wrap_table_lines = false;
    // Remake: a box higher than the screen (long French texts) moves its texts closer together until it is whole; the
    // original cuts it at the top and the bottom (#2481).
    bool whole_on_screen = false;
};

// How many records the player's help archive has.
[[nodiscard]] std::size_t help_record_count(Assets& assets);
// The pages that record `record` opens. Errors name the record; a picture that cannot be read is left out. `remake`:
// both differences of HelpWindowArt.
[[nodiscard]] Expected<std::vector<HelpPage>, std::string> load_help_pages(Assets& assets, std::size_t record);
// Remake: `drop_new_game_buttons` leaves out the pictures of the new game screen's own buttons, so that the headline
// has the whole width (#2456); Classic shows them as the original does.
[[nodiscard]] Expected<std::shared_ptr<const HelpWindowArt>, std::string> load_help_window(
    Assets& assets, std::size_t record, bool remake = false, bool drop_new_game_buttons = false);

void draw_help_window(Surface& surface, const HelpWindowArt& art, HelpLook look);

// Any click or key closes it; with the original's keys only Escape and the function keys do, and Enter as a click.
class HelpWindow final : public Screen {
public:
    HelpWindow(std::shared_ptr<const HelpWindowArt> art, HelpLook look) : art_(std::move(art)), look_(look) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "help-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // A click counts where and when the button is let go, as in the original.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return one_field_key(key, true); }
    void draw(Surface& surface) override;
    [[nodiscard]] render::Rect box() const;  // where the box stands in the 640x480 frame

    // Remake (#305): a button below (or above) the box that opens the record in the encyclopedia. The box itself and
    // what closes it stay as they are.
    using More = std::function<Transition()>;
    void set_more(std::size_t record, std::shared_ptr<const MetalArt> look, std::string label, More more) {
        record_ = record;
        metal_ = std::move(look);
        label_ = std::move(label);
        more_ = std::move(more);
    }
    [[nodiscard]] std::size_t record() const noexcept { return record_; }
    [[nodiscard]] std::optional<render::Rect> more_rect() const;

private:
    std::shared_ptr<const HelpWindowArt> art_;
    HelpLook look_;
    std::size_t record_ = 0;
    std::shared_ptr<const MetalArt> metal_{};
    std::string label_{};
    More more_{};
};

// The box for ScreenStack::set_help_opener; null (and a line in the log) when the record cannot be read.
[[nodiscard]] std::unique_ptr<Screen> open_help_window(Assets& assets, std::size_t record, HelpLook look,
                                                       bool remake = false, bool drop_new_game_buttons = false);

}  // namespace openmoo2::ui
