// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/new_game_screens.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <limits>
#include <span>
#include <utility>

#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/empire_room.hpp"
#include "openmoo2/ui/key_sounds.hpp"
#include "openmoo2/ui/menu_space.hpp"
#include "openmoo2/ui/more_empires_art.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/wrapped_text.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kMainMenu = "MAINMENU.LBX";
constexpr std::string_view kNewGame = "NEWGAME.LBX";
constexpr std::string_view kRaceOpt = "RACEOPT.LBX";
constexpr std::size_t kRaceOptBackground = 4;  // the custom race screen
constexpr std::size_t kRaceOptCover = 6;       // covers its buttons and numbers for the screens after it
constexpr render::Point kCoverAt{0, 430};
constexpr std::string_view kRaceSel = "RACESEL.LBX";
constexpr std::size_t kMenuPalette = 5;
constexpr std::size_t kNewGamePalette = 9;

// Loads one sprite or records the first error.
// Loads the pictures of one screen and keeps the first error, so a loader checks once at the end.
class Loader {
public:
    explicit Loader(Assets& assets, std::string screen) : assets_(&assets), screen_(std::move(screen)) {}
    std::shared_ptr<const render::Sprite> sprite(std::string_view archive, std::size_t entry, std::size_t frame = 0) {
        auto s = assets_->sprite(archive, entry, frame);
        if (!s) {
            note(s.error());
            return nullptr;
        }
        return *s;
    }
    std::optional<formats::PalettePart> palette_part(std::string_view archive, std::size_t entry) {
        auto p = assets_->picture(archive, entry);
        if (!p) {
            note(p.error());
            return std::nullopt;
        }
        return (*p)->palette;
    }
    void note(const std::string& e) {
        if (error_.empty()) {
            error_ = std::format("{}: {}", screen_, e);
        }
    }
    [[nodiscard]] const std::string& error() const { return error_; }

private:
    Assets* assets_;
    std::string screen_;
    std::string error_;
};

// A palette of FONTS.LBX (with the pointer pictures), or null and the error noted.
std::shared_ptr<const formats::PaletteEntry> palette_entry(Loader& l, Assets& assets, std::size_t n) {
    auto p = assets.font_palette(n);
    if (!p) {
        l.note(p.error());
        return nullptr;
    }
    return *p;
}

// The frame of pipes with the grid: the part of the larger one behind the screen, else the original's picture.
void draw_background(Surface& s, const FrameSides* sides, const render::Sprite& frame,
                     const render::Sprite* cover = nullptr) {
    if (sides != nullptr) {
        sides->paint(s);
        return;
    }
    s.draw(frame, {0, 0});
    if (cover != nullptr) {
        s.draw(*cover, kCoverAt);
    }
}

// A new screen: its palette and pointer, no clip.
void start_screen(Surface& s, const formats::Vga6Palette& base,
                  const std::shared_ptr<const formats::PaletteEntry>& pointers) {
    s.set_palette(base);
    s.set_pointer_images(pointers);
    s.clear_clip();
}

}  // namespace

// ---- main menu -------------------------------------------------------------------------------------------------

namespace {

// The menu's button of a row of the higher monitor.
constexpr MenuButton menu_button_of(MenuWord word) noexcept {
    switch (word) {
        case MenuWord::continue_game:
            return MenuButton::continue_game;
        case MenuWord::load_game:
            return MenuButton::load_game;
        case MenuWord::new_game:
            return MenuButton::new_game;
        case MenuWord::campaign:
            return MenuButton::campaign;
        case MenuWord::multi_player:
            return MenuButton::multi_player;
        case MenuWord::options:
            return MenuButton::options;
        case MenuWord::mods:
            return MenuButton::mods;
        case MenuWord::hall_of_fame:
            return MenuButton::hall_of_fame;
        default:
            return MenuButton::quit_game;
    }
}

// The Remake's buttons from the player's; null when their pictures are not the known ones.
std::shared_ptr<const RemakeMainMenu> make_remake_menu(const MainMenuArt& art, Assets& assets, Language language) {
    const auto painted = load_painted_menu(assets);
    if (!painted) {
        return nullptr;
    }
    Surface colours;
    colours.set_palette(art.base_palette);
    if (art.palette_part) {
        colours.apply(*art.palette_part);
    }
    auto out = std::make_shared<RemakeMainMenu>();
    out->language = language;
    out->pixels = make_monitor_buttons(*painted, colours.palette(), language);
    for (std::size_t row = 0; row < kMainMenuRows.size(); ++row) {
        for (std::size_t k = 0; k < kMenuLooks; ++k) {
            out->buttons[row][k] = to_sprite(out->pixels[row][k]);
        }
    }
    return out;
}

}  // namespace

std::vector<MainMenuButtonPlace> main_menu_buttons(const MainMenuArt& art) {
    std::vector<MainMenuButtonPlace> out;
    if (art.remake) {
        for (std::size_t row = 0; row < kMainMenuRows.size(); ++row) {
            const auto& faces = art.remake->buttons[row];
            out.push_back({menu_button_of(kMainMenuRows[row].word),
                           {kMenuButtonX, kMainMenuRows[row].y, faces[0]->size.w, faces[0]->size.h},
                           &faces});
        }
        return out;
    }
    for (std::size_t b = 0; b < kMenuButtons; ++b) {
        if (const auto& faces = art.buttons[b]; faces[0]) {
            out.push_back({static_cast<MenuButton>(b),
                           {kMenuButtonX, kMenuButtonY[b], faces[0]->size.w, faces[0]->size.h},
                           &faces});
        }
    }
    return out;
}

// The credits in English for data that lack them in their language: then also in the English way.
CreditStyle credit_style(const content::DataFiles& data) {
    constexpr std::array<CreditStyle, kDataLanguages> kStyles{{{.font = 3, .spacing = 1, .names_x = 194},
                                                               {.font = 2, .spacing = 2, .names_x = 224},
                                                               {.font = 2, .spacing = 1, .names_x = 234},
                                                               {.font = 2, .spacing = 1, .names_x = 216},
                                                               {.font = 2, .spacing = 1, .names_x = 216}}};
    const bool own = content::credits_archive(data) != "CREDITS.LBX";
    return kStyles[own ? static_cast<std::size_t>(data.language()) : 0];
}

std::string main_menu_version(bool remake) {
    if (!remake) {
        return "Version 1.31";
    }
    const Version own = openmoo2::version();
    return std::format("Version {}.{}.{}", own.major, own.minor, own.patch);
}

Expected<std::shared_ptr<const MainMenuArt>, std::string> load_main_menu_art(Assets& assets,
                                                                             std::optional<Language> remake) {
    auto art = std::make_shared<MainMenuArt>();
    Loader l(assets, "main menu");
    if (auto pal = palette_entry(l, assets, kMenuPalette)) {
        art->base_palette = pal->colours;
        art->pointer_images = pal;
    }
    art->palette_part = l.palette_part(kMainMenu, 1);
    art->backdrop = l.sprite(kMainMenu, 1);
    for (std::size_t f = 0; f < kMenuTitleFrames; ++f) {
        art->title[f] = l.sprite(kMainMenu, 0, f);
    }
    for (std::size_t b = 0; b < kMenuButtons; ++b) {
        for (std::size_t k = 0; k < 3; ++k) {
            art->buttons[b][k] = l.sprite(kMainMenu, 3 + 3 * b + k);
        }
    }
    auto fonts = assets.fonts();
    if (fonts) {
        art->fonts = *fonts;
    } else {
        l.note(fonts.error());
    }
    auto credits = content::load_credit_rows(assets.files());
    if (credits) {
        art->credit_rows = std::move(*credits);
        art->credit_style = credit_style(assets.files());
    } else {
        l.note(credits.error());
    }
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    art->version_text = main_menu_version(remake.has_value());
    if (remake) {
        art->remake = make_remake_menu(*art, assets, *remake);
    }
    return std::shared_ptr<const MainMenuArt>{std::move(art)};
}

namespace {

constexpr std::int32_t kCreditFullColoursTop = 300;  // a row in the middle of the window
// The colours of a row of the roll by its top, for the glyph slots 0, 1, 2 and 3 to 7 (docs/re/new-game.md "Main
// menu"): darker while the row comes in at the lower edge of the window and while it leaves at the upper one.
std::array<std::uint8_t, 8> credit_colours(std::int32_t top) {
    const auto shades = [](std::int32_t shade, std::int32_t body, std::int32_t second) {
        const auto b = static_cast<std::uint8_t>(body);
        return std::array<std::uint8_t, 8>{
            static_cast<std::uint8_t>(shade), b, static_cast<std::uint8_t>(second), b, b, b, b, b};
    };
    if (const std::int32_t in = kCreditClip.y2 - top; in < kCreditRowPitch) {
        const std::int32_t lighter = 2 * (in / 4);
        return shades(211, 213 + lighter, 212 + lighter);
    }
    if (const std::int32_t out = kCreditClip.y1 - top; out >= 0) {
        const std::int32_t darker = 2 * (out / 3);
        return shades(212, 217 - darker, 215 - darker);
    }
    return shades(213, 220, 218);
}

// The first row of a column that looks like the lower rail or its device: from there down the picture is metal, grey
// and not black, while the nebula has a colour.
std::int32_t metal_top_at(const render::Framebuffer8& fb, const formats::Vga6Palette& colours, std::int32_t x) {
    constexpr std::int32_t kFirst = 426, kRail = 446, kThick = 3;
    const auto metal = [&](std::int32_t y) {
        const formats::Vga6& c = colours[fb.at({x, y})];
        const auto [low, high] = std::minmax({c.r, c.g, c.b});
        return low >= 4 && high - low <= 6;
    };
    for (std::int32_t y = kFirst; y < kRail; ++y) {
        std::int32_t thick = 0;
        while (thick < kThick && metal(y + thick)) {
            ++thick;
        }
        if (thick == kThick) {
            return y;
        }
    }
    return kRail;
}

// The same for the columns x1 .. x2. Stars that stand close together look like metal too, but never as wide as the
// frame is: a few columns alone do not count, or they cut holes into the letters (#1848).
std::vector<std::int32_t> frame_tops(const render::Framebuffer8& fb, const formats::Vga6Palette& colours,
                                     std::int32_t x1, std::int32_t x2) {
    constexpr std::int32_t kWide = 5;
    const std::int32_t first = std::max(x1 - kWide + 1, 0);
    const std::int32_t last = std::max(std::min(x2 + kWide - 1, fb.width() - 1), first + kWide - 1);
    std::vector<std::int32_t> raw;
    for (std::int32_t x = first; x <= last; ++x) {
        raw.push_back(metal_top_at(fb, colours, x));
    }
    // Every column takes the highest row that kWide columns beside each other, itself among them, have in common.
    std::vector<std::int32_t> out(raw.size(), std::numeric_limits<std::int32_t>::max());
    for (std::size_t from = 0; from + kWide <= raw.size(); ++from) {
        const auto columns = [from](std::vector<std::int32_t>& v) { return std::span(v).subspan(from, kWide); };
        const std::int32_t common = std::ranges::max(columns(raw));
        for (std::int32_t& top : columns(out)) {
            top = std::min(top, common);
        }
    }
    // A dark pixel in the rail is no gap in it: a column takes the row that both its sides reach within two columns.
    constexpr std::ptrdiff_t kNear = 2;
    const std::vector<std::int32_t> tops = out;
    for (std::ptrdiff_t n = kNear; n + kNear < std::ssize(tops); ++n) {
        const auto lowest = [&](std::ptrdiff_t from) {
            return std::ranges::min(std::span(tops).subspan(static_cast<std::size_t>(from), kNear + 1));
        };
        out.at(static_cast<std::size_t>(n)) = std::max(lowest(n - kNear), lowest(n));
    }
    out.erase(out.begin(), out.begin() + (x1 - first));
    return out;
}

// What the frame hides of the credits, and their way into the dark at the top. `before`: the picture without them.
void put_credits_behind(Surface& surface, const render::Framebuffer8& before, const render::ClipRect& area) {
    render::Framebuffer8& fb = surface.pixels();
    const formats::Vga6Palette& colours = surface.palette();
    const ColourFinder nearest(colours);
    const std::int32_t right = std::min(area.x2, surface.width() - 1);
    const std::vector<std::int32_t> tops = frame_tops(before, colours, area.x1, right);
    for (std::int32_t x = area.x1; x <= right; ++x) {
        for (std::int32_t y = area.y1; y < area.y1 + kCreditFadeRows; ++y) {
            const formats::Vga6& under = colours[before.at({x, y})];
            const formats::Vga6& over = colours[fb.at({x, y})];
            if (fb.at({x, y}) == before.at({x, y})) {
                continue;
            }
            const std::int32_t part = y - area.y1 + 1;
            const auto mix = [part](std::int32_t a, std::int32_t b) {
                return static_cast<std::uint8_t>(a + (b - a) * part / (kCreditFadeRows + 1));
            };
            fb.put({x, y}, nearest.closest({mix(under.r, over.r), mix(under.g, over.g), mix(under.b, over.b)}));
        }
        for (std::int32_t y = tops.at(static_cast<std::size_t>(x - area.x1)); y <= area.y2; ++y) {
            fb.put({x, y}, before.at({x, y}));
        }
    }
}

// The credit names, two pixels up per step. `behind`: they come out from behind the frame (Remake, #530).
void draw_credit_roll(Surface& surface, const MainMenuArt& art, std::int32_t step, std::int32_t left_edge,
                      bool behind) {
    const auto rows = static_cast<std::int32_t>(art.credit_rows.size());
    if (rows == 0) {
        return;
    }
    // After its last row the window stays empty until the cycle is over, as in the original (docs/re/new-game.md).
    const std::int32_t start = behind ? kCreditHiddenTop : kCreditFirstRowTop;
    const std::int32_t s = step % credit_cycle_steps(art.credit_rows.size(), behind);
    if (s == 0) {
        return;  // the original's first picture is that of step 1; the Remake's first row is still hidden
    }
    const render::ClipRect window{kCreditClip.x1 + left_edge, kCreditClip.y1, kCreditClip.x2 + left_edge,
                                  behind ? kCreditHiddenTop + kCreditRowPitch : kCreditClip.y2};
    const render::Framebuffer8 before = behind ? surface.pixels() : render::Framebuffer8{};
    surface.set_clip(window);
    for (std::int32_t j = 0; j < rows; ++j) {
        const std::int32_t top = start + kCreditRowPitch * j - 2 * s;
        if (top > window.y2 || top + kCreditRowPitch <= window.y1) {
            continue;
        }
        render::TextStyle style;
        style.font = art.credit_style.font;
        style.hspace = art.credit_style.spacing;
        style.outline_style = 4;
        style.outline_colour = 0;
        style.colours = credit_colours(behind ? kCreditFullColoursTop : top);
        // Each row is drawn into a strip of its own height: an outline never leaves it.
        const render::ClipRect clip{window.x1, std::max(window.y1, top), window.x2,
                                    std::min(window.y2, top + kCreditRowPitch - 1)};
        const auto& [left, right] = art.credit_rows[static_cast<std::size_t>(j)];
        const auto put = [&](render::Point at, const std::string& text) {
            render::draw_text(surface.pixels(), *art.fonts, style, {at.x + left_edge, at.y}, text, &clip);
        };
        if (!left.empty()) {
            put({kCreditLeftX, top}, left);
        }
        if (!right.empty()) {
            // A dotted leader joins the heading to its first name (0x80C8A).
            if (!left.empty()) {
                constexpr std::int32_t kGap = 4;
                std::int32_t x = kCreditLeftX + render::text_width(*art.fonts, style, left) + kGap;
                const std::int32_t dot = std::max(render::text_width(*art.fonts, style, "."), 1);
                do {
                    put({x, top}, ".");
                    x += dot;
                } while (x < art.credit_style.names_x - kGap);
            }
            put({art.credit_style.names_x, top}, right);
        }
    }
    surface.clear_clip();
    if (behind) {
        put_credits_behind(surface, before, window);
    }
}

}  // namespace

