// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The list of keys (F1, #234): a help box like the original's own (ui/native_look.hpp, #233) over the current screen,
// with two columns. Any key or a click closes it. More lines than fit at 640 x 480 are scrolled with the wheel, the
// arrow keys and the page keys.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The lines that apply: those whose comfort is switched on, in a campaign its own, and in a game with scripts of mods
// (`mod_pages`) the keys of their pages and panels.
[[nodiscard]] std::vector<KeyHelp> active_key_help(const ComfortFeatures& on, bool campaign = false,
                                                   bool mod_pages = false);

// Where the second column starts, from the first one.
inline constexpr std::int32_t kKeyHelpMeaningX = 112;
// One line as it is drawn: the keys, the meaning and where the meaning starts.
struct KeyHelpRow {
    std::string keys{};
    std::string meaning{};
    std::int32_t meaning_x = kKeyHelpMeaningX;
};
// The columns for these lines (keys and meaning, UTF-8) in a box `room` wide: the second column moves right until the
// longest keys are clear of it. Keys too long for that are written shorter; a line that is still too long starts its
// meaning later and, as a last resort, cuts it.
[[nodiscard]] std::vector<KeyHelpRow> key_help_rows(std::vector<KeyHelpRow> lines, std::int32_t room,
                                                    const std::function<std::int32_t(std::string_view)>& width_of);
// The lines the box holds at 640 x 480.
inline constexpr std::size_t kKeyHelpRows = 28;

// The list of keys in a box, scrolled when it is long.
class KeyHelpScreen final : public Screen {
public:
    // `fonts` with composed umlauts (render::with_composed_umlauts).
    KeyHelpScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                  const ComfortFeatures& on, Language language, const KeyBindings& keys = {}, bool campaign = false,
                  bool mod_pages = false);
    // The same for a screen with keys of its own (editor_keys.hpp).
    KeyHelpScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                  std::vector<KeyHelp> lines, Language language, const KeyBindings& keys = {});
    [[nodiscard]] std::string_view name() const noexcept override { return "key-help"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // A row or line counts where the button is let go (docs/re/input-fields.md): the whole screen is one field.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    void draw(Surface& surface) override;

    // The line shown at the top.
    [[nodiscard]] std::size_t first() const noexcept { return first_; }
    [[nodiscard]] const std::vector<KeyHelp>& lines() const noexcept { return lines_; }

private:
    std::shared_ptr<const NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::vector<KeyHelp> lines_;
    KeyBindings keys_;
    LiveLanguage language_;
    std::size_t first_ = 0;

    void scroll(std::int32_t rows) noexcept;
};

}  // namespace openmoo2::ui
