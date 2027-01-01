// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's comforts over the game (#161, comforts.hpp): tooltips, extra keys, quick save and load, jumps to what
// waits for orders, the question before a turn with forgotten orders.
#include "openmoo2/app/comforts.hpp"

#include <algorithm>
#include <format>
#include <system_error>
#include <utility>

#include "fleet_handlers.hpp"
#include "game_inputs.hpp"
#include "mod_orders.hpp"
#include "mod_windows.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/encyclopedia.hpp"
#include "openmoo2/app/find_notes.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/replay_screen.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/key_texts.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/sim/star_colonies.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/battle_windows.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/editor_keys.hpp"
#include "openmoo2/ui/encyclopedia_screen.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/key_help_screen.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/message_log_screen.hpp"
#include "openmoo2/ui/mod_page_screen.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "openmoo2/ui/research_help.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
#include "openmoo2/ui/star_system_popup.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/tooltips.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

namespace openmoo2::app {
namespace {

constexpr std::string_view kMapScreen = "galaxy-map";
constexpr int kMostScreens = 8;  // more screens than ever lie over the map: a stop for screens that stay open

// The last screens of a game, which is over by then.
bool ends_a_game(std::string_view screen) noexcept {
    return screen == "score" || screen == "hall-of-fame";
}

// What DEFAULT of the ship design screen does, with the player's own key for the same.
constexpr ui::Bilingual kDefaultHelp{
    "Puts sensible weapons and systems into this ship, as many as fit. Nothing is stored before you press BUILD. As "
    "soon "
    "as the ship has a weapon or a system, this button reads CLEAR and takes them out again.",
    "Gibt diesem Schiff sinnvolle Waffen und Systeme, so viele hineinpassen. Gespeichert wird erst mit BUILD. Sobald "
    "das "
    "Schiff eine Waffe oder ein System hat, heißt dieser Knopf CLEAR und nimmt sie wieder heraus."};
std::string default_tooltip(const ui::ShipDesignScreen& screen, render::Point at, const KeyBindings& keys,
                            Language language) {
    if (!screen.on_default_button(at)) {
        return {};
    }
    const std::string name = key_of_action("design_fill", keys, language);
    return (name.empty() ? std::string{"DEFAULT"} : std::format("DEFAULT ({})", name)) +
           (language == Language::german ? ": sinnvolle Waffen und Systeme für dieses Schiff"
                                         : ": sensible weapons and systems for this ship");
}

}  // namespace

// The next colony that builds nothing after `after`, wrapping around.
std::optional<std::uint16_t> next_idle_colony(const sim::ColoniesListView& view,
                                              std::optional<std::uint16_t> after) noexcept {
    std::optional<std::uint16_t> first;
    for (const sim::ColoniesListRow& row : view.rows) {
        if (row.item != sim::kNoQueueItem || row.autobuild) {
            continue;
        }
        if (!after || row.colony > *after) {
            return row.colony;  // the rows are in slot order
        }
        if (!first) {
            first = row.colony;
        }
    }
    return first;
}

// The next own fleet in orbit, in star order, after the star `after`.
std::optional<std::size_t> next_idle_fleet(const sim::GalaxyView& view, std::uint16_t viewer,
                                           std::optional<std::uint16_t> after) noexcept {
    std::optional<std::size_t> next;
    std::optional<std::size_t> first;
    for (std::size_t i = 0; i < view.fleets.size(); ++i) {
        const sim::FleetSight& f = view.fleets[i];
        if (f.owner != viewer || f.spot != sim::FleetSpot::star_primary || f.star >= view.stars.size()) {
            continue;
        }
        if (!first || f.star < view.fleets[*first].star) {
            first = i;
        }
        if (after && f.star > *after && (!next || f.star < view.fleets[*next].star)) {
            next = i;
        }
    }
    return next ? next : first;
}

// What the turn-end question says; empty when nothing was forgotten.
std::string forgotten_orders(const Session& session) {
    if (!session.save || !session.rules) {
        return {};
    }
    const bool de = session.language == Language::german;
    std::string text;
    if (auto view = save::to_colonies_list_view(*session.save, session.viewer, play_rules(session)->economy,
                                                session.save_name, session_view_options(session))) {
        std::size_t idle = 0;
        std::string first;
        for (const sim::ColoniesListRow& row : view->rows) {
            if (row.item == sim::kNoQueueItem && !row.autobuild) {
                first = idle++ == 0 ? row.planet_name : first;
            }
        }
        if (idle == 1) {
            text = de ? std::format("{} baut nichts.", first) : std::format("{} builds nothing.", first);
        } else if (idle > 1) {
            text =
                de ? std::format("{} Kolonien bauen nichts.", idle) : std::format("{} colonies build nothing.", idle);
        }
    } else {
        OPENMOO2_LOG_WARN("app", "question before the turn: {}", view.error().message);
    }
    if (auto research = save::to_research_state(*session.save);
        research && sim::research_needs_choice(*research, session.viewer)) {
        text += text.empty() ? "" : " ";
        // The names of planets are in the letters of the font already, this sentence is not.
        text +=
            render::utf8_to_font_text(de ? "Es wird nichts erforscht. Wählen kannst du mit dem Mikroskop rechts unten."
                                         : "No research is chosen. Choose it with the microscope at the lower right.");
    }
    if (!text.empty()) {
        text += de ? " Spielzug trotzdem beenden?" : " End the turn anyway?";
    }
    return text;
}

// The question before the turn (comfort setting); empty = end the turn now.
std::optional<ui::Transition> ask_before_turn(Session& session, ui::GalaxyMapScreen& map,
                                              std::function<ui::Transition(ui::GalaxyMapScreen&)> on_yes) {
    if (std::exchange(session.turn_confirmed, false) || !session.comforts.turn_warning || !session.assets) {
        return std::nullopt;
    }
    const std::string text = forgotten_orders(session);
    if (text.empty()) {
        return std::nullopt;
    }
    auto art = ui::load_confirm_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "question before the turn: {}", !art ? art.error() : fonts.error());
        return std::nullopt;
    }
    // The turn replaces the map, so it runs from the map's own tick once the box is gone.
    auto answer = [&session, &map, on_yes = std::move(on_yes)](bool yes) {
        if (yes) {
            map.set_start_prompt([&session, on_yes](ui::GalaxyMapScreen& self) {
                OPENMOO2_LOG_DEBUG("app", "turn confirmed although orders are forgotten");
                if (on_yes) {
                    return on_yes(self);
                }
                session.turn_confirmed = true;
                ui::Transition next = self.press_turn();
                session.turn_confirmed = false;
                return next;
            });
        }
    };
    return ui::Transition::push(std::make_unique<ui::ConfirmBoxScreen>(std::move(*art), *fonts, text, std::move(answer),
                                                                       ui::box_text_base(ui::kQuestionKindBase, 0)));
}

