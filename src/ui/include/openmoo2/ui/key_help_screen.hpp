// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The list of keys (F1, #234): a help box like the original's own (ui/native_look.hpp, #233) over the current screen,
// with two columns. Any key or a click closes it.
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The lines that apply: those whose comfort is switched on.
[[nodiscard]] std::vector<KeyHelp> active_key_help(const ComfortFeatures& on);

// Where the second column starts, from the first one.
inline constexpr std::int32_t kKeyHelpMeaningX = 112;

class KeyHelpScreen final : public Screen {
public:
    // `fonts` with composed umlauts (render::with_composed_umlauts).
    KeyHelpScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                  const ComfortFeatures& on, Language language, const KeyBindings& keys = {});
    [[nodiscard]] std::string_view name() const noexcept override { return "key-help"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

private:
    std::shared_ptr<const NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::vector<KeyHelp> lines_;
    KeyBindings keys_;
    Language language_;
};

}  // namespace openmoo2::ui