// The painting with the monitor as picture `last` of the opening shows it, without buttons and texts.
static void draw_menu_background(Surface& surface, const MainMenuArt& art, std::size_t last = kMenuTitleFrames - 1) {
    surface.draw(*art.backdrop, {0, 0});
    for (std::size_t f = 0; f <= last; ++f) {  // the key frame, then the delta frames
        surface.draw(*art.title[f], {0, 0});
    }
}

void draw_main_menu(Surface& surface, const MainMenuArt& art, const MainMenuState& state, const MainMenuPlaces& places,
                    const render::Framebuffer8* wide) {
    start_screen(surface, art.base_palette, art.pointer_images);
    if (art.palette_part) {
        surface.apply(*art.palette_part);
    }
    if (wide != nullptr) {
        surface.pixels().blit(*wide, {0, 0});
    } else {
        draw_menu_background(surface, art, state.opening.value_or(kMenuTitleFrames - 1));
    }
    if (state.opening) {
        return;  // buttons, version and credits come with the finished menu
    }
    for (const MainMenuButtonPlace& b : main_menu_buttons(art)) {
        const bool enabled = state.enabled[static_cast<std::size_t>(b.button)];
        const MenuLook look = !enabled                  ? MenuLook::dimmed
                              : state.hover == b.button ? MenuLook::active
                                                        : MenuLook::plain;
        surface.draw(*(*b.faces)[static_cast<std::size_t>(look)], {b.rect.x + places.menu_x(), b.rect.y});
    }
    render::TextStyle version;
    version.font = 1;
    version.colours[0] = 208;
    version.colours[1] = 215;
    render::draw_text(surface.pixels(), *art.fonts, version, {492 + places.menu_x(), 433}, art.version_text, nullptr);
    if (state.credit_step >= 0) {
        draw_credit_roll(surface, art, state.credit_step, places.credits_x(), state.credits_behind);
    }
}

MainMenuScreen::MainMenuScreen(std::shared_ptr<const MainMenuArt> art, Action action)
    : art_(std::move(art)), action_(std::move(action)), buttons_(main_menu_buttons(*art_)) {}

ClickSound MainMenuScreen::click_sound(render::Point at) const {
    return button_at(at) ? ClickSound::field : ClickSound::none;
}

std::optional<MenuButton> MainMenuScreen::button_at(render::Point p) const {
    const render::Point at{p.x - places_.menu_x(), p.y};
    for (const MainMenuButtonPlace& b : buttons_) {
        if (b.rect.contains(at) && state_.enabled[static_cast<std::size_t>(b.button)]) {
            return b.button;
        }
    }
    return std::nullopt;
}

std::optional<MenuWord> MainMenuScreen::word_at(render::Point p) const {
    if (!art_->remake || state_.opening) {
        return std::nullopt;
    }
    const render::Point at{p.x - places_.menu_x(), p.y};
    for (std::size_t row = 0; row < buttons_.size(); ++row) {
        if (buttons_[row].rect.contains(at)) {
            return kMainMenuRows.at(row).word;
        }
    }
    return std::nullopt;
}

std::optional<render::Point> MainMenuScreen::lit_point() const {
    const auto lit = std::ranges::find_if(buttons_, [&](const auto& b) { return state_.hover == b.button; });
    if (!art_->remake || state_.opening || lit == buttons_.end()) {
        return std::nullopt;
    }
    return render::Point{lit->rect.x + lit->rect.w / 2 + places_.menu_x(), lit->rect.y + lit->rect.h / 2};
}

// The player's help texts belong to the original's six buttons, wherever they stand; the new ones keep the click.
ScreenHelp MainMenuScreen::help() const {
    if (state_.opening) {
        return {};
    }
    ScreenHelp out = places_.help();
    if (!art_->remake) {
        return out;
    }
    std::vector<HelpArea> areas;
    for (const MainMenuButtonPlace& b : buttons_) {
        const render::Rect at{b.rect.x + places_.menu_x(), b.rect.y, b.rect.w, b.rect.h - 1};
        const auto n = static_cast<std::size_t>(b.button);
        if (n >= out.areas.size()) {
            out.own.push_back(at);
            continue;
        }
        areas.push_back({out.areas[n].record, static_cast<std::int16_t>(at.x), static_cast<std::int16_t>(at.y),
                         static_cast<std::int16_t>(at.x + at.w - 1), static_cast<std::int16_t>(at.y + at.h - 1)});
    }
    out.areas = std::move(areas);
    return out;
}

// The first menu of a run: the monitor moves in.
void MainMenuScreen::start_opening(Sound sound, bool n_starts_new_game) {
    if (access_look().calm) {
        OPENMOO2_LOG_DEBUG("ui", "main menu: no opening with calm pictures");
        return;
    }
    sound_ = std::move(sound);
    opening_takes_n_ = n_starts_new_game;
    state_.opening = 0;
}

void MainMenuScreen::play(audio::Effect effect, audio::EffectOrder::Kind kind) const {
    if (sound_) {
        sound_({.effect = effect, .kind = kind});
    }
}

// The finished menu; skipped = by the player, with the sound of the stop.
void MainMenuScreen::end_opening(bool skipped) {
    OPENMOO2_LOG_DEBUG("ui", "main menu: opening {} at picture {}", skipped ? "skipped" : "done",
                       state_.opening.value_or(0));
    if (skipped) {
        play(audio::Effect::menu_monitor_moves, audio::EffectOrder::Kind::fade);
        play(audio::Effect::menu_monitor_stops);
    }
    if (art_->remake) {
        held_ = false;  // a button held across the last picture presses nothing of the menu
    }
    state_.opening.reset();
}

// Another screen was over the menu: the credits begin again, as in the original.
void MainMenuScreen::shown_again() {
    ticks_ = 0;
    state_.credit_step = -1;
}

// Input during the opening: a click, the space bar, Escape and the letters of the buttons end it; C, L,
// M, H and Q also do what their buttons do. The original waits for S instead of N: S only ends the opening, and N does
// nothing in Classic. In the Remake N is a button's letter like the others (#491), and so are O, A and D.
Transition MainMenuScreen::opening_input(const InputEvent& e) {
    if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left && std::exchange(held_, false)) {
        end_opening(true);
        state_.hover = button_at(e.pos);
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        held_ = true;
    } else if (e.type == InputEvent::Type::key_down) {
        const char c = e.key == Key::character ? e.character : '\0';
        if (e.key == Key::escape || e.key == Key::space || c == 's') {
            end_opening(true);
        } else if (c == 'c' || c == 'l' || c == 'm' || c == 'h' || c == 'q' || (c == 'n' && opening_takes_n_) ||
                   ((c == 'o' || c == 'a' || c == 'd') && art_->remake)) {
            end_opening(true);
            return handle(e);
        }
    }
    return Transition::stay();
}

Transition MainMenuScreen::handle(const InputEvent& e) {
    if (state_.opening) {
        return opening_input(e);
    }
    if (e.type == InputEvent::Type::mouse_move) {
        state_.hover = button_at(e.pos);
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::right && explain_) {
        if (const auto word = word_at(e.pos); word && !menu_word_about(*word).en.empty()) {
            return explain_(*word);
        }
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        held_ = true;
        state_.hover = button_at(e.pos);
    } else if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left) {
        const auto released = button_at(e.pos);  // the field under the pointer counts, wherever the button went down
        if (std::exchange(held_, false) && released && action_) {
            return action_(*released);
        }
    } else if (e.type == InputEvent::Type::key_down && action_) {
        return key(e);
    }
    return Transition::stay();
}

// CONTINUE stands there only with a game to go on with, LOAD only with a save: a grey line has no field.
ClickSound MainMenuScreen::key_sound(const InputEvent& event) const {
    const auto there = [this](MenuButton button) {
        return std::ranges::any_of(buttons_, [&](const MainMenuButtonPlace& b) {
            return b.button == button && state_.enabled[static_cast<std::size_t>(button)];
        });
    };
    const char key = field_key(event);
    const bool grey =
        (key == 'c' && !there(MenuButton::continue_game)) || (key == 'l' && !there(MenuButton::load_game));
    return state_.opening || grey ? ClickSound::none : Screen::key_sound(event);
}

// The original's hot keys; the Remake has three more (A, O, and D for Mods: M is taken), and the arrows with Enter.
Transition MainMenuScreen::key(const InputEvent& e) {
    static constexpr std::array<char, kAllMenuButtons> kHotKeys{'c', 'l', 'n', 'm', 'h', 'q', 'a', 'o', 'd'};
    if (art_->remake && (e.key == Key::up || e.key == Key::down)) {
        // The button under the pointer or chosen before; without one the first or the last.
        const bool up = e.key == Key::up;
        const std::size_t n = buttons_.size();
        const auto lit = std::ranges::find_if(buttons_, [&](const auto& b) { return state_.hover == b.button; });
        std::size_t row = lit != buttons_.end() ? static_cast<std::size_t>(lit - buttons_.begin()) : up ? 0 : n - 1;
        for (std::size_t tries = 0; tries < n; ++tries) {
            row = (row + (up ? n - 1 : 1)) % n;
            if (state_.enabled[static_cast<std::size_t>(buttons_[row].button)]) {
                state_.hover = buttons_[row].button;
                break;
            }
        }
        return Transition::stay();
    }
    if (art_->remake && e.key == Key::enter) {
        return state_.hover ? action_(*state_.hover) : Transition::stay();
    }
    const char c = e.key == Key::escape ? 'q' : (e.key == Key::character ? e.character : '\0');
    for (const MainMenuButtonPlace& b : buttons_) {
        const auto n = static_cast<std::size_t>(b.button);
        if (c != '\0' && kHotKeys[n] == c && state_.enabled[n]) {
            return action_(b.button);
        }
    }
    return Transition::stay();
}

Transition MainMenuScreen::tick() {
    if (state_.opening) {
        if (opening_clock_.tick()) {
            const std::size_t next = *state_.opening + 1;
            if (next == kMenuOpeningPictures) {
                end_opening(false);
                return Transition::stay();
            }
            state_.opening = next;
            if (next == kMenuMoveSoundPicture) {
                play(audio::Effect::menu_monitor_moves);
            } else if (next == kMenuStopSoundPicture) {
                play(audio::Effect::menu_monitor_moves, audio::EffectOrder::Kind::fade);
                play(audio::Effect::menu_monitor_stops);
            }
        }
        return Transition::stay();
    }
    ++ticks_;
    // The roll loops: after a cycle (the last row has left the window) it starts again.
    state_.credit_step = ticks_ < kCreditStartTicks
                             ? -1
                             : static_cast<std::int32_t>(static_cast<std::int64_t>(ticks_ - kCreditStartTicks) *
                                                         kCreditStepsPer60000Ticks / 60000) %
                                   credit_cycle_steps(art_->credit_rows.size(), state_.credits_behind);
    return Transition::stay();
}

void MainMenuScreen::canvas_changed() {
    places_ = MainMenuPlaces::for_width(canvas_width());
    painting_ = {};
    wide_bare_ = {};
    look_at_painting();
    state_.hover.reset();
    held_ = false;
}

// Is it the painting that can stand in the middle? Then its space is computed while the videos run.
void MainMenuScreen::look_at_painting() {
    const bool wide = canvas_width() > kScreenSize.w;
    if ((!wide && !art_->remake) || art_->backdrop == nullptr) {
        return;
    }
    if (bare_.width() == 0) {
        Surface bare;
        bare.set_palette(art_->base_palette);
        if (art_->palette_part) {
            bare.apply(*art_->palette_part);
        }
        bare.draw(*art_->backdrop, {0, 0});
        bare_ = bare.pixels();
        colours_ = bare.rgb_palette();
        known_ = is_known_menu_painting(bare_, colours_);
    }
    if (known_ && wide) {
        prepare_menu_space(bare_, colours_);  // once a run
    }
    places_.middle = known_ && wide;
}

// The background with the monitor where it is now; in the Remake the monitor has room for nine buttons.
void MainMenuScreen::make_background() {
    if (bare_.width() == 0) {
        look_at_painting();
    }
    shown_opening_ = state_.opening;
    Surface picture;
    draw_menu_background(picture, *art_, state_.opening.value_or(kMenuTitleFrames - 1));
    if (art_->remake) {
        render::Framebuffer8 grown = grow_monitor(bare_, picture.pixels());
        Surface colours;
        colours.set_palette(art_->base_palette);
        if (art_->palette_part) {
            colours.apply(*art_->palette_part);
        }
        std::array<MenuLook, kMainMenuRows.size()> looks{};
        for (std::size_t row = 0; row < looks.size(); ++row) {
            looks[row] =
                state_.enabled[static_cast<std::size_t>(buttons_[row].button)] ? MenuLook::plain : MenuLook::dimmed;
        }
        put_monitor_buttons(grown, picture.pixels(), colours.palette(), art_->remake->pixels, looks,
                            state_.opening.value_or(kMenuTitleFrames - 1));
        picture.pixels() = std::move(grown);
        if (places_.width == kScreenSize.w) {
            painting_ = picture.pixels();
            return;
        }
    }
    if (wide_bare_.width() == 0) {
        wide_bare_ = known_ ? make_middle_menu_painting(bare_, colours_, places_.width)
                            : make_wide_menu_painting(bare_, bare_, places_.width);
    }
    if (known_ || state_.opening) {
        painting_ = wide_bare_;
        put_menu_monitor(painting_, bare_, picture.pixels());
    } else {
        painting_ = make_wide_menu_painting(picture.pixels(), bare_, places_.width);
    }
}

void MainMenuScreen::pictures_changed() {
    auto again = source_ ? source_() : nullptr;
    if (!again) {
        return;
    }
    art_ = std::move(again);
    buttons_ = main_menu_buttons(*art_);
    bare_ = {};
    known_ = false;
    canvas_changed();
}

void MainMenuScreen::draw(Surface& surface) {
    if (source_ && art_->remake && art_->remake->language != access_language()) {
        if (auto again = source_(); again && again->remake && again->remake->language == access_language()) {
            art_ = std::move(again);
            buttons_ = main_menu_buttons(*art_);
            painting_ = {};
        }
    }
    if (surface.width() == kScreenSize.w && !art_->remake) {
        draw_main_menu(surface, *art_, state_);
        return;
    }
    if (painting_.width() == 0 || shown_opening_ != state_.opening) {
        make_background();
    }
    draw_main_menu(surface, *art_, state_, places_, &painting_);
}

// ---- new game options ------------------------------------------------------------------------------------------

namespace {

constexpr std::array<std::size_t, sim::kOptionKinds> kPictureBase{4, 9, 1, 13, 20};  // first NEWGAME.LBX entry
constexpr std::array<std::size_t, 5> kDifficultyStrings{545, 280, 190, 318, 328};
constexpr std::array<std::size_t, 4> kSizeStrings{480, 371, 360, 323};
constexpr std::array<std::size_t, 3> kAgeStrings{377, 190, 402};
constexpr std::array<std::size_t, 3> kTechStrings{429, 190, 169};
constexpr std::size_t kPlayersString = 421;
constexpr std::array<std::int32_t, sim::kOptionKinds> kOptionTextY{214, 214, 214, 359, 359};
// Centre of each value plate (the plates are 101 pixels wide, x 119..219 / 275..375 / 431..531).
constexpr std::array<std::int32_t, sim::kOptionKinds> kOptionTextCentre{169, 325, 481, 169, 325};

}  // namespace