// Parsecs of every star to the nearest own colony.
std::vector<std::int16_t> own_colony_distances(const Session& session) {
    if (!session.save || !session.rules) {
        return {};
    }
    auto view = save::to_colonies_list_view(*session.save, session.viewer, play_rules(session)->economy,
                                            session.save_name, session_view_options(session));
    if (!view) {
        OPENMOO2_LOG_WARN("app", "distances to the own colonies: {}", view.error().message);
        return {};
    }
    std::vector<sim::MapPoint> stars;
    for (const save::Star& star : session.save->stars) {
        stars.push_back({.x = star.x, .y = star.y});
    }
    std::vector<bool> own(stars.size(), false);
    for (const sim::ColoniesListRow& row : view->rows) {
        if (row.star < own.size()) {
            own[row.star] = true;
        }
    }
    return sim::own_colony_parsecs(stars, own);
}

Comforts::Comforts(const Options& options, Session& session, ui::ScreenStack& stack, const ComfortSettings& settings)
    : options_(options), session_(session), stack_(stack), settings_(settings) {
    layer_.set_source([this](render::Point at) { return tooltip(at); });
}

// The colonies list of the current save, computed again when the save changes.
const sim::ColoniesListView* Comforts::colonies() {
    if (!session_.save || !session_.rules) {
        return nullptr;
    }
    if (colonies_of_ != session_.save) {
        colonies_of_ = session_.save;
        colonies_.reset();
        if (auto view = save::to_colonies_list_view(*session_.save, session_.viewer, play_rules(session_)->economy,
                                                    session_.save_name, session_view_options(session_))) {
            colonies_ = std::move(*view);
        } else {
            OPENMOO2_LOG_WARN("app", "figures of the empire: {}", view.error().message);
        }
    }
    return colonies_ ? &*colonies_ : nullptr;
}

// The tooltip of the top screen at a point of the picture; empty = none.
std::string Comforts::tooltip(render::Point at) {
    if (!settings_.comforts.tooltips || stack_.finished() || stack_.empty() || stack_.fading()) {
        return {};
    }
    if (panel_tooltip_) {
        if (auto panel = panel_tooltip_(at)) {
            return std::move(*panel);
        }
    }
    const ui::Screen* top = stack_.top();
    at = top->in_frame(at);  // the pointer is in pixels of the whole picture, a 640x480 screen has its own
    if (const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(top)) {
        if (const auto icon = map->icon_at(at); icon && *icon < map->view().fleets.size()) {
            return ui::fleet_tooltip(map->view().fleets[*icon], session_.viewer, session_.language);
        }
        if (const auto button = map->bar_button_at(at)) {
            return ui::bar_button_tooltip(
                *button, key_of_action(ui::bar_button_action(*button), session_.keys, session_.language),
                session_.language);
        }
        const auto& values = map->view().values;
        return values ? ui::map_panel_tooltip(at, picture_, *values, session_.language, unit_language(session_))
                      : std::string{};
    }
    if (const auto* log = dynamic_cast<const ui::MessageLogScreen*>(top)) {
        return log->tooltip(at);
    }
    if (const auto* page = dynamic_cast<const ui::ModPageScreen*>(top)) {
        return page->tooltip(at);
    }
    if (const auto* book = dynamic_cast<const ui::EncyclopediaScreen*>(top)) {
        if (const auto known = book->mine_rect(); known && known->contains(at)) {
            return ui::book_known_tooltip(book->only_mine(), session_.language);
        }
        const auto picture = book->motion_rect();
        return picture && picture->contains(at) ? ui::book_motion_tooltip(book->moving(), session_.language)
                                                : std::string{};
    }
    if (const auto* info = dynamic_cast<const ui::InfoScreen*>(top)) {
        constexpr auto kCodex = ui::BarButton::codex;
        return info->codex_at(at)
                   ? ui::bar_button_tooltip(
                         kCodex, key_of_action(ui::bar_button_action(kCodex), session_.keys, session_.language),
                         session_.language)
                   : std::string{};
    }
    if (const auto* replay = dynamic_cast<const ReplayScreen*>(top)) {
        return replay->tooltip(at, settings_.keys);
    }
    if (std::string menu = menu_tooltip(*top, at, session_.language); !menu.empty()) {
        return menu;
    }
    if (const auto* start = dynamic_cast<const ui::NewGameOptionsScreen*>(top)) {
        return start->tooltip(at);
    }
    if (const auto* target = dynamic_cast<const ui::TargetDialog*>(top)) {
        return target->tooltip(at);
    }
    if (const auto* colony = dynamic_cast<const ui::ColonyScreen*>(top)) {
        return ui::colony_tooltip(at, colony->view(), session_.language, unit_language(session_), colony->places(),
                                  colony->morale());
    }
    if (const auto* leaders = dynamic_cast<const ui::LeadersScreen*>(top)) {
        return leaders->tooltip(at);
    }
    if (const auto* battle = dynamic_cast<const ui::TacticalScreen*>(top)) {
        return battle->tooltip(at);
    }
    if (const auto* design = dynamic_cast<const ui::ShipDesignScreen*>(top)) {
        return default_tooltip(*design, at, settings_.keys, session_.language);
    }
    if (const auto* list = dynamic_cast<const ui::ColoniesListScreen*>(top)) {
        return ui::colonies_list_tooltip(at, list->state(), list->view(), session_.language, unit_language(session_),
                                         list->layout());
    }
    return {};
}

