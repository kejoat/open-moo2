// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The hot-seat screens: multi-player set-up, the human players of a new game, the hand-over and the next player's
// choice.
#include "openmoo2/ui/hotseat_screens.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/wrapped_text.hpp"

namespace openmoo2::ui {
namespace {

// Archive and palette.
constexpr std::string_view kArchive = "MULTIGM.LBX";
constexpr std::size_t kPalette = 11;

// Positions: docs/re/hotseat.md "Pictures" (every picture matched in the captures).
constexpr render::Point kSetupPanelAt{79, 72};
constexpr std::array<render::Point, kMultiplayerModes> kModeAt{{{138, 163}, {138, 194}, {138, 227}, {138, 259}}};
constexpr std::array<render::Point, kMultiplayerButtons> kSetupButtonAt{
    {{348, 163}, {348, 194}, {348, 227}, {348, 259}, {255, 358}, {189, 292}}};
constexpr std::array<std::size_t, kMultiplayerButtons> kSetupButtonEntry{7, 8, 9, 10, 6, 256};
constexpr std::array<char, kMultiplayerModes> kModeKeys{'n', 'm', 'u', 'h'};
constexpr std::array<char, kMultiplayerButtons> kSetupButtonKeys{'s', 'l', 'j', 'c', '\0', 't'};

constexpr render::Point kHotseatPanelAt{116, 117};
constexpr std::array<render::Point, 3> kHotseatButtonAt{{{241, 216}, {241, 253}, {256, 317}}};
constexpr std::int32_t kNumberX = 130, kNumberY = 187, kNumberPitch = 9;
constexpr int kNumberRows = 8, kNumberRowsOfTwo = 7;  // more than eight players: two columns, 7 and up to 6
constexpr std::int32_t kNumberColumn = 20;
constexpr std::uint8_t kNumberShade = 0x9A, kNumberHuman = 0x9F, kNumberComputer = 0x9C;

constexpr std::int32_t kSeatX = 80, kSeatPitch = 36;
// More than ten humans: the lines move together so that the box is not higher than the original's with ten, by whole
// periods of the stripes behind them. At the smallest pitch the banners just touch.
constexpr std::int32_t kSeatPeriod = 3, kSeatLeastPitch = 27, kSeatAround = 30;
constexpr std::size_t kSeatsOfOriginal = 10;
constexpr std::int32_t kSeatBannerX = 120, kSeatBannerDown = 65;
constexpr render::Rect kSeatLine{186, 64, 329, 29};  // y from the top of the box
constexpr std::int32_t kSeatTextX = 196, kSeatTextDown = 72;
constexpr std::uint8_t kSeatColours = 0x70;  // six palette entries per banner colour
constexpr std::uint8_t kSeatOpen = 4, kSeatDone = 2, kSeatHover = 3;
constexpr int kPulseLimit = 2, kPulseTicks = 4;

// The list of saves: offsets in its panel (docs/re/hotseat.md "The list of saves behind LOAD").
constexpr std::int32_t kListPanelTop = 37, kListPanelRoom = 399;  // the panel is centred in these rows
constexpr render::Rect kListRow{38, 64, 362, 22};                 // the first row's field; the texts stand 2 lower
constexpr std::int32_t kListPitch = 27, kListTextDown = 2;
constexpr std::int32_t kListNameX = 38 + 9, kListDateX = 38 + 243, kListIconX = 38 + 380;
constexpr render::Point kListCancelAt{191, 344};
constexpr std::uint8_t kListColours = 0x90, kListDark = 0x93, kListBright = 0x97, kListHover = 0x99;
constexpr int kListPulseLow = -2, kListPulseHigh = 4;
// The list puts sixteen greens of rising light over the palette from kListColours on: red and blue as they are, green.
constexpr std::array<std::uint8_t, 16> kListGreen{8, 11, 14, 17, 20, 22, 25, 28, 31, 34, 36, 39, 42, 45, 48, 50};

// Loads pictures of the archive and keeps the first error.
class Loader {
public:
    Loader(Assets& assets, std::string_view screen) : assets_(&assets), screen_(screen) {}
    std::shared_ptr<const render::Sprite> sprite(std::size_t entry, std::size_t frame = 0) {
        auto s = assets_->sprite(kArchive, entry, frame);
        if (!s) {
            note(s.error());
            return nullptr;
        }
        return *s;
    }
    // A banner of a row of eight; base() was called before.
    std::shared_ptr<const render::Sprite> banner(std::size_t first, std::size_t colour) {
        auto s = empire_sprite(*assets_, kArchive, first, 1, colour, 0, palette_, kSeatEmpires);
        if (!s) {
            note(s.error());
            return nullptr;
        }
        return *s;
    }
    void base(MultiplayerArt& art, bool new_colours = false) {
        if (auto pal = assets_->font_palette(kPalette)) {
            art.palette = (*pal)->colours;
            art.pointer_images = *pal;
            if (new_colours) {
                add_empire_colours(art.palette, kSeatEmpires);
            }
            palette_ = art.palette;
        } else {
            note(pal.error());
        }
        if (auto fonts = assets_->fonts()) {
            art.fonts = *fonts;
        } else {
            note(fonts.error());
        }
        art.console = sprite(0);
    }
    void note(const std::string& e) {
        OPENMOO2_LOG_WARN("ui", "{}: not loaded: {}", screen_, e);
        if (error_.empty()) {
            error_ = std::format("{}: {}", screen_, e);
        }
    }
    [[nodiscard]] const std::string& error() const { return error_; }

private:
    Assets* assets_;
    std::string_view screen_;
    formats::Vga6Palette palette_{};
    std::string error_;
};

// Background and palette of these screens.
void start_screen(Surface& surface, const MultiplayerArt& art, const FrameSides& sides) {
    surface.set_palette(art.palette);
    surface.set_pointer_images(art.pointer_images);
    surface.clear_clip();
    sides.paint(surface);
}

// True when a point is on the picture drawn at `at`.
bool hit(const std::shared_ptr<const render::Sprite>& sprite, render::Point at, render::Point p) {
    return sprite && render::Rect{at.x, at.y, sprite->size.w, sprite->size.h}.contains(p);
}

char key_of(const InputEvent& e) {
    return e.type == InputEvent::Type::key_down && e.key == Key::character ? e.character : '\0';
}

}  // namespace

// ---- multi-player set-up ---------------------------------------------------------------------------------------

// Loads the set-up screen.
Expected<std::shared_ptr<const MultiplayerSetupArt>, std::string> load_multiplayer_setup_art(Assets& assets) {
    auto art = std::make_shared<MultiplayerSetupArt>();
    Loader l(assets, "multi-player set-up");
    l.base(art->base);
    art->panel = l.sprite(1);
    for (std::size_t m = 0; m < kMultiplayerModes; ++m) {
        for (std::size_t f = 0; f < 2; ++f) {
            art->modes[m][f] = l.sprite(2 + m, f);
        }
    }
    for (std::size_t b = 0; b < kMultiplayerButtons; ++b) {
        const bool has_dark = b < 4;  // cancel and the service button are never dark
        for (std::size_t f = 0; f < (has_dark ? 3U : 2U); ++f) {
            art->buttons[b][f] = l.sprite(kSetupButtonEntry[b], f);
        }
    }
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    return std::shared_ptr<const MultiplayerSetupArt>{std::move(art)};
}

// JOIN and the connection settings exist only for some modes.
bool multiplayer_button_enabled(MultiplayerMode mode, MultiplayerButton button) noexcept {
    switch (button) {
        case MultiplayerButton::join:
            return mode != MultiplayerMode::hotseat;
        case MultiplayerButton::comm:
            return mode == MultiplayerMode::modem || mode == MultiplayerMode::null_modem;
        default:
            return true;
    }
}

// The set-up screen with the mode kept from before.
MultiplayerSetupScreen::MultiplayerSetupScreen(std::shared_ptr<const MultiplayerSetupArt> art, MultiplayerMode mode,
                                               Action action)
    : art_(std::move(art)), mode_(mode), action_(std::move(action)), sides_(pipe_frame_sides(art_->base.console)) {}

// The button under a point.
std::optional<std::size_t> MultiplayerSetupScreen::button_at(render::Point p) const {
    for (std::size_t b = 0; b < kMultiplayerButtons; ++b) {
        if (multiplayer_button_enabled(mode_, static_cast<MultiplayerButton>(b)) &&
            hit(art_->buttons[b][0], kSetupButtonAt[b], p)) {
            return b;
        }
    }
    return std::nullopt;
}

// The kinds of game are fields without a held picture (seen in the original), the others buttons with one.
std::vector<HeldButton> MultiplayerSetupScreen::held_buttons() const {
    std::vector<HeldButton> out;
    for (std::size_t m = 0; m < kMultiplayerModes; ++m) {
        out.push_back({.field = held_button(art_->modes[m][0], kModeAt[m]).field});
    }
    for (std::size_t b = 0; b < kMultiplayerButtons; ++b) {
        if (multiplayer_button_enabled(mode_, static_cast<MultiplayerButton>(b))) {
            out.push_back(held_button(art_->buttons[b][1], kSetupButtonAt[b]));
        }
    }
    return out;
}

MarkFields MultiplayerSetupScreen::mark_fields() const {
    MarkFields out;
    const auto add = [&out](const render::Sprite& picture, render::Point at) {
        out.add_button({at.x, at.y, picture.size.w, picture.size.h});  // by its place: buttons come and go
    };
    for (std::size_t m = 0; m < kMultiplayerModes; ++m) {
        add(*art_->modes[m][0], kModeAt[m]);
    }
    out.first = static_cast<std::size_t>(mode_);
    for (std::size_t b = 0; b < kMultiplayerButtons; ++b) {
        if (multiplayer_button_enabled(mode_, static_cast<MultiplayerButton>(b))) {
            add(*art_->buttons[b][0], kSetupButtonAt[b]);
        }
    }
    return out;
}

// A button's action, if it is enabled in this mode.
Transition MultiplayerSetupScreen::press(MultiplayerButton button) {
    if (!multiplayer_button_enabled(mode_, button) || !action_) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "multi-player set-up: button {} in mode {}", static_cast<int>(button),
                       static_cast<int>(mode_));
    return action_(mode_, button);
}

