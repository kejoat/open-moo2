// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game menu's data and pictures; its input is in game_menu_screen.cpp.
#include "openmoo2/ui/game_menu.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "game_menu_layout.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

using namespace game_menu;

// Archives, palettes and backdrop.
constexpr std::string_view kArchive = "GAME.LBX";
constexpr std::string_view kMenuArchive = "MAINMENU.LBX";
constexpr std::size_t kMapPalette = 0;
constexpr std::size_t kMenuPalette = 5;
constexpr std::size_t kMenuBackdrop = 21;
constexpr std::size_t kMenuBareBackdrop = 1;

// GAME.LBX entries (docs/re/game-menu.md "Pictures").
constexpr std::array<std::size_t, 4> kPanelEntry{0, 29, 11, 14};
constexpr std::array<std::size_t, 6> kMainButtonEntry{1, 2, 3, 4, 5, 6};
constexpr std::size_t kVolumeEntry = 7;
constexpr std::size_t kCheckEntry = 9;
constexpr std::size_t kAcceptEntry = 10;
constexpr std::array<std::size_t, 2> kLoadButtonEntry{12, 13};
constexpr std::array<std::size_t, 2> kSaveButtonEntry{15, 13};
constexpr std::array<std::size_t, 3> kIconEntry{16, 17, 18};
constexpr std::size_t kMenuPanelEntry = 20;
constexpr std::array<std::size_t, 2> kMenuButtonEntry{21, 22};
constexpr std::array<std::size_t, 3> kMenuIconEntry{23, 24, 25};

// H string numbers of the option texts and of an empty slot.
constexpr std::array<std::size_t, kGameOptionCount> kOptionStrings{0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xAB, 0xAC,
                                                                   0xAD, 0xAE, 0xAF, 0xB0, 0xB1, 0x187};
constexpr std::size_t kEmptySlotString = 0x184;

// A font style with shade, body and light colour.
render::TextStyle text_style(std::size_t font, std::uint8_t shade, std::uint8_t body, std::uint8_t light) {
    render::TextStyle s;
    s.font = font;
    s.colours = {shade, body, light, body, body, body, body, body};
    return s;
}

// Draws relative to the panel's corner.
struct Painter {
    Surface& surface;
    const GameMenuArt& art;
    render::Point at;  // the panel's corner
    std::optional<render::ClipRect> clip;
    MenuColours* colours = nullptr;  // over a running game: every picture and text goes through it

    void picture(const std::shared_ptr<const render::Sprite>& sprite, render::Point p) const {
        if (colours != nullptr) {
            colours->draw(surface, sprite, {at.x + p.x, at.y + p.y});
        } else if (sprite) {
            surface.draw(*sprite, {at.x + p.x, at.y + p.y});
        }
    }
    void text(const render::TextStyle& style, render::Point p, std::string_view t) const {
        render::draw_text(surface.pixels(), *art.fonts, colours != nullptr ? colours->style(style) : style,
                          {at.x + p.x, at.y + p.y}, t, clip ? &*clip : nullptr);
    }
};

// The Remake's first page: what stands otherwise than in the panel's picture is drawn over it.
void draw_remake_page(const Painter& p, const GameMenuState& s) {
    for (std::size_t b = 0; b < kGameMenuWords.size(); ++b) {
        const bool dimmed = game_menu_dimmed(s, b);
        const MenuLook look = dimmed ? MenuLook::dimmed : s.active == b ? MenuLook::active : MenuLook::plain;
        if (look != MenuLook::plain) {
            p.picture(p.art.remake->buttons[b][static_cast<std::size_t>(look)], game_menu_button_at(b));
        }
    }
}