// The text on an option's value plate (from the player's data).
std::string OptionTexts::value_text(const sim::NewGameSettings& s, sim::OptionKind kind,
                                    std::pair<int, int> by_lot) const {
    if (!e) {
        return {};
    }
    const auto text = [this](std::size_t number) {
        auto t = e->at(number);
        return t ? std::string{*t} : std::string{};
    };
    switch (kind) {
        case sim::OptionKind::difficulty:
            return text(kDifficultyStrings[s.difficulty % kDifficultyStrings.size()]);
        case sim::OptionKind::galaxy_size:
            if (small_reads_medium && s.galaxy_size % kSizeStrings.size() == 0) {
                // The program of the original has the word for medium with its other ending.
                std::string word = text(kSizeStrings[1]);
                if (word.ends_with('o')) {
                    word.back() = 'a';
                }
                return word;
            }
            return text(kSizeStrings[s.galaxy_size % kSizeStrings.size()]);
        case sim::OptionKind::galaxy_age:
            return text(kAgeStrings[s.galaxy_age % kAgeStrings.size()]);
        case sim::OptionKind::players:
            // A random number shows its limits (#705, S95).
            if (s.random_players && by_lot.second > 0) {
                return std::format("{}-{} {}", by_lot.first, by_lot.second, text(kPlayersString));
            }
            return s.random_players ? std::format("{}-{} {}", sim::kMinPlayers, s.players, text(kPlayersString))
                                    : std::format("{} {}", s.players, text(kPlayersString));
        case sim::OptionKind::tech_level:
            return text(kTechStrings[s.tech_level % kTechStrings.size()]);
    }
    return {};
}

Expected<std::shared_ptr<const NewGameOptionsArt>, std::string> load_new_game_options_art(Assets& assets,
                                                                                          bool small_reads_medium) {
    auto art = std::make_shared<NewGameOptionsArt>();
    Loader l(assets, "new game options");
    if (auto pal = palette_entry(l, assets, kNewGamePalette)) {
        art->base_palette = pal->colours;
        art->pointer_images = pal;
    }
    art->frame_palette = l.palette_part(kRaceOpt, 0);
    art->frame = l.sprite(kRaceOpt, 0);
    art->backdrop = l.sprite(kNewGame, 28);
    for (std::size_t i = 0; i < art->pictures.size(); ++i) {
        art->pictures[i] = l.sprite(kNewGame, 1 + i);
    }
    for (std::size_t a = 0; a < 3; ++a) {
        art->age_palettes[a] = l.palette_part(kNewGame, 1 + a);
    }
    for (std::size_t s = 0; s < 3; ++s) {
        for (std::size_t f = 0; f < 2; ++f) {
            art->switches[s][f] = l.sprite(kNewGame, 23 + s, f);
        }
    }
    for (std::size_t b = 0; b < 2; ++b) {
        for (std::size_t f = 0; f < 2; ++f) {
            art->buttons[b][f] = l.sprite(kNewGame, 26 + b, f);
        }
    }
    auto fonts = assets.fonts();
    if (fonts) {
        art->fonts = *fonts;
    } else {
        l.note(fonts.error());
    }
    auto e = assets.e_strings();
    if (e) {
        art->texts.e = *e;
        art->texts.small_reads_medium = small_reads_medium;
    } else {
        l.note(e.error());
    }
    if (auto box = load_notice_box_art(assets)) {
        art->help = std::make_shared<const HelpBoxArt>(HelpBoxArt{*box, art->fonts});
    } else {
        l.note(box.error());
    }
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    formats::Vga6Palette colours = art->base_palette;
    for (const auto& part : {art->frame_palette, art->age_palettes[0]}) {  // the numbers look the same with every age
        for (std::size_t i = 0; part && i < part->colours.size() && part->start + i < colours.size(); ++i) {
            colours[part->start + i] = part->colours[i];
        }
    }
    constexpr std::size_t kFirstNumber = 12;  // NEWGAME.LBX 13: two players
    for (std::size_t i = 0; i < art->more_players.size(); ++i) {
        art->more_players[i] = std::make_shared<const render::Sprite>(
            make_player_number(std::span{art->pictures}.subspan<kFirstNumber, kNumberPictures>(),
                               static_cast<int>(sim::kMaxPlayersChoice + 1 + i), colours));
    }
    art->random_players = std::make_shared<const render::Sprite>(
        make_random_number(std::span{art->pictures}.subspan<kFirstNumber, kNumberPictures>(), colours));
    return std::shared_ptr<const NewGameOptionsArt>{std::move(art)};
}

void draw_new_game_options(Surface& surface, const NewGameOptionsArt& art, const NewGameOptionsState& state,
                           const FrameSides* sides) {
    const sim::NewGameSettings& s = state.settings;
    start_screen(surface, art.base_palette, art.pointer_images);
    if (art.frame_palette) {
        surface.apply(*art.frame_palette);
    }
    // The age pictures carry colours 128..255; the one shown sets them for the whole screen.
    if (const auto& part = art.age_palettes[s.galaxy_age % 3]; part) {
        surface.apply(*part);
    }
    draw_background(surface, sides, *art.frame);
    surface.draw(*art.backdrop, kOptionsBackdropAt);
    for (std::size_t k = 0; k < sim::kOptionKinds; ++k) {
        const auto kind = static_cast<sim::OptionKind>(k);
        if (kind == sim::OptionKind::players && s.random_players) {
            surface.draw(*art.random_players, kOptionPictureAt[k]);
            continue;
        }
        if (kind == sim::OptionKind::players && s.players > sim::kMaxPlayersChoice) {
            const std::size_t more = std::min<std::size_t>(s.players, sim::kMostPlayers) - sim::kMaxPlayersChoice - 1U;
            surface.draw(*art.more_players[more], kOptionPictureAt[k]);
            continue;
        }
        const std::size_t entry = kPictureBase[k] + sim::option_index(s, kind);
        surface.draw(*art.pictures[entry - 1], kOptionPictureAt[k]);
    }
    const std::array<bool, 3> on{s.tactical_combat, s.random_events, s.antarans};
    for (std::size_t k = 0; k < 3; ++k) {
        surface.draw(*art.switches[k][0], kOptionSwitchAt[k]);
        if (on[k]) {
            surface.draw(*art.switches[k][1], kOptionSwitchAt[k]);  // frame 1 is drawn over frame 0
        }
    }
    const std::array<render::Point, 2> button_at{kOptionsCancelAt, kOptionsAcceptAt};
    for (std::size_t b = 0; b < 2; ++b) {
        surface.draw(*art.buttons[b][0], button_at[b]);
        if (state.pressed_button == b) {
            surface.draw(*art.buttons[b][1], button_at[b]);
        }
    }
    render::TextStyle style;
    style.font = 2;
    style.colours = {121, 123, 123, 123, 123, 123, 123, 123};
    for (std::size_t k = 0; k < sim::kOptionKinds; ++k) {
        const std::string text = art.texts.value_text(s, static_cast<sim::OptionKind>(k), state.by_lot);
        // Centred on the plate by the ink width: the advance sum without the spacing after the last glyph.
        const std::int32_t width = render::text_width(*art.fonts, style, text) - art.fonts->faces[style.font].hspace;
        render::draw_text(surface.pixels(), *art.fonts, style, {kOptionTextCentre[k] - width / 2, kOptionTextY[k]},
                          text, nullptr);
    }
}

NewGameOptionsScreen::NewGameOptionsScreen(std::shared_ptr<const NewGameOptionsArt> art, Accept accept)
    : art_(std::move(art)), accept_(std::move(accept)), sides_(pipe_frame_sides(art_->frame)) {}

namespace {

// The fields of the page: the pictures and the value plates below them (both cycle), the switches, the two buttons.
constexpr std::array<render::Rect, sim::kOptionKinds> kOptionPictureField{
    {{136, 124, 68, 66}, {291, 124, 68, 66}, {446, 124, 68, 66}, {136, 264, 68, 66}, {291, 264, 68, 66}}};
constexpr std::array<render::Rect, sim::kOptionKinds> kOptionPlateField{
    {{120, 209, 101, 21}, {276, 209, 101, 21}, {432, 209, 101, 21}, {120, 354, 101, 21}, {276, 354, 101, 21}}};
constexpr std::array<render::Rect, 3> kOptionSwitchField{
    {{395, 264, 144, 32}, {395, 300, 144, 30}, {395, 335, 144, 31}}};
constexpr std::array<render::Rect, 2> kOptionButtonField{{{115, 391, 95, 22}, {433, 392, 95, 23}}};
// The number of players with its title: the area of the original's help table.
constexpr render::Rect kPlayersArea{99, 228, 114, 144};

}  // namespace

void NewGameOptionsScreen::offer_more_empires(std::shared_ptr<sim::EmpireRoom> room, const sim::GalaxyOptions& galaxy,
                                              Language language) {
    room_ = std::move(room);
    galaxy_ = galaxy;
    language_ = language;
    room_->wanted = state_.settings.players;
    room_->random = state_.settings.random_players;
    settle_empires();
}

void NewGameOptionsScreen::settle_empires() {
    if (!room_) {
        return;
    }
    room_->fit(state_.settings.galaxy_size, galaxy_);
    state_.settings.players = room_->players();
    state_.settings.random_players = room_->random;
}

bool NewGameOptionsScreen::number_changed() const {
    return room_ && (room_->players() != state_.settings.players || room_->random != state_.settings.random_players);
}

// Back on top after the Rules window: its number of empires shows at once.
Transition NewGameOptionsScreen::tick() {
    look_limited();
    if (number_changed()) {
        look_again();  // the generator's settings may be others, too
        settle_empires();
    }
    return Transition::stay();
}

void NewGameOptionsScreen::look_again() {
    if (!now_ || !room_) {
        return;
    }
    const auto [language, galaxy] = now_();
    // Kept always: the room of another size may differ although the room of this one does not (#1992).
    galaxy_ = galaxy;
    if (language != language_ || sim::most_empires(state_.settings.galaxy_size, galaxy) != room_->most ||
        number_changed()) {
        language_ = language;
        settle_empires();
    }
}

// ---- the page before a campaign (#994) ----

void NewGameOptionsScreen::limit(OptionLimits limits) {
    limits_ = std::move(limits);
    wanted_ = state_.settings.random_players ? 0 : state_.settings.players;
    fit_limited();
}

// The number the player wished, or the next smaller one for which the galaxy has room.
void NewGameOptionsScreen::fit_limited() {
    room_seen_ = room_limited();
    const std::vector<int> fits = open_values(static_cast<std::size_t>(sim::OptionKind::players));
    // The plate of a random number shows the campaign's limits only, never a number that is known already.
    state_.by_lot = limits_->drawn.value_or(std::pair{0, 0});
    auto& [low, high] = state_.by_lot;
    if (limits_->drawn) {  // only what fits into the galaxy is drawn
        high = std::max(low, std::min(high, room_seen_));
    }
    for (const int n : fits) {
        low = n > 0 && (low == 0 || n < low) ? n : low;
        high = std::max(high, n);
    }
    if (fits.empty() || fits.front() == 0 || state_.settings.random_players) {
        return;
    }
    int best = 0;
    for (const int n : fits) {
        best = n <= wanted_ ? std::max(best, n) : best;
    }
    state_.settings.players = static_cast<std::uint8_t>(best > 0 ? best : fits.front());
}

// Back from the window of the rules, which may give the galaxy more stars.
void NewGameOptionsScreen::look_limited() {
    if (!limits_ || !now_) {
        return;
    }
    auto [language, galaxy] = now_();
    limits_->language = language;
    limits_->galaxy = galaxy;
    if (room_limited() != room_seen_) {
        fit_limited();
    }
}

int NewGameOptionsScreen::room_limited() const {
    return limits_->room ? limits_->room(state_.settings)
                         : int{sim::most_empires(state_.settings.galaxy_size, limits_->galaxy)};
}

// What a click goes through; of the empires those that fit into the chosen size.
std::vector<int> NewGameOptionsScreen::open_values(std::size_t option) const {
    std::vector<int> out = limits_->values[option];
    if (static_cast<sim::OptionKind>(option) == sim::OptionKind::players) {
        const int most = room_limited();
        std::erase_if(out, [&](int n) { return n > most; });
    }
    return out;
}

void NewGameOptionsScreen::step_limited(std::size_t option, int by) {
    sim::NewGameSettings& s = state_.settings;
    const auto kind = static_cast<sim::OptionKind>(option);
    const bool players = kind == sim::OptionKind::players;
    const std::vector<int> values = open_values(option);
    if (values.size() < 2) {
        return;
    }
    const int now = !players ? int{sim::option_index(s, kind)} : s.random_players ? 0 : int{s.players};
    const auto count = static_cast<std::ptrdiff_t>(values.size());
    const std::ptrdiff_t at = std::ranges::find(values, now) - values.begin();
    const int next = values[static_cast<std::size_t>(((at < count ? at : 0) + by + count) % count)];
    const auto value = static_cast<std::uint8_t>(next);
    switch (kind) {
        case sim::OptionKind::difficulty:
            s.difficulty = value;
            break;
        case sim::OptionKind::galaxy_size:
            s.galaxy_size = value;
            fit_limited();
            break;
        case sim::OptionKind::galaxy_age:
            s.galaxy_age = value;
            break;
        case sim::OptionKind::players:
            s.random_players = next == 0;
            s.players = next == 0 ? s.players : value;
            wanted_ = next;
            break;
        case sim::OptionKind::tech_level:
            s.tech_level = value;
            break;
    }
    OPENMOO2_LOG_DEBUG("ui", "campaign options: option {} set to {}", option, next);
}

// Only what is open reacts; everything else opens the box that says who has set it.
Transition NewGameOptionsScreen::handle_limited(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down && e.key == Key::escape) {  // CANCEL's key, as in every new game (#1418)
        return Transition::pop().fading(true, false);
    }
    const bool wheel = e.type == InputEvent::Type::mouse_wheel;
    const bool click = e.type == InputEvent::Type::mouse_down;
    if (!wheel && !click) {
        return Transition::stay();
    }
    look_limited();
    const bool left = click && e.button == MouseButton::left;
    const auto who = [&](bool by_way) {
        const Language language = limits_->language;
        return art_->help ? Transition::push(std::make_unique<HelpBoxScreen>(
                                art_->help, std::string{(by_way ? kSetByWay : kSetByCampaign).in(language)},
                                std::string{(by_way ? kSetByWayHelp : kSetByCampaignHelp).in(language)}))
                          : Transition::stay();
    };
    for (std::size_t k = 0; k < sim::kOptionKinds; ++k) {
        if (!kOptionPictureField[k].contains(e.pos) && !kOptionPlateField[k].contains(e.pos)) {
            continue;
        }
        const bool open = limits_->values[k].size() > 1;
        if (wheel && open && static_cast<sim::OptionKind>(k) == sim::OptionKind::players) {
            step_limited(k, e.wheel > 0 ? 1 : -1);
        } else if (left && open) {
            step_limited(k, 1);
        } else if (click && !open) {
            return who(limits_->by_way[k]);
        } else if (click && art_->help && static_cast<sim::OptionKind>(k) == sim::OptionKind::players) {
            // The game's own help knows two to eight empires only.
            return Transition::push(std::make_unique<HelpBoxScreen>(
                art_->help, std::string{kEmpireTitle.in(limits_->language)}, limited_tooltip(e.pos)));
        }
        return Transition::stay();
    }
    const std::array<bool*, 3> flags{&state_.settings.tactical_combat, &state_.settings.random_events,
                                     &state_.settings.antarans};
    for (std::size_t k = 0; k < flags.size(); ++k) {
        if (!click || !kOptionSwitchField[k].contains(e.pos)) {
            continue;
        }
        if (!limits_->switches[k]) {
            return who(limits_->switches_by_way[k]);
        }
        *flags[k] = left ? !*flags[k] : *flags[k];
        return Transition::stay();
    }
    if (left && kOptionButtonField[0].contains(e.pos)) {
        return Transition::pop().fading(true, false);
    }
    return left && kOptionButtonField[1].contains(e.pos) && accept_ ? accept_(state_.settings) : Transition::stay();
}

