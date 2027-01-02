// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game menu's input, the opening and closing of its panel, and the warning box over it.
#include <algorithm>
#include <cstdint>
#include <utility>

#include "game_menu_layout.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/key_sounds.hpp"
#include "openmoo2/ui/menu_space.hpp"
#include "openmoo2/ui/options_screen.hpp"
#include "openmoo2/ui/wide_paintings.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {

using namespace game_menu;

// The main menu behind the load list on a wide canvas, as the menu itself shows it.
static render::Framebuffer8 widen_backdrop(const GameMenuArt& art, const render::Framebuffer8& with_monitor,
                                           std::int32_t width) {
    if (art.bare_backdrop) {
        Surface bare;
        bare.set_palette(art.palette);
        if (art.backdrop_palette) {
            bare.apply(*art.backdrop_palette);
        }
        bare.draw(*art.bare_backdrop, {0, 0});
        const formats::Palette palette = bare.rgb_palette();
        if (is_known_menu_painting(bare.pixels(), palette)) {
            render::Framebuffer8 out = make_middle_menu_painting(bare.pixels(), palette, width);
            put_menu_monitor(out, bare.pixels(), with_monitor);
            return out;
        }
    }
    return make_wide_menu_painting(with_monitor, with_monitor, width);
}

// Opens on the first page (the main menu goes straight to LOAD) and slides in over the map.
GameMenuScreen::GameMenuScreen(std::shared_ptr<const GameMenuArt> art, GameMenuState start, GameMenuActions actions)
    : art_(std::move(art)),
      actions_(std::move(actions)),
      state_(std::move(start)),
      sides_(
          [this](Surface& s) {
              if (art_->backdrop) {
                  s.draw(*art_->backdrop, {0, 0});
              }
          },
          [this](const render::Framebuffer8& bare, render::Size size) { return widen_backdrop(*art_, bare, size.w); }) {
    if (art_->made_for) {
        colours_.emplace(*art_->made_for);
    }
    open_page(art_->main_menu ? GameMenuPage::load : state_.page);
    if (slides()) {
        state_.slide = 0;
        rested_ = resting();
    }
}

// ---- the Remake's first page ------------------------------------------------------------------------------------

std::optional<std::size_t> GameMenuScreen::remake_button_at(render::Point at) const {
    if (!remake_page()) {
        return std::nullopt;
    }
    const render::Rect o = game_menu_panel(*art_, state_.page);
    for (std::size_t b = 0; b < kGameMenuWords.size(); ++b) {
        const render::Point p = game_menu_button_at(b);
        const render::Size size = art_->remake->buttons.at(b).front()->size;
        if (render::Rect{o.x + p.x, o.y + p.y, size.w, size.h}.contains(at)) {
            return b;
        }
    }
    return std::nullopt;
}

bool GameMenuScreen::usable(std::size_t button) const noexcept {
    return !game_menu_dimmed(state_, button);
}

std::optional<MenuWord> GameMenuScreen::word_at(render::Point at) const {
    const auto button = remake_button_at(at);
    return button ? std::optional{kGameMenuWords.at(*button)} : std::nullopt;
}

// The original's help texts of its own buttons at their new places; the other buttons keep the click.
ScreenHelp GameMenuScreen::help() const {
    ScreenHelp out = help::game_menu(state_.page, art_->main_menu);
    if (!remake_page()) {
        return out;
    }
    constexpr std::array<std::int16_t, 4> kRecords{416, 417, 418, 419};  // save, load, new game, quit
    constexpr std::int16_t kReturnRecord = 423, kAround = 415;
    const render::Rect o = game_menu_panel(*art_, state_.page);
    const auto area = [](std::int16_t record, render::Rect r) {
        return HelpArea{record, static_cast<std::int16_t>(r.x), static_cast<std::int16_t>(r.y),
                        static_cast<std::int16_t>(r.x + r.w - 1), static_cast<std::int16_t>(r.y + r.h - 1)};
    };
    out.areas.clear();
    for (std::size_t b = 0; b < kGameMenuWords.size(); ++b) {
        const render::Point p = game_menu_button_at(b);
        const render::Size size = art_->remake->buttons.at(b).front()->size;
        const render::Rect r{o.x + p.x, o.y + p.y, size.w, size.h};
        if (state_.save_shut && kGameMenuWords.at(b) == MenuWord::save) {
            out.own.push_back(r);  // a dimmed SAVE says itself why
        } else if (b < kRecords.size()) {
            out.areas.push_back(area(kRecords.at(b), r));
        } else if (kGameMenuWords.at(b) == MenuWord::back) {
            out.areas.push_back(area(kReturnRecord, r));
        } else {
            out.own.push_back(r);
        }
    }
    // The screen around the panel.
    out.areas.push_back(area(kAround, {0, 0, kScreenSize.w, o.y}));
    out.areas.push_back(area(kAround, {0, o.y, o.x, kScreenSize.h - o.y}));
    out.areas.push_back(area(kAround, {o.x + o.w, o.y, kScreenSize.w - o.x - o.w, kScreenSize.h - o.y}));
    out.areas.push_back(area(kAround, {o.x, o.y + o.h, o.w, kScreenSize.h - o.y - o.h}));
    return out;
}