std::shared_ptr<const render::FontSet> Comforts::fonts() {
    if (!fonts_ && session_.assets) {
        if (auto loaded = session_.assets->fonts()) {
            fonts_ = *loaded;
        }
    }
    return fonts_;
}

std::vector<render::Rect> Comforts::message_places(std::optional<std::size_t> star) const {
    std::vector<render::Rect> out;
    if (const auto* panel = dynamic_cast<const ui::FleetPanel*>(stack_.find("fleet-panel"))) {
        out.push_back(panel->in_picture(panel->layout().box));
    }
    const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(stack_.find(kMapScreen));
    if (star && map != nullptr && map->art() != nullptr && *star < map->view().stars.size()) {
        const sim::StarSight& s = map->view().stars[*star];
        const render::Point c = map->viewport().to_screen(s.x, s.y);
        constexpr std::int32_t kWide = 40, kAbove = 14, kBelow = 28;  // the star and its name
        out.push_back({c.x - kWide, c.y - kAbove, 2 * kWide, kAbove + kBelow});
    }
    return out;
}

void Comforts::message(std::string_view what, std::string_view english, std::string_view german,
                       std::optional<std::size_t> star) {
    const std::string_view text = session_.language == Language::german ? german : english;
    // The text may name a star or a leader: the log gets the kind and the length only (#517).
    OPENMOO2_LOG_INFO("app", "comforts: message shown: {} ({} bytes)", what, text.size());
    layer_.set_fonts(fonts());
    layer_.message(std::string{text}, message_places(star));
}

void Comforts::show_kept_picture() {
    if (!kept_picture_ || stack_.empty() || stack_.fading() || ui::is_film(stack_.top()->name())) {
        return;
    }
    // Between two films of a turn the map, or the screen that works the turn out, stands for a moment.
    if (const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(stack_.top());
        stack_.top()->only_works() || (map != nullptr && map->has_start_prompt())) {
        return;
    }
    const KeptPicture kept = *std::exchange(kept_picture_, std::nullopt);
    tell_window_picture(kept.file, kept.in_pictures);
}

void Comforts::tell_window_picture(const std::filesystem::path& file, bool in_pictures) {
    if (!stack_.empty() && ui::is_film(stack_.top()->name())) {
        kept_picture_ = KeptPicture{.file = file, .in_pictures = in_pictures};
        return;
    }
    kept_picture_.reset();  // the newer one counts
    if (file.empty()) {
        message("picture of the window not saved", "The picture could not be saved.",
                "Das Bild konnte nicht gespeichert werden.");
        return;
    }
    const std::string name = content::to_utf8(file.filename());
    const std::string folder = content::to_utf8(file.parent_path());
    message("picture of the window saved",
            in_pictures ? std::format("Picture saved:\n{}\nin the folder OpenMOO2 of your pictures", name)
                        : std::format("Picture saved:\n{}\nin the folder {}", name, folder),
            in_pictures ? std::format("Bild gespeichert:\n{}\nim Ordner OpenMOO2 deiner Bilder", name)
                        : std::format("Bild gespeichert:\n{}\nim Ordner {}", name, folder));
}

// A key or click during a run of turns stops it.
bool Comforts::interrupt_run(const ui::InputEvent& press) {
    if (!session_.run.active || stack_.empty() || stack_.finished()) {
        return false;
    }
    const ui::Screen& top = *stack_.top();
    if (!stack_.fading() && top.name() != kMapScreen && !top.only_works()) {
        if (top.name() != "run-turns" || press.type != ui::InputEvent::Type::key_down) {
            return false;  // a question takes its own input, and clicks reach the box by themselves
        }
        stack_.handle(press);  // the box stops the run, but for an Enter that comes too soon (#2600)
        return true;
    }
    stop_run(session_, "a key or a click", "Run stopped.", "Durchlauf angehalten.");
    return true;
}

// An order that a key gives here is a step of its own, also when the next input follows before the next tick (#2257).
bool Comforts::key(const ui::InputEvent& event) {
    const bool used = take_key(event);
    if (used) {
        session_.undo.observe(session_);
    }
    return used;
}