std::string NewGameOptionsScreen::limited_tooltip(render::Point at) const {
    const bool de = limits_->language == Language::german;
    for (std::size_t k = 0; k < sim::kOptionKinds; ++k) {
        if (!kOptionPictureField[k].contains(at) && !kOptionPlateField[k].contains(at)) {
            continue;
        }
        const bool players = static_cast<sim::OptionKind>(k) == sim::OptionKind::players;
        if (players && limits_->drawn) {
            const auto [low, high] = state_.by_lot;
            return de ? std::format("{} bis {} Reiche, deines mitgezählt. Die Anzahl bleibt geheim.\n{}.", low, high,
                                    kSetByCampaign.de)
                      : std::format("{} to {} empires, you included. The number stays secret.\n{}.", low, high,
                                    kSetByCampaign.en);
        }
        const std::vector<int> values = open_values(k);
        if (limits_->values[k].size() < 2) {
            return std::string{(limits_->by_way[k] ? kSetByWay : kSetByCampaign).in(limits_->language)};
        }
        if (!players) {
            return de ? std::format("Klick: die nächste Möglichkeit. Die Kampagne lässt dir {}.", values.size())
                      : std::format("Click: the next one. The campaign leaves you {} to choose from.", values.size());
        }
        std::string numbers;
        for (const int n : values) {
            numbers += (numbers.empty() ? "" : ", ") + (n == 0 ? std::string{"?"} : std::to_string(n));
        }
        return de ? std::format("Klick oder Mausrad: {} Reiche, deines mitgezählt.", numbers)
                  : std::format("Click or mouse wheel: {} empires, you included.", numbers);
    }
    for (std::size_t k = 0; k < kOptionSwitchField.size(); ++k) {
        if (kOptionSwitchField[k].contains(at) && !limits_->switches[k]) {
            return std::string{(limits_->switches_by_way[k] ? kSetByWay : kSetByCampaign).in(limits_->language)};
        }
    }
    return {};
}

std::string NewGameOptionsScreen::tooltip(render::Point at) const {
    if (limits_) {
        return limited_tooltip(at);
    }
    if (!room_) {
        return {};
    }
    // A smaller galaxy lowers the number by itself: told where the player clicked, too.
    constexpr auto kSize = static_cast<std::size_t>(sim::OptionKind::galaxy_size);
    if (room_->lowered() && (kOptionPictureField[kSize].contains(at) || kOptionPlateField[kSize].contains(at))) {
        return empire_note(*room_, language_);
    }
    return kPlayersArea.contains(at) ? empire_tooltip(*room_, language_) : std::string{};
}

// The original's areas; the Remake explains the number of empires itself.
ScreenHelp NewGameOptionsScreen::help() const {
    ScreenHelp out = help::new_game(static_cast<int>(state_.settings.tech_level));
    if ((room_ || limits_) && art_->help) {
        out.own.push_back(kPlayersArea);
    }
    // Before a campaign a thing it has set explains who has set it, not how to change it.
    for (std::size_t k = 0; limits_ && art_->help && k < sim::kOptionKinds; ++k) {
        if (limits_->values[k].size() < 2) {
            out.own.push_back(kOptionPictureField[k]);
            out.own.push_back(kOptionPlateField[k]);
        }
    }
    for (std::size_t k = 0; limits_ && art_->help && k < kOptionSwitchField.size(); ++k) {
        if (!limits_->switches[k]) {
            out.own.push_back(kOptionSwitchField[k]);
        }
    }
    return out;
}

// The sounds of the screens of a new game: those of the original's own click fields (docs/re/game-audio.md, #1827).
ClickSound NewGameOptionsScreen::click_sound(render::Point at) const {
    const auto under = [at](const render::Rect& field) { return field.contains(at); };
    return std::ranges::any_of(kOptionButtonField, under)   ? ClickSound::button
           : std::ranges::any_of(kOptionSwitchField, under) ? ClickSound::field
                                                            : ClickSound::none;  // the pictures are silent
}

std::vector<HeldButton> NewGameOptionsScreen::held_buttons() const {
    std::vector<HeldButton> out;
    for (std::size_t k = 0; k < sim::kOptionKinds; ++k) {
        out.push_back({.field = kOptionPictureField[k]});
        out.push_back({.field = kOptionPlateField[k]});
    }
    // A switch that is held shows the value it gets.
    const std::array<bool, 3> on{state_.settings.tactical_combat, state_.settings.random_events,
                                 state_.settings.antarans};
    for (std::size_t k = 0; k < 3; ++k) {
        out.push_back({.field = kOptionSwitchField[k],
                       .picture = art_->switches[k][on[k] ? 0 : 1].get(),
                       .at = kOptionSwitchAt[k]});
    }
    if (limits_) {  // what is set does not move under the pointer
        std::erase_if(out, [&](const HeldButton& b) {
            for (std::size_t k = 0; k < sim::kOptionKinds; ++k) {
                if (b.field == kOptionPictureField[k] || b.field == kOptionPlateField[k]) {
                    return limits_->values[k].size() < 2;
                }
            }
            for (std::size_t k = 0; k < kOptionSwitchField.size(); ++k) {
                if (b.field == kOptionSwitchField[k]) {
                    return !limits_->switches[k];
                }
            }
            return false;
        });
    }
    out.push_back({.field = kOptionButtonField[0], .picture = art_->buttons[0][1].get(), .at = kOptionsCancelAt});
    out.push_back({.field = kOptionButtonField[1], .picture = art_->buttons[1][1].get(), .at = kOptionsAcceptAt});
    return out;
}

MarkFields NewGameOptionsScreen::mark_fields() const {
    MarkFields out;
    for (std::size_t k = 0; k < sim::kOptionKinds; ++k) {  // the plate is the wider of the two
        const render::Rect& picture = kOptionPictureField[k];
        const render::Rect& plate = kOptionPlateField[k];
        out.places.push_back({plate.x, picture.y, plate.w, plate.y + plate.h - picture.y});
        for (const render::Rect& part : {picture, plate}) {  // not the ground between them
            out.parts.push_back({.place = k, .area = part, .keeps = nullptr});
        }
    }
    out.places.insert(out.places.end(), kOptionSwitchField.begin(), kOptionSwitchField.end());
    out.steps = out.places;  // a press goes on to the next value
    out.places.insert(out.places.end(), kOptionButtonField.begin(), kOptionButtonField.end());
    out.first = out.places.size() - 1;
    return out;
}

Transition NewGameOptionsScreen::handle(const InputEvent& e) {
    if (limits_) {
        return handle_limited(e);
    }
    look_again();
    if (room_ && kPlayersArea.contains(e.pos)) {
        if (e.type == InputEvent::Type::mouse_wheel) {
            room_->step(e.wheel > 0 ? 1 : -1);
            settle_empires();
            OPENMOO2_LOG_DEBUG("ui", "new game options: {} players by the wheel, random {}", state_.settings.players,
                               state_.settings.random_players);
            return Transition::stay();
        }
        if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::right && art_->help) {
            return Transition::push(std::make_unique<HelpBoxScreen>(art_->help, std::string{kEmpireTitle.in(language_)},
                                                                    empire_help(*room_, language_)));
        }
    }
    const bool escape = e.type == InputEvent::Type::key_down && e.key == Key::escape;  // CANCEL's key
    if (!escape && (e.button != MouseButton::left || e.type != InputEvent::Type::mouse_down)) {
        return Transition::stay();
    }
    if (escape || kOptionButtonField[0].contains(e.pos)) {
        OPENMOO2_LOG_DEBUG("ui", "new game options: cancelled, by key {}", escape);
        return Transition::pop().fading(true, false);  // cancel: back to the main menu
    }
    if (kOptionButtonField[1].contains(e.pos)) {
        OPENMOO2_LOG_DEBUG("ui",
                           "new game options: accepted: difficulty {}, size {}, age {}, {} players, tech level {}, "
                           "tactical {}, events {}, antarans {}",
                           state_.settings.difficulty, state_.settings.galaxy_size, state_.settings.galaxy_age,
                           state_.settings.players, state_.settings.tech_level, state_.settings.tactical_combat,
                           state_.settings.random_events, state_.settings.antarans);
        return accept_ ? accept_(state_.settings) : Transition::stay();
    }
    for (std::size_t k = 0; k < sim::kOptionKinds; ++k) {
        if (kOptionPictureField[k].contains(e.pos) || kOptionPlateField[k].contains(e.pos)) {
            const auto kind = static_cast<sim::OptionKind>(k);
            if (room_ && kind == sim::OptionKind::players) {
                room_->cycle();
            } else {
                sim::cycle_option(state_.settings, kind);
            }
            settle_empires();
            OPENMOO2_LOG_DEBUG("ui", "new game options: option {} cycled to {}", k,
                               sim::option_index(state_.settings, static_cast<sim::OptionKind>(k)));
            return Transition::stay();
        }
    }
    const std::array<bool*, 3> flags{&state_.settings.tactical_combat, &state_.settings.random_events,
                                     &state_.settings.antarans};
    for (std::size_t k = 0; k < 3; ++k) {
        if (kOptionSwitchField[k].contains(e.pos)) {
            *flags[k] = !*flags[k];
            OPENMOO2_LOG_DEBUG("ui", "new game options: switch {} set to {}", k, *flags[k]);
        }
    }
    return Transition::stay();
}

void NewGameOptionsScreen::draw(Surface& surface) {
    look_again();
    draw_new_game_options(surface, *art_, state_, &sides_);
}

// ---- race selection --------------------------------------------------------------------------------------------

render::Point race_button_origin(std::size_t button) noexcept {
    const std::size_t column = button / 7;
    const auto row = static_cast<std::int32_t>(button % 7);
    return {column == 0 ? kRaceButtonLeftX : kRaceButtonRightX, kRaceButtonTop + kRaceButtonPitch * row};
}

namespace {

// Green, shadowed (verified against all 13 premade races).
constexpr std::size_t kRaceTakenMessage = 72;
constexpr render::Rect kRaceTakenBox{60, 175, 280, 0};

render::ParagraphStyle race_description_style() {
    render::ParagraphStyle style;
    style.font = 2;
    style.colours[0] = {120, 124, 124, 124, 124, 124, 124, 124};
    style.outline_style = 1;
    style.outline_colour = 0;
    return style;
}

}  // namespace

Expected<std::shared_ptr<const RaceSelectArt>, std::string> load_race_select_art(Assets& assets,
                                                                                 const sim::RaceRules& rules) {
    auto art = std::make_shared<RaceSelectArt>();
    Loader l(assets, "race selection");
    if (auto pal = palette_entry(l, assets, kNewGamePalette)) {
        art->base_palette = pal->colours;
        art->pointer_images = pal;
    }
    art->frame_palette = l.palette_part(kRaceOpt, 0);
    art->frame = l.sprite(kRaceOpt, 0);
    art->title = l.sprite(kRaceSel, 33);
    art->picture_title = l.sprite(kRaceSel, 29);
    art->portrait_frame = l.sprite(kRaceSel, 0);
    for (std::size_t r = 0; r < kRaceButtons; ++r) {
        art->portraits[r] = l.sprite(kRaceSel, 15 + r);
        art->portrait_palettes[r] = l.palette_part(kRaceSel, 15 + r);
        for (std::size_t f = 0; f < 2; ++f) {
            art->buttons[r][f] = l.sprite(kRaceSel, 1 + r, f);
        }
    }
    auto fonts = assets.fonts();
    if (fonts) {
        art->fonts = *fonts;
    } else {
        l.note(fonts.error());
    }
    // The description of each premade race, built from its pick bytes and the data's own texts.
    const auto data = content::load_new_game_data(assets.files());
    const auto texts = content::load_race_texts(assets.files(), assets.language());
    if (!data) {
        l.note(data.error());
    }
    if (!texts) {
        l.note(texts.error());
    }
    if (l.error().empty()) {
        for (std::size_t r = 0; r < data->picks.size() && r < kRaceButtons; ++r) {
            art->descriptions[r] =
                render::layout_paragraph(*art->fonts, race_description_style(),
                                         sim::describe_race(data->picks[r], rules, *texts), kRaceDescriptionWidth);
        }
    }
    if (auto note = assets.language_message("KENTEXT.LBX", kRaceTakenMessage); note && l.error().empty()) {
        render::ParagraphStyle style;
        style.font = 4;
        style.colours[0] = {120, 124, 124, 124, 124, 124, 124, 124};
        style.outline_style = 1;
        style.outline_colour = 0;
        art->taken_note = render::layout_paragraph(*art->fonts, style, *note, kRaceTakenBox.w);
        art->note_style = style;
    }
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    return std::shared_ptr<const RaceSelectArt>{std::move(art)};
}

Expected<std::shared_ptr<const RaceSelectArt>, std::string> load_race_select_art(Assets& assets,
                                                                                 const sim::RaceRules& rules,
                                                                                 const sim::LastRace& last,
                                                                                 sim::Halves halves) {
    auto plain = load_race_select_art(assets, rules);
    if (!plain) {
        return plain;
    }
    auto art = std::make_shared<RaceSelectArt>(**plain);
    Loader l(assets, "last custom race");
    for (std::size_t f = 0; f < 2; ++f) {
        art->last_race_button[f] = l.sprite("PATCH13.LBX", 1, f);
    }
    if (const auto texts = content::load_race_texts(assets.files(), assets.language())) {
        art->last_race_description =
            render::layout_paragraph(*art->fonts, race_description_style(),
                                     sim::describe_race(last.picks, rules, *texts, halves), kRaceDescriptionWidth);
    } else {
        l.note(texts.error());
    }
    art->last_race_name = last.name;
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    return std::shared_ptr<const RaceSelectArt>{std::move(art)};
}

// The name of the last custom race over its picture.
static void draw_last_race_name(Surface& surface, const RaceSelectArt& art) {
    render::TextStyle style;
    style.font = 4;
    style.colours = {120, 124, 124, 124, 124, 124, 124, 124};
    style.outline_style = 1;
    style.outline_colour = 0;
    const std::int32_t width = render::text_width(*art.fonts, style, art.last_race_name);
    render::draw_text(surface.pixels(), *art.fonts, style, {kLastRaceNameAt.x - width / 2, kLastRaceNameAt.y},
                      art.last_race_name, nullptr);
}

// The note of a taken or closed race, every line centred on its own.
static void draw_race_note(Surface& surface, const RaceSelectArt& art, const render::ParagraphLayout& note) {
    if (note.lines.empty()) {
        return;
    }
    render::ParagraphLayout line = note;
    line.lines.resize(1);
    for (std::size_t n = 0; n < note.lines.size(); ++n) {
        line.lines[0] = note.lines[n];
        render::TextStyle style;
        style.font = line.style.font;
        std::int32_t width = 0;
        for (const render::ParagraphRun& run : line.lines[0].runs) {
            width = std::max(width, run.x + render::text_width(*art.fonts, style, run.text));
        }
        render::draw_paragraph(surface.pixels(), *art.fonts, line,
                               {kRaceTakenBox.x + (kRaceTakenBox.w + 1 - width) / 2,
                                kRaceTakenBox.y + line.pitch * static_cast<std::int32_t>(n)},
                               nullptr);
    }
}