// What a button of the first page does; a dimmed one nothing, only SAVE of a game that cannot be saved says why.
Transition GameMenuScreen::press_remake(std::size_t button) {
    const MenuWord word = kGameMenuWords.at(button);
    if (!usable(button) && !(state_.save_shut && word == MenuWord::save)) {
        return Transition::stay();
    }
    switch (word) {
        case MenuWord::save:
            return act(GameMenuButton::save);
        case MenuWord::load:
            return act(GameMenuButton::load);
        case MenuWord::new_game:
            return act(GameMenuButton::new_game);
        case MenuWord::quit_game:
            return act(GameMenuButton::quit);
        case MenuWord::back:
            return act(GameMenuButton::close);
        default:
            OPENMOO2_LOG_DEBUG("ui", "game menu: page of settings: {}", menu_word(word).en);
            return actions_.page ? actions_.page(word, !state_.only_pages) : Transition::stay();
    }
}

// Letters press, arrows choose, Enter presses the chosen one, F10 closes what it opened. O, the original's letter for
// its settings, opens the page that has most of them.
Transition GameMenuScreen::remake_key(const InputEvent& e) {
    if (e.key == Key::up || e.key == Key::down || e.key == Key::left || e.key == Key::right) {
        state_.active = next_menu_button(state_.active, e.key, kGameMenuWords.size(), false,
                                         [this](std::size_t b) { return usable(b); });
        return Transition::stay();
    }
    if (e.key == Key::enter) {
        return state_.active ? press_remake(*state_.active) : Transition::stay();
    }
    if (e.key == Key::function && e.number == 10) {
        return close();
    }
    if (e.key == Key::character) {
        const char c = e.character == 'o' ? menu_key(MenuWord::gameplay) : e.character;
        for (std::size_t b = 0; b < kGameMenuWords.size(); ++b) {
            if (c != '\0' && menu_key(kGameMenuWords.at(b)) == c) {
                return press_remake(b);
            }
        }
    }
    return Transition::stay();
}

// The button of the page under a point.
std::optional<GameMenuButton> GameMenuScreen::button_at(render::Point at) const {
    const render::Rect o = game_menu_panel(*art_, state_.page);
    const auto hit = [&](const GameMenuArt::Button& b, render::Point p) {
        return b[0] && render::Rect{o.x + p.x, o.y + p.y, b[0]->size.w, b[0]->size.h}.contains(at);
    };
    if (remake_page()) {
        return std::nullopt;  // remake_button_at
    }
    switch (state_.page) {
        case GameMenuPage::main:
            for (std::size_t b = 0; b < kMainButtons.size(); ++b) {
                if (hit(art_->main_buttons[b], kMainButtonAt[b])) {
                    return kMainButtons[b];
                }
            }
            break;
        case GameMenuPage::settings:
            if (hit(art_->accept, kAcceptAt)) {
                return GameMenuButton::accept;
            }
            break;
        case GameMenuPage::load:
        case GameMenuPage::save: {
            const bool save = state_.page == GameMenuPage::save;
            const auto& buttons = save ? art_->save_buttons : art_->load_buttons;
            const auto& places = save ? kSaveButtonAt : kLoadButtonAt;
            for (std::size_t b = 0; b < buttons.size(); ++b) {
                if (hit(buttons[b], places[b])) {
                    return kListButtons[b];
                }
            }
            break;
        }
    }
    return std::nullopt;
}

// The option or save row under a point.
std::optional<std::size_t> GameMenuScreen::row_at(render::Point at) const {
    const render::Rect o = game_menu_panel(*art_, state_.page);
    const auto find = [&](std::size_t rows, render::Rect first, std::int32_t pitch) -> std::optional<std::size_t> {
        for (std::size_t i = 0; i < rows; ++i) {
            if (render::Rect{o.x + first.x, o.y + first.y + static_cast<std::int32_t>(i) * pitch, first.w, first.h}
                    .contains(at)) {
                return i;
            }
        }
        return std::nullopt;
    };
    switch (state_.page) {
        case GameMenuPage::settings: {
            // Between two lines and right of the texts the original has no field; the Remake's lines touch.
            const bool wider = art_->remake != nullptr;
            return find(kGameOptionCount + (state_.more_settings.empty() ? 0U : 1U),
                        {kOptionAt.x, kOptionAt.y, wider ? kOptionWidth : kOptionFieldWidth,
                         wider ? kOptionPitch : kOptionFieldHeight},
                        kOptionPitch);
        }
        case GameMenuPage::load:
        case GameMenuPage::save:
            return find(kSaveRows, {kRowX, kRowY, kRowWidth, kRowHeight}, kRowPitch);
        case GameMenuPage::main:
            break;
    }
    return std::nullopt;
}