// The extra keys; true = used up here.
bool Comforts::take_key(const ui::InputEvent& event) {
    layer_.dismiss();
    since_input_ = 0;
    if (event.type == ui::InputEvent::Type::key_down && interrupt_run(event)) {
        return true;
    }
    if (stack_.finished() || stack_.fading()) {
        return false;
    }
    // A letter of the map over one of its boxes counts as on the map; the box closes first, as with F2.
    const ui::Screen* const under = stack_.under();
    const bool over_box = event.of_map && ui::is_map_box(stack_.top()->name()) && under != nullptr &&
                          under->name() == kMapScreen && session_.program_is_remake();
    const std::string_view screen = over_box ? kMapScreen : stack_.top()->name();
    // The goals of a campaign (#620); in every other game the key stays free.
    const bool goals = session_.campaign && event.type == ui::InputEvent::Type::key_down &&
                       event.key == ui::Key::character && event.character == 'o' && screen == kMapScreen;
    const auto action = ui::comfort_action(screen, event, settings_.comforts);
    if (!goals && !action) {
        return false;
    }
    // The pages of the mods open from the map alone: a box stays open, and a game without scripts leaves the key free.
    if (action == ui::ComfortAction::mod_pages && (over_box || !has_mod_windows(session_))) {
        return false;
    }
    if (action == ui::ComfortAction::mod_panels) {
        return !over_box && next_panel_ && next_panel_();  // as the pages: a box stays open
    }
    if (over_box && back_to_map() == nullptr) {
        return true;  // the box wants something first
    }
    if (goals) {
        stack_.request(open_campaign_goals(session_, stack_.top()));
        return true;
    }
    if (*action == ui::ComfortAction::design_fill) {
        return press_fill_ship();
    }
    if (*action == ui::ComfortAction::fill_designs) {
        auto* build = dynamic_cast<ui::BuildScreen*>(stack_.top());
        return build != nullptr && build->press_fill();
    }
    if (*action == ui::ComfortAction::quick_save && !session_.in_game && !ends_a_game(stack_.top()->name())) {
        return false;  // no game yet: the screens before one keep the key
    }
    OPENMOO2_LOG_DEBUG("app", "comforts: action {} on screen '{}'", static_cast<int>(*action), stack_.top()->name());
    run(*action);
    return true;
}

// Mouse events: tooltips; true = not for the screens.
bool Comforts::mouse(const ui::InputEvent& event) {
    if (event.type == ui::InputEvent::Type::mouse_move) {
        if (settings_.comforts.tooltips) {
            layer_.set_fonts(fonts());
            layer_.pointer(event.pos);
        }
        return false;
    }
    since_input_ = 0;
    if (event.type != ui::InputEvent::Type::mouse_up) {
        layer_.dismiss();  // not on the release: it may belong to the click that brought the message
    }
    if (event.type == ui::InputEvent::Type::mouse_down && interrupt_run(event)) {
        return true;
    }
    return event.type == ui::InputEvent::Type::mouse_wheel && !settings_.comforts.wheel_lists && !stack_.empty() &&
           ui::is_wheel_list(stack_.top()->name());
}

void Comforts::picture_moved(std::optional<render::Point> at) {
    layer_.picture_moved(settings_.comforts.tooltips ? at : std::nullopt);
}

// What each extra key does.
void Comforts::run(ui::ComfortAction action) {
    stack_.asked_on_map();
    switch (action) {
        case ui::ComfortAction::help:
            open_help();
            return;
        case ui::ComfortAction::end_turn:
            if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack_.top())) {
                if (!stack_.turn_rests()) {
                    stack_.request(map->press_turn());
                }
            }
            return;
        case ui::ComfortAction::quick_save:
            quick_save();
            return;
        case ui::ComfortAction::quick_load:
            ask_quick_load();
            return;
        case ui::ComfortAction::next_colony:
            jump_to_colony();
            return;
        case ui::ComfortAction::next_fleet:
            jump_to_fleet();
            return;
        case ui::ComfortAction::message_log:
            if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack_.top())) {
                stack_.request(open_message_log(session_, *map));
            }
            return;
        case ui::ComfortAction::find:
            if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack_.top())) {
                stack_.request(open_find(session_, *map));
            }
            return;
        case ui::ComfortAction::notes:
            if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack_.top())) {
                stack_.request(open_notes(session_, *map));
            }
            return;
        case ui::ComfortAction::star_note:
            if (auto* popup = dynamic_cast<ui::StarSystemPopup*>(stack_.top())) {
                stack_.request(popup->open_footer());
            }
            return;
        case ui::ComfortAction::run_turns:
            if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack_.top())) {
                stack_.request(start_run(session_, *map));
            }
            return;
        case ui::ComfortAction::build_lists:
            stack_.request(open_build_lists(
                session_, *stack_.top(),
                [this](const std::string& en, const std::string& de) { message("build lists", en, de); }));
            return;
        case ui::ComfortAction::replay:
            stack_.request(open_replay(session_));
            return;
        case ui::ComfortAction::undo:
            take_back_order();
            return;
        case ui::ComfortAction::mark_all:
            mark_ships(ui::FleetMark::all);
            return;
        case ui::ComfortAction::mark_none:
            mark_ships(ui::FleetMark::none);
            return;
        case ui::ComfortAction::mark_armed:
            mark_ships(ui::FleetMark::armed);
            return;
        case ui::ComfortAction::mark_class:
            mark_ships(ui::FleetMark::one_class);
            return;
        case ui::ComfortAction::explore:
            toggle_exploring();
            return;
        case ui::ComfortAction::same_destination:
            send_to_last_destination();
            return;
        case ui::ComfortAction::encyclopedia:
            open_book();
            return;
        case ui::ComfortAction::battle_wait_all:
            all_ships_wait();
            return;
        case ui::ComfortAction::mod_pages:
            stack_.request(open_mod_windows(session_));
            return;
        case ui::ComfortAction::mod_panels:
            return;  // key() has done it
        case ui::ComfortAction::next_track:
            if (next_track_) {
                next_track_();
            }
            return;
        case ui::ComfortAction::battle_tab_own:
        case ui::ComfortAction::battle_tab_target:
            if (auto* battle = dynamic_cast<ui::TacticalScreen*>(stack_.top())) {
                battle->open_next_tab(action == ui::ComfortAction::battle_tab_own);
            }
            return;
        default:
            open(action);
            return;
    }
}