// The button of a race that a campaign does not allow: the same colours at two fifths of their light.
static void darken_button(Surface& surface, std::size_t button) {
    constexpr int kPart = 2, kOf = 5;
    const formats::Vga6Palette& screen = surface.palette();
    std::array<std::optional<std::uint8_t>, 256> dark{};
    const auto darkened = [&](std::uint8_t now) {
        if (!dark[now]) {
            const formats::Vga6 c = screen[now];
            const std::array<int, 3> want{c.r * kPart / kOf, c.g * kPart / kOf, c.b * kPart / kOf};
            int best = std::numeric_limits<int>::max();
            for (std::size_t i = 0; i < screen.size(); ++i) {
                const int r = screen[i].r - want[0], g = screen[i].g - want[1], b = screen[i].b - want[2];
                if (const int d = r * r + g * g + b * b; d < best) {
                    best = d;
                    dark[now] = static_cast<std::uint8_t>(i);
                }
            }
        }
        return *dark[now];
    };
    const render::Point at = race_button_origin(button);
    render::Framebuffer8& pixels = surface.pixels();
    for (std::int32_t y = at.y; y < at.y + kRaceButtonHeight; ++y) {
        for (std::int32_t x = at.x; x < at.x + kRaceButtonWidth; ++x) {
            pixels.put({x, y}, darkened(pixels.at({x, y})));
        }
    }
}

void draw_race_select(Surface& surface, const RaceSelectArt& art, const RaceSelectState& state,
                      const FrameSides* sides) {
    const std::size_t h = state.highlight % kRaceButtons;
    start_screen(surface, art.base_palette, art.pointer_images);
    if (art.frame_palette) {
        surface.apply(*art.frame_palette);
    }
    draw_background(surface, sides, *art.frame);
    if (art.portrait_palettes[h]) {
        surface.apply(*art.portrait_palettes[h]);
    }
    if (state.taken[h] || state.closed[h]) {
        draw_race_note(surface, art, state.taken[h] ? art.taken_note : state.closed_note);
    } else if (state.portrait_visible) {
        surface.draw(*art.portraits[h], {54, 63});
    }
    surface.draw(*art.portrait_frame, {48, 58});
    if (state.picture_mode) {
        surface.draw(*art.picture_title, art.picture_title_at);
    } else {
        surface.draw(*art.title, art.title_at);
    }
    const bool last_race = state.picture_mode && art.last_race_button[0] != nullptr;
    for (std::size_t b = 0; b < kRaceButtons - (state.picture_mode && !last_race ? 1 : 0); ++b) {
        const auto& button = last_race && b == kRaceButtons - 1 ? art.last_race_button : art.buttons[b];
        surface.draw(*button[0], race_button_origin(b));
        if (state.closed[b]) {
            darken_button(surface, b);
        } else if (b == h && state.lit) {
            surface.draw(*button[1], race_button_origin(b));  // the highlight is a delta over frame 0
        }
    }
    if (last_race && h == kRaceButtons - 1) {
        render::draw_paragraph(surface.pixels(), *art.fonts, art.last_race_description, kRaceDescriptionAt, nullptr);
        draw_last_race_name(surface, art);
    }
    if (!state.picture_mode && !state.taken[h] && !state.closed[h]) {
        render::draw_paragraph(surface.pixels(), *art.fonts, art.descriptions[h], kRaceDescriptionAt, nullptr);
    }
}

RaceSelectScreen::RaceSelectScreen(std::shared_ptr<const RaceSelectArt> art, Choose choose, bool picture_mode)
    : art_(std::move(art)), choose_(std::move(choose)), sides_(pipe_frame_sides(art_->frame)) {
    state_.picture_mode = picture_mode;
    if (picture_mode) {
        state_.highlight = kRaceButtons - 1;  // the pointer comes from the custom button: its portrait shows
    }
}

void RaceSelectScreen::set_closed(const std::array<bool, kRaceButtons>& closed, Bilingual note) {
    state_.closed = closed;
    closed_words_ = note;
    closed_in_.reset();
    lay_note();
}

void RaceSelectScreen::lay_note() {
    const Language now = access_language();
    if (art_->fonts && closed_in_ != now) {
        closed_in_ = now;
        state_.closed_note = render::layout_paragraph(
            *art_->fonts, art_->note_style, render::utf8_to_font_text(closed_words_.in(now)), kRaceTakenBox.w);
    }
}

std::optional<std::size_t> RaceSelectScreen::button_at(render::Point p) const {
    for (std::size_t b = 0; b < buttons(); ++b) {
        const render::Point o = race_button_origin(b);
        if (render::Rect{o.x, o.y, kRaceButtonWidth, kRaceButtonHeight}.contains(p)) {
            return b;
        }
    }
    return std::nullopt;
}

ClickSound RaceSelectScreen::click_sound(render::Point at) const {
    return button_at(at) ? ClickSound::button : ClickSound::none;
}

std::vector<HeldButton> RaceSelectScreen::held_buttons() const {
    std::vector<HeldButton> out;
    for (std::size_t b = 0; b < buttons(); ++b) {
        const render::Point o = race_button_origin(b);
        const bool last_race = state_.picture_mode && b == kRaceButtons - 1;
        // Lit under the pointer, dark while it is held.
        out.push_back({.field = {o.x, o.y, kRaceButtonWidth, kRaceButtonHeight},
                       .picture = state_.taken[b] || state_.closed[b] ? nullptr
                                  : last_race                         ? art_->last_race_button[0].get()
                                                                      : art_->buttons[b][0].get(),
                       .at = o});
    }
    return out;
}

MarkFields RaceSelectScreen::mark_fields() const {
    MarkFields out;
    out.own_light = true;  // the word of the pointed button lights up
    for (std::size_t b = 0; b < buttons(); ++b) {
        if (state_.taken[b] || state_.closed[b]) {  // another person's, or not for this campaign
            continue;
        }
        if (b == state_.highlight) {
            out.first = out.places.size();
        }
        const render::Point o = race_button_origin(b);
        out.places.push_back({o.x, o.y, kRaceButtonWidth, kRaceButtonHeight});
    }
    return out;
}

void RaceSelectScreen::point(render::Point p) {
    if (const auto b = button_at(p); b && *b != state_.highlight) {
        state_.highlight = *b;
        state_.lit = true;
    }
}

Transition RaceSelectScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::mouse_move) {
        point(e.pos);
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        if (const auto b = button_at(e.pos)) {
            state_.highlight = *b;
            state_.lit = !state_.taken[*b] && !state_.closed[*b];
            OPENMOO2_LOG_DEBUG("ui", "race selection: race {} clicked, free {}", *b, state_.lit);
            if (choose_ && state_.lit) {
                OPENMOO2_LOG_DEBUG("ui", "race selection: race {} chosen", *b);
                return choose_(static_cast<std::uint8_t>(*b));
            }
        }
    } else if (e.type == InputEvent::Type::key_down && e.key == Key::escape && cancel_) {
        OPENMOO2_LOG_DEBUG("ui", "race selection: cancelled with Escape");
        return cancel_();
    }
    return Transition::stay();
}

Transition RaceSelectScreen::tick() {
    if (portrait_pending_) {
        portrait_pending_ = false;
        state_.portrait_visible = true;
    }
    return Transition::stay();
}

void RaceSelectScreen::draw(Surface& surface) {
    lay_note();
    draw_race_select(surface, *art_, state_, &sides_);
}

}  // namespace openmoo2::ui

namespace openmoo2::ui {
namespace {

constexpr std::size_t kInboxEntryDialog = 0;
constexpr std::size_t kInboxEntryAccept = 1;
constexpr std::size_t kRulerTitleMessage = 26;  // KENTEXT1.LBX message "enter ruler name"
constexpr std::size_t kRulerTitleFont = 4;
constexpr std::size_t kRulerNameFont = 3;
constexpr std::size_t kRaceSelPortrait = 15;
constexpr std::size_t kRaceSelPanel = 32;
// The field text takes its colours from the dialog's 32 colours and an almost black one, matched to the screen
// palette like the dialog itself (verified for three races' portrait palettes).
constexpr std::size_t kRulerTextDialogColour = 20;
constexpr formats::Vga6 kRulerTextShade{1, 0, 0};

// Index of the screen colour nearest to `c` (squared distance of the 6-bit values, the lowest index wins ties).
std::uint8_t nearest_colour(const formats::Vga6Palette& screen, const formats::Vga6& c) {
    std::uint8_t best = 0;
    int best_distance = std::numeric_limits<int>::max();
    // Squared distance over the 6-bit values.
    for (std::size_t i = 0; i < screen.size(); ++i) {
        const int dr = int{screen[i].r} - int{c.r};
        const int dg = int{screen[i].g} - int{c.g};
        const int db = int{screen[i].b} - int{c.b};
        const int d = dr * dr + dg * dg + db * db;
        if (d < best_distance) {
            best_distance = d;
            best = static_cast<std::uint8_t>(i);
        }
    }
    return best;
}

// The sprite with every colour index < part.colours.size() replaced by the screen colour nearest to the part's colour.
template <typename Lookup>
render::Sprite remapped_with(const render::Sprite& sprite, const Lookup& lookup, const formats::PalettePart& part) {
    std::array<std::uint8_t, 256> table{};
    for (std::size_t i = 0; i < table.size(); ++i) {
        table[i] = static_cast<std::uint8_t>(i);
    }
    for (std::size_t i = 0; i < part.colours.size() && part.start + i < table.size(); ++i) {
        table[part.start + i] = lookup(part.colours[i]);
    }
    render::Sprite out = sprite;
    for (std::uint8_t& b : out.bytes) {
        b = table[b];
    }
    return out;
}

// The same, matched by plain distance or by the original's colour search.
render::Sprite remapped(const render::Sprite& sprite, const formats::Vga6Palette& screen,
                        const formats::PalettePart& part) {
    return remapped_with(sprite, [&](const formats::Vga6& c) { return nearest_colour(screen, c); }, part);
}

render::Sprite remapped(const render::Sprite& sprite, const ColourFinder& finder, const formats::PalettePart& part) {
    return remapped_with(sprite, [&](const formats::Vga6& c) { return finder.closest(c); }, part);
}

}  // namespace

Expected<std::shared_ptr<const RulerNameArt>, std::string> load_ruler_name_art(Assets& assets, std::uint8_t race,
                                                                               bool after_custom_race) {
    auto art = std::make_shared<RulerNameArt>();
    Loader l(assets, "ruler name");
    if (auto pal = palette_entry(l, assets, kNewGamePalette)) {
        art->base_palette = pal->colours;
        art->pointer_images = pal;
    }
    art->frame_palette = l.palette_part(kRaceOpt, after_custom_race ? kRaceOptBackground : 0);
    art->portrait_palette = l.palette_part(kRaceSel, kRaceSelPortrait + race % kRaceButtons);
    art->dialog_palette = l.palette_part("INBOX.LBX", kInboxEntryDialog);
    art->frame = l.sprite(kRaceOpt, after_custom_race ? kRaceOptBackground : 0);
    if (after_custom_race) {
        art->frame_cover = l.sprite(kRaceOpt, kRaceOptCover);
    }
    art->dialog = l.sprite("INBOX.LBX", kInboxEntryDialog);
    art->accept = l.sprite("INBOX.LBX", kInboxEntryAccept);
    auto fonts = assets.fonts();
    if (fonts) {
        art->fonts = *fonts;
    } else {
        l.note(fonts.error());
    }
    auto title = assets.language_message("KENTEXT1.LBX", kRulerTitleMessage);
    if (title) {
        art->title = *title;
    } else {
        l.note(title.error());
    }
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    return std::shared_ptr<const RulerNameArt>{std::move(art)};
}

// Pixels from the first letter of a name to the cursor.
static std::int32_t before_cursor(const render::FontSet& fonts, const render::TextStyle& style,
                                  const RulerNameState& state) {
    return render::text_width(fonts, style, std::string_view{state.name}.substr(0, state.edit.cursor(state.name)));
}

void draw_ruler_name(Surface& surface, const RulerNameArt& art, const RulerNameState& state, const FrameSides* sides) {
    start_screen(surface, art.base_palette, art.pointer_images);
    if (art.frame_palette) {
        surface.apply(*art.frame_palette);
    }
    if (art.portrait_palette) {
        surface.apply(*art.portrait_palette);
    }
    if (art.frame_cover && art.frame_palette) {
        surface.apply(*art.frame_palette);  // the custom race screen came after the portrait: its 160 colours stay
    }
    draw_background(surface, sides, *art.frame, art.frame_cover.get());
    const formats::PalettePart empty{};
    const formats::PalettePart& part = art.dialog_palette ? *art.dialog_palette : empty;
    surface.draw(remapped(*art.dialog, surface.palette(), part), kRulerDialogAt);
    surface.draw(remapped(*art.accept, surface.palette(), part), kRulerAcceptAt);
    // Title and field text take dialog colours (numbers of its 32 colours) matched to the screen palette like the
    // dialog.
    const auto dialog_colour = [&](std::size_t k) {
        return part.colours.size() > k ? nearest_colour(surface.palette(), part.colours[k]) : std::uint8_t{116};
    };
    render::TextStyle title;
    title.font = kRulerTitleFont;
    const std::uint8_t title_ink = dialog_colour(kRulerTextDialogColour);
    title.colours = {dialog_colour(10), dialog_colour(26), title_ink, title_ink,
                     title_ink,         title_ink,         title_ink, title_ink};
    const std::int32_t title_width = render::text_width(*art.fonts, title, art.title);
    render::draw_text(surface.pixels(), *art.fonts, title, {kRulerTitleCentreX - title_width / 2, kRulerTitleY},
                      art.title, nullptr);
    render::TextStyle field;
    field.font = kRulerNameFont;
    const std::uint8_t ink = title_ink;
    field.colours = {nearest_colour(surface.palette(), kRulerTextShade), ink, ink, ink, ink, ink, ink, ink};
    draw_name_mark(surface, *art.fonts, field, kRulerNameAt, state.name, state.edit);
    render::draw_text(surface.pixels(), *art.fonts, field, kRulerNameAt, state.name, nullptr);
    if (state.cursor_on) {
        const std::int32_t x = kRulerNameAt.x + before_cursor(*art.fonts, field, state);
        for (std::int32_t dx = 0; dx < kRulerCursorWidth; ++dx) {
            surface.pixels().put({x + dx, kRulerCursorY}, ink);
        }
    }
}

// A name as the original's box hands it on: without the blanks at its ends.
static std::string finished_name(std::string_view typed) {
    const std::size_t first = typed.find_first_not_of(' ');
    return first == std::string_view::npos ? std::string{}
                                           : std::string{typed.substr(first, typed.find_last_not_of(' ') - first + 1)};
}

static bool on_name_field(const render::Rect& field, render::Point box, render::Point at) {
    return field.contains({at.x - box.x, at.y - box.y});
}

// Where the mouse reaches a name. The original's fields end before the last letters of a long one; in the Remake
// (`tools`) they go on to one letter behind the longest name, which is `limit` pixels wide (#2570).
static render::Rect mouse_field(render::Rect field, std::int32_t limit, const TextTools* tools) {
    constexpr std::int32_t kBeforeName = 10, kOneLetter = 14;
    if (tools != nullptr) {
        field.w = std::max(field.w, kBeforeName + limit + kOneLetter);
    }
    return field;
}

static render::Rect moved(const render::Rect& field, render::Point box) {
    return {field.x + box.x, field.y + box.y, field.w, field.h};
}

// Remake: a key or the mouse in the field of one of the two boxes; true when it was the field's. `room`: whether one
// more character fits behind the name so far.
static bool edit_box_name(RulerNameState& state, const InputEvent& e, const TextTools& tools,
                          const render::FontSet& fonts, const render::Rect& field, std::int32_t left,
                          const std::function<bool(const std::string&)>& room) {
    if (e.type == InputEvent::Type::key_down) {
        const TextRule rule{
            .signs = tools.names,
            .room = [&room](const std::string& name, std::size_t, std::string_view) { return room(name); }};
        return state.edit.key(state.name, e, rule, &tools) != TextEdit::Did::nothing;
    }
    render::TextStyle style;
    style.font = kRulerNameFont;
    return state.edit.mouse(e, field, state.name, [&](render::Point at) {
        return sign_at(state.name, at.x - left, name_width(fonts, style));
    });
}

// Whether one more character fits the field.
bool ruler_name_has_room(const RulerNameArt& art, const std::string& name) {
    render::TextStyle field;
    field.font = kRulerNameFont;
    return render::text_width(*art.fonts, field, name) < kRulerNameWidthLimit;
}

RulerNameScreen::RulerNameScreen(std::shared_ptr<const RulerNameArt> art, std::string default_name, Accept accept)
    : art_(std::move(art)),
      accept_(std::move(accept)),
      proposed_(std::move(default_name)),
      sides_(pipe_frame_sides(art_->frame, PipeDevice::plain, art_->frame_cover, kCoverAt)) {
    state_.name = proposed_;
}

ClickSound RulerNameScreen::click_sound(render::Point at) const {
    return on_accept(at)                                     ? ClickSound::button
           : on_name_field(name_field(), kRulerDialogAt, at) ? ClickSound::field
                                                             : ClickSound::none;
}

render::Rect RulerNameScreen::name_field() const {
    return mouse_field(kRulerNameField, kRulerNameWidthLimit, text_tools());
}

bool RulerNameScreen::on_accept(render::Point p) const {
    return render::Rect{kRulerAcceptAt.x, kRulerAcceptAt.y, art_->accept->size.w, art_->accept->size.h}.contains(p);
}

// The name is taken; nothing but blanks means the proposed one, as in the original.
Transition RulerNameScreen::finish() {
    std::string name = finished_name(state_.name);
    OPENMOO2_LOG_DEBUG("ui", "ruler name: accepted, the proposed one: {}", name.empty() || name == proposed_);
    return accept_ ? accept_(name.empty() ? proposed_ : name) : Transition::stay();
}

bool RulerNameScreen::drag_from(render::Point press) const {
    return text_tools() != nullptr && on_name_field(name_field(), kRulerDialogAt, press);
}

Transition RulerNameScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down && e.key == Key::escape && cancel_) {
        OPENMOO2_LOG_DEBUG("ui", "ruler name: Escape, back to the races");
        return cancel_();
    }
    if (text_tools() != nullptr &&
        edit_box_name(state_, e, *text_tools(), *art_->fonts, moved(name_field(), kRulerDialogAt), kRulerNameAt.x,
                      [this](const std::string& name) {
                          return name.size() < kRulerNameMaxChars && ruler_name_has_room(*art_, name);
                      })) {
        ticks_ = kRulerCursorBlinkTicks;  // the cursor is seen where it goes
        state_.cursor_on = true;
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::key_down && field_.typing) {
        char c = 0;
        if (e.key == Key::character) {
            c = e.character;
            if (e.shift && c >= 'a' && c <= 'z') {
                c = static_cast<char>(c - 'a' + 'A');
            }
        } else if (e.key == Key::space) {
            c = ' ';
        } else if (e.key == Key::backspace) {
            field_.backspace(state_.name, e.ctrl);
        } else if (e.key == Key::enter) {
            return finish();
        }
        field_.first_key = field_.first_key && c == 0;
        if (c != 0 && ruler_name_has_room(*art_, state_.name)) {
            state_.name.push_back(c);
        }
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        pressed_ = true;
        field_.touched(on_name_field(name_field(), kRulerDialogAt, e.pos));
    } else if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left) {
        const bool on_field = on_name_field(name_field(), kRulerDialogAt, e.pos);
        const bool act = std::exchange(pressed_, false) && (on_accept(e.pos) || field_.takes_name(on_field));
        field_.touched(on_field);
        if (act) {
            return finish();
        }
    }
    return Transition::stay();
}