// The pager of the load lists.
bool GameMenuScreen::on_pager(render::Point at) const {
    const render::Rect o = game_menu_panel(*art_, state_.page);
    return state_.page == GameMenuPage::load && state_.lists.size() > 1 &&
           render::Rect{o.x + kPager.x, o.y + kPager.y, kPager.w, kPager.h}.contains(at);
}

std::optional<render::Point> GameMenuScreen::lit_point() const {
    if (!remake_page() || closing_ || state_.slide || !state_.active) {
        return std::nullopt;
    }
    const render::Rect o = game_menu_panel(*art_, state_.page);
    const render::Point p = game_menu_button_at(*state_.active);
    const render::Size size = art_->remake->buttons.at(*state_.active).front()->size;
    return render::Point{o.x + p.x + size.w / 2, o.y + p.y + size.h / 2};
}

MarkFields GameMenuScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    const bool save = state_.page == GameMenuPage::save;
    if (closing_ || state_.slide || !(save || state_.page == GameMenuPage::load)) {
        return out;
    }
    const render::Rect o = game_menu_panel(*art_, state_.page);
    // All of the line with its icon; the middle lies in the field that reacts.
    constexpr std::int32_t kAcross = kIconX + 10 - kRowX;
    for (std::size_t i = 0; i < kSaveRows; ++i) {
        const std::int32_t down = static_cast<std::int32_t>(i) * kRowPitch;
        out.places.push_back({o.x + kRowX - 1, o.y + kRowY + down - 2, kAcross, kRowHeight + 2});
        out.lit_rows.push_back({o.x + kLineLeft, o.y + kRowY + down - 2, kLineWidth, kRowHeight + 2});
    }
    const auto& buttons = save ? art_->save_buttons : art_->load_buttons;
    const auto& at = save ? kSaveButtonAt : kLoadButtonAt;
    for (std::size_t b = 0; b < buttons.size(); ++b) {
        if (buttons[b][0]) {
            out.places.push_back({o.x + at[b].x, o.y + at[b].y, buttons[b][0]->size.w, buttons[b][0]->size.h});
        }
    }
    if (!save && state_.lists.size() > 1) {  // its left half goes back, the right one on
        const std::int32_t half = kPager.w / 2;
        out.places.push_back({o.x + kPager.x, o.y + kPager.y, half, kPager.h});
        out.places.push_back({o.x + kPager.x + half, o.y + kPager.y, kPager.w - half, kPager.h});
        out.steps = {*(out.places.end() - 2), out.places.back()};
    }
    // The slot used last, else the first one with a game.
    if (state_.list < state_.lists.size()) {
        const auto& rows = state_.lists[state_.list].rows;
        const auto ready = [](const SaveRow& r) { return r.state == SaveRow::State::ready; };
        const bool last = state_.list == 0 && state_.last_slot >= 1 && state_.last_slot <= static_cast<int>(kSaveRows);
        const auto found = std::ranges::find_if(rows, ready);
        if (last && (save || ready(rows[static_cast<std::size_t>(state_.last_slot) - 1]))) {
            out.first = static_cast<std::size_t>(state_.last_slot) - 1;
        } else if (!save && found != rows.end()) {
            out.first = static_cast<std::size_t>(found - rows.begin());
        }
    }
    return out;
}

// Turns to the next or previous save list.
void GameMenuScreen::turn_list(bool forward) {
    const std::size_t n = state_.lists.size();
    if (n > 1) {
        state_.list = (state_.list + (forward ? 1 : n - 1)) % n;
    }
}

// Changes the page and takes what it shows: volumes, save lists, last slot.
void GameMenuScreen::open_page(GameMenuPage page) {
    state_.page = page;
    forget_mark();
    if (remake_input()) {
        holding_ = false;  // a key has turned the page under a held button: its release presses nothing here
    }
    OPENMOO2_LOG_DEBUG("ui", "game menu: page {}", static_cast<int>(page));
    state_.pressed.reset();
    state_.active.reset();
    state_.edit.reset();
    held_row_.reset();
    slider_.reset();
    if (page == GameMenuPage::main && actions_.levels) {
        const auto [music, effects] = actions_.levels();
        state_.music = std::clamp(music, 0, 100) * kGameMenuSliderMax / 100;
        state_.effects = std::clamp(effects, 0, 100) * kGameMenuSliderMax / 100;
    }
    if (page == GameMenuPage::load || page == GameMenuPage::save) {
        state_.lists = actions_.lists ? actions_.lists() : std::vector<SaveRows>{};
        state_.last_slot = actions_.last_slot ? actions_.last_slot() : 0;
        state_.list = 0;
        const auto empty = [](const SaveRow& r) { return r.state == SaveRow::State::empty; };
        if (page == GameMenuPage::load && state_.lists.size() > 1 && std::ranges::all_of(state_.lists[0].rows, empty)) {
            state_.list = 1;  // nothing saved yet: the first list that holds something
        }
    }
}

// Whether the panel slides in and out.
bool GameMenuScreen::slides() const noexcept {
    return !art_->main_menu && state_.options.animations;
}