// The main page: pressed button and volume bars.
void draw_main_page(const Painter& p, const GameMenuState& s) {
    for (std::size_t b = 0; b < kMainButtons.size(); ++b) {
        // The panel shows the buttons as they stand: only a pressed one is drawn over it.
        if (s.pressed == kMainButtons[b]) {
            p.picture(p.art.main_buttons[b][1], kMainButtonAt[b]);
        }
    }
    const std::array<std::int32_t, 2> level{s.music, s.effects};
    for (std::size_t i = 0; i < level.size(); ++i) {
        const render::Point at{p.at.x + kSliderX, p.at.y + kSliderY[i]};
        render::ClipRect lit{at.x, at.y, at.x + level[i], at.y + 13};
        if (p.clip) {
            lit = {std::max(lit.x1, p.clip->x1), std::max(lit.y1, p.clip->y1), std::min(lit.x2, p.clip->x2),
                   std::min(lit.y2, p.clip->y2)};
        }
        if (p.art.volume_bar && lit.x1 <= lit.x2 && lit.y1 <= lit.y2) {
            p.surface.set_clip(lit);
            p.picture(p.art.volume_bar, {kSliderX, kSliderY[i]});
        }
        if (p.clip) {
            p.surface.set_clip(*p.clip);
        } else {
            p.surface.clear_clip();
        }
    }
}

// The settings page: check boxes with their keys.
void draw_settings_page(const Painter& p, const GameMenuState& s) {
    render::TextStyle style = text_style(kNameFont, 0x55, 0x7E, 0x55);
    style.outline_style = 4;
    style.outline_slot0 = std::uint8_t{0x55};
    style.hspace = 1;  // the font's own is 2
    for (std::size_t i = 0; i < kGameOptionCount; ++i) {
        const std::int32_t y = kOptionAt.y + static_cast<std::int32_t>(i) * kOptionPitch;
        p.picture(p.art.check[s.options.*(kGameOptionFields[i].field) ? 1 : 0], {kOptionAt.x, y});
        p.text(style, {kOptionTextX, y + 2}, p.art.option_texts[i]);
        if (kOptionKeys[i] != 0) {
            p.text(style, {kOptionKeyX, y + 2}, std::format("(ALT-F{})", kOptionKeys[i]));
        }
    }
    if (!s.more_settings.empty()) {
        const std::int32_t y = kOptionAt.y + static_cast<std::int32_t>(kGameOptionCount) * kOptionPitch;
        p.text(style, {kOptionTextX, y + 2}, s.more_settings);
        p.text(style, {kOptionKeyX, y + 2}, "(F10)");
    }
    if (s.pressed == GameMenuButton::accept) {
        p.picture(p.art.accept[1], kAcceptAt);
    }
}

// The load list's pager.
void draw_pager(const Painter& p, const GameMenuState& s) {
    const auto centred = [&p](const render::TextStyle& style, std::int32_t y, std::string_view t) {
        const std::int32_t w = render::text_width(*p.art.fonts, style, t);
        p.text(style, {kPager.x + (kPager.w - w) / 2, y}, t);
    };
    centred(game_menu_row_style(p.art, kNameFont, true), kPager.y,
            std::format("< {}/{} >", s.list + 1, s.lists.size()));
    centred(game_menu_row_style(p.art, kDateFont, false), kPager.y + kSecondLineDown, s.lists[s.list].label);
}

// The save name being typed, with its cursor.
void draw_name_edit(const Painter& p, const SaveNameEdit& e, const render::TextStyle& style, std::int32_t y) {
    if (e.field) {
        draw_edited_name(p.surface, *p.art.fonts, style, {p.at.x + kSaveNameX, p.at.y + y}, e.text, *e.field,
                         e.cursor_lit);
        return;
    }
    p.text(style, {kSaveNameX, y}, e.text);
    if (e.cursor_lit) {
        const std::string before = e.text.substr(0, e.cursor);
        p.text(style, {kSaveNameX + render::text_width(*p.art.fonts, style, before), y}, "_");
    }
}