// All own ships of the battle wait; says so when there is nobody to wait for.
void Comforts::all_ships_wait() {
    auto* battle = dynamic_cast<ui::TacticalScreen*>(stack_.top());
    if (battle == nullptr || battle->let_all_wait() != ui::TacticalScreen::WaitAll::nobody) {
        return;
    }
    if (battle->run()->state.initiative == 0) {
        message("nobody to wait for", "Waiting only helps with ship initiative",
                "Warten hilft nur mit Schiffsinitiative");
    } else {
        message("nobody to wait for", "Every enemy ship has acted already", "Alle Gegner waren schon dran");
    }
}

// The page of the help box that is open, which gives way to it; else the first page over the shown screen.
void Comforts::open_book() {
    std::size_t record = 0;
    const auto* box = dynamic_cast<const ui::HelpWindow*>(stack_.top());
    const auto* research = dynamic_cast<const ui::ResearchHelpBox*>(stack_.top());
    if (box != nullptr) {
        record = box->record();
    } else if (research != nullptr) {
        record = research->app();
    }
    auto screen = open_encyclopedia(session_, static_cast<std::uint16_t>(record));
    if (!screen) {
        (void)cannot_open(session_, screen.error());
        return;
    }
    // The boxes with texts of our own (settings, rules) have no page, but give way too.
    const bool over_box = research != nullptr || (stack_.top() != nullptr && stack_.top()->name() == "help-box");
    stack_.request(over_box ? ui::Transition::replace(std::move(*screen)) : ui::Transition::push(std::move(*screen)));
}

// The list of the extra keys.
void Comforts::open_help() {
    auto art = session_.assets ? ui::load_notice_box_art(*session_.assets)
                               : Unexpected<std::string>{std::string{"no data folder is open"}};
    if (!art || !fonts()) {
        OPENMOO2_LOG_INFO("app", "list of keys not opened: {}", art ? "no fonts" : art.error());
        return;
    }
    if (const auto own = ui::editor_keys_of(*stack_.top()); !own.empty()) {  // the map's keys do nothing there (#2446)
        stack_.push(std::make_unique<ui::KeyHelpScreen>(std::move(*art), fonts(),
                                                        std::vector<ui::KeyHelp>(own.begin(), own.end()),
                                                        session_.language, settings_.keys));
        return;
    }
    // The keys and the mouse for a battle's tiles only where a battle has room for them (#891).
    ComfortFeatures on = settings_.comforts;
    const std::int32_t width = std::min(stack_.canvas().w, ui::kTacticalLargestCanvas.w);
    on.battle_tiles = !ui::battle_tiles_for(width, on).tiles.empty();
    stack_.push(std::make_unique<ui::KeyHelpScreen>(std::move(*art), fonts(), on, session_.language, settings_.keys,
                                                    session_.campaign != nullptr, has_mod_windows(session_)));
}

// Closes the main screens with Escape until the galaxy map is on top; nullptr when one stays open.
ui::Screen* Comforts::back_to_map() {
    ui::InputEvent escape;
    escape.key = ui::Key::escape;
    const auto carries = [this] {
        const auto* colony = dynamic_cast<const ui::ColonyScreen*>(stack_.top());
        const auto* list = dynamic_cast<const ui::ColoniesListScreen*>(stack_.top());
        const auto* races = dynamic_cast<const ui::RacesScreen*>(stack_.top());
        return (colony != nullptr && colony->carrying()) || (list != nullptr && list->state().carried) ||
               (races != nullptr && races->carrying());
    };
    for (int n = 0; n < kMostScreens && !stack_.finished(); ++n) {
        ui::Screen* top = stack_.top();
        if (top->name() == kMapScreen) {
            return top;
        }
        const std::size_t depth = stack_.size();
        if (!ui::is_main_screen(top->name()) || depth < 2) {
            return nullptr;
        }
        const bool carried = carries();
        stack_.handle(escape);
        if (stack_.size() >= depth) {
            if (carried && !carries()) {
                continue;  // colonists or spies are back where they were, the next Escape leaves
            }
            return nullptr;  // the screen wants something first (a question)
        }
    }
    return nullptr;
}

// Goes to another main screen from any of them.
void Comforts::open(ui::ComfortAction action) {
    if (stack_.top()->name() == ui::screen_of(action) || back_to_map() == nullptr) {
        return;
    }
    auto screen = [&]() -> Expected<std::unique_ptr<ui::Screen>, std::string> {
        switch (action) {
            case ui::ComfortAction::colonies:
                return open_colonies_list(session_);
            case ui::ComfortAction::planets:
                return open_planets_list(session_);
            case ui::ComfortAction::fleets:
                return open_fleets_screen(session_);
            case ui::ComfortAction::leaders:
                return open_leaders_screen(session_);
            case ui::ComfortAction::races:
                return open_diplomacy_screen(session_);
            case ui::ComfortAction::info:
                return open_info_screen(session_);
            case ui::ComfortAction::research:
                return open_research_screen(session_);
            default:
                return Unexpected<std::string>{std::string{"no screen for this key"}};
        }
    }();
    if (!screen) {
        (void)cannot_open(session_, screen.error());
        return;
    }
    stack_.push(std::move(*screen));
}