namespace {
// When a panel moved last, by the clock of 60 ticks a second.
std::uint32_t g_moved_at = 0;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
bool g_moved = false;          // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
}  // namespace

// With `epilepsy` (#2641): the bright rows of the panel pass the same place, more than three times a second when the
// menu is closed and opened again and again (#2498). So the next way begins only a while after the last one.
bool GameMenuScreen::resting() const noexcept {
    return access_look().epilepsy && slide_step_ == 0 && g_moved && access_clock() - g_moved_at < kGameMenuRest;
}

// Such a rest must cost no input that would have counted without it. It counts for what is seen: the map before the
// panel has come, and beside it or under it while it goes.
std::optional<Screen::LiveBox> GameMenuScreen::live_box() const {
    if (!rested_ || (!closing_ && !resting())) {
        return std::nullopt;
    }
    return LiveBox{.box = closing_ && resting() ? game_menu_panel(*art_, state_.page) : render::Rect{}};
}

// Input while the panel rests or moves. Without a rest before it nothing counts, as in the original.
Transition GameMenuScreen::while_moving(const InputEvent& event) {
    const bool pressed = event.type == InputEvent::Type::mouse_down;
    if (event.type == InputEvent::Type::key_down) {
        const bool opens = event.key == Key::character && (event.character == 'g' || event.character == 'G');
        if (event.key == Key::escape || opens) {  // the last wish counts
            turn_back_ = access_look().epilepsy && opens == closing_;
            kept_.clear();
            return Transition::stay();
        }
    }
    if (!rested_ || event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_wheel) {
        return Transition::stay();
    }
    const std::optional<LiveBox> live = live_box();
    if (pressed && live && !live->box.contains(event.pos)) {
        note_moved();
        return Transition::below(event, BoxPass::close);
    }
    if (closing_ && pressed && resting()) {  // a click on the panel that still stands there: it stays open
        closing_ = rested_ = false;
        return handle(event);
    }
    if (closing_ && event.type == InputEvent::Type::key_down) {
        note_moved();
        return Transition::below(event, BoxPass::close);
    }
    if (!closing_) {
        kept_.push_back(event);  // for the menu, once it is open
    }
    return Transition::stay();
}

// The panel has moved or has gone at once: the rest begins anew.
void GameMenuScreen::note_moved() noexcept {
    g_moved_at = access_clock();
    g_moved = true;
}

// Slides the panel out, or closes at once.
Transition GameMenuScreen::close() {
    OPENMOO2_LOG_DEBUG("ui", "game menu closes");
    if (slides()) {
        closing_ = true;
        slide_step_ = 0;
        rested_ = resting();
        return Transition::stay();
    }
    return Transition::pop();
}

// Loads a slot, or tells why it cannot be loaded.
Transition GameMenuScreen::load_row(std::size_t row) {
    if (state_.list >= state_.lists.size()) {
        return Transition::stay();
    }
    const bool ready = state_.lists[state_.list].rows[row].state == SaveRow::State::ready;
    OPENMOO2_LOG_DEBUG("ui", "game menu: load list {} row {}: ready {}", state_.list, row, ready);
    const auto& action = ready ? actions_.load : actions_.not_loadable;
    return action ? action(state_.list, row) : Transition::stay();
}

// Whether the slot has no name to go on with: an empty one, in the Remake also one with a damaged file, whose row only
// shows a mark (#597).
bool GameMenuScreen::nameless(const SaveRow& row) const noexcept {
    return row.state == SaveRow::State::empty || (state_.fresh_names && row.state == SaveRow::State::damaged);
}

// Starts typing the name of a save slot.
void GameMenuScreen::start_edit(std::size_t row) {
    if (state_.lists.empty()) {
        return;
    }
    const SaveRow& r = state_.lists[0].rows[row];
    SaveNameEdit edit;
    edit.row = row;
    if (!nameless(r)) {
        edit.text = r.name;
    } else if (!state_.fresh_names) {
        edit.text = art_->empty_slot;  // the original types behind it
    }
    edit.cursor = edit.text.size();
    edit.cursor_lit = true;
    if (text_tools() != nullptr) {
        edit.field = TextEdit{true};
    }
    state_.edit = std::move(edit);
    ticks_ = 0;
    OPENMOO2_LOG_DEBUG("ui", "game menu: name edit of slot row {}", row);
}

// Saves into the edited slot, else into the last used one.
Transition GameMenuScreen::save_chosen() {
    if (state_.lists.empty() || !actions_.save) {
        return Transition::stay();
    }
    std::size_t row = 0;
    std::string name;  // empty = the app's default name
    if (state_.edit) {
        row = state_.edit->row;
        if (state_.edit->touched || !nameless(state_.lists[0].rows[row])) {
            name = state_.edit->text;
        }
    } else if (state_.last_slot >= 1 && state_.last_slot <= static_cast<int>(kSaveRows)) {
        row = static_cast<std::size_t>(state_.last_slot) - 1;
        if (state_.lists[0].rows[row].state == SaveRow::State::ready) {
            name = state_.lists[0].rows[row].name;
        }
    } else {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "game menu: save to row {}", row);
    std::optional<Transition> problem = actions_.save(row, name);
    open_page(GameMenuPage::save);  // the list as it is on the disk now
    return problem ? std::move(*problem) : close();
}

