// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Rules window of the new-game flow (issues #156, #165, docs/design/rule-options.md, docs/design/ui-screens.md
// "Remake-only screens"): a preset row, a "Bug fixes" page, a "Rule changes" page (Remake only) and a help line per
// option. Rules are chosen only here, before a game starts (open-decisions A5). Remake-only, so it has no original
// picture to match: flat panels on the new-game palette, the original's fonts, 640x480 like every screen.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Palette indices of the window's colours: background, panel, border, text, dim text, accent, selection, stub.
enum RulesColour : std::size_t {
    rc_back,
    rc_panel,
    rc_border,
    rc_text,
    rc_dim,
    rc_accent,
    rc_select,
    rc_stub,
    rc_count
};

struct RulesArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 9 (the new-game screens' palette)
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::array<std::uint8_t, rc_count> colours{
        {0, 1, 2, 3, 4, 5, 6, 7}};  // nearest palette entries of the wanted colours
    std::shared_ptr<const render::FontSet>
        fonts{};  // the game's fonts plus composed umlauts (render::with_composed_umlauts)
};

[[nodiscard]] Expected<std::shared_ptr<const RulesArt>, std::string> load_rules_art(Assets& assets);

inline constexpr std::int32_t kRulesRowTop = 104;
inline constexpr std::int32_t kRulesRowHeight = 22;
inline constexpr std::size_t kRulesRowsVisible = 11;

enum class RulesPage : std::uint8_t { fixes, changes };

struct RulesState {
    sim::RuleMode mode = sim::RuleMode::remake;
    std::vector<std::string> enabled{};  // sorted ids
    RulesPage page = RulesPage::fixes;
    std::size_t first = 0;                        // first visible row of the page
    std::optional<std::size_t> cursor{};          // row (index into the page's list) that the help line describes
    std::optional<std::size_t> pressed_button{};  // 0 back, 1 accept
    std::string note{};                           // one line under the list (why a click did nothing)
    bool dragging_thumb = false;                  // the scroll bar's thumb follows the pointer (#197)
    std::int32_t drag_offset = 0;                 // pointer y minus thumb top at the press
};

class RulesScreen final : public Screen {
public:
    using Accept = std::function<Transition(const std::vector<std::string>&)>;
    // `registry` must outlive the screen (the built-in one is static). `initial` is validated by the caller.
    RulesScreen(std::shared_ptr<const RulesArt> art, std::span<const sim::RuleOptionDef> registry, sim::RuleMode mode,
                std::vector<std::string> initial, Accept accept, Language language = Language::english);
    [[nodiscard]] std::string_view name() const noexcept override { return "rules"; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;
    [[nodiscard]] const RulesState& state() const noexcept { return state_; }

    // The registry entries listed on the current page, in order.
    [[nodiscard]] std::vector<const sim::RuleOptionDef*> page_rows() const;
    void set_preset(sim::RulePreset preset);
    void toggle(const sim::RuleOptionDef& def);
    // Scrolls the list by `rows` (positive = down), clamped; the mouse wheel and the scroll bar use it.
    void scroll_by(std::int32_t rows);
    [[nodiscard]] Language language() const noexcept { return language_; }

private:
    Transition click(render::Point p);
    std::shared_ptr<const RulesArt> art_;
    std::span<const sim::RuleOptionDef> registry_;
    Accept accept_;
    Language language_ = Language::english;
    RulesState state_{};
};

// Layout (screen pixels), shared by the screen and the tests.
[[nodiscard]] render::Rect rules_preset_rect(std::size_t index);  // 0 none, 1 all, 2 recommended, 3 custom
[[nodiscard]] render::Rect rules_tab_rect(std::size_t index);     // 0 bug fixes, 1 rule changes
[[nodiscard]] render::Rect rules_row_rect(std::size_t visible_row);
[[nodiscard]] render::Rect rules_button_rect(std::size_t index);  // 0 back, 1 accept
// The scroll bar at the right edge of the list (#197): the track, and the thumb for `first` of `total` rows (the whole
// track when everything is visible). `rules_first_for_thumb_top` maps a thumb top back to the first visible row.
[[nodiscard]] render::Rect rules_scroll_track_rect();
[[nodiscard]] render::Rect rules_scroll_thumb_rect(std::size_t first, std::size_t total);
[[nodiscard]] std::size_t rules_first_for_thumb_top(std::int32_t thumb_top, std::size_t total);
inline constexpr std::int32_t kRulesWheelRows = 3;  // rows per wheel notch

}  // namespace openmoo2::ui