// Keys choose modes and buttons; clicks choose a mode, buttons act on release.
Transition MultiplayerSetupScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        if (e.key == Key::escape) {
            return press(MultiplayerButton::cancel);
        }
        const char c = key_of(e);
        for (std::size_t m = 0; m < kMultiplayerModes && c != '\0'; ++m) {
            if (kModeKeys[m] == c) {
                mode_ = static_cast<MultiplayerMode>(m);
                OPENMOO2_LOG_DEBUG("ui", "multi-player set-up: mode {} by key", m);
                return Transition::stay();
            }
        }
        for (std::size_t b = 0; b < kMultiplayerButtons && c != '\0'; ++b) {
            if (kSetupButtonKeys[b] == c) {
                return press(static_cast<MultiplayerButton>(b));
            }
        }
        return Transition::stay();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_down) {
        for (std::size_t m = 0; m < kMultiplayerModes; ++m) {
            if (hit(art_->modes[m][0], kModeAt[m], e.pos)) {
                mode_ = static_cast<MultiplayerMode>(m);
                OPENMOO2_LOG_DEBUG("ui", "multi-player set-up: mode {}", m);
            }
        }
        pressed_ = button_at(e.pos);
    } else if (e.type == InputEvent::Type::mouse_up) {
        const auto pressed = std::exchange(pressed_, std::nullopt);
        if (pressed && button_at(e.pos) == pressed) {
            return press(static_cast<MultiplayerButton>(*pressed));
        }
    }
    return Transition::stay();
}