// Adds one typed character while the name fits.
void GameMenuScreen::type(char c) {
    SaveNameEdit& e = *state_.edit;
    e.touched = true;
    std::string longer = e.text;
    longer.insert(e.cursor, 1, c);
    if (longer.size() > kSaveNameKeys ||
        render::text_width(*art_->fonts, game_menu_row_style(*art_, kNameFont, false), longer) > kSaveNameWidth) {
        return;
    }
    e.text = std::move(longer);
    ++e.cursor;
}

render::Rect GameMenuScreen::name_field() const {
    if (!state_.edit || !state_.edit->field) {
        return {};
    }
    const render::Rect o = game_menu_panel(*art_, state_.page);
    return {o.x + kSaveNameX - 4, o.y + kRowY + static_cast<std::int32_t>(state_.edit->row) * kRowPitch,
            kSaveNameWidth + 8, kRowHeight};
}

bool GameMenuScreen::edit_name(const InputEvent& e) {
    if (!state_.edit || !state_.edit->field || text_tools() == nullptr) {
        return false;
    }
    SaveNameEdit& edit = *state_.edit;
    const TextWidth width = name_width(*art_->fonts, game_menu_row_style(*art_, kNameFont, false));
    bool mine = false;
    if (e.type == InputEvent::Type::key_down) {
        const TextRule rule{.signs = text_tools()->names,
                            .room = [&width](const std::string& name, std::size_t at, std::string_view sign) {
                                return name.size() < kSaveNameKeys &&
                                       width(std::string{name}.insert(at, sign)) <= kSaveNameWidth;
                            }};
        mine = edit.field->key(edit.text, e, rule, text_tools()) != TextEdit::Did::nothing;
        edit.touched = edit.touched || mine;
    } else {
        const std::int32_t left = game_menu_panel(*art_, state_.page).x + kSaveNameX;
        mine = edit.field->mouse(e, name_field(), edit.text,
                                 [&](render::Point at) { return sign_at(edit.text, at.x - left, width); });
    }
    if (mine) {
        ticks_ = 0;
        edit.cursor_lit = true;
    }
    return mine;
}

// Switches a game option and hands all to the app.
void GameMenuScreen::toggle(std::size_t option) {
    bool& value = state_.options.*(kGameOptionFields[option].field);
    value = !value;
    if (actions_.options) {
        OPENMOO2_LOG_DEBUG("ui", "game menu: option {} set to {}", option, value);
        actions_.options(state_.options);
    }
}

// What a menu button does.
Transition GameMenuScreen::act(GameMenuButton button) {
    const auto call = [](const std::function<Transition()>& action) { return action ? action() : Transition::stay(); };
    static constexpr std::array<std::string_view, 9> kWords{"save",  "load",   "new game", "quit",  "settings",
                                                            "close", "accept", "confirm",  "cancel"};
    OPENMOO2_LOG_DEBUG("ui", "game menu: button {} ({})", static_cast<int>(button),
                       kWords[static_cast<std::size_t>(button)]);
    switch (button) {
        case GameMenuButton::save:
            if (state_.save_shut) {
                return call(actions_.no_save);
            }
            if (actions_.save_page) {
                return actions_.save_page();
            }
            open_page(GameMenuPage::save);
            break;
        case GameMenuButton::load:
            if (actions_.load_page) {
                return actions_.load_page();
            }
            open_page(GameMenuPage::load);
            break;
        case GameMenuButton::new_game:
            return call(actions_.new_game);
        case GameMenuButton::quit:
            return call(actions_.quit);
        case GameMenuButton::settings:
            open_page(GameMenuPage::settings);
            break;
        case GameMenuButton::close:
            return close();
        case GameMenuButton::accept:
            open_page(GameMenuPage::main);
            break;
        case GameMenuButton::confirm:
            if (state_.page == GameMenuPage::save) {
                return save_chosen();
            }
            if (state_.list == 0 && state_.last_slot >= 1 && state_.last_slot <= static_cast<int>(kSaveRows)) {
                return load_row(static_cast<std::size_t>(state_.last_slot) - 1);
            }
            break;
        case GameMenuButton::cancel:
            if (art_->main_menu) {
                return Transition::pop();
            }
            open_page(GameMenuPage::main);
            break;
    }
    return Transition::stay();
}