// The load or save list.
void draw_list_page(const Painter& p, const GameMenuState& s) {
    const bool save = s.page == GameMenuPage::save;
    const auto& buttons = save ? p.art.save_buttons : p.art.load_buttons;
    const auto& places = save ? kSaveButtonAt : kLoadButtonAt;
    for (std::size_t b = 0; b < buttons.size(); ++b) {
        if (s.pressed == kListButtons[b]) {
            p.picture(buttons[b][1], places[b]);
        }
    }
    if (s.lists.empty()) {
        return;
    }
    const std::size_t list = save ? 0 : std::min(s.list, s.lists.size() - 1);
    for (std::size_t i = 0; i < kSaveRows; ++i) {
        const SaveRow& row = s.lists[list].rows[i];
        const std::int32_t y = kRowY + static_cast<std::int32_t>(i) * kRowPitch;
        const bool bright = list == 0 && s.last_slot == static_cast<int>(i) + 1;
        const render::TextStyle name = game_menu_row_style(p.art, kNameFont, bright);
        const render::TextStyle line = game_menu_row_style(p.art, kDateFont, bright);
        if (row.state != SaveRow::State::empty && row.icon < p.art.icons.size()) {
            p.picture(p.art.icons[row.icon], {kIconX, kIconDown + y});
        }
        if (save && s.edit && s.edit->row == i) {
            draw_name_edit(p, *s.edit, name, y);
        } else {
            p.text(name, {save ? kSaveNameX : kNameX, y},
                   row.state == SaveRow::State::empty ? p.art.empty_slot : row.name);
        }
        const std::int32_t x = save ? kSaveLineX : kNameX;
        p.text(line, {x, y + kSecondLineDown}, row.stardate);
        p.text(line, {x + kDateRight, y + kSecondLineDown}, row.date);
    }
    if (!save && s.lists.size() > 1) {
        draw_pager(p, s);
    }
}

}  // namespace

// The colours of a list line: the slot used last is bright.
render::TextStyle game_menu_row_style(const GameMenuArt& art, std::size_t font, bool bright) {
    if (art.main_menu) {
        return bright ? text_style(font, 0xFB, 0xFC, 0xFC) : text_style(font, 0xFE, 0xFF, 0xFF);
    }
    return bright ? text_style(font, 0x59, 0x7E, 0x5B) : text_style(font, 0x56, 0x5B, 0x59);
}

bool game_menu_dimmed(const GameMenuState& state, std::size_t button) noexcept {
    constexpr std::size_t kGameButtons = 4;  // save, load, new game, quit
    const MenuWord word = kGameMenuWords.at(button);
    return word == MenuWord::mods || (state.only_pages && button < kGameButtons) ||
           (state.save_shut && word == MenuWord::save);
}

// The panel's place: over the map or centred in the main menu.
render::Rect game_menu_panel(const GameMenuArt& art, GameMenuPage page) {
    if (art.remake && page == GameMenuPage::main) {  // wider to both sides
        const render::Size size = art.remake->panel->size;
        return {kGameMenuAt.x - kGameMenuWider / 2, kGameMenuAt.y, size.w, size.h};
    }
    const auto& panel = art.panels[static_cast<std::size_t>(page)];
    const render::Size size = panel ? panel->size : render::Size{279, 378};
    if (!art.main_menu) {
        return {kGameMenuAt.x, kGameMenuAt.y, size.w, size.h};
    }
    return {(kScreenSize.w - size.w) / 2, (kScreenSize.h - size.h) / 2, size.w, size.h};
}