// The question of F9, the page LOAD of the Remake or the load list of Classic's GAME menu, also with something over
// them: all of them tell what the file of the quick save held when they opened.
bool Comforts::chooses_a_save() const {
    const auto* menu = dynamic_cast<const ui::GameMenuScreen*>(stack_.find("game-menu"));
    return !load_question_.expired() || !load_now_.empty() || stack_.has("load-list") ||
           (menu != nullptr && menu->state().page == ui::GameMenuPage::load);
}

// Saves what closing the window here would save (write_auto_save), into a file of its own; or says why not.
void Comforts::quick_save() {
    if (session_.door) {
        const std::string why = saved_elsewhere_text(session_);  // in the session's language already
        message("the game is at another computer", why, why);
        return;
    }
    if (!session_.in_game) {
        message("no game to save", "There is no game to save", "Es gibt kein Spiel, das man speichern kann");
        return;
    }
    if (chooses_a_save()) {
        message("a save is being chosen", "Not while you choose what to load",
                "Nicht, solange du auswählst, was geladen wird");
        return;
    }
    if (!session_.rules_window.expired()) {
        // Saved now, the game would never ask for its rules again (#1216).
        message("the rules are being chosen", "Choose the rules of this game first",
                "Wähle zuerst die Regeln für dieses Spiel");
        return;
    }
    if (session_.turn && !session_.turn->kept && !session_.comforts.save_in_battle) {
        // The file would hold the game before the turn, which is not what the player sees.
        message("saving inside a turn is off", "Saving inside a turn is switched off",
                "Speichern mitten im Spielzug ist ausgeschaltet");
        return;
    }
    if (campaign_forbids_saving(session_)) {
        const std::string why = campaign_saving_text(session_);  // in the session's language already
        message("the campaign allows no save", why, why);
        return;
    }
    const std::filesystem::path path = quick_save_path(options_, session_);
    if (path.empty()) {
        message("no folder for quick saves", "No folder for quick saves (--save-dir)",
                "Kein Ordner zum Schnellspeichern (--save-dir)");
        OPENMOO2_LOG_DEBUG("app", "quick save refused: no folder");
        return;
    }
    if (const std::string error = write_quick_save(session_, path); !error.empty()) {
        OPENMOO2_LOG_WARN("app", "quick save: {}", error);
        const std::string words = file_not_saved_text(session_, path);
        message("quick save failed", words, words);
        return;
    }
    OPENMOO2_LOG_INFO("app", "quick save written to {}", log::path_str(path));
    message("game saved", "Game saved", "Spiel gespeichert");
}

// The question with the date as the map writes it (#873).
std::string quick_load_question(const Session& session, std::int64_t stardate_x10, bool running, int shift) {
    const std::string date = stardate_text(session, stardate_x10, shift);
    if (session.language == Language::german) {
        return std::format("Schnellspeicherstand von {} laden?{}", date,
                           running ? " Was seitdem geschah, geht verloren." : "");
    }
    return std::format("Load the quick save of {}?{}", date, running ? " Everything since then is lost." : "");
}

// Loads the quick save after a question; the load itself runs in the next tick().
void Comforts::ask_quick_load() {
    const std::filesystem::path path = quick_save_path(options_, session_);
    std::error_code ec;
    if (path.empty() || !std::filesystem::exists(path, ec)) {
        message("no quick save", "There is no quick save yet", "Es gibt noch keinen Schnellspeicherstand");
        return;
    }
    // Read it now: the question names its date, and an unusable file never costs the running game.
    auto loaded = save::load_save_patiently(path);
    auto state = loaded ? save::to_game_state(loaded->save, content::to_utf8(path))
                        : Expected<sim::GameState, save::SaveError>{Unexpected<save::SaveError>{loaded.error()}};
    auto art = session_.assets ? ui::load_confirm_box_art(*session_.assets)
                               : Unexpected<std::string>{std::string{"no data folder is open"}};
    if (!state || !art || !fonts()) {
        OPENMOO2_LOG_WARN("app", "quick load: {}", !state ? state.error().message : !art ? art.error() : "no fonts");
        const std::string told = loaded ? std::string{} : refused_load_text(session_, path, loaded.error().code);
        const std::string words = !told.empty() ? told : !state ? damaged_save_text(session_, path) : std::string{};
        message("quick save not readable",
                !words.empty() ? words : "The quick save cannot be loaded (see the log file)",
                !words.empty() ? words : "Der Schnellspeicherstand lässt sich nicht laden (siehe Logdatei)");
        return;
    }
    const bool running = session_.save != nullptr && stack_.top()->name() != "main-menu";
    const std::string text = quick_load_question(session_, state->stardate_x10, running,
                                                 shift_of_save(loaded->sidecar ? &*loaded->sidecar : nullptr));
    const auto standing = std::make_shared<int>(0);  // lives as long as the question
    load_question_ = standing;
    auto question = std::make_unique<ui::ConfirmBoxScreen>(
        std::move(*art), fonts(), render::utf8_to_font_text(text),
        [this, path, standing](bool yes) {
            OPENMOO2_LOG_DEBUG("app", "quick load of {}: yes={}", log::path_str(path), yes);
            if (yes) {
                load_now_ = path;
            }
        },
        ui::box_text_base(ui::kQuestionKindBase, 0));
    question->set_beside_game();
    if (ui::is_battle_screen(stack_.top()->name())) {
        question->set_weighs();  // Enter fires there, and the battle would be lost
    }
    stack_.push(std::move(question));
}