// Keys while a save name is typed.
Transition GameMenuScreen::edit_key(const InputEvent& e) {
    if (edit_name(e)) {
        return Transition::stay();
    }
    SaveNameEdit& edit = *state_.edit;
    switch (e.key) {
        case Key::escape:
            OPENMOO2_LOG_DEBUG("ui", "game menu: save name edit cancelled");
            open_page(GameMenuPage::main);
            break;
        case Key::enter:
            return save_chosen();
        case Key::backspace:
            if (!edit.touched || e.ctrl) {  // the first key, or Ctrl held (#1398): the whole name goes
                edit.text.clear();
                edit.cursor = 0;
            } else if (edit.cursor > 0) {
                edit.text.erase(--edit.cursor, 1);
            }
            edit.touched = true;
            break;
        case Key::del:
            if (edit.cursor < edit.text.size()) {
                edit.text.erase(edit.cursor, 1);
            }
            edit.touched = true;
            break;
        case Key::left:
            edit.cursor -= edit.cursor > 0 ? 1U : 0U;
            edit.touched = true;
            break;
        case Key::right:
            edit.cursor += edit.cursor < edit.text.size() ? 1U : 0U;
            edit.touched = true;
            break;
        case Key::space:
            type(' ');
            break;
        case Key::character:
            type(e.shift && e.character >= 'a' && e.character <= 'z' ? static_cast<char>(e.character - 'a' + 'A')
                                                                     : e.character);
            break;
        default:
            break;
    }
    return Transition::stay();
}

// Escape, page keys, option keys and hot letters.
Transition GameMenuScreen::key(const InputEvent& e) {
    if (state_.edit) {
        return edit_key(e);
    }
    if (e.key == Key::escape) {
        return close();
    }
    if (remake_page()) {
        return remake_key(e);
    }
    if (state_.page == GameMenuPage::load && (e.key == Key::page_down || e.key == Key::page_up)) {
        turn_list(e.key == Key::page_down);
        return Transition::stay();
    }
    if (state_.page == GameMenuPage::settings && e.key == Key::function && e.alt) {
        const auto option = std::ranges::find(kOptionKeys, static_cast<int>(e.number));
        if (option != kOptionKeys.end()) {
            toggle(static_cast<std::size_t>(option - kOptionKeys.begin()));
            OPENMOO2_LOG_DEBUG("ui", "game menu: option key F{}", e.number);
        }
        return Transition::stay();
    }
    if (e.key != Key::character) {
        return Transition::stay();
    }
    struct HotKey {
        GameMenuPage page;
        char key;
        GameMenuButton button;
    };
    static constexpr std::array<HotKey, 10> kHotKeys{{
        {GameMenuPage::main, 's', GameMenuButton::save},
        {GameMenuPage::main, 'l', GameMenuButton::load},
        {GameMenuPage::main, 'n', GameMenuButton::new_game},
        {GameMenuPage::main, 'q', GameMenuButton::quit},
        {GameMenuPage::main, 'o', GameMenuButton::settings},
        {GameMenuPage::settings, 'a', GameMenuButton::accept},
        {GameMenuPage::load, 'l', GameMenuButton::confirm},
        {GameMenuPage::load, 'c', GameMenuButton::cancel},
        {GameMenuPage::save, 's', GameMenuButton::confirm},
        {GameMenuPage::save, 'c', GameMenuButton::cancel},
    }};
    for (const HotKey& k : kHotKeys) {
        if (k.page == state_.page && k.key == e.character) {
            OPENMOO2_LOG_DEBUG("ui", "game menu: hot key '{}'", e.character);
            return act(k.button);
        }
    }
    return Transition::stay();
}

// Moves a volume slider.
void GameMenuScreen::drag(render::Point at, bool released) {
    const std::int32_t x = at.x - game_menu_panel(*art_, state_.page).x - kSliderX;
    std::int32_t& pos = *slider_ == 0 ? state_.music : state_.effects;
    pos = std::clamp(x, 0, kGameMenuSliderMax);
    if (actions_.volume) {
        const int percent = pos * 100 / kGameMenuSliderMax;
        actions_.volume(*slider_ == 1, percent < 6 ? 0 : percent, released);  // the original's lowest steps are off
    }
}

void GameMenuScreen::end_drag() {
    if (slider_) {
        drag({game_menu_panel(*art_, state_.page).x + kSliderX + (*slider_ == 0 ? state_.music : state_.effects), 0},
             true);
    } else {
        keep_volumes();
    }
    if (volume_moved_) {  // the button that moved it does nothing more
        holding_ = volume_moved_ = false;
    }
    slider_.reset();
}

// A bar was moved and the pointer has left it since: its value is written down without the sample.
void GameMenuScreen::keep_volumes() {
    if (volume_moved_ && actions_.keep_volumes) {
        actions_.keep_volumes();
    }
}

// The volume slider under a point.
std::optional<int> GameMenuScreen::slider_at(render::Point at) const {
    const render::Rect o = game_menu_panel(*art_, state_.page);
    for (std::size_t i = 0; state_.page == GameMenuPage::main && !art_->remake && i < kSliderY.size(); ++i) {
        if (render::Rect{o.x + kSliderX, o.y + kSliderY[i], kGameMenuSliderWidth, kSliderHeight}.contains(at)) {
            return static_cast<int>(i);
        }
    }
    return std::nullopt;
}