void MultiplayerSetupScreen::draw(Surface& surface) {
    start_screen(surface, art_->base, sides_);
    surface.draw(*art_->panel, kSetupPanelAt);
    for (std::size_t m = 0; m < kMultiplayerModes; ++m) {
        surface.draw(*art_->modes[m][static_cast<std::size_t>(mode_) == m ? 1 : 0], kModeAt[m]);
    }
    for (std::size_t b = 0; b < kMultiplayerButtons; ++b) {
        const bool enabled = multiplayer_button_enabled(mode_, static_cast<MultiplayerButton>(b));
        surface.draw(*art_->buttons[b][!enabled ? 2 : (pressed_ == b ? 1 : 0)], kSetupButtonAt[b]);
    }
}

// ---- the saves of games for several (Classic) --------------------------------------------------------------------

Expected<std::shared_ptr<const MultiplayerLoadArt>, std::string> load_multiplayer_load_art(Assets& assets) {
    auto art = std::make_shared<MultiplayerLoadArt>();
    Loader l(assets, "saves for several");
    l.base(art->base);
    art->panel = l.sprite(255);
    art->cancel = l.sprite(257);
    art->cancel_held = l.sprite(257, 1);
    for (std::size_t k = 0; k < art->icons.size(); ++k) {
        art->icons[k] = l.sprite(258 + k);
    }
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    return std::shared_ptr<const MultiplayerLoadArt>{std::move(art)};
}

// The console's palette with the greens of the list.
formats::Vga6Palette multiplayer_load_palette(const MultiplayerArt& art) {
    formats::Vga6Palette palette = art.palette;
    for (std::size_t k = 0; k < kListGreen.size(); ++k) {
        const auto tint = [&k](std::size_t a, std::size_t b, std::size_t c) {
            return static_cast<std::uint8_t>(1 + (k >= a) + (k >= b) + (k >= c));
        };
        palette[kListColours + k] = {static_cast<std::uint8_t>(k < 2 ? 4 : 5), kListGreen[k], tint(1, 6, 11)};
    }
    return palette;
}

MultiplayerLoadScreen::MultiplayerLoadScreen(std::shared_ptr<const MultiplayerLoadArt> art, Rows rows, Choose choose,
                                             Cancel cancel)
    : art_(std::move(art)),
      rows_(std::move(rows)),
      choose_(std::move(choose)),
      cancel_(std::move(cancel)),
      sides_(pipe_frame_sides(art_->base.console)) {}

// The panel's corner.
render::Point MultiplayerLoadScreen::corner() const noexcept {
    return {(640 - art_->panel->size.w) / 2, (kListPanelRoom - art_->panel->size.h) / 2 + kListPanelTop};
}

// The row under a point, dark ones too.
std::optional<std::size_t> MultiplayerLoadScreen::row_at(render::Point p) const {
    const render::Point at = corner();
    for (std::size_t r = 0; r < rows_.size(); ++r) {
        const std::int32_t down = kListPitch * static_cast<std::int32_t>(r);
        if (render::Rect{at.x + kListRow.x, at.y + kListRow.y + down, kListRow.w, kListRow.h}.contains(p)) {
            return r;
        }
    }
    return std::nullopt;
}