Transition RulerNameScreen::tick() {
    ++ticks_;
    state_.cursor_on = field_.typing && (access_look().calm || (ticks_ / kRulerCursorBlinkTicks) % 2 == 1);
    return Transition::stay();
}

void RulerNameScreen::draw(Surface& surface) {
    draw_ruler_name(surface, *art_, state_, &sides_);
}

// ---- home star name prompt -------------------------------------------------------------------------------------

namespace {
// Text colours as indices of the map's screen palette (verified 2026-12-16 against two captures): the dialog's grey
// ramp sits in colours 1..31 of it, so the text is not matched like the ruler dialog's but takes ramp steps directly.
constexpr std::uint8_t kHomePromptShade = 12;
constexpr std::uint8_t kHomePromptBody = 24;
constexpr std::uint8_t kHomePromptTitleInk = 19;
}  // namespace

Expected<std::shared_ptr<const HomePromptArt>, std::string> load_home_prompt_art(Assets& assets,
                                                                                 std::size_t title_string) {
    auto art = std::make_shared<HomePromptArt>();
    Loader l(assets, "home star prompt");
    art->dialog_palette = l.palette_part("INBOX.LBX", kInboxEntryDialog);
    art->dialog = l.sprite("INBOX.LBX", kInboxEntryDialog);
    art->accept = l.sprite("INBOX.LBX", kInboxEntryAccept);
    art->accept_held = l.sprite("INBOX.LBX", kInboxEntryAccept, 1);
    auto fonts = assets.fonts();
    if (fonts) {
        art->fonts = *fonts;
    } else {
        l.note(fonts.error());
    }
    auto strings = assets.h_strings();
    if (strings) {
        auto text = (*strings)->at(title_string);
        if (text) {
            art->title = std::string(*text);
        } else {
            l.note(text.error().message);
        }
    } else {
        l.note(strings.error());
    }
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    return std::shared_ptr<const HomePromptArt>{std::move(art)};
}

void draw_home_prompt(Surface& surface, const HomePromptArt& art, const RulerNameState& state,
                      const StarPromptPlace& place) {
    const formats::PalettePart empty{};
    const formats::PalettePart& part = art.dialog_palette ? *art.dialog_palette : empty;
    const ColourFinder finder(surface.palette());
    const render::Point at = place.at;
    const render::Point accept_at{at.x + kHomePromptAcceptAt.x - kHomePromptAt.x,
                                  at.y + kHomePromptAcceptAt.y - kHomePromptAt.y};
    const render::Point name_at{at.x + kHomePromptNameAt.x - kHomePromptAt.x,
                                at.y + kHomePromptNameAt.y - kHomePromptAt.y};
    surface.draw(remapped(*art.dialog, finder, part), at);
    surface.draw(remapped(*art.accept, finder, part), accept_at);
    // A dialog colour as the text uses it: as it is over the map, else looked up like the pictures' colours.
    const auto colour = [&](std::uint8_t c) -> std::uint8_t {
        if (!place.remap_text || c < part.start || c >= part.start + part.colours.size()) {
            return c;
        }
        return finder.closest(part.colours[c - part.start]);
    };
    const std::uint8_t shade = colour(kHomePromptShade);
    const std::uint8_t body = colour(kHomePromptBody);
    const std::uint8_t ink = colour(kHomePromptTitleInk);
    render::TextStyle title;
    title.font = kRulerTitleFont;
    title.colours = {shade, body, ink, ink, ink, ink, ink, ink};
    // Centred in the dialog picture as the original does: left = corner + (picture width - text width) / 2 (for the
    // home prompt's title the same column as the verified centre 274, which is off by one for an even width).
    const std::int32_t title_width = render::text_width(*art.fonts, title, art.title);
    render::draw_text(surface.pixels(), *art.fonts, title,
                      {at.x + (art.dialog->size.w - title_width) / 2, at.y + kHomePromptTitleY - kHomePromptAt.y},
                      art.title, nullptr);
    render::TextStyle field;
    field.font = kRulerNameFont;
    field.colours = {shade, body, body, body, body, body, body, body};
    draw_name_mark(surface, *art.fonts, field, name_at, state.name, state.edit);
    render::draw_text(surface.pixels(), *art.fonts, field, name_at, state.name, nullptr);
    if (state.cursor_on) {
        const std::int32_t x = name_at.x + before_cursor(*art.fonts, field, state);
        for (std::int32_t dx = 0; dx < kRulerCursorWidth; ++dx) {
            surface.pixels().put({x + dx, at.y + kHomePromptCursorY - kHomePromptAt.y}, body);
        }
    }
}

HomeStarPromptScreen::HomeStarPromptScreen(std::shared_ptr<const HomePromptArt> art, std::string default_name,
                                           Accept accept, StarPromptPlace place)
    : art_(std::move(art)), accept_(std::move(accept)), place_(place) {
    state_.name = std::move(default_name);
}

render::Rect HomeStarPromptScreen::name_field() const {
    return mouse_field(kStarNameField, kHomePromptWidthLimit, text_tools());
}

render::Rect HomeStarPromptScreen::accept_field() const {
    return {place_.at.x + kHomePromptAcceptAt.x - kHomePromptAt.x,
            place_.at.y + kHomePromptAcceptAt.y - kHomePromptAt.y, art_->accept->size.w, art_->accept->size.h};
}

ClickSound HomeStarPromptScreen::click_sound(render::Point at) const {
    return accept_field().contains(at)                  ? ClickSound::button
           : on_name_field(name_field(), place_.at, at) ? ClickSound::field
                                                        : ClickSound::none;
}

// ACCEPT lights up while the mouse button is held on it (#954).
std::vector<HeldButton> HomeStarPromptScreen::held_buttons() const {
    const render::Rect field = accept_field();
    return {HeldButton{.field = field, .picture = held_.get(), .at = {field.x, field.y}}};
}

// An empty name, or one of blanks only, closes the prompt and keeps the old name (original 1.31, issue #181).
Transition HomeStarPromptScreen::finish() {
    const std::string name = finished_name(state_.name);
    OPENMOO2_LOG_DEBUG("ui", "home star prompt: {}", name.empty() ? "empty name, the old one stays" : "name accepted");
    if (name.empty()) {
        return name_kept_ ? name_kept_() : Transition::pop();
    }
    return accept_ ? accept_(name) : Transition::stay();
}

// Whether one more character fits behind the name so far.
static bool star_name_has_room(const render::FontSet& fonts, const std::string& name) {
    render::TextStyle field;
    field.font = kRulerNameFont;
    return name.size() < kHomePromptMaxChars && render::text_width(fonts, field, name) <= kHomePromptWidthLimit;
}

bool HomeStarPromptScreen::drag_from(render::Point press) const {
    return text_tools() != nullptr && on_name_field(name_field(), place_.at, press);
}

Transition HomeStarPromptScreen::handle(const InputEvent& e) {
    // Classic: F1 to F10 do the same at the home star (seen there; the box after a landing was not tried, #1672).
    const bool function = e.key == Key::function && field_.original && !place_.remap_text;
    if (e.type == InputEvent::Type::key_down && (e.key == Key::escape || function)) {
        OPENMOO2_LOG_DEBUG("ui", "home star prompt: closed with a key, the old name stays");
        return name_kept_ ? name_kept_() : Transition::pop();  // no other name (original 1.31, issue #181)
    }
    if (text_tools() != nullptr &&
        edit_box_name(state_, e, *text_tools(), *art_->fonts, moved(name_field(), place_.at),
                      place_.at.x + kHomePromptNameAt.x - kHomePromptAt.x,
                      [this](const std::string& name) { return star_name_has_room(*art_->fonts, name); })) {
        ticks_ = kRulerCursorBlinkTicks;  // the cursor is seen where it goes
        state_.cursor_on = true;
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::key_down && field_.typing) {
        char c = 0;
        if (e.key == Key::character) {
            c = e.character;
            if (e.shift && c >= 'a' && c <= 'z') {
                c = static_cast<char>(c - 'a' + 'A');
            }
        } else if (e.key == Key::space) {
            c = ' ';
        } else if (e.key == Key::backspace) {
            field_.backspace(state_.name, e.ctrl);
        } else if (e.key == Key::enter) {
            return finish();
        }
        field_.first_key = field_.first_key && c == 0;
        if (c != 0 && star_name_has_room(*art_->fonts, state_.name)) {
            state_.name.push_back(c);
        }
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        pressed_ = true;
        field_.touched(on_name_field(name_field(), place_.at, e.pos));
    } else if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left) {
        if (!std::exchange(pressed_, false)) {  // of the press that opened the box: it does not end the typing (#1640)
            return Transition::stay();
        }
        const bool on_field = on_name_field(name_field(), place_.at, e.pos);
        const bool act = accept_field().contains(e.pos) || field_.takes_name(on_field);
        field_.touched(on_field);
        if (act) {
            return finish();
        }
    }
    return Transition::stay();
}

Transition HomeStarPromptScreen::tick() {
    ++ticks_;
    state_.cursor_on = field_.typing && (access_look().calm || (ticks_ / kRulerCursorBlinkTicks) % 2 == 1);
    return Transition::stay();
}

void HomeStarPromptScreen::draw(Surface& surface) {
    draw_home_prompt(surface, *art_, state_, place_);
    if (art_->accept_held && art_->dialog_palette) {
        held_ = std::make_shared<const render::Sprite>(
            remapped(*art_->accept_held, ColourFinder(surface.palette()), *art_->dialog_palette));
    }
}

// ---- banner colour ---------------------------------------------------------------------------------------------

render::Point banner_at_place(std::size_t banner, std::size_t count) noexcept {
    if (count <= sim::kBannerCount) {
        return kBannerAt[banner % kBannerAt.size()];
    }
    const render::Point opening = many_banners_opening(banner);
    return {kManyBannersPanelAt.x + opening.x, kManyBannersPanelAt.y + opening.y + 1};
}

Expected<std::shared_ptr<const BannerArt>, std::string> load_banner_art(Assets& assets, std::uint8_t race,
                                                                        bool after_custom_race, std::size_t count) {
    auto art = std::make_shared<BannerArt>();
    Loader l(assets, "banner colour");
    if (auto pal = palette_entry(l, assets, kNewGamePalette)) {
        art->base_palette = pal->colours;
        art->pointer_images = pal;
    }
    art->frame_palette = l.palette_part(kRaceOpt, after_custom_race ? kRaceOptBackground : 0);
    art->panel_palette = l.palette_part(kRaceSel, kRaceSelPanel);
    art->frame = l.sprite(kRaceOpt, after_custom_race ? kRaceOptBackground : 0);
    if (after_custom_race) {
        art->frame_cover = l.sprite(kRaceOpt, kRaceOptCover);
    }
    art->panel = l.sprite(kRaceSel, kRaceSelPanel);
    const bool many = count > sim::kBannerCount;
    formats::Vga6Palette colours = art->base_palette;
    if (many && art->panel) {
        for (const auto& part : {art->frame_palette, art->panel_palette}) {
            for (std::size_t i = 0; part && i < part->colours.size() && part->start + i < colours.size(); ++i) {
                colours[part->start + i] = part->colours[i];
            }
        }
        add_empire_colours(colours, kBannerEmpires);
        art->panel = std::make_shared<const render::Sprite>(make_many_banners_panel(*art->panel));
    }
    for (std::size_t c = 0; c < std::min(count, kAllColours); ++c) {
        auto banner = empire_sprite(assets, kRaceSel, kBannerFirstEntry + sim::kBannerCount * (race % sim::kRaceCount),
                                    1, c, 0, colours, kBannerEmpires);
        if (!banner) {
            l.note(banner.error());
        }
        art->banners.push_back(banner ? *banner : nullptr);
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        return Unexpected<std::string>{fonts.error()};
    }
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    return std::shared_ptr<const BannerArt>{std::move(art)};
}