namespace {

// The Remake's first page from the player's pictures; null when one has another size than those the cuts were measured
// on (a mod): then the original's page stays.
std::shared_ptr<const RemakeGameMenu> make_remake_page(const GameMenuArt& art, Assets& assets, Language language) {
    constexpr render::Size kPanelSize{279, 378};
    constexpr std::array<std::size_t, 2> kDimmedEntry{27, 28};
    constexpr std::int32_t kButtonWidth = 91, kLeastHeight = 27;
    GameMenuSource source;
    const auto fits = [](const PixelImage& i) { return i.size.w == kButtonWidth && i.size.h >= kLeastHeight; };
    bool known = true;
    source.panel = to_pixels(*art.panels[0]);
    known = source.panel.size == kPanelSize;
    for (std::size_t b = 0; b < source.buttons.size(); ++b) {
        for (std::size_t f = 0; f < 2; ++f) {
            source.buttons.at(b).at(f) = to_pixels(*art.main_buttons[b][f]);
            known = known && fits(source.buttons.at(b).at(f));
        }
    }
    for (std::size_t k = 0; k < kDimmedEntry.size(); ++k) {
        const auto sprite = assets.sprite(kArchive, kDimmedEntry.at(k), 0);
        if (sprite) {
            source.dimmed.at(k) = to_pixels(**sprite);
        }
        known = known && fits(source.dimmed.at(k));
    }
    if (!known) {
        OPENMOO2_LOG_INFO("ui", "game menu: pictures of another size, the original's first page is kept");
        return nullptr;
    }
    const GameMenuPictures pictures = make_game_menu_pictures(source, art.made_for.value_or(art.palette), language);
    auto out = std::make_shared<RemakeGameMenu>();
    out->language = language;
    out->panel = to_sprite(pictures.panel);
    for (std::size_t b = 0; b < pictures.buttons.size(); ++b) {
        for (std::size_t look = 0; look < kMenuLooks; ++look) {
            out->buttons.at(b).at(look) = to_sprite(pictures.buttons.at(b).at(look));
        }
    }
    return out;
}

// The main menu behind the load list with the Remake's nine buttons; the original's picture when they cannot be made.
std::shared_ptr<const render::Sprite> remake_backdrop(const GameMenuArt& art, Assets& assets, Language language,
                                                      bool can_continue) {
    const auto painted = load_painted_menu(assets);
    if (!painted) {
        return art.backdrop;
    }
    Surface bare;
    bare.set_palette(art.palette);
    if (art.backdrop_palette) {
        bare.apply(*art.backdrop_palette);
    }
    bare.draw(*art.bare_backdrop, {0, 0});
    Surface menu = bare;
    menu.draw(*art.backdrop, {0, 0});
    render::Framebuffer8 grown = grow_monitor(bare.pixels(), menu.pixels());
    constexpr std::size_t kFinished = 49;  // the picture of the opening that this one is like
    std::array<MenuLook, kMainMenuRows.size()> looks{};
    for (std::size_t row = 0; row < looks.size(); ++row) {
        const MenuWord word = kMainMenuRows.at(row).word;
        const bool dimmed = word == MenuWord::mods || (word == MenuWord::continue_game && !can_continue);
        looks.at(row) = dimmed ? MenuLook::dimmed : MenuLook::plain;
    }
    put_monitor_buttons(grown, menu.pixels(), bare.palette(), make_monitor_buttons(*painted, bare.palette(), language),
                        looks, kFinished);
    PixelImage out(grown.size());
    std::ranges::copy(grown.pixels(), out.pixels.begin());
    return to_sprite(out);
}

}  // namespace

// Loads the pictures and texts of the menu; the first failure is the error.
Expected<std::shared_ptr<const GameMenuArt>, std::string> load_game_menu_art(Assets& assets, bool main_menu,
                                                                             std::optional<Language> remake,
                                                                             bool can_continue) {
    auto art = std::make_shared<GameMenuArt>();
    art->main_menu = main_menu;
    std::string error;
    const auto failed = [&error](const std::string& e) {
        if (error.empty()) {
            error = e;
        }
    };
    const auto sprite = [&](std::string_view archive, std::size_t entry,
                            std::size_t frame) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(archive, entry, frame);
        if (!s) {
            failed(s.error());
            return nullptr;
        }
        return *s;
    };
    const auto button = [&](std::size_t entry) {
        return GameMenuArt::Button{sprite(kArchive, entry, 0), sprite(kArchive, entry, 1)};
    };
    if (auto palette = assets.font_palette(main_menu ? kMenuPalette : kMapPalette)) {
        art->palette = (*palette)->colours;
        art->pointer_images = *palette;
    } else {
        failed(palette.error());
    }
    if (main_menu) {
        art->backdrop = sprite(kMenuArchive, kMenuBackdrop, 0);
        art->bare_backdrop = sprite(kMenuArchive, kMenuBareBackdrop, 0);
        if (auto picture = assets.picture(kMenuArchive, kMenuBackdrop)) {
            art->backdrop_palette = (*picture)->palette;
        }
        art->panels[static_cast<std::size_t>(GameMenuPage::load)] = sprite(kArchive, kMenuPanelEntry, 0);
        art->load_buttons = {button(kMenuButtonEntry[0]), button(kMenuButtonEntry[1])};
    } else {
        for (std::size_t i = 0; i < art->panels.size(); ++i) {
            art->panels[i] = sprite(kArchive, kPanelEntry[i], 0);
        }
        for (std::size_t i = 0; i < art->main_buttons.size(); ++i) {
            art->main_buttons[i] = button(kMainButtonEntry[i]);
        }
        if (auto map = galaxy_map_palette(assets)) {
            art->made_for = *map;
        } else {
            failed(map.error());
        }
        art->volume_bar = sprite(kArchive, kVolumeEntry, 0);
        art->check = button(kCheckEntry);
        art->accept = button(kAcceptEntry);
        art->load_buttons = {button(kLoadButtonEntry[0]), button(kLoadButtonEntry[1])};
        art->save_buttons = {button(kSaveButtonEntry[0]), button(kSaveButtonEntry[1])};
    }
    for (std::size_t i = 0; i < art->icons.size(); ++i) {
        art->icons[i] = sprite(kArchive, main_menu ? kMenuIconEntry[i] : kIconEntry[i], 0);
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        failed(fonts.error());
    }
    if (auto h = assets.h_strings()) {
        const auto text = [&h](std::size_t number) {
            auto t = (*h)->at(number);
            return t ? std::string{*t} : std::string{};
        };
        for (std::size_t i = 0; i < kOptionStrings.size(); ++i) {
            art->option_texts[i] = text(kOptionStrings[i]);
        }
        art->empty_slot = text(kEmptySlotString);
    } else {
        failed(h.error());
    }
    Surface screen;
    screen.set_palette(art->palette);
    if (art->backdrop_palette) {
        screen.apply(*art->backdrop_palette);
    }
    if (auto warning = load_warning_box_art(assets, screen.palette())) {
        art->warning = *warning;
    } else {
        failed(warning.error());
    }
    if (!error.empty()) {
        OPENMOO2_LOG_WARN("ui", "game menu: not loaded: {}", error);
        return Unexpected<std::string>{std::format("game menu: {}", error)};
    }
    if (remake && !main_menu) {
        art->remake = make_remake_page(*art, assets, *remake);
    }
    if (remake && main_menu) {
        art->backdrop = remake_backdrop(*art, assets, *remake, can_continue);
    }
    return std::shared_ptr<const GameMenuArt>{std::move(art)};
}