bool MultiplayerLoadScreen::on_cancel(render::Point p) const {
    return hit(art_->cancel, {corner().x + kListCancelAt.x, corner().y + kListCancelAt.y}, p);
}

std::vector<HeldButton> MultiplayerLoadScreen::held_buttons() const {
    const render::Point at = corner();
    std::vector<HeldButton> out{held_button(art_->cancel_held, {at.x + kListCancelAt.x, at.y + kListCancelAt.y})};
    for (std::size_t r = 0; r < rows_.size(); ++r) {
        const std::int32_t down = kListPitch * static_cast<std::int32_t>(r);
        out.push_back({.field = {at.x + kListRow.x, at.y + kListRow.y + down, kListRow.w, kListRow.h}});
    }
    return out;
}

// Rows and CANCEL count where the button is let go (held_buttons); Escape is CANCEL.
Transition MultiplayerLoadScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return e.key == Key::escape ? cancel_() : Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_move) {
        const auto row = row_at(e.pos);
        if (row && row != hover_) {
            pulse_ = 0;
            direction_ = 1;
        }
        hover_ = row;
        return Transition::stay();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_down) {
        pressed_ = on_cancel(e.pos);
        if (const auto row = row_at(e.pos)) {
            OPENMOO2_LOG_DEBUG("ui", "saves for several: row {}, loadable {}", *row + 1, rows_[*row].loadable);
            return choose_(*row);
        }
    } else if (e.type == InputEvent::Type::mouse_up && std::exchange(pressed_, false) && on_cancel(e.pos)) {
        return cancel_();
    }
    return Transition::stay();
}

// The row under the pointer pulses.
Transition MultiplayerLoadScreen::tick() {
    if (!access_look().calm && hover_ && rows_[*hover_].loadable && ++ticks_ % kPulseTicks == 0) {
        pulse_ += direction_;
        if (pulse_ >= kListPulseHigh || pulse_ <= kListPulseLow) {
            direction_ = -direction_;
        }
    }
    return Transition::stay();
}

void MultiplayerLoadScreen::draw(Surface& surface) {
    start_screen(surface, art_->base, sides_);
    surface.set_palette(multiplayer_load_palette(art_->base));
    const render::Point at = corner();
    surface.draw(*art_->panel, at);
    if (pressed_) {
        surface.draw(*art_->cancel_held, {at.x + kListCancelAt.x, at.y + kListCancelAt.y});
    }
    const render::FontSet& fonts = *art_->base.fonts;
    for (std::size_t r = 0; r < rows_.size(); ++r) {
        const MultiplayerSaveRow& row = rows_[r];
        const bool hovered = row.loadable && hover_ == r;
        const int light = !row.loadable ? kListDark : hovered ? kListHover : kListBright;
        render::TextStyle style;
        style.colours[0] = kListColours;
        const std::int32_t y = at.y + kListRow.y + kListTextDown + kListPitch * static_cast<std::int32_t>(r);
        const auto text = [&](std::uint8_t font, std::int32_t x, std::int32_t top, const std::string& t) {
            // Only the name of the row under the pointer pulses.
            const int shown = light + (hovered && font == 2 ? pulse_ : 0);
            std::fill(style.colours.begin() + 1, style.colours.end(), static_cast<std::uint8_t>(shown));
            style.font = font;
            render::draw_text(surface.pixels(), fonts, style, {at.x + x, top}, t, nullptr);
        };
        text(2, kListNameX, y + (kListRow.h - fonts.faces[2].height) / 2, row.name);
        text(1, kListDateX, y, row.stardate);
        const std::int32_t second = y + fonts.faces[1].height + 2;
        text(1, kListDateX, second, row.date);
        surface.draw(*art_->icons[std::min<std::size_t>(row.icon, 2)], {at.x + kListIconX, second});
    }
}

// ---- the human players of a new game ---------------------------------------------------------------------------

// Loads the screen for the number of human players.
Expected<std::shared_ptr<const HotseatSetupArt>, std::string> load_hotseat_setup_art(Assets& assets) {
    auto art = std::make_shared<HotseatSetupArt>();
    Loader l(assets, "hotseat set-up");
    l.base(art->base);
    art->panel = l.sprite(11);
    for (std::size_t b = 0; b < art->buttons.size(); ++b) {
        for (std::size_t f = 0; f < 2; ++f) {
            art->buttons[b][f] = l.sprite(12 + b, f);
        }
    }
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    return std::shared_ptr<const HotseatSetupArt>{std::move(art)};
}

// See the header.
HotseatSetupScreen::HotseatSetupScreen(std::shared_ptr<const HotseatSetupArt> art, int humans, int players,
                                       Action action, bool random)
    : art_(std::move(art)),
      humans_(humans),
      players_(players),
      random_(random),
      action_(std::move(action)),
      sides_(pipe_frame_sides(art_->base.console)) {}