// Sounds for buttons and fields; silent while the panel moves. A press on a volume bar is silent too, as in the
// original: only letting the bar of the sounds go plays its sample (docs/re/game-audio.md, #1656).
ClickSound GameMenuScreen::click_sound(render::Point at) const {
    if (closing_ || state_.slide) {
        return ClickSound::none;
    }
    if (const auto button = remake_button_at(at)) {
        return usable(*button) ? ClickSound::button : ClickSound::none;
    }
    if (button_at(at)) {
        return ClickSound::button;
    }
    const render::Rect panel = game_menu_panel(*art_, state_.page);
    const bool leaves = !art_->main_menu && !panel.contains(at);
    if (state_.page == GameMenuPage::settings && row_at(at) && at.x < panel.x + kOptionAt.x + kOptionBoxWidth) {
        return ClickSound::button;  // the box of a switch, unlike its text
    }
    return leaves || row_at(at) || on_pager(at) ? ClickSound::field : ClickSound::none;
}

// The lists of LOAD and SAVE and the page of the settings have other buttons than the first page.
ClickSound GameMenuScreen::key_sound(const InputEvent& event) const {
    if (closing_ || state_.slide) {
        return ClickSound::none;
    }
    return original_key_sound(state_.page == GameMenuPage::main       ? "game-menu"
                              : state_.page == GameMenuPage::settings ? "game-menu-settings"
                                                                      : "game-menu-list",
                              event);
}

// What the pointer holds down.
void GameMenuScreen::hold(render::Point at) {
    const render::Rect o = game_menu_panel(*art_, state_.page);
    state_.pressed = button_at(at);
    const auto active = remake_button_at(at);
    state_.active = active && usable(*active) ? active : std::nullopt;
    held_row_ = state_.pressed ? std::nullopt : row_at(at);
    held_pager_ = on_pager(at);
    held_outside_ = !art_->main_menu && !o.contains(at);
    slider_ = slider_at(at);
}

// While the button is held a volume bar under the pointer follows it; off the bar it keeps its value.
void GameMenuScreen::hold_or_drag(render::Point at) {
    hold(at);
    if (slider_) {
        volume_moved_ = true;
        drag(at, false);
    }
}

// Mouse down.
void GameMenuScreen::press(render::Point at) {
    holding_ = true;
    hold_or_drag(at);
}

// Mouse up: the field under the pointer counts.
Transition GameMenuScreen::release(render::Point at) {
    if (std::exchange(holding_, false)) {
        hold(at);  // the field under the pointer counts, wherever the button went down (docs/re/input-fields.md)
    }
    const render::Rect o = game_menu_panel(*art_, state_.page);
    const auto button = std::exchange(state_.pressed, std::nullopt);
    const auto row = std::exchange(held_row_, std::nullopt);
    const bool outside = std::exchange(held_outside_, false);
    const bool pager = std::exchange(held_pager_, false);
    if (const auto remake = std::exchange(state_.active, std::nullopt)) {
        return press_remake(*remake);
    }
    if (state_.save_shut && word_at(at) == MenuWord::save) {
        slider_.reset();
        return act(GameMenuButton::save);
    }
    if (!slider_) {
        keep_volumes();
    }
    volume_moved_ = false;
    if (slider_) {
        OPENMOO2_LOG_DEBUG("ui", "game menu: slider {} released", *slider_);
        drag(at, true);
        slider_.reset();
    } else if (button) {
        return button_at(at) == button ? act(*button) : Transition::stay();
    } else if (pager) {
        if (on_pager(at)) {
            turn_list(at.x >= o.x + kPager.x + kPager.w / 2);
        }
    } else if (outside) {
        return o.contains(at) ? Transition::stay() : close();
    } else if (row && row_at(at) == row) {
        if (state_.page == GameMenuPage::load) {
            return load_row(*row);
        }
        if (state_.page == GameMenuPage::save) {
            start_edit(*row);
        } else if (*row < kGameOptionCount) {
            toggle(*row);
        } else if (actions_.more_settings) {
            return actions_.more_settings();
        }
    }
    return Transition::stay();
}

// The left button is not held any more, and nothing was clicked.
void GameMenuScreen::press_lost() {
    end_drag();
    const bool by_mouse = std::exchange(holding_, false);
    held_pager_ = held_outside_ = false;
    held_row_.reset();
    state_.pressed.reset();
    if (by_mouse) {
        state_.active.reset();  // else the arrow keys have chosen it
    }
    other_opens();  // the marking of a name
}

// Input; nothing while the panel moves.
Transition GameMenuScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right && state_.save_shut &&
        !closing_ && word_at(event.pos) == MenuWord::save) {
        return actions_.no_save ? actions_.no_save() : Transition::stay();
    }
    if (closing_ || state_.slide) {
        return while_moving(event);
    }
    if (event.type != InputEvent::Type::key_down && edit_name(event)) {
        return Transition::stay();
    }
    switch (event.type) {
        case InputEvent::Type::key_down:
            end_drag();  // the key may open a box, which then gets the release
            return key(event);
        case InputEvent::Type::mouse_down:
            end_drag();
            if (event.button == MouseButton::left) {
                press(event.pos);
            } else if (const auto word = word_at(event.pos); event.button == MouseButton::right && word &&
                                                             actions_.explain && !menu_word_about(*word).en.empty()) {
                return actions_.explain(*word);
            }
            break;
        case InputEvent::Type::mouse_up:
            return event.button == MouseButton::left ? release(event.pos) : Transition::stay();
        case InputEvent::Type::mouse_move:
            if (holding_) {
                hold_or_drag(event.pos);
            } else {
                state_.active.reset();  // the pointer takes over from the arrow keys
            }
            break;
        case InputEvent::Type::mouse_wheel:
            break;
    }
    return Transition::stay();
}