// Ctrl+Z: takes the last order back where that is safe.
void Comforts::take_back_order() {
    const ui::Screen* top = stack_.top();
    // Colonists in the hand are not put down anywhere yet: nothing changes under them.
    if (const auto* colony = dynamic_cast<const ui::ColonyScreen*>(top); colony != nullptr && colony->carrying()) {
        return;
    }
    if (const auto* list = dynamic_cast<const ui::ColoniesListScreen*>(top); list != nullptr && list->state().carried) {
        return;
    }
    // The fleet panel and the officers' screen show things as they were: they close, the other screens build their
    // views again.
    if ((top->name() == "fleet-panel" || top->name() == "leaders") && back_to_map() == nullptr) {
        return;
    }
    const bool german = session_.language == Language::german;
    if (const auto what = session_.undo.take_back(session_)) {
        OPENMOO2_LOG_INFO("app", "order taken back ({})", undo_what_text(*what, false));
        if (*what == UndoWhat::script) {
            log_orders_taken_back(session_);
        }
        const std::string_view thing = undo_what_text(*what, german);
        message("order taken back", std::format("Taken back: {}", undo_what_text(*what, false)),
                std::format("Zurückgenommen: {}", german ? thing : undo_what_text(*what, true)));
        return;
    }
    OPENMOO2_LOG_DEBUG("app", "nothing to take back: {}", undo_end_text(session_.undo.end(), false));
    message("nothing to take back", undo_end_text(session_.undo.end(), false),
            undo_end_text(session_.undo.end(), true));
}

// The build screen of the next idle colony.
void Comforts::jump_to_colony() {
    look_who_plays();
    if (!session_.save || !session_.rules) {
        return;
    }
    const sim::ColoniesListView* view = colonies();
    if (view == nullptr) {
        return;
    }
    const auto colony = next_idle_colony(*view, last_colony_);
    if (!colony) {
        // Nothing to go to: the quiet click of the original's fields answers the key, no box (#1895).
        OPENMOO2_LOG_DEBUG("app", "next idle colony: none, every colony builds something");
        session_.pending_effects.push_back({audio::Effect::click});
        return;
    }
    last_colony_ = colony;
    // The build screen itself, not the colony screen below it: leaving that one fills an empty list.
    auto screen = open_build_screen(session_, *colony);
    if (!screen) {
        (void)cannot_open(session_, screen.error());
        return;
    }
    stack_.push(std::move(*screen));
}

// The panel of the next fleet in orbit.
void Comforts::jump_to_fleet() {
    look_who_plays();
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(back_to_map());
    if (map == nullptr) {
        return;
    }
    const auto icon = next_idle_fleet(map->view(), session_.viewer, last_fleet_star_);
    if (!icon) {
        message("no fleet waits", "No fleet waits for an order", "Keine Flotte wartet auf einen Befehl");
        return;
    }
    last_fleet_star_ = map->view().fleets[*icon].star;
    stack_.request(map->open_fleet(*icon));
}

// Colony marks at the stars of the map (overlays).
void Comforts::refresh_star_marks() {
    const bool wanted = settings_.overlays.colony_state || settings_.overlays.production;
    // Also below a page of the settings, which shows its changes on the map at once (#1586). Not below other windows:
    // while a turn is told the map still shows the game before it.
    ui::Screen* const top = wanted && !stack_.empty() ? stack_.top() : nullptr;
    auto* map =
        dynamic_cast<ui::GalaxyMapScreen*>(top != nullptr && top->name() == "settings" ? stack_.find(kMapScreen) : top);
    // The map itself knows whether it was told: a new one can lie where the last one was.
    if (map == nullptr || (map->has_star_colonies() && marked_save_ == session_.save)) {
        return;
    }
    marked_save_ = session_.save;
    const auto* view = colonies();
    map->set_star_colonies(view != nullptr ? sim::star_colonies(*view, map->view().stars.size())
                                           : std::vector<sim::StarColonies>{});
}

std::string Comforts::key_line(std::string_view action, std::string_view english, std::string_view german) const {
    const std::string name = key_of_action(action, settings_.keys, session_.language);
    return name.empty() ? name : std::format("{}: {}", name, session_.language == Language::german ? german : english);
}

void Comforts::look(bool shift, bool guided) {
    guided_ = guided;
    if (stack_.empty() || stack_.finished()) {
        return;
    }
    const ComfortFeatures& on = settings_.comforts;
    const bool held = shift && !guided && !stack_.fading();
    ui::Screen* const top = stack_.top();
    if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack_.find(kMapScreen))) {
        const bool runs = held && map == top && on.run_turns && !session_.run.active;
        if (runs != map->shows_run()) {
            map->set_run(runs ? ui::GalaxyMapScreen::TurnHandler{[this, map] { return start_run(session_, *map); }}
                              : ui::GalaxyMapScreen::TurnHandler{});
        }
    }
    if (auto* battle = dynamic_cast<ui::TacticalScreen*>(stack_.find("tactical"))) {
        const bool named = on.battle_wait_all && battle->run() != nullptr && battle->run()->state.initiative != 0;
        battle->set_wait_line(named ? key_line("battle_wait_all", "all ships wait", "alle Schiffe warten")
                                    : std::string{});
    }
    // The filling of ships: as long as the switch is on, whatever screen was opened before.
    const bool fill = on.design_fill && session_.program_is_remake();
    if (auto* design = dynamic_cast<ui::ShipDesignScreen*>(stack_.find("ship-design"));
        design != nullptr && design->builds() && design->fills() != fill) {
        design->set_fill(fill ? ui::ShipDesignScreen::Fill{[this](sim::DesignEditor& ship) { fill_ship(ship); }}
                              : ui::ShipDesignScreen::Fill{});
        design->set_default_help([this]() -> ui::Transition {
            auto metal = ui::load_metal_art(*session_.assets);
            if (!metal) {
                OPENMOO2_LOG_WARN("app", "help of DEFAULT: {}", metal.error());
                return ui::Transition::stay();
            }
            return ui::Transition::push(std::make_unique<ui::HelpBoxScreen>(
                (*metal)->help, "DEFAULT", std::string{kDefaultHelp.in(session_.language)}));
        });
    }
    if (auto* build = dynamic_cast<ui::BuildScreen*>(stack_.find("build"))) {
        if (build->fills() != fill) {
            build->set_fill(fill ? std::function<void()>{[this] { fill_designs(); }} : std::function<void()>{});
        }
        std::string line = key_line("fill_designs", "fill free designs", "freie Entwürfe füllen");
        if (line.empty()) {  // no key: the button is still there
            line = session_.language == Language::german ? "Umschalt + Klick: freie Entwürfe füllen"
                                                         : "Shift + click: fill free designs";
        }
        build->offer_fill(held && build == top, std::move(line));
    }
}