// The button under a point.
std::optional<std::size_t> HotseatSetupScreen::button_at(render::Point p) const {
    for (std::size_t b = 0; b < art_->buttons.size(); ++b) {
        if (hit(art_->buttons[b][0], kHotseatButtonAt[b], p)) {
            return b;
        }
    }
    return std::nullopt;
}

std::vector<HeldButton> HotseatSetupScreen::held_buttons() const {
    std::vector<HeldButton> out;
    for (std::size_t b = 0; b < art_->buttons.size(); ++b) {
        out.push_back(held_button(art_->buttons[b][1], kHotseatButtonAt[b]));
    }
    return out;
}

MarkFields HotseatSetupScreen::mark_fields() const {
    MarkFields out;
    for (std::size_t b = 0; b < art_->buttons.size(); ++b) {
        const render::Size size = art_->buttons[b][0]->size;
        out.places.push_back({kHotseatButtonAt[b].x, kHotseatButtonAt[b].y, size.w, size.h});
    }
    return out;
}

// Escape cancels; buttons act on release.
Transition HotseatSetupScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down && e.key == Key::escape && action_) {
        OPENMOO2_LOG_DEBUG("ui", "hot-seat set-up: cancelled by escape");
        return action_(HotseatButton::cancel);
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_down) {
        pressed_ = button_at(e.pos);
    } else if (e.type == InputEvent::Type::mouse_up) {
        const auto pressed = std::exchange(pressed_, std::nullopt);
        if (pressed && button_at(e.pos) == pressed && action_) {
            OPENMOO2_LOG_DEBUG("ui", "hot-seat set-up: button {}, {} humans of {}", *pressed, humans_, players_);
            return action_(static_cast<HotseatButton>(*pressed));
        }
    }
    return Transition::stay();
}

void HotseatSetupScreen::draw(Surface& surface) {
    start_screen(surface, art_->base, sides_);
    surface.draw(*art_->panel, kHotseatPanelAt);
    for (std::size_t b = 0; b < art_->buttons.size(); ++b) {
        surface.draw(*art_->buttons[b][0], kHotseatButtonAt[b]);
        if (pressed_ == b) {
            surface.draw(*art_->buttons[b][1], kHotseatButtonAt[b]);
        }
    }
    render::TextStyle style;
    style.font = 1;
    style.outline_style = 1;
    style.outline_colour = 0;
    const int lines = random_ ? humans_ + 1 : players_;
    for (int p = 0; p < lines; ++p) {
        style.colours.fill(p < humans_ ? kNumberHuman : kNumberComputer);
        style.colours[0] = kNumberShade;
        const int rows = lines > kNumberRows ? kNumberRowsOfTwo : kNumberRows;
        render::draw_text(surface.pixels(), *art_->base.fonts, style,
                          {kNumberX + kNumberColumn * (p / rows), kNumberY + kNumberPitch * (p % rows)},
                          random_ && p == humans_ ? std::string{"?"} : std::to_string(p + 1), nullptr);
    }
}

// ---- the next player -------------------------------------------------------------------------------------------

// Loads the next-player screen with a banner per seat.
Expected<std::shared_ptr<const NextPlayerArt>, std::string> load_next_player_art(Assets& assets,
                                                                                 const std::vector<SeatRow>& rows) {
    constexpr std::size_t kFirstBanner = 46, kBannerColours = 8;
    auto art = std::make_shared<NextPlayerArt>();
    Loader l(assets, "next player");
    l.base(art->base, std::ranges::any_of(rows, [](const SeatRow& row) { return is_new_colour(row.banner); }));
    art->top = l.sprite(19);
    art->row = l.sprite(20);
    art->bottom = l.sprite(21);
    for (const SeatRow& row : rows) {
        art->banners.push_back(l.banner(kFirstBanner + kBannerColours * row.race, row.banner));
    }
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    return std::shared_ptr<const NextPlayerArt>{std::move(art)};
}

// Loads the hand-over screen.
Expected<MultiplayerArt, std::string> load_multiplayer_art(Assets& assets, std::uint8_t banner) {
    MultiplayerArt art;
    Loader l(assets, "hand-over");
    l.base(art, is_new_colour(banner));
    if (!l.error().empty()) {
        return Unexpected<std::string>{l.error()};
    }
    return art;
}

// The loader has told the log what is missing.
MultiplayerArt load_hand_over_art(Assets& assets, std::uint8_t banner) {
    MultiplayerArt art;
    Loader l(assets, "hand-over");
    l.base(art, is_new_colour(banner));
    return art;
}

