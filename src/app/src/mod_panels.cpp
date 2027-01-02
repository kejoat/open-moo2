// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The panels of mods in a running game: switched on by the player, filled when they are seen (mod_panels.hpp).
#include "mod_panels.hpp"

#include <algorithm>
#include <format>
#include <string_view>
#include <utility>

#include "campaign_boxes.hpp"
#include "mod_order_windows.hpp"
#include "mod_orders.hpp"
#include "mod_scripts.hpp"
#include "mod_windows.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/box_scale.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

namespace openmoo2::app {
namespace {

constexpr std::string_view kTurnMap = "turn-battles";  // the map behind the questions of a turn (turn_run.cpp)

static_assert(mods::kPanelScreens.size() == ui::kModPanelScreens.size(), "one name in mod.json for each screen");
static_assert(mods::kMostScripts * scripting::kPanelLimits.instructions <= scripting::kModLimits.instructions_per_turn,
              "all panels beside a screen together do no more work than one script of a mod in a turn");

// "my.mod:map", as the setting names a panel.
std::string name_of(const mods::Mod& mod, std::size_t screen) {
    return std::format("{}:{}", mod.head.id, mods::kPanelScreens.at(screen));
}

// Whether the list, names with blanks between them, has this one.
bool has_name(std::string_view list, std::string_view name) {
    while (!list.empty()) {
        const std::size_t end = std::min(list.find(' '), list.size());
        if (list.substr(0, end) == name) {
            return true;
        }
        list.remove_prefix(std::min(end + 1, list.size()));
    }
    return false;
}

bool script_has_panel(const mods::GameScript& script, std::size_t screen) {
    return script.runs() && !script.mod->window.empty() && script.mod->panels.at(screen);
}

std::string_view code_of(Language language) {
    return language == Language::german ? "de" : "en";
}

}  // namespace

bool panel_switched_on(const Session& session, const mods::Mod& mod, std::size_t screen) {
    return !session.options.mod_panels.empty() && has_name(session.options.mod_panels, name_of(mod, screen));
}

void switch_panel(Session& session, const mods::Mod& mod, std::size_t screen, bool on) {
    constexpr std::size_t kMostRemembered = 100;  // the oldest ones are forgotten
    const std::string name = name_of(mod, screen);
    std::vector<std::string> names;
    std::string_view rest = session.options.mod_panels;
    while (!rest.empty()) {
        const std::size_t end = std::min(rest.find(' '), rest.size());
        if (const std::string_view one = rest.substr(0, end); !one.empty() && one != name) {
            names.emplace_back(one);
        }
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    if (on) {
        names.push_back(name);
    }
    std::string all;
    for (std::size_t i = names.size() - std::min(names.size(), kMostRemembered); i < names.size(); ++i) {
        all += all.empty() ? "" : " ";
        all += names[i];
    }
    OPENMOO2_LOG_INFO("app", "panel {} of a mod is switched {}", log::untrusted(name), on ? "on" : "off");
    session.options.mod_panels = std::move(all);
    if (session.remember_options) {
        session.remember_options(session.options);
    }
}

bool game_has_panels(const Session& session) {
    return mod_windows_open(session) && std::ranges::any_of(*session.mod_scripts, [](const mods::GameScript& s) {
               return s.runs() && !s.mod->window.empty() &&
                      std::ranges::find(s.mod->panels, true) != s.mod->panels.end();
           });
}

bool goals_beside_map(const Session& session) {
    return session.campaign && session.in_game && session.program_is_remake() && session.comforts.campaign_goals &&
           !played_by_seats(session) && !guide_speaks(*session.campaign);
}

// The map of a turn that asks something is the same one to the player: what stands beside it stays, or the map would
// jump aside and back (#2927).
std::string_view PanelsBeside::base_name() const {
    const ui::Screen* const base = stack_.base();
    const std::string_view name = base != nullptr ? base->name() : std::string_view{};
    return name == kTurnMap ? ui::kModPanelScreens.front().screen : name;
}

std::size_t PanelsBeside::beside() const {
    if (session_.campaign) {
        return goals_beside_map(session_) && base_name() == ui::kModPanelScreens.front().screen ? 1 : 0;
    }
    // The two first questions are all that a game without mods or without a panel is asked.
    if (!session_.mod_scripts || session_.options.mod_panels.empty()) {
        return 0;
    }
    const auto screen = ui::mod_panel_screen(base_name());
    // While a turn runs the strip stays, and only its words go: the map beside it does not move.
    const bool has = screen && session_.in_game && session_.program_is_remake() && !played_by_seats(session_) &&
                     std::ranges::any_of(*session_.mod_scripts, [&](const mods::GameScript& s) {
                         return script_has_panel(s, *screen) && panel_switched_on(session_, *s.mod, *screen);
                     });
    return has ? *screen + 1 : 0;
}

// The briefing asks before the map has its first picture, so what the map will look like is worked out.
PanelsBeside::PanelsBeside(Session& session, ui::ScreenStack& stack) : session_(session), stack_(stack) {
    panels_.on_press([this](std::size_t page, std::size_t part) { press(page, part); });
    session_.window_comes = [this] { return window_comes(); };
    session_.goals_in_view = [this] {
        return goals_beside_map(session_) && !panels_.folded() && ui::mod_panel_strip(stage_, factor_) > 0;
    };
}

PanelsBeside::~PanelsBeside() {
    session_.goals_in_view = {};
    session_.window_comes = {};
}

void PanelsBeside::look(render::Size stage, std::int32_t factor) {
    stage_ = stage;
    const std::size_t screen = beside();
    factor_ = std::max(factor, 1);
    const ui::Screen* const map = stack_.base();
    sign_ = map != nullptr && map->name() == "galaxy-map" && mod_acts_by_itself(session_);
    sign_free_ = sign_ && stack_.top() == map;
    if ((screen != 0 || sign_) && session_.assets && session_.assets->pictures_number() != art_of_) {
        art_of_ = session_.assets->pictures_number();
        if (auto art = ui::load_metal_art(*session_.assets)) {
            art_ = *art;
            panels_.set_art(std::move(*art));
        } else {
            OPENMOO2_LOG_ERROR("app", "no panels of mods: {}", art.error());
        }
    }
    const ui::Screen* const base = stack_.base();
    const bool goals = screen != 0 && session_.campaign;
    panels_.set_goals(goals ? campaign_words(session_, "Goals", "Ziele") : std::string{});
    const bool free = screen != 0 && stack_.top() == base && !session_.run.active &&
                      (goals ? !session_.turn : mod_windows_open(session_));
    panels_.look(base_name(), screen != 0, free, stage, factor);
    if (screen == 0) {
        filled_for_.reset();
        game_.reset();
        scripts_.reset();
        campaign_.reset();
    }
}

std::optional<std::uint16_t> PanelsBeside::colony_on_screen() const {
    const auto* const colony = dynamic_cast<const ui::ColonyScreen*>(stack_.base());
    return colony != nullptr ? std::optional{colony->view().colony} : std::nullopt;
}

void PanelsBeside::fill() {
    const ui::Screen* const base = stack_.base();
    if (!panels_.wants_pages() || (base != nullptr && base->name() == kTurnMap && panels_.has_pages())) {
        return;  // while a turn asks its questions the words are those from before it
    }
    const std::size_t screen = beside() - 1;
    const auto colony = colony_on_screen();
    For now{.game = session_.save.get(),
            .scripts = session_.mod_scripts.get(),
            .campaign = session_.campaign.get(),
            .viewer = session_.viewer,
            .language = session_.language,
            .large = session_.campaign && ui::access_look().large_boxes,
            .screen = screen,
            .colony = colony,
            .switched = session_.options.mod_panels,
            .allowed = session_.options.mod_orders,
            .scouts = session_.scouts};
    if (filled_for_ == now && panels_.has_pages()) {
        return;
    }
    filled_for_ = std::move(now);
    game_ = session_.save;
    scripts_ = session_.mod_scripts;
    campaign_ = session_.campaign;
    if (campaign_) {
        ++runs_;
        buttons_.clear();
        panels_.set_pages({goals_beside(session_, *campaign_)}, ++number_);
        return;
    }
    panels_.set_pages(filled(screen, colony), ++number_);
}

// The panels of this screen in the order of the mods, each with its own share of work.
std::vector<ui::ModPage> PanelsBeside::filled(std::size_t screen, std::optional<std::uint16_t> colony) {
    const auto words = [this](std::string_view en, std::string_view de) {
        return std::string{session_.language == Language::german ? de : en};
    };
    std::vector<ui::ModPage> out;
    buttons_.clear();
    work_ = 0;
    WindowKeys keys;  // as long as the facts
    std::optional<mods::WindowFacts> facts;
    for (std::size_t s = 0; s < session_.mod_scripts->size(); ++s) {
        const mods::GameScript& script = (*session_.mod_scripts)[s];
        if (!script_has_panel(script, screen) || !panel_switched_on(session_, *script.mod, screen)) {
            continue;
        }
        ui::ModPage& page = out.emplace_back();
        Buttons& buttons = buttons_.emplace_back(Buttons{.script = s});
        page.may_press = may_order(session_, *script.mod, OrderSwitch::press);
        page.whose = "Mod " + quoted_mod_title(*script.mod, session_.language);
        if (!window_failed(session_, script) && !facts) {
            // The things that orders can name cost some work, so they are there only when one of these mods asks for
            // it.
            const bool orders = std::ranges::any_of(*session_.mod_scripts, [&](const mods::GameScript& one) {
                return script_has_panel(one, screen) && one.mod->wants_orders() &&
                       panel_switched_on(session_, *one.mod, screen);
            });
            auto known = window_facts(session_, colony, orders ? &keys : nullptr);
            if (!known) {
                OPENMOO2_LOG_ERROR("app", "no panel of a mod: {}", known.error());
                page.instead = words("This panel cannot be shown now.", "Diese Tafel lässt sich jetzt nicht zeigen.");
                continue;
            }
            facts = std::move(*known);
        }
        if (!window_failed(session_, script)) {
            ++runs_;
            mods::FilledWindow window = mods::fill_window(*script.mod, script.shown, *facts, code_of(session_.language),
                                                          mods::kPanelScreens.at(screen));
            work_ += window.instructions;
            if (window.fault == scripting::Fault::machine) {
                OPENMOO2_LOG_ERROR("app", "no panel of a mod, this PC cannot run its script: {}", window.detail);
                page.instead =
                    words("This PC cannot show the panel just now.", "Dieser PC kann die Tafel gerade nicht zeigen.");
                continue;
            }
            if (window.fault == scripting::Fault::none) {
                page.parts = drawn_parts(window.parts);
                buttons.parts = std::move(window.parts);
                if (page.parts.empty()) {
                    page.instead = words("The mod shows nothing at the moment.", "Der Mod zeigt im Moment nichts.");
                }
                continue;
            }
            note_window_fault(session_, script, window);
        }
        page.instead = words(
            "There is a mistake in a window of this mod. Its windows stay off until you load the game "
            "again.",
            "In einem Fenster dieses Mods ist ein Fehler. Seine Fenster bleiben aus, bis du das Spiel "
            "neu lädst.");
    }
    return out;
}

bool PanelsBeside::mouse(const ui::InputEvent& event, render::Point stage, render::Point picture) {
    if (stack_.fading()) {  // nothing is clicked now, but a button that is let go is let go
        if (event.type == ui::InputEvent::Type::mouse_up) {
            panels_.press_lost();
        }
        return false;
    }
    if (on_sign(picture) && event.type == ui::InputEvent::Type::mouse_down) {
        if (event.button == ui::MouseButton::left) {
            press_sign();
        }
        return true;
    }
    const bool taken = panels_.mouse(event, stage, picture);
    if (panels_.take_goals_click() && session_.campaign) {  // as the key O
        stack_.request(open_campaign_goals(session_, stack_.top()));
    }
    return taken || (on_sign(picture) && event.type != ui::InputEvent::Type::mouse_up);
}

bool PanelsBeside::window_comes() const {
    const auto* const map = stack_.empty() ? nullptr : dynamic_cast<const ui::GalaxyMapScreen*>(stack_.base());
    return map != nullptr && map->has_start_prompt();
}

// The last look may be older than what lies over the screen now: asked here once more.
void PanelsBeside::press(std::size_t page, std::size_t part) {
    if (page >= buttons_.size() || part >= buttons_[page].parts.size() || stack_.fading() ||
        stack_.top() != stack_.base() || !filled_for_ || filled_for_->game != session_.save.get() ||
        filled_for_->scouts != session_.scouts || window_comes()) {
        return;
    }
    // Colonists in the hand are not put down anywhere yet: nothing changes under them.
    const auto* const colony = dynamic_cast<const ui::ColonyScreen*>(stack_.top());
    const auto* const list = dynamic_cast<const ui::ColoniesListScreen*>(stack_.top());
    if ((colony != nullptr && colony->carrying()) || (list != nullptr && list->state().carried)) {
        return;
    }
    const mods::WindowPart pressed = buttons_[page].parts[part];
    if (pressed.kind == mods::WindowPart::Kind::button) {
        stack_.request(press_in_window(session_, buttons_[page].script, pressed.button, pressed.number));
    }
}

void PanelsBeside::act() {
    // The first question is all that a game without mods is asked.
    if (!session_.mod_scripts || stack_.finished() || stack_.empty() || stack_.fading() ||
        stack_.top() != stack_.base()) {
        return;
    }
    const auto* const map = dynamic_cast<const ui::GalaxyMapScreen*>(stack_.top());
    if (map == nullptr || map->has_start_prompt() || !session_.data_notice.empty() ||
        !session_.run.note_english.empty()) {
        return;
    }
    while (const auto orders = next_orders_with_sign(session_)) {  // each of them settles one script
        if (auto note = orders_note(session_, *orders)) {
            stack_.request(std::move(*note));
            return;  // the next one when this is closed
        }
    }
}

bool PanelsBeside::on_sign(render::Point picture) const noexcept {
    return sign_free_ && ui::kModSign.contains(ui::BoxScale::over(picture_, factor_).to_box(picture));
}

void PanelsBeside::press_sign() {
    if (stack_.top() == stack_.base()) {
        stack_.request(open_game_scripts(session_));
    }
}

std::string PanelsBeside::tooltip(render::Point stage, render::Point picture) const {
    if (on_sign(picture)) {
        return session_.language == Language::german
                   ? "Ein Mod darf von selbst Befehle geben. Klick: die Liste der Mods."
                   : "A mod may give orders by itself. Click: the list of the mods.";
    }
    return panels_.tooltip(stage, picture);
}

void PanelsBeside::draw_over_picture(ui::Surface& picture) {
    picture_ = picture.pixels().size();
    panels_.draw_over_picture(picture);
    if (sign_free_ && art_) {  // on the map alone: nothing of it lies over a window
        ui::draw_mod_sign(picture, factor_, *art_);
    }
}

bool PanelsBeside::next() {
    if (panels_.next()) {
        return true;
    }
    // Under a box, or where a panel is switched on that cannot be seen now, the key does nothing of its own.
    if (stack_.fading() || beside() != 0 || stack_.top() != stack_.base() || !game_has_panels(session_)) {
        return false;
    }
    stack_.request(open_game_scripts(session_));  // none is switched on here: this is where that is done
    return true;
}

}  // namespace openmoo2::app
