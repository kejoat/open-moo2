// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/tutorial_guide.hpp"

#include <format>
#include <utility>

#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/races_screen.hpp"

namespace openmoo2::app {
namespace {

constexpr std::string_view kMainMenu = "main-menu";

// FNV-1a: only to see whether something changed.
void mix(std::uint64_t& hash, std::uint64_t value) noexcept {
    hash = (hash ^ value) * 1099511628211ULL;
}

// A frame around a point of the map, when it lies in the map window.
std::optional<render::Rect> around(const ui::GalaxyMapScreen& map, render::Point at, render::Rect box) {
    const render::ClipRect area = map.map_area();
    if (at.x < area.x1 || at.x > area.x2 || at.y < area.y1 || at.y > area.y2) {
        return std::nullopt;
    }
    return box;
}

}  // namespace

// Whether a plain start may ask about the tutorial (Remake only).
bool tutorial_may_offer(const Options& o, bool classic) noexcept {
    if (o.tutorial_offer) {
        return !classic;  // a test asks for it (--tutorial-offer)
    }
    return !classic && !o.headless && o.frames == 0 && o.input_script.empty() && o.snap_at.empty() && o.snap.empty() &&
           o.window_shot.empty() && o.load.empty() && o.tactical.empty() && !o.settings_screen;
}

// What the tutorial's steps look at, read from the game.
TutorialFacts tutorial_facts(const Session& session) {
    TutorialFacts facts;
    if (!session.in_game || !session.save || !session.rules) {
        return facts;
    }
    const auto colonies = save::to_colonies_list_view(*session.save, session.viewer, session.rules->economy);
    const auto state = save::to_game_state(*session.save, session.save_name);
    const auto research = save::to_research_state(*session.save);
    const auto view = session_galaxy_view(session);
    if (!colonies || !state || !research || !view || session.viewer >= state->empires.size()) {
        OPENMOO2_LOG_DEBUG("app", "tutorial: the game cannot be read");
        return facts;
    }
    facts.in_game = true;
    facts.viewer = session.viewer;
    facts.stardate = view->stardate_x10;
    facts.research_chosen = !sim::research_needs_choice(*research, session.viewer);
    facts.first_items = 14695981039346656037ULL;
    for (const sim::ColoniesListRow& row : colonies->rows) {
        ++facts.colonies;
        facts.any_item = facts.any_item || row.item != sim::kNoQueueItem;
        mix(facts.first_items, row.colony);
        mix(facts.first_items, static_cast<std::uint16_t>(row.item));
        for (const char c : row.item_label) {
            mix(facts.first_items, static_cast<unsigned char>(c));
        }
        for (const sim::PopSight& pop : row.view.pops) {
            const std::size_t job = pop.job;
            if (job < facts.jobs.size()) {
                ++facts.jobs.at(job);
            }
        }
    }
    for (const sim::FleetSight& fleet : view->fleets) {
        if (fleet.owner == session.viewer && (fleet.order_eta >= 0 || fleet.route_to != sim::kNoStar)) {
            ++facts.fleets_under_way;
        }
    }
    const auto others = static_cast<unsigned>(state->empires[session.viewer].known) & ~(1U << session.viewer);
    facts.knows_empire = others != 0;
    return facts;
}

TutorialGuide::TutorialGuide(Session& session, ui::ScreenStack& stack, const ComfortSettings& settings,
                             const ComfortSettings& stored, bool may_offer, Keep keep)
    : session_(session),
      stack_(stack),
      settings_(settings),
      stored_(stored),
      may_offer_(may_offer),
      keep_(std::move(keep)),
      run_(stored.tutorial_step),
      on_(settings.comforts.tutorial) {}

// Whether the one-time offer is due.
bool TutorialGuide::offering() const noexcept {
    return may_offer_ && !stored_.tutorial_offered && !settings_.comforts.tutorial;
}

// The facts, read again when the game, viewer or screen state changes.
const TutorialFacts& TutorialGuide::facts() {
    if (facts_of_ != session_.save || facts_viewer_ != session_.viewer || facts_in_game_ != session_.in_game) {
        facts_of_ = session_.save;
        facts_viewer_ = session_.viewer;
        facts_in_game_ = session_.in_game;
        facts_ = tutorial_facts(session_);
        home_star_ = 0;
        if (facts_.in_game) {
            const auto colonies = save::to_colonies_list_view(*session_.save, session_.viewer, session_.rules->economy);
            if (colonies && !colonies->rows.empty()) {
                home_star_ = colonies->rows.front().star;
            }
        }
    }
    return facts_;
}

// Follows the settings switch and moves on to the next step when the screens show it was done.
void TutorialGuide::tick() {
    // The settings screen hands back the values it was opened with when it closes: wait for that.
    if (stack_.finished() || stack_.empty() || stack_.top()->name() == "settings") {
        return;
    }
    if (const bool on = settings_.comforts.tutorial; on != on_) {
        on_ = on;
        if (on) {  // switched on in the settings: from the first step
            run_.go_to(0);
            keep_(true, 0, true);
            OPENMOO2_LOG_DEBUG("app", "tutorial: switched on in the settings");
        }
    }
    if (!on_ || stack_.fading()) {
        return;
    }
    const std::string_view screen = stack_.top()->name();
    if (run_.observe(screen, facts())) {
        OPENMOO2_LOG_DEBUG("app", "tutorial: on to step {} at screen '{}'", run_.index() + 1, screen);
        keep_(true, static_cast<int>(run_.index()), true);
    }
}

void TutorialGuide::load_art() {
    if (!session_.assets || session_.assets.get() == art_of_) {
        return;
    }
    art_of_ = session_.assets.get();
    auto art = ui::load_metal_art(*session_.assets);
    has_art_ = art.has_value();
    if (!art) {
        OPENMOO2_LOG_WARN("app", "tutorial: {}", art.error());
        layer_.set_art(nullptr);
        return;
    }
    layer_.set_art(std::move(*art));
}

// Where the current step's frame goes; nullopt when its place is not on screen.
std::optional<render::Rect> TutorialGuide::frame(TutorialPlace place, render::Size picture) const {
    const ui::Screen* top = stack_.top();
    const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(top);
    if (place == TutorialPlace::home_star) {
        if (map == nullptr || home_star_ >= map->view().stars.size()) {
            return std::nullopt;
        }
        const sim::StarSight& star = map->view().stars[home_star_];
        const render::Point at = map->viewport().to_screen(star.x, star.y);
        return around(*map, at, {at.x - 16, at.y - 16, 32, 32});
    }
    if (place == TutorialPlace::own_fleet || place == TutorialPlace::colony_fleet) {
        if (map == nullptr) {
            return std::nullopt;
        }
        for (std::size_t i = 0; i < map->view().fleets.size(); ++i) {
            const sim::FleetSight& fleet = map->view().fleets[i];
            if (fleet.owner != session_.viewer ||
                (place == TutorialPlace::colony_fleet && fleet.counts.colony_ships == 0)) {
                continue;
            }
            if (const auto at = map->icon_position(i)) {
                return around(*map, *at, {at->x - 2, at->y - 2, 24, 20});
            }
        }
        return std::nullopt;
    }
    if (const auto* list = dynamic_cast<const ui::ColoniesListScreen*>(top);
        list != nullptr && place == TutorialPlace::colony_names) {
        // All lines of the name column, wherever the list stands.
        return render::Rect{ui::kListNameField.x + list->frame_x(), ui::kListNameField.y + list->frame_y(),
                            ui::kListNameField.w, 300 + list->layout().boxes_down()};
    }
    auto rect = ui::tutorial_place_rect(place, top->wide() ? picture.w : ui::kScreenSize.w);
    if (rect && !top->wide()) {
        rect->x += top->frame_x();
        rect->y += top->frame_y();
    }
    return rect;
}

// What the box of a step must not cover.
ui::TutorialKeep TutorialGuide::keep_free(render::Size picture) const {
    const ui::Screen* top = stack_.top();
    ui::TutorialLive live;
    if (const auto* fleet = dynamic_cast<const ui::FleetPanel*>(top)) {
        const render::Rect box = fleet->layout().box;  // wherever it opened
        live.fleet_box = render::Rect{box.x + fleet->frame_x(), box.y + fleet->frame_y(), box.w, box.h};
    } else if (const auto* list = dynamic_cast<const ui::ColoniesListScreen*>(top)) {
        live.rows = list->view().rows.size();
        live.list = list->layout();
        live.list_at = {list->frame_x(), list->frame_y()};
    } else if (const auto* races = dynamic_cast<const ui::RacesScreen*>(top)) {
        live.rows = races->view().rows.size();
    }
    return ui::tutorial_keep_free(top->name(), live, picture.w);
}

// The box to show now: the offer on the main menu, else the current step.
std::optional<ui::TutorialBox> TutorialGuide::box(render::Size picture) {
    if (stack_.finished() || stack_.empty() || stack_.fading()) {
        return std::nullopt;
    }
    const bool german = session_.language == Language::german;
    const std::string_view screen = stack_.top()->name();
    const auto* menu = dynamic_cast<const ui::MainMenuScreen*>(stack_.top());
    const bool opening = menu != nullptr && menu->state().opening;  // the monitor with the buttons still moves in
    if (offering()) {
        if (screen != kMainMenu || opening) {
            return std::nullopt;
        }
        ui::TutorialBox out;
        out.title = german ? "Einführung" : "Tutorial";
        out.text = german ? "Möchtest du ein kurzes geführtes Spiel? Diese Frage kommt nur einmal; später schaltest "
                            "du es mit F10 in den Einstellungen ein."
                          : "Would you like a short guided game? This is asked only once; later F10 opens the "
                            "settings, where it can be switched on.";
        out.buttons = ui::tutorial_offer_labels(german);
        out.modal = true;
        return out;
    }
    if (!on_ || !settings_.comforts.tutorial) {
        return std::nullopt;
    }
    const auto place = run_.place_on(screen);
    if (!place || opening) {
        return std::nullopt;
    }
    const TutorialEntry& entry = run_.entry();
    ui::TutorialBox out;
    out.title = std::format("{} {}/{}", german ? "Einführung" : "Tutorial", run_.index() + 1, kTutorialSteps);
    out.text = german ? entry.german : entry.english;
    out.buttons = ui::tutorial_button_labels(german, run_.last());
    out.frame = frame(*place, picture);
    out.keep = keep_free(picture);
    return out;
}

// A button of the box: accept or refuse the offer, next step, or end.
void TutorialGuide::answer(std::size_t button) {
    if (offering()) {
        run_.go_to(0);
        on_ = button == 0;
        OPENMOO2_LOG_INFO("app", "tutorial: offer {}", on_ ? "accepted" : "refused");
        keep_(on_, 0, true);
    } else if (!run_.last() && button == 0) {
        OPENMOO2_LOG_DEBUG("app", "tutorial: next after step {}", run_.index() + 1);
        (void)run_.skip();
        keep_(true, static_cast<int>(run_.index()), true);
    } else {
        OPENMOO2_LOG_DEBUG("app", "tutorial: ended at step {}", run_.index() + 1);
        on_ = false;
        run_.go_to(0);
        keep_(false, 0, true);
    }
    layer_.hide();  // the next drawing puts up what follows
}

// Enter and Escape answer the modal offer.
bool TutorialGuide::key(const ui::InputEvent& event) {
    if (event.type != ui::InputEvent::Type::key_down || !layer_.shown() || !layer_.shown()->modal) {
        return false;
    }
    if (event.key == ui::Key::enter) {
        answer(0);
    } else if (event.key == ui::Key::escape) {
        answer(1);
    }
    return true;
}

bool TutorialGuide::mouse(const ui::InputEvent& event) {
    const ui::TutorialLayer::Answer got = layer_.handle(event);
    if (got.button && layer_.shown()) {
        answer(*got.button);
    }
    return got.taken;
}

// Draws the box and frame over the screens.
void TutorialGuide::draw(ui::Surface& surface) {
    if (!offering() && !(on_ && settings_.comforts.tutorial)) {
        layer_.hide();  // off: the picture is not touched
        return;
    }
    load_art();
    auto next = has_art_ ? box(surface.pixels().size()) : std::nullopt;
    if (!next) {
        layer_.hide();  // nothing is shown, so nothing takes a click
        return;
    }
    if (next->modal && !layer_.shown()) {
        OPENMOO2_LOG_INFO("app", "tutorial: offered over the main menu");
    }
    layer_.show(std::move(*next), surface.pixels().size());
    layer_.draw(surface);
}

}  // namespace openmoo2::app