// Enter, Space, Escape or a whole click closes the hand-over, but only what the human who is called can mean by it: not
// the release of the click that closed the window before, not what the one before him pressed while the turn was
// calculated or in impatience after it, and no key that is meant for something else (Alt + Tab, the volume, F5).
Transition HandOverScreen::handle(const InputEvent& e) {
    const bool left = e.button == MouseButton::left;
    const bool key = e.type == InputEvent::Type::key_down;
    const bool press = e.type == InputEvent::Type::mouse_down;
    const auto button = key ? std::nullopt : button_at(e.pos);
    if (e.type == InputEvent::Type::mouse_move) {
        inside_ = held_ && button == held_;
    }
    if (deaf_ > 0) {
        deaf_ = key || press ? kCallDeafTicks : deaf_;
        return Transition::stay();
    }
    if (press) {
        held_ = left ? button : std::nullopt;
        inside_ = held_.has_value();
        pressed_ = left && !button;
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_up && left) {
        // It counts when it is let go where it was pressed, and only while it can be pressed.
        if (const auto held = std::exchange(held_, std::nullopt)) {
            return held == button ? press_(*held) : Transition::stay();
        }
    }
    const bool clicked = e.type == InputEvent::Type::mouse_up && left && std::exchange(pressed_, false);
    const bool meant = key && !e.ctrl && !e.alt && (e.key == Key::enter || e.key == Key::space || e.key == Key::escape);
    if (!clicked && !meant) {
        return Transition::stay();
    }
    return follow_ ? follow_() : watch_ ? Transition::stay() : Transition::pop();
}

Transition HandOverScreen::tick() {
    deaf_ = std::max(deaf_ - 1, 0);
    if (tell_) {
        others_ = tell_();
    }
    if (ask_buttons_) {
        buttons_ = ask_buttons_();
    }
    return watch_ ? watch_() : Transition::stay();
}

namespace {

// What the program has to say while others play, from `y` to the console's lower edge: in smaller letters when it is
// long, and never beyond the edge.
void draw_notice(Surface& surface, const render::FontSet& fonts, const std::string& told, std::int32_t y) {
    if (told.empty()) {
        return;
    }
    constexpr std::int32_t kLeft = 180, kWidth = 280, kEnd = 390;
    render::TextStyle style;
    style.colours.fill(kNumberHuman);
    style.colours[0] = kNumberShade;
    std::int32_t pitch = 0;
    std::vector<WrappedLine> lines;
    std::size_t fits = 0;
    for (const auto& [font, height] : {std::pair{std::size_t{3}, 16}, std::pair{std::size_t{2}, 12}}) {
        style.font = font;
        pitch = height;
        fits = static_cast<std::size_t>(std::max((kEnd - y) / pitch, 1));
        lines = wrap_text(fonts, style, told, kWidth);
        if (lines.size() <= fits) {
            break;
        }
    }
    std::string shown = told;
    if (lines.size() > fits) {
        shown.clear();
        for (std::size_t n = 0; n < fits; ++n) {
            for (const std::string& word : lines[n].words) {
                shown += word + " ";
            }
        }
        do {  // the last words give way to "..."
            while (!shown.empty() && shown.back() == ' ') {
                shown.pop_back();
            }
            shown.erase(shown.find_last_of(' ') + 1);
        } while (!shown.empty() && wrap_text(fonts, style, shown + "...", kWidth).size() > fits);
        shown += "...";
    }
    draw_wrapped_text(surface, fonts, style, {kLeft, y}, kWidth, pitch, shown, TextAlign::centred);
}

}  // namespace

render::Rect HandOverScreen::button_rect(std::size_t button) noexcept {
    constexpr std::int32_t kWidth = 126, kHeight = 24, kGap = 10, kTop = 404;
    constexpr std::int32_t kAll = static_cast<std::int32_t>(kConsoleButtons) * (kWidth + kGap) - kGap;
    return {(render::kClassicSize.w - kAll) / 2 + static_cast<std::int32_t>(button) * (kWidth + kGap), kTop, kWidth,
            kHeight};
}

// The button that can be pressed there.
std::optional<std::size_t> HandOverScreen::button_at(render::Point p) const {
    for (std::size_t b = 0; face_ && b < buttons_.size(); ++b) {
        if (buttons_[b].enabled && button_rect(b).contains(p)) {
            return b;
        }
    }
    return std::nullopt;
}

std::vector<HeldButton> HandOverScreen::held_buttons() const {
    std::vector<HeldButton> out;
    for (std::size_t b = 0; face_ && b < buttons_.size(); ++b) {
        out.push_back({.field = button_rect(b), .own = true});
    }
    return out;
}

MarkFields HandOverScreen::mark_fields() const {
    MarkFields out;
    for (std::size_t b = 0; face_ && b < buttons_.size(); ++b) {
        if (buttons_[b].enabled) {
            out.add(button_rect(b), static_cast<std::int64_t>(b) + 1);
        }
    }
    return out;
}

void HandOverScreen::draw_buttons(Surface& surface) const {
    if (!face_) {
        return;
    }
    NativePainter painter(surface, art_.palette, art_.fonts.get());
    for (std::size_t b = 0; b < buttons_.size(); ++b) {
        draw_button(painter, *face_, button_rect(b), buttons_[b].word, held_ == b && inside_, buttons_[b].enabled);
    }
}