// Height shown after `step` steps of the slide-in.
std::int32_t game_menu_slide(std::int32_t height, std::int32_t step) noexcept {
    std::int32_t out = 0;
    for (std::int32_t n = 1; n <= step; ++n) {
        out += height * n / 100;
    }
    return std::min(out, height);
}

// Draws the menu at this state.
void draw_game_menu(Surface& surface, const GameMenuArt& art, const GameMenuState& state, const FrameSides* sides,
                    MenuColours* colours) {
    const render::Rect panel = game_menu_panel(art, state.page);
    std::optional<MenuColours> own;
    if (colours == nullptr && art.made_for) {
        colours = &own.emplace(*art.made_for);
    }
    if (colours != nullptr) {
        colours->follow(surface.palette());  // the palette of the screen below
    }
    Painter p{surface, art, {panel.x, panel.y}, std::nullopt, colours};
    surface.clear_clip();
    if (art.main_menu) {
        surface.set_palette(art.palette);
        surface.set_pointer_images(art.pointer_images);
        if (art.backdrop_palette) {
            surface.apply(*art.backdrop_palette);
        }
        if (sides != nullptr) {
            sides->paint(surface);
        } else if (art.backdrop) {
            surface.draw(*art.backdrop, {0, 0});
        }
    }
    if (state.slide && *state.slide < panel.h) {
        const std::int32_t out = std::max(*state.slide, 0);
        p.clip = render::ClipRect{panel.x, panel.y, panel.x + panel.w, panel.y + out + 1};
        p.at.y += out - panel.h - 4;
        surface.set_clip(*p.clip);
    }
    const bool remake_page = art.remake && state.page == GameMenuPage::main;
    p.picture(remake_page ? art.remake->panel : art.panels[static_cast<std::size_t>(state.page)], {0, 0});
    switch (state.page) {
        case GameMenuPage::main:
            if (remake_page) {
                draw_remake_page(p, state);
            } else {
                draw_main_page(p, state);
            }
            break;
        case GameMenuPage::settings:
            draw_settings_page(p, state);
            break;
        case GameMenuPage::load:
        case GameMenuPage::save:
            draw_list_page(p, state);
            break;
    }
    surface.clear_clip();
}

}  // namespace openmoo2::ui
