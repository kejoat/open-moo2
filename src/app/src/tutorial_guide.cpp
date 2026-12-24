// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/tutorial_guide.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/key_texts.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_growth.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/races_screen.hpp"

namespace openmoo2::app {
namespace {

constexpr std::string_view kMainMenu = "main-menu";

// FNV-1a: only to see whether something changed.
void mix(std::uint64_t& hash, std::uint64_t value) noexcept {
    hash = (hash ^ value) * 1099511628211ULL;
}

// The place around a point of the map, when it lies in the map window.
std::optional<render::Rect> around(const ui::GalaxyMapScreen& map, render::Point at, render::Rect box) {
    const render::ClipRect area = map.map_area();
    if (at.x < area.x1 || at.x > area.x2 || at.y < area.y1 || at.y > area.y2) {
        return std::nullopt;
    }
    return box;
}

// The own fleet to mark: the first one, or the first with a colony ship.
std::optional<std::size_t> fleet_to_mark(const ui::GalaxyMapScreen& map, TutorialPlace place, std::uint16_t viewer) {
    const auto& fleets = map.view().fleets;
    for (std::size_t i = 0; i < fleets.size(); ++i) {
        if (fleets[i].owner == viewer && (place != TutorialPlace::colony_fleet || fleets[i].counts.colony_ships != 0) &&
            map.icon_position(i)) {
            return i;
        }
    }
    return std::nullopt;
}

// The button of a screen with this field, as a mark: its pressed picture is the lit one.
ui::TutorialMark button_mark(const ui::Screen& screen, render::Rect field) {
    ui::TutorialMark out{.kind = ui::TutorialMarkKind::button, .place = field};
    for (const ui::HeldButton& b : screen.held_buttons()) {
        if (b.field == field) {
            out.lit = b.picture;
            out.lit_at = b.at;
        }
    }
    return out;
}

}  // namespace

// Whether a plain start may ask about the tutorial (Remake only).
bool tutorial_may_offer(const Options& o, bool classic) {
    if (o.tutorial_offer) {
        return !classic;  // a test asks for it (--tutorial-offer)
    }
    return !classic && !run_by_machine(o) && o.load.empty() && o.tactical.empty() && !o.settings_screen &&
           o.settings_page.empty();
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
    layer_.tick();
    // The settings screen hands back the values it was opened with when it closes: wait for that.
    if (stack_.finished() || stack_.empty() || stack_.has("settings")) {  // also below its rules or keys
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
    auto marks = ui::load_tutorial_mark_art(*session_.assets);
    if (!marks) {
        OPENMOO2_LOG_WARN("app", "{}", marks.error());  // the other marks go without it
    }
    layer_.set_art(std::move(*art), marks ? std::move(*marks) : nullptr);
}

// The current step's place and how it is marked; nullopt when it is not on screen.
std::optional<ui::TutorialMark> TutorialGuide::mark(TutorialPlace place, render::Size picture) const {
    const ui::Screen* top = stack_.top();
    const ui::TutorialMarkKind kind = ui::tutorial_mark_kind(place);
    const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(top);
    if (kind == ui::TutorialMarkKind::star || kind == ui::TutorialMarkKind::fleet) {
        std::optional<render::Rect> at;
        if (map != nullptr && kind == ui::TutorialMarkKind::fleet) {
            if (const auto fleet = fleet_to_mark(*map, place, session_.viewer)) {
                const render::Point icon = *map->icon_position(*fleet);
                const render::Size size = map->icon_size(*fleet);
                at = around(*map, icon, {icon.x - 4, icon.y - 4, size.w + 8, size.h + 8});
            }
        } else if (map != nullptr && home_star_ < map->view().stars.size()) {
            const sim::StarSight& star = map->view().stars[home_star_];
            const render::Point middle = map->viewport().to_screen(star.x, star.y);
            // As wide as in the star box, or as the star needs; they end above the name.
            const std::int32_t star_half = ui::shown_star_side(map->viewport(), map->view(), home_star_) / 2;
            const std::int32_t half = std::max(17, star_half + 6);
            const std::int32_t below = std::max(star_half - star.size, 6);
            at = around(*map, middle, {middle.x - half, middle.y - half + 2, 2 * half + 1, half - 2 + below});
        }
        return at ? std::optional{ui::TutorialMark{.kind = kind, .place = *at}} : std::nullopt;
    }
    if (const auto* menu = dynamic_cast<const ui::MainMenuScreen*>(top);
        menu != nullptr && place == TutorialPlace::new_game) {
        const ui::HeldButton lit = menu->lit_button(ui::MenuButton::new_game);
        return ui::TutorialMark{.kind = kind, .place = lit.field, .lit = lit.picture, .lit_at = lit.at};
    }
    if (const auto* list = dynamic_cast<const ui::ColoniesListScreen*>(top);
        list != nullptr && place == TutorialPlace::colony_names) {
        // The names of all colonies in sight, wherever the list stands.
        const std::size_t rows = std::min(list->view().rows.size(), list->layout().rows());
        const render::Rect first = ui::list_name_field(0, list->layout());
        if (rows == 0) {
            return std::nullopt;
        }
        ui::TutorialMark out{.kind = kind,
                             .place = {first.x + list->frame_x(), first.y + list->frame_y(), first.w,
                                       static_cast<std::int32_t>(rows - 1) * ui::kListRowPitch + first.h}};
        for (std::size_t row = 0; row < rows; ++row) {  // the words without the lines of the table
            const render::Rect field = ui::list_name_field(row, list->layout());
            out.parts.push_back({field.x + list->frame_x(), field.y + list->frame_y() + 3, field.w - 3, field.h - 7});
        }
        return out;
    }
    if (const auto* colony = dynamic_cast<const ui::ColonyScreen*>(top);
        colony != nullptr && place == TutorialPlace::colony_item) {
        const ui::HeldButton change = colony->change_button();
        const render::Point at{colony->frame_x(), colony->frame_y()};
        if (change.picture != nullptr) {
            return ui::TutorialMark{
                .kind = kind,
                .place = {change.field.x + at.x, change.field.y + at.y, change.field.w, change.field.h},
                .lit = change.picture,
                .lit_at = {change.at.x + at.x, change.at.y + at.y}};
        }
    }
    if (const auto* colony = dynamic_cast<const ui::ColonyScreen*>(top);
        colony != nullptr && place == TutorialPlace::colonists) {
        if (const auto rows = ui::tutorial_place_rect(place, picture)) {
            ui::TutorialMark out{.kind = kind, .place = *rows, .parts = colony->colonist_places()};
            for (render::Rect& r : out.parts) {
                r.x += colony->frame_x();
                r.y += colony->frame_y();
            }
            return out;
        }
    }
    auto rect = ui::tutorial_place_rect(place, top->wide() ? picture : ui::kScreenSize);
    if (!rect) {
        return std::nullopt;
    }
    if (map != nullptr && kind == ui::TutorialMarkKind::button) {
        ui::TutorialMark out = button_mark(*map, *rect);
        out.sinks = place != TutorialPlace::turn_button;  // the plates of the bar
        return out;
    }
    if (!top->wide()) {
        rect->x += top->frame_x();
        rect->y += top->frame_y();
    }
    return ui::TutorialMark{.kind = kind, .place = *rect};
}

// Lets the map itself mark the step's star or fleet as if the pointer were on it; `none` ends that.
void TutorialGuide::mark_on_map(TutorialPlace place) const {
    auto* map = stack_.empty() ? nullptr : dynamic_cast<ui::GalaxyMapScreen*>(stack_.top());
    if (map == nullptr) {
        return;
    }
    const ui::TutorialMarkKind kind = ui::tutorial_mark_kind(place);
    const bool star = kind == ui::TutorialMarkKind::star && home_star_ < map->view().stars.size();
    map->point_out(star ? std::optional<std::size_t>{home_star_} : std::nullopt,
                   kind == ui::TutorialMarkKind::fleet ? fleet_to_mark(*map, place, session_.viewer) : std::nullopt);
}

// The rolling credits rest while a box is over the main menu (#528).
void TutorialGuide::rest_credits() {
    if (auto* menu = stack_.empty() ? nullptr : dynamic_cast<ui::MainMenuScreen*>(stack_.top())) {
        menu->rest_credits(layer_.shown().has_value());
    }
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
    return ui::tutorial_keep_free(top->name(), live, picture);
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
        out.keep.inside = ui::tutorial_inside(screen, picture);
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
    ui::TutorialBox out;
    out.title = std::format("{} {}/{}", german ? "Einführung" : "Tutorial", run_.index() + 1, kTutorialSteps);
    out.text = with_keys(run_.text_on(screen, german), settings_.keys, session_.language);
    out.buttons = ui::tutorial_button_labels(german, run_.last());
    out.mark = mark(*place, picture);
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

// Draws the box and the mark over the screens.
void TutorialGuide::draw(ui::Surface& surface) {
    const bool wanted = offering() || (on_ && settings_.comforts.tutorial);
    if (wanted) {
        load_art();
    }
    auto next = wanted && has_art_ ? box(surface.pixels().size()) : std::nullopt;
    const auto place = next && !next->modal ? run_.place_on(stack_.top()->name()) : std::nullopt;
    mark_on_map(place.value_or(TutorialPlace::none));
    if (!next) {
        layer_.hide();  // off or no box here: the picture is not touched, nothing takes a click
        rest_credits();
        return;
    }
    if (next->modal && !layer_.shown()) {
        OPENMOO2_LOG_INFO("app", "tutorial: offered over the main menu");
    }
    layer_.show(std::move(*next), surface.pixels().size());
    rest_credits();
    layer_.draw(surface);
}

}  // namespace openmoo2::app