void HandOverScreen::draw(Surface& surface) {
    if (!art_.console) {
        surface.fill(0);
    }
    start_screen(surface, art_, sides_);
    if (!art_.fonts) {
        return;
    }
    if (ruler_.empty() && tell_) {
        draw_others(surface);
        draw_buttons(surface);
        return;
    }
    const auto centred = [&](const std::string& text, std::int32_t y, std::uint8_t shade, std::uint8_t body) {
        render::TextStyle style;
        style.font = 4;
        style.colours.fill(body);
        style.colours[0] = shade;
        const std::int32_t width = render::text_width(*art_.fonts, style, text);
        render::draw_text(surface.pixels(), *art_.fonts, style, {(render::kClassicSize.w - width) / 2, y}, text,
                          nullptr);
    };
    const EmpireInk ink(surface.palette(), kSeatEmpires, banner_);
    const int base = kSeatColours + 6 * static_cast<int>(ink.row());
    centred(ruler_, 210, ink(base), ink(base + kSeatOpen));
    centred(line_, 234, kNumberShade, kNumberHuman);
    draw_notice(surface, *art_.fonts, noticed(), 276);
}

// The title and the line in the middle, below them a row for everybody: the name in the colour of the empire, what he
// does at the right.
void HandOverScreen::draw_others(Surface& surface) const {
    constexpr std::int32_t kLeft = 176, kRight = 464, kHead = 58, kPitch = 24, kLeast = 17;
    const auto text = [&](const std::string& words, std::int32_t x, std::int32_t y, std::uint8_t shade,
                          std::uint8_t body, int part) {  // part: 0 begins at x, 1 stands around it, 2 ends there
        render::TextStyle style;
        style.font = 4;
        style.colours.fill(body);
        style.colours[0] = shade;
        const std::int32_t width = render::text_width(*art_.fonts, style, words);
        render::draw_text(surface.pixels(), *art_.fonts, style, {x - part * width / 2, y}, words, nullptr);
    };
    const auto count = static_cast<std::int32_t>(others_.rows.size());
    // The console's empty middle; the lower part of it for what the program has to say.
    constexpr std::int32_t kTop = 90, kRoom = 300, kForWords = 60;
    const std::string told = noticed();
    const std::int32_t room = told.empty() ? kRoom : kRoom - kForWords;
    const std::int32_t pitch = count == 0 ? kPitch : std::clamp((room - kHead) / count, kLeast, kPitch);
    std::int32_t y = kTop + std::max(0, (room - kHead - count * pitch) / 2);
    constexpr std::int32_t kMiddle = render::kClassicSize.w / 2;
    text(others_.title, kMiddle, y, kNumberShade, kNumberHuman, 1);
    text(others_.line, kMiddle, y + kPitch, kNumberShade, kNumberHuman, 1);
    y += kHead;
    for (const OthersView::Row& row : others_.rows) {
        const EmpireInk ink(surface.palette(), kSeatEmpires, row.banner);
        const int base = kSeatColours + 6 * static_cast<int>(ink.row());
        const std::uint8_t body = ink(base + (row.strong ? kSeatOpen : kSeatDone));
        text(row.name, kLeft, y, ink(base), body, 0);
        text(row.state, kRight, y, ink(base), body, 2);
        y += pitch;
    }
    draw_notice(surface, *art_.fonts, told, y + kLeast);
}

// One row per human seat.
NextPlayerScreen::NextPlayerScreen(std::shared_ptr<const NextPlayerArt> art, std::vector<SeatRow> rows, Choose choose)
    : art_(std::move(art)),
      rows_(std::move(rows)),
      choose_(std::move(choose)),
      sides_(pipe_frame_sides(art_->base.console)) {}

// From one line to the next: the original's up to ten humans, less for more when the picture has no room for it.
std::int32_t NextPlayerScreen::pitch() const noexcept {
    if (rows_.size() <= kSeatsOfOriginal) {
        return kSeatPitch;
    }
    const std::int32_t room = canvas_height() - kSeatAround - art_->top->size.h - art_->bottom->size.h;
    const std::int32_t fits = room / static_cast<std::int32_t>(rows_.size() - 1) / kSeatPeriod * kSeatPeriod;
    return std::clamp(fits, kSeatLeastPitch, kSeatPitch);
}

// Top of the box, centred by the number of rows.
std::int32_t NextPlayerScreen::top() const noexcept {
    const auto rows = static_cast<std::int32_t>(rows_.size());
    return std::max(0, (canvas_height() - art_->top->size.h - rows * pitch() - art_->bottom->size.h) / 2);
}

render::Rect NextPlayerScreen::line_of(std::size_t row) const noexcept {
    const std::int32_t down = top() + pitch() * static_cast<std::int32_t>(row);
    return {kSeatLine.x, kSeatLine.y + down, kSeatLine.w, std::min(kSeatLine.h, pitch())};
}