namespace {

// The colours' names in the order of the banners, English and German (our own words, shown with `access_signs` only).
constexpr std::array<Bilingual, kAllColours> kBannerNames{{{"Red", "Rot"},
                                                           {"Yellow", "Gelb"},
                                                           {"Green", "Grün"},
                                                           {"White", "Weiß"},
                                                           {"Blue", "Blau"},
                                                           {"Brown", "Braun"},
                                                           {"Purple", "Violett"},
                                                           {"Orange", "Orange"},
                                                           {"Cyan", "Türkis"},
                                                           {"Lime", "Hellgrün"},
                                                           {"Lilac", "Flieder"},
                                                           {"Salmon", "Lachs"},
                                                           {"Cream", "Creme"}}};
constexpr std::size_t kBannerNameFont = 2;
constexpr std::int32_t kNameInBanner = 9;  // three rows of banners leave no room below them: the notch at their foot

// With `access_signs`: the shape on the banner and the colour's name under it.
void draw_banner_help(Surface& surface, const BannerArt& art, std::size_t banner) {
    if (!access_signs() || !art.fonts) {
        return;
    }
    const bool many = art.banners.size() > sim::kBannerCount;
    const render::Point at = banner_at_place(banner, art.banners.size());
    const render::Size size = art.banners[banner]->size;
    draw_empire_sign(surface, {at.x + size.w / 2, at.y + 9}, banner);
    const render::TextStyle style = access_label(surface, kBannerNameFont);
    const std::string name = render::utf8_to_font_text(kBannerNames[banner].in(access_language()));
    render::draw_text(surface.pixels(), *art.fonts, style,
                      {at.x + (size.w - render::text_width(*art.fonts, style, name)) / 2,
                       at.y + size.h + (many ? -kNameInBanner : 1)},
                      name, nullptr);
}

}  // namespace

void draw_banner_select(Surface& surface, const BannerArt& art, const BannersTaken& taken, const FrameSides* sides) {
    start_screen(surface, art.base_palette, art.pointer_images);
    if (art.frame_palette) {
        surface.apply(*art.frame_palette);
    }
    if (art.panel_palette) {
        surface.apply(*art.panel_palette);
    }
    draw_background(surface, sides, *art.frame, art.frame_cover.get());
    const std::size_t count = art.banners.size();
    if (count > sim::kBannerCount) {
        add_empire_colours(surface, kBannerEmpires);
    }
    surface.draw(*art.panel, count > sim::kBannerCount ? kManyBannersPanelAt : kBannerPanelAt);
    for (std::size_t c = 0; c < count; ++c) {
        if (!taken.at(c)) {
            surface.draw(*art.banners[c], banner_at_place(c, count));
            draw_banner_help(surface, art, c);
        }
    }
}

BannerScreen::BannerScreen(std::shared_ptr<const BannerArt> art, Choose choose)
    : art_(std::move(art)),
      choose_(std::move(choose)),
      sides_(pipe_frame_sides(art_->frame, PipeDevice::plain, art_->frame_cover, kCoverAt)) {}

ClickSound BannerScreen::click_sound(render::Point at) const {
    return banner_at(at) ? ClickSound::field : ClickSound::none;
}

std::optional<std::size_t> BannerScreen::banner_at(render::Point p) const {
    for (std::size_t c = 0; c < art_->banners.size(); ++c) {
        const render::Size size = art_->banners[c]->size;
        const render::Point at = banner_at_place(c, art_->banners.size());
        if (!taken_.at(c) && render::Rect{at.x, at.y, size.w, size.h}.contains(p)) {
            return c;
        }
    }
    return std::nullopt;
}

MarkFields BannerScreen::mark_fields() const {
    MarkFields out;
    for (std::size_t c = 0; c < art_->banners.size(); ++c) {
        if (!taken_.at(c)) {
            const render::Point at = banner_at_place(c, art_->banners.size());
            const render::Size size = art_->banners[c]->size;
            // The recess lights up and not the banner: another tone would be the colour of another empire.
            const bool many = art_->banners.size() > sim::kBannerCount;  // with narrower walls between them
            const std::int32_t across = many ? 7 : 13;
            const std::int32_t down = many ? 5 : 15;
            out.parts.push_back({.place = out.places.size(),
                                 .area = {at.x - across, at.y - down, size.w + 2 * across, size.h + 2 * down},
                                 .keeps = art_->banners[c],
                                 .keeps_at = at});
            out.places.push_back({at.x, at.y, size.w, size.h});
        }
    }
    return out;
}

Transition BannerScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down && e.key == Key::escape && cancel_) {
        OPENMOO2_LOG_DEBUG("ui", "banner colour: cancelled with Escape");
        return cancel_();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_down) {
        held_ = true;
    } else if (e.type == InputEvent::Type::mouse_up) {
        const auto banner = banner_at(e.pos);
        if (std::exchange(held_, false) && banner && choose_) {
            OPENMOO2_LOG_DEBUG("ui", "banner colour: banner {} chosen", *banner);
            return choose_(static_cast<std::uint8_t>(*banner));
        }
    }
    return Transition::stay();
}

void BannerScreen::draw(Surface& surface) {
    draw_banner_select(surface, *art_, taken_, &sides_);
}

// ---- custom race -----------------------------------------------------------------------------------------------

namespace {

constexpr std::size_t kRaceNameString = 645;  // E string of the first race's name (one race per string)
constexpr std::size_t kCustomNameFont = 4;
constexpr std::size_t kCustomRefusalMessage = 73;  // KENTEXT.LBX messages 73..75
constexpr std::size_t kCustomHeadingFont = 4;
constexpr std::size_t kCustomOptionFont = 2;
constexpr std::uint8_t kCustomShadow = 119;
constexpr std::int32_t kCustomLabelOffset = 20;  // option text x from the box
constexpr std::int32_t kCustomDotWidth = 4;
constexpr std::int32_t kCustomLeaderGap = 6;  // a dot is drawn while its start is this close to the cost or closer
constexpr render::Point kCustomPicksRight{304, 449};
constexpr render::Point kCustomScoreRight{453, 449};

// Text colour slots of an option by look: glyph value 1 (the shaded part) and 2 (the body), by palette index.
struct CustomLook {
    std::uint8_t shade;
    std::uint8_t body;
};
constexpr CustomLook kCustomLooks[3] = {{145, 149}, {122, 157}, {137, 145}};  // available, selected, disabled

std::array<CustomOption, 9 * 3 + 4 + 22> make_custom_options() {
    std::array<CustomOption, 9 * 3 + 4 + 22> o{};
    std::size_t n = 0;
    for (std::size_t g = 0; g < sim::kStatGroups; ++g) {
        const std::size_t column = g < 5 ? 0 : 1;
        const std::size_t row = g < 5 ? g : g - 5;
        for (std::size_t j = 0; j < 3; ++j) {
            o[n++] = {CustomOptionKind::stat,
                      g,
                      j,
                      column,
                      {kCustomBoxX[column], kCustomFirstBoxY + kCustomGroupPitch * static_cast<std::int32_t>(row) +
                                                kCustomOptionPitch * static_cast<std::int32_t>(j)}};
        }
    }
    for (std::size_t j = 0; j < sim::kGovernments; ++j) {
        o[n++] = {CustomOptionKind::government,
                  0,
                  j,
                  1,
                  {kCustomBoxX[1],
                   kCustomFirstBoxY + kCustomGroupPitch * 4 + kCustomOptionPitch * static_cast<std::int32_t>(j)}};
    }
    for (std::size_t a = 0; a < sim::kAbilityOptions; ++a) {
        o[n++] = {CustomOptionKind::ability,
                  0,
                  a,
                  2,
                  {kCustomBoxX[2], kCustomFirstBoxY + kCustomAbilityPitch * static_cast<std::int32_t>(a)}};
    }
    return o;
}

// Stat options skip each group's heading in the list; then governments and abilities.
// The index of an option's text in the pick name list.
std::size_t custom_name_index(const CustomOption& o) {
    switch (o.kind) {
        case CustomOptionKind::stat:
            return 4 * o.group + 1 + o.index;
        case CustomOptionKind::government:
            return 37 + o.index;
        case CustomOptionKind::ability:
            return 42 + o.index;
    }
    return 0;
}

// How an option is drawn (available, selected, disabled).
sim::PickLook custom_look(const sim::CustomRace& r, const sim::RaceRules& rules, const CustomOption& o) {
    switch (o.kind) {
        case CustomOptionKind::stat:
            return r.stat_look(rules, o.group, o.index);
        case CustomOptionKind::government:
            return r.government_look(rules, o.index);
        case CustomOptionKind::ability:
            return r.ability_look(rules, o.index);
    }
    return sim::PickLook::available;
}

// The picks an option costs.
int custom_cost(const sim::RaceRules& rules, const CustomOption& o) {
    switch (o.kind) {
        case CustomOptionKind::stat:
            return rules.stat_cost[o.group][o.index];
        case CustomOptionKind::government:
            return rules.government_cost[o.index];
        case CustomOptionKind::ability:
            return rules.ability_cost[o.index];
    }
    return 0;
}

void draw_right_aligned(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style,
                        render::Point right, const std::string& text) {
    render::draw_text(surface.pixels(), fonts, style, {right.x - render::text_width(fonts, style, text), right.y}, text,
                      nullptr);
}

}  // namespace

const std::array<CustomOption, 9 * 3 + 4 + 22>& custom_options() {
    static const auto options = make_custom_options();
    return options;
}

Expected<std::shared_ptr<const CustomRaceArt>, std::string> load_custom_race_art(
    Assets& assets, const sim::RaceRules& rules, std::uint8_t race, bool after_picture_choice, bool last_race) {
    auto art = std::make_shared<CustomRaceArt>();
    art->rules = rules;
    Loader l(assets, "custom race");
    if (auto pal = palette_entry(l, assets, kNewGamePalette)) {
        art->base_palette = pal->colours;
        art->pointer_images = pal;
    }
    art->background_palette = l.palette_part(kRaceOpt, kRaceOptBackground);
    art->background = l.sprite(kRaceOpt, kRaceOptBackground);
    art->name_bar = l.sprite("PATCH13.LBX", 0);
    art->boxes[0] = l.sprite(kRaceOpt, 1, 0);
    art->boxes[1] = l.sprite(kRaceOpt, 1, 1);
    art->boxes[2] = l.sprite(kRaceOpt, 5, 0);
    for (std::size_t b = 0; b < 2; ++b) {
        art->buttons[b] = l.sprite(kRaceOpt, 2 + b, 0);
        art->pressed_buttons[b] = l.sprite(kRaceOpt, 2 + b, 1);
    }
    auto fonts = assets.fonts();
    if (fonts) {
        art->fonts = *fonts;
    } else {
        l.note(fonts.error());
    }
    auto names = content::load_pick_names(assets.files(), assets.language());
    if (names) {
        art->names = std::move(*names);
    } else {
        l.note(names.error());
    }
    auto e = assets.e_strings();
    if (e) {
        auto n = (*e)->at(kRaceNameString + race % sim::kRaceCount);
        art->race_name = n ? std::string{*n} : std::string{};
    } else {
        l.note(e.error());
    }
    for (std::size_t i = 0; i < art->refusals.size(); ++i) {
        auto text = assets.language_message("KENTEXT.LBX", kCustomRefusalMessage + i);
        if (text) {
            art->refusals[i] = *text;
        } else {
            l.note(text.error());
        }
    }
    // The box is remapped to the screen's palette: the base palette with the background's colours on top.
    formats::Vga6Palette screen = art->base_palette;
    if (art->background_palette) {
        for (std::size_t i = 0;
             i < art->background_palette->colours.size() && art->background_palette->start + i < screen.size(); ++i) {
            screen[art->background_palette->start + i] = art->background_palette->colours[i];
        }
    }
    // The picture choice before the screen leaves its portrait's colours in the palette (from colour 128 up, the
    // frame's 160 colours on top): the box's greys are the nearest of them (#284).
    if (after_picture_choice) {
        const std::size_t portrait = last_race ? kRaceButtons - 1 : race % kRaceButtons;
        art->portrait_palette = l.palette_part(kRaceSel, kRaceSelPortrait + portrait);
    }
    if (art->portrait_palette) {
        for (std::size_t i = 0;
             i < art->portrait_palette->colours.size() && art->portrait_palette->start + i < screen.size(); ++i) {
            if (art->portrait_palette->start + i >= 160) {
                screen[art->portrait_palette->start + i] = art->portrait_palette->colours[i];
            }
        }
    }
    if (auto box = load_warning_box_art(assets, screen)) {
        art->warning_box = *box;
    } else {
        l.note(box.error());
    }
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    return std::shared_ptr<const CustomRaceArt>{std::move(art)};
}