// Once, when the player lets a third ship of a battle wait alone: there is a key for all of them. Any key or click
// closes the window, so it comes only when the player has paused: the next WAIT would take it away unread.
void Comforts::show_tip() {
    constexpr int kSingleWaits = 3;
    constexpr int kPause = 45;  // three quarters of a second
    const ComfortFeatures& on = settings_.comforts;
    if (guided_ || since_input_ < kPause || !on.tips || !on.battle_wait_all || settings_.tip_wait_all_told ||
        !session_.assets || stack_.empty() || stack_.finished() || stack_.fading()) {
        return;
    }
    const auto* battle = dynamic_cast<const ui::TacticalScreen*>(stack_.top());
    if (battle == nullptr || battle->single_waits() < kSingleWaits || !battle->waiting() || battle->options().shown() ||
        battle->run()->state.initiative == 0) {
        return;
    }
    const std::string name = key_of_action("battle_wait_all", settings_.keys, session_.language);
    if (name.empty()) {
        return;
    }
    const std::string text =
        session_.language == Language::german
            ? std::format("Tipp: {} lässt alle deine Schiffe auf einmal warten, bis die Gegner dran waren.", name)
            : std::format("Tip: {} lets all your ships wait at once, until the enemy's have acted.", name);
    auto box = note_box(session_, render::utf8_to_font_text(text));
    if (!box.next) {
        return;
    }
    OPENMOO2_LOG_DEBUG("app", "tip about the key for all ships of a battle");
    stack_.push(std::move(box.next));
    if (tip_told_) {
        tip_told_();
    }
}

void Comforts::look_who_plays() {
    const std::optional<std::uint16_t> here = human_at_computer(session_);
    const bool other_human = std::exchange(seat_, here) != here;  // at the same computer, or nobody
    const bool other_game = game_ != session_.own_files;
    game_ = session_.own_files;
    if (other_human || other_game) {
        last_colony_.reset();
        last_fleet_star_.reset();
    }
}

void Comforts::tick() {
    look_who_plays();
    refresh_star_marks();
    show_run_note();
    show_kept_picture();
    ++since_input_;
    show_tip();
    if (const ui::Screen* top = stack_.finished() || stack_.empty() ? nullptr : stack_.top(); top != last_top_) {
        last_top_ = top;
        layer_.hide_tooltip();
        look_at_design(top);
    }
    layer_.tick();
    if (!load_now_.empty()) {
        const std::filesystem::path path = std::exchange(load_now_, {});
        const std::string answers = session_.own_files->declined;  // of a Continue just before; they still count
        auto map = load_into_session(options_, session_, path);
        if (!map) {
            OPENMOO2_LOG_WARN("app", "quick load: {}", map.error());
            message("quick load failed", map.error(), map.error());  // the player's language already
            return;
        }
        OPENMOO2_LOG_INFO("app", "quick load of {} done", log::path_str(path));
        if (session_.program_is_remake()) {
            session_.own_files->declined = add_answers(answers, seen_by_loading(session_, path));
        }
        stack_.reset(std::move(*map));
        message("game loaded", "Game loaded", "Spiel geladen");
    }
}

// Why the run of turns ended (#294), on the map only: while a window, the council or a battle is in front, or the next
// window of the turn waits, the note waits too, so it covers nothing (#523).
void Comforts::show_run_note() {
    RunState& run = session_.run;
    if (run.note_english.empty() || stack_.finished() || stack_.empty()) {
        return;
    }
    if (stack_.top()->name() != "main-menu") {  // the game is left: nothing to say any more
        const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(stack_.top());
        if (map == nullptr || map->has_start_prompt() || stack_.fading()) {
            return;
        }
        message("why the run of turns ended", run.note_english, run.note_german);
        if (run.call_owed) {  // a key, a click or a question ended it: one call, as when it ends by itself (#2832)
            session_.pending_effects.push_back({.effect = audio::Effect::new_turn});
        }
    }
    run.call_owed = false;
    run.note_english.clear();
    run.note_german.clear();
}

void Comforts::draw(ui::Surface& surface, std::int32_t arrow_rows) {
    picture_ = surface.pixels().size();
    layer_.draw(surface, stack_.box_scale(), ui::pointer_gap(settings_.pointer_size, arrow_rows));
}

}  // namespace openmoo2::app