MarkFields NextPlayerScreen::mark_fields() const {
    MarkFields out;
    for (std::size_t r = 0; r < rows_.size(); ++r) {
        if (!rows_[r].done) {
            out.add(line_of(r), static_cast<std::int64_t>(r));
            constexpr std::int32_t kFieldLeft = 184, kFieldWidth = 337;  // of the dark field between the rails
            out.lit_rows.push_back({kFieldLeft, out.places.back().y, kFieldWidth, out.places.back().h});
        }
    }
    return out;
}

// The same fields as row_at.
std::vector<HeldButton> NextPlayerScreen::held_buttons() const {
    std::vector<HeldButton> out;
    for (std::size_t r = 0; r < rows_.size(); ++r) {
        if (!rows_[r].done) {
            const std::int32_t down = top() + pitch() * static_cast<std::int32_t>(r);
            out.push_back({.field = line_of(r)});
            out.push_back({.field = held_button(art_->banners[r], {kSeatBannerX, kSeatBannerDown + down}).field});
        }
    }
    return out;
}

// The open seat under a point.
std::optional<std::size_t> NextPlayerScreen::row_at(render::Point p) const {
    for (std::size_t r = 0; r < rows_.size(); ++r) {
        const std::int32_t down = top() + pitch() * static_cast<std::int32_t>(r);
        if (!rows_[r].done &&
            (line_of(r).contains(p) || hit(art_->banners[r], {kSeatBannerX, kSeatBannerDown + down}, p))) {
            return r;
        }
    }
    return std::nullopt;
}

// Hover pulses a row; a released click chooses the player.
Transition NextPlayerScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::mouse_move) {
        const auto row = row_at(e.pos);
        if (row && row != hover_) {
            pulse_ = 0;
            direction_ = 1;
        }
        hover_ = row;
        return Transition::stay();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_down) {
        pressed_ = row_at(e.pos);
    } else if (e.type == InputEvent::Type::mouse_up) {
        const auto pressed = std::exchange(pressed_, std::nullopt);
        if (pressed && row_at(e.pos) == pressed && choose_) {
            OPENMOO2_LOG_DEBUG("ui", "next player: empire {} chosen", rows_[*pressed].empire);
            return choose_(rows_[*pressed].empire);
        }
    }
    return Transition::stay();
}

// Animates the hovered row.
Transition NextPlayerScreen::tick() {
    if (!access_look().calm && hover_ && ++ticks_ % kPulseTicks == 0) {
        pulse_ += direction_;
        if (pulse_ >= kPulseLimit || pulse_ <= -kPulseLimit) {
            direction_ = -direction_;
        }
    }
    return watch_ ? watch_() : Transition::stay();
}

// Draws the box with its seats.
void NextPlayerScreen::draw(Surface& surface) {
    start_screen(surface, art_->base, sides_);
    std::int32_t y = top();
    surface.draw(*art_->top, {kSeatX, y});
    y += art_->top->size.h;
    // A lower line is the middle of the picture, so that its bar stays between two banners.
    const std::int32_t less = kSeatPitch - pitch();
    const std::int32_t above = less / 2 / kSeatPeriod * kSeatPeriod;
    for (std::size_t r = 1; r < rows_.size(); ++r) {
        if (less > 0) {
            surface.set_clip({0, y, surface.width() - 1, y + pitch() - 1});
        }
        surface.draw(*art_->row, {kSeatX, y - above});
        y += pitch();
    }
    surface.clear_clip();
    surface.draw(*art_->bottom, {kSeatX, y});
    for (std::size_t r = 0; r < rows_.size(); ++r) {
        const SeatRow& row = rows_[r];
        const std::int32_t down = top() + pitch() * static_cast<std::int32_t>(r);
        if (!row.done) {
            surface.draw(*art_->banners[r], {kSeatBannerX, kSeatBannerDown + down});
            draw_empire_sign(surface, {kSeatBannerX - kSignBox, kSeatBannerDown + down + art_->banners[r]->size.h / 2},
                             row.banner);
        }
        const EmpireInk ink(surface.palette(), kSeatEmpires, row.banner);
        const int base = kSeatColours + 6 * static_cast<int>(ink.row());
        const bool hovered = hover_ == r && !row.done;
        const int limit = base + (hovered ? kSeatHover : (row.done ? kSeatDone : kSeatOpen));
        render::TextStyle style;
        style.font = 4;
        style.hspace = 1;
        for (std::size_t k = 1; k < style.colours.size(); ++k) {
            const int colour = k == 2 ? limit - 1 : limit;
            style.colours[k] = ink(hovered ? std::clamp(colour + pulse_, base + 1, base + 5) : colour);
        }
        style.colours[0] = ink(base);
        render::draw_text(surface.pixels(), *art_->base.fonts, style, {kSeatTextX, kSeatTextDown + down}, row.text,
                          nullptr);
    }
}

}  // namespace openmoo2::ui