// Blinks the edit cursor and moves the panel.
Transition GameMenuScreen::tick() {
    ++ticks_;
    if (state_.edit) {
        state_.edit->cursor_lit = access_look().calm || (ticks_ / kSaveNameCursorTicks) % 2 == 0;
    }
    if (!closing_ && !state_.slide) {
        return actions_.saved_later && actions_.saved_later() ? close() : Transition::stay();
    }
    if (resting()) {
        // Nothing of the panel has been seen yet, or all of it is still there: the wish is fulfilled at once.
        if (std::exchange(turn_back_, false)) {
            if (!closing_) {
                return Transition::pop();
            }
            closing_ = rested_ = false;
        }
        return Transition::stay();
    }
    note_moved();
    const std::int32_t height = game_menu_panel(*art_, state_.page).h;
    const std::int32_t moved = game_menu_slide(height, ++slide_step_);
    if (slide_step_ < kGameMenuSlideSteps) {
        state_.slide = closing_ ? height - moved : moved;
        return Transition::stay();
    }
    state_.slide.reset();
    slide_step_ = 0;
    if (std::exchange(turn_back_, false)) {
        closing_ = !closing_;
        rested_ = true;
        if (!closing_) {
            open_page(GameMenuPage::main);
            state_.slide = 0;
        }
        return Transition::stay();
    }
    if (closing_) {
        return Transition::pop();
    }
    rested_ = false;
    for (const InputEvent& event : std::exchange(kept_, {})) {
        if (Transition next = handle(event); next.kind != Transition::Kind::stay) {
            return next;
        }
    }
    return Transition::stay();
}

void GameMenuScreen::pictures_changed() {
    if (auto again = source_ ? source_() : nullptr) {
        art_ = std::move(again);
        sides_.forget();
    }
}

// Draws the menu.
void GameMenuScreen::draw(Surface& surface) {
    const auto fits = [this](const RemakeGameMenu& page) {
        return page.language == access_language() && (!different_text_ || page.different_text == different_text_());
    };
    if (source_ && art_->remake && !fits(*art_->remake)) {
        if (auto again = source_(); again && again->remake && fits(*again->remake)) {
            art_ = std::move(again);
            if (state_.page == GameMenuPage::save && actions_.lists) {
                state_.lists = actions_.lists();  // their words, too (#2240)
            }
        }
    }
    draw_game_menu(surface, *art_, state_, &sides_, colours_ ? &*colours_ : nullptr);
}

// ---- the warning box -------------------------------------------------------------------------------------------

// The box keeps its text and closes on a key or a click.
WarningBoxScreen::WarningBoxScreen(std::shared_ptr<const WarningBoxArt> art,
                                   std::shared_ptr<const render::FontSet> fonts, std::string text,
                                   const std::optional<formats::Vga6Palette>& made_for)
    : art_(std::move(art)), fonts_(std::move(fonts)), text_(std::move(text)) {
    if (made_for) {
        colours_.emplace(*made_for);
    }
    OPENMOO2_LOG_DEBUG("ui", "warning box opens: {} characters", text_.size());
}

Transition WarningBoxScreen::handle(const InputEvent& event) {
    // The release of the button that opened the box does not close it.
    pressed_ = pressed_ || event.type == InputEvent::Type::mouse_down;
    const bool closes =
        event.type == InputEvent::Type::key_down || (event.type == InputEvent::Type::mouse_up && pressed_);
    if (closes && !next_.empty()) {
        return Transition::replace(std::make_unique<WarningBoxScreen>(art_, fonts_, std::move(next_)));
    }
    return closes ? Transition::pop() : Transition::stay();
}

Transition WarningBoxScreen::tick() {
    if (passes_.tick()) {  // one frame a pass of the box's loop: two timer ticks, 9.1 a second (measured, #277)
        step_ = (step_ + 1) % (2 * (kWarningBoxFrames - 1));
    }
    return Transition::stay();
}

// Animates the box's frames back and forth.
void WarningBoxScreen::draw(Surface& surface) {
    if (art_ && fonts_) {
        const std::size_t last = kWarningBoxFrames - 1;
        if (colours_) {
            colours_->follow(surface.palette());
        }
        draw_warning_box(surface, *art_, *fonts_, text_, step_ <= last ? step_ : 2 * last - step_,
                         colours_ ? &*colours_ : nullptr);
    }
}

}  // namespace openmoo2::ui