void draw_race_sheet(Surface& surface, const CustomRaceArt& art,
                     const std::function<RaceOptionLook(const CustomOption&)>& look_of, int picks, int score_percent,
                     const FrameSides* sides) {
    start_screen(surface, art.base_palette, art.pointer_images);
    if (art.portrait_palette) {
        surface.apply(*art.portrait_palette);
    }
    if (art.background_palette) {
        surface.apply(*art.background_palette);
    }
    draw_background(surface, sides, *art.background);
    surface.draw(*art.name_bar, kCustomNameBarAt);
    const render::FontSet& fonts = *art.fonts;
    // Group headings.
    render::TextStyle heading;
    heading.font = kCustomHeadingFont;
    heading.colours = {122, 157, 150, 150, 150, 150, 150, 150};
    heading.outline_style = 1;
    heading.outline_colour = kCustomShadow;
    heading.outline_slot0 = std::uint8_t{0};  // the shade pixels cast a black shadow
    const auto name = [&](std::size_t i) { return i < art.names.size() ? art.names[i] : std::string{}; };
    for (std::size_t g = 0; g < 9; ++g) {
        const std::size_t column = g < 5 ? 0 : 1;
        const std::size_t row = g < 5 ? g : g - 5;
        render::draw_text(
            surface.pixels(), fonts, heading,
            {kCustomBoxX[column] - 2, kCustomHeadingY + kCustomGroupPitch * static_cast<std::int32_t>(row)},
            name(4 * g), nullptr);
    }
    render::draw_text(surface.pixels(), fonts, heading, {kCustomBoxX[1] - 2, kCustomHeadingY + kCustomGroupPitch * 4},
                      name(36), nullptr);
    render::draw_text(surface.pixels(), fonts, heading, {kCustomBoxX[2] - 2, kCustomHeadingY}, name(41), nullptr);
    // The options: box, label, dotted leader, cost.
    for (const CustomOption& o : custom_options()) {
        const RaceOptionLook look = look_of(o);
        const auto k = static_cast<std::size_t>(look.text);
        surface.draw(*art.boxes[static_cast<std::size_t>(look.box)], o.box);
        render::TextStyle text;
        text.font = kCustomOptionFont;
        text.colours = {kCustomLooks[k].shade, kCustomLooks[k].body, kCustomLooks[k].body, kCustomLooks[k].body,
                        kCustomLooks[k].body,  kCustomLooks[k].body, kCustomLooks[k].body, kCustomLooks[k].body};
        text.outline_style = 1;
        text.outline_colour = kCustomShadow;
        text.outline_slot0 = std::uint8_t{0};
        const std::string label = name(custom_name_index(o));
        const std::string cost = std::to_string(custom_cost(art.rules, o));
        const std::int32_t x = o.box.x + kCustomLabelOffset;
        const std::int32_t cost_x = kCustomCostRight[o.column] - render::text_width(fonts, text, cost);
        render::draw_text(surface.pixels(), fonts, text, {x, o.box.y}, label, nullptr);
        // The leader starts a pixel before the label's end and runs while a dot still fits before the cost.
        for (std::int32_t dot = x + render::text_width(fonts, text, label) - 1; dot + kCustomLeaderGap <= cost_x;
             dot += kCustomDotWidth) {
            render::draw_text(surface.pixels(), fonts, text, {dot, o.box.y}, ".", nullptr);
        }
        render::draw_text(surface.pixels(), fonts, text, {cost_x, o.box.y}, cost, nullptr);
    }
    surface.draw(*art.buttons[0], kCustomClearAt);
    surface.draw(*art.buttons[1], kCustomAcceptAt);
    render::TextStyle counter;
    counter.font = 3;
    counter.colours = {122, 157, 157, 157, 157, 157, 157, 157};
    counter.outline_style = 1;
    counter.outline_colour = kCustomShadow;
    counter.outline_slot0 = std::uint8_t{0};
    draw_right_aligned(surface, fonts, counter, kCustomPicksRight, std::to_string(picks));
    // The percent sign sits a pixel further right than its advance says (verified with 100% and 200%).
    const std::string score = std::to_string(score_percent);
    const std::int32_t score_x = kCustomScoreRight.x - render::text_width(fonts, counter, score + "%");
    render::draw_text(surface.pixels(), fonts, counter, {score_x, kCustomScoreRight.y}, score, nullptr);
    render::draw_text(surface.pixels(), fonts, counter,
                      {score_x + render::text_width(fonts, counter, score) + 1, kCustomScoreRight.y}, "%", nullptr);
}

render::Rect custom_option_field(const CustomOption& o) {
    constexpr std::int32_t kAreaHeight = 10;
    constexpr std::array<std::int32_t, 3> kAreaRight{205, 393, 595};
    return {o.box.x, o.box.y, kAreaRight[o.column] - o.box.x, kAreaHeight};
}

render::Rect custom_option_line(const CustomOption& o) {
    const render::Rect r = custom_option_field(o);
    return {r.x - 2, r.y - 1, r.w + 4, r.h + 2};
}

// The option whose line has the point.
const CustomOption* custom_option_at(render::Point at) {
    for (const CustomOption& o : custom_options()) {
        if (custom_option_field(o).contains(at)) {
            return &o;
        }
    }
    return nullptr;
}

void draw_custom_race(Surface& surface, const CustomRaceArt& art, const CustomRaceState& state,
                      const FrameSides* sides) {
    const auto look = [&](const CustomOption& o) {
        const sim::PickLook l = custom_look(state.race, art.rules, o);
        return RaceOptionLook{.text = l, .box = l};
    };
    draw_race_sheet(surface, art, look, state.race.picks_left(art.rules), state.race.score_percent(art.rules), sides);
    render::TextStyle name_style;
    name_style.font = kCustomNameFont;
    name_style.colours = {122, 157, 150, 150, 150, 150, 150, 150};
    draw_edited_name(surface, *art.fonts, name_style, kCustomNameAt, state.name,
                     state.editing_name ? state.edit : TextEdit{}, state.editing_name && state.cursor_on);
    if (!state.warning.empty() && art.warning_box) {
        draw_warning_box(surface, *art.warning_box, *art.fonts, state.warning,
                         static_cast<std::size_t>(state.warning_frame));
    }
}

// Whether `next` still fits: a character limit and a width limit.
bool custom_name_has_room(const CustomRaceArt& art, const std::string& name, char next) {
    if (name.size() >= kCustomNameMaxChars) {
        return false;
    }
    render::TextStyle style;
    style.font = kCustomNameFont;
    return render::text_width(*art.fonts, style, name + next) <= kCustomNameMaxWidth;
}

CustomRaceScreen::CustomRaceScreen(std::shared_ptr<const CustomRaceArt> art, const sim::CustomRace& start,
                                   Accept accept, const std::optional<std::string>& name)
    : art_(std::move(art)),
      accept_(std::move(accept)),
      sides_(pipe_frame_sides(art_->background, PipeDevice::buttons)) {
    state_.race = start;
    state_.name = name.value_or(art_->race_name);
}

// Shows the warning box; `shown` is on the sheet until it closes, then the old state returns.
void CustomRaceScreen::refuse(std::size_t message, const sim::CustomRace& shown) {
    refuse(art_->refusals[message], shown);
}

// The game's own sentence names its limit of picks given back; a campaign may have another one.
std::string CustomRaceScreen::too_much_given_back() const {
    const int limit = state_.race.limits.give_back;
    if (limit == sim::kCustomRacePenaltyLimit) {
        return art_->refusals[1];
    }
    const bool one = limit == 1;
    return render::utf8_to_font_text(
        language_ == Language::german
            ? std::format("In dieser Kampagne geben Schwächen höchstens {} {} zurück.", limit, one ? "Pick" : "Picks")
            : std::format("In this campaign weak sides give back {} {} at most.", limit, one ? "pick" : "picks"));
}

void CustomRaceScreen::refuse(std::string text, const sim::CustomRace& shown) {
    kept_ = state_.race;
    state_.race = shown;
    state_.warning = std::move(text);
    state_.warning_frame = 0;
    state_.warning_step = 1;
}

Transition CustomRaceScreen::accept() {
    if (!state_.race.acceptable(art_->rules)) {
        OPENMOO2_LOG_DEBUG("ui", "custom race: accept refused, the picks are not acceptable ({} left)",
                           state_.race.picks_left(art_->rules));
        refuse(2, state_.race);
        return Transition::stay();
    }
    if (state_.race.gives_too_much(art_->rules)) {
        // The picks of the picture's race stood there without a click that could be refused.
        OPENMOO2_LOG_DEBUG("ui", "custom race: accept refused, {} picks given back",
                           state_.race.penalties(art_->rules));
        refuse(too_much_given_back(), state_.race);
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "custom race: accepted with {} picks left, score {} %",
                       state_.race.picks_left(art_->rules), state_.race.score_percent(art_->rules));
    return accept_ ? accept_(state_.race.to_picks(), state_.name) : Transition::stay();
}

render::Rect CustomRaceScreen::field(std::size_t button) const {
    const render::Point at = button == 0 ? kCustomClearAt : kCustomAcceptAt;
    return {at.x, at.y, art_->buttons[button]->size.w, art_->buttons[button]->size.h};
}

ClickSound CustomRaceScreen::click_sound(render::Point at) const {
    if (!state_.warning.empty()) {
        return ClickSound::field;  // any click closes the box
    }
    return field(0).contains(at) || field(1).contains(at) ? ClickSound::button
           : custom_option_at(at) != nullptr              ? ClickSound::field
                                                          : ClickSound::none;
}

// The refusal is one field with the key Escape; what lies under it hears no key.
ClickSound CustomRaceScreen::key_sound(const InputEvent& event) const {
    if (!state_.warning.empty()) {
        return field_key(event) == kEscapeKey ? ClickSound::field : ClickSound::none;
    }
    return Screen::key_sound(event);
}

std::vector<HeldButton> CustomRaceScreen::held_buttons() const {
    std::vector<HeldButton> out;
    if (!state_.warning.empty()) {
        return {held_everywhere()};  // the click that closes the box takes no option below it
    }
    for (const CustomOption& o : custom_options()) {
        out.push_back({.field = custom_option_field(o)});
    }
    out.push_back({.field = name_field(), .own = text_tools() != nullptr});  // Remake: the mouse marks letters
    out.push_back({.field = field(0), .picture = art_->pressed_buttons[0].get(), .at = kCustomClearAt});
    out.push_back({.field = field(1), .picture = art_->pressed_buttons[1].get(), .at = kCustomAcceptAt});
    return out;
}

render::Rect CustomRaceScreen::name_field() const {
    return mouse_field(kCustomNameField, kCustomNameMaxWidth, text_tools());
}

bool CustomRaceScreen::drag_from(render::Point press) const {
    return text_tools() != nullptr && state_.editing_name && name_field().contains(press);
}

bool CustomRaceScreen::edit_name(const InputEvent& e) {
    const TextTools& tools = *text_tools();
    if (e.type == InputEvent::Type::key_down) {
        if (!state_.editing_name) {
            return false;
        }
        if (e.key == Key::enter || e.key == Key::escape) {
            if (e.key == Key::escape) {
                state_.name = name_before_;
            }
            OPENMOO2_LOG_DEBUG("ui", "custom race: the typing of the name ends");
            state_.editing_name = false;
            return true;
        }
        const TextRule rule{.signs = tools.names,
                            .room = [this](const std::string& name, std::size_t, std::string_view sign) {
                                return custom_name_has_room(*art_, name, sign.front());
                            }};
        state_.edit.key(state_.name, e, rule, &tools);
    } else {
        const bool begins = e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left &&
                            name_field().contains(e.pos) && !state_.editing_name;
        if (begins) {
            OPENMOO2_LOG_DEBUG("ui", "custom race: the typing of the name begins");
            state_.editing_name = true;
            state_.edit = TextEdit{};
            name_before_ = state_.name;
        } else if (!state_.editing_name) {
            return false;
        }
        render::TextStyle style;
        style.font = kCustomNameFont;
        if (!state_.edit.mouse(e, name_field(), state_.name, [&](render::Point at) {
                return sign_at(state_.name, at.x - kCustomNameAt.x, name_width(*art_->fonts, style));
            })) {
            return false;
        }
    }
    blink_ = 0;
    state_.cursor_on = true;
    return true;
}

MarkFields CustomRaceScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::green;
    if (!state_.warning.empty()) {
        return out;  // every key closes the box
    }
    for (const CustomOption& o : custom_options()) {
        out.places.push_back(custom_option_field(o));
        out.lit_rows.push_back(custom_option_line(o));
    }
    out.places.insert(out.places.end(), {kCustomNameField, field(0), field(1)});
    return out;
}

Transition CustomRaceScreen::handle(const InputEvent& e) {
    if (!state_.warning.empty()) {
        // Any click or key closes the box; the kept state returns.
        // A warning box takes all input.
        if (e.type == InputEvent::Type::mouse_down || e.type == InputEvent::Type::key_down) {
            OPENMOO2_LOG_DEBUG("ui", "custom race: warning box closed");
            state_.warning.clear();
            state_.race = kept_;
        }
        return Transition::stay();
    }
    if (text_tools() != nullptr && edit_name(e)) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::key_down) {
        if (state_.editing_name) {
            // Typing into the name. Enter ends it, Escape too and gives the name from before back; both do nothing
            // else, in Classic as well (docs/re/new-game.md).
            if (e.key == Key::enter || e.key == Key::escape) {
                if (e.key == Key::escape) {
                    state_.name = name_before_;
                }
                OPENMOO2_LOG_DEBUG("ui", "custom race: the typing of the name ends");
                state_.editing_name = false;
            } else if (e.key == Key::backspace) {
                if (!state_.name.empty()) {
                    state_.name.pop_back();
                }
            } else {
                char c = 0;
                if (e.key == Key::character) {
                    c = e.character;
                    if (e.shift && c >= 'a' && c <= 'z') {
                        c = static_cast<char>(c - 'a' + 'A');
                    }
                } else if (e.key == Key::space) {
                    c = ' ';
                }
                if (c != 0 && custom_name_has_room(*art_, state_.name, c)) {
                    state_.name.push_back(c);
                }
            }
        } else if (e.key == Key::character && e.character == 'c') {
            OPENMOO2_LOG_DEBUG("ui", "custom race: all picks cleared");
            state_.race.clear();
        } else if (e.key == Key::escape && cancel_) {
            OPENMOO2_LOG_DEBUG("ui", "custom race: cancelled with Escape");
            return cancel_();
        } else if (e.key == Key::character && e.character == 'a') {
            return accept();
        }
        return Transition::stay();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_down) {
        // A click on the name bar starts editing, a click anywhere else ends it.
        if (const bool on = name_field().contains(e.pos); on != state_.editing_name) {
            state_.editing_name = on;
            name_before_ = state_.name;
        }
        if (field(0).contains(e.pos)) {
            OPENMOO2_LOG_DEBUG("ui", "custom race: all picks cleared");
            state_.race.clear();
            return Transition::stay();
        }
        if (field(1).contains(e.pos)) {
            return accept();
        }
        // A click on an option line.
        if (const CustomOption* option = custom_option_at(e.pos)) {
            const CustomOption& o = *option;
            sim::CustomRace shown;
            sim::CustomRace::Click result = sim::CustomRace::Click::done;
            switch (o.kind) {
                case CustomOptionKind::stat:
                    result = state_.race.click_stat(art_->rules, o.group, o.index, &shown);
                    break;
                case CustomOptionKind::government:
                    result = state_.race.click_government(art_->rules, o.index, &shown);
                    break;
                case CustomOptionKind::ability:
                    result = state_.race.click_ability(art_->rules, o.index, &shown);
                    break;
            }
            OPENMOO2_LOG_DEBUG("ui", "custom race: option kind {} group {} index {} clicked, result {}, {} picks left",
                               static_cast<int>(o.kind), o.group, o.index, static_cast<int>(result),
                               state_.race.picks_left(art_->rules));
            if (result == sim::CustomRace::Click::refused_penalties) {
                refuse(too_much_given_back(), shown);
            } else if (result == sim::CustomRace::Click::refused_closed) {
                refuse(render::utf8_to_font_text(kPickNotHere.in(language_)), state_.race);
            } else if (result == sim::CustomRace::Click::refused_rock_eater) {
                refuse(0, shown);
            }
        }
    }
    return Transition::stay();
}

Transition CustomRaceScreen::tick() {
    state_.cursor_on = text_tools() != nullptr && (access_look().calm || (blink_++ / kRulerCursorBlinkTicks) % 2 == 0);
    if (passes_.tick() && !state_.warning.empty()) {
        // The lights step 0..6 and back, one step per pass (as the planets list's box).
        if (state_.warning_frame == 0) {
            state_.warning_step = 1;
        } else if (state_.warning_frame == static_cast<std::int32_t>(kWarningBoxFrames) - 1) {
            state_.warning_step = -1;
        }
        state_.warning_frame += state_.warning_step;
    }
    return Transition::stay();
}

// The open refusal, for "Larger boxes".
std::function<void(Surface&)> CustomRaceScreen::inner_box() const {
    if (state_.warning.empty() || !art_->warning_box) {
        return {};
    }
    return [this](Surface& to) {
        draw_warning_box(to, *art_->warning_box, *art_->fonts, state_.warning,
                         static_cast<std::size_t>(state_.warning_frame));
    };
}

void CustomRaceScreen::draw(Surface& surface) {
    draw_custom_race(surface, *art_, state_, &sides_);
}

}  // namespace openmoo2::ui
