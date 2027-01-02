// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The pictures of the Remake's menus (#538, #539, docs/design/menus.md), put together at run time from the player's
// own: the main menu's monitor with nine buttons, the wider game menu with twelve, the console of the options screen
// with six. Nothing is stretched: rows and columns of the player's pictures stand once more where both ends fit, and a
// new button is one of the player's buttons without its word. The words come from menu_letters.hpp.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/menu_letters.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

// The looks of a button: as it stands, under the pointer (main menu) or held (the two others), without use.
enum class MenuLook : std::uint8_t { plain, active, dimmed };
inline constexpr std::size_t kMenuLooks = 3;
template <class Picture>
using MenuFaces = std::array<Picture, kMenuLooks>;  // by MenuLook

// A picture as a sprite of the original's kind, for Surface::draw.
[[nodiscard]] std::shared_ptr<const render::Sprite> to_sprite(const PixelImage& image);

// ---- main menu --------------------------------------------------------------------------------------------------

// The six painted buttons of the player's data, in the original's order.
using PaintedMenu = std::array<MenuFaces<PixelImage>, 6>;
// Loads them; none when a picture has another size than the one the rows were measured on (a mod): then the original's
// menu is kept.
[[nodiscard]] std::optional<PaintedMenu> load_painted_menu(Assets& assets);
using MonitorButtons = std::array<MenuFaces<PixelImage>, kMainMenuRows.size()>;  // as kMainMenuRows
// The nine buttons. English keeps the painted words but MULTIPLAYER (#1847), German has all words in our letters.
[[nodiscard]] MonitorButtons make_monitor_buttons(const PaintedMenu& painted, const formats::Vga6Palette& palette,
                                                  Language language);
// The 640x480 `picture` of the menu or of its opening with the monitor 69 rows higher; `bare` = the painting without
// the monitor. The buttons painted in it stay where they were: put_monitor_buttons covers them.
inline constexpr std::int32_t kMonitorMoreRows = 69;
[[nodiscard]] render::Framebuffer8 grow_monitor(const render::Framebuffer8& bare, const render::Framebuffer8& picture);
// Lays the nine buttons into the grown picture number `opening` (0 .. 49) of the opening, turned and lit as the painted
// ones are in `before`, the same picture as it was. `looks`: how each of them stands.
void put_monitor_buttons(render::Framebuffer8& grown, const render::Framebuffer8& before,
                         const formats::Vga6Palette& palette, const MonitorButtons& buttons,
                         const std::array<MenuLook, kMainMenuRows.size()>& looks, std::size_t opening);

// ---- game menu --------------------------------------------------------------------------------------------------

struct GameMenuSource {
    PixelImage panel{};                                  // GAME.LBX 0
    std::array<std::array<PixelImage, 2>, 6> buttons{};  // 1 .. 6: up, held
    std::array<PixelImage, 2> dimmed{};                  // 27 (load), 28 (new game)
};
struct GameMenuPictures {
    PixelImage panel{};  // with the twelve buttons as they stand, Mods dimmed
    std::array<MenuFaces<PixelImage>, kGameMenuWords.size()> buttons{};
};
// `different_text`: every word in the second lettering (#2978), else the painted ones and ours like them.
[[nodiscard]] GameMenuPictures make_game_menu_pictures(const GameMenuSource& source,
                                                       const formats::Vga6Palette& palette, Language language,
                                                       std::int32_t softness = kLetterSoftness,
                                                       bool different_text = false);

// ---- options screen ---------------------------------------------------------------------------------------------

struct OptionsSource {
    PixelImage console{};                            // MULTIGM.LBX 1
    std::array<MenuFaces<PixelImage>, 5> buttons{};  // 2 .. 6; the last one, CANCEL, has no dimmed picture
};
struct OptionsPictures {
    PixelImage console{};  // without buttons
    std::array<MenuFaces<PixelImage>, kOptionsWords.size()> buttons{};
};
[[nodiscard]] OptionsPictures make_options_pictures(const OptionsSource& source, const formats::Vga6Palette& palette,
                                                    Language language, std::int32_t softness = kLetterSoftness);

}  // namespace openmoo2::ui
