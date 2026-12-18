// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/comforts.hpp"

#include <utility>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/key_help_screen.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {
namespace {

constexpr std::string_view kMapScreen = "galaxy-map";
constexpr int kMostScreens = 8;  // more screens than ever lie over the map: a stop for screens that stay open

}  // namespace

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

Comforts::Comforts(const Options& options, Session& session, ui::ScreenStack& stack, const ComfortSettings& settings)
    : options_(options), session_(session), stack_(stack), settings_(settings) {}

std::shared_ptr<const render::FontSet> Comforts::fonts() {
    if (!fonts_ && session_.assets) {
        if (auto loaded = session_.assets->fonts()) {
            fonts_ = std::make_shared<const render::FontSet>(render::with_composed_umlauts(**loaded));
        }
    }
    return fonts_;
}

void Comforts::message(std::string_view english, std::string_view german) {
    const std::string_view text = session_.language == Language::german ? german : english;
    OPENMOO2_LOG_INFO("app", "comforts: {}", english);
    layer_.set_fonts(fonts());
    layer_.message(std::string{text});
}

bool Comforts::key(const ui::InputEvent& event) {
    if (stack_.finished() || stack_.fading()) {
        return false;
    }
    const auto action = ui::comfort_action(stack_.top()->name(), event, settings_.comforts);
    if (!action) {
        return false;
    }
    run(*action);
    return true;
}

void Comforts::run(ui::ComfortAction action) {
    switch (action) {
        case ui::ComfortAction::help:
            open_help();
            return;
        case ui::ComfortAction::end_turn:
            if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack_.top())) {
                stack_.request(map->press_turn());
            }
            return;
        case ui::ComfortAction::next_colony:
            jump_to_colony();
            return;
        case ui::ComfortAction::next_fleet:
            jump_to_fleet();
            return;
        default:
            open(action);
            return;
    }
}

void Comforts::open_help() {
    auto art = session_.assets ? ui::load_notice_box_art(*session_.assets)
                               : Unexpected<std::string>{std::string{"no data folder is open"}};
    if (!art || !fonts()) {
        OPENMOO2_LOG_INFO("app", "list of keys not opened: {}", art ? "no fonts" : art.error());
        return;
    }
    stack_.push(std::make_unique<ui::KeyHelpScreen>(std::move(*art), fonts(), settings_.comforts, session_.language));
}

ui::Screen* Comforts::back_to_map() {
    ui::InputEvent escape;
    escape.key = ui::Key::escape;
    for (int n = 0; n < kMostScreens && !stack_.finished(); ++n) {
        ui::Screen* top = stack_.top();
        if (top->name() == kMapScreen) {
            return top;
        }
        const std::size_t depth = stack_.size();
        if (!ui::is_main_screen(top->name()) || depth < 2) {
            return nullptr;
        }
        stack_.handle(escape);
        if (stack_.size() >= depth) {
            return nullptr;  // the screen wants something first (a picked-up colonist, a question)
        }
    }
    return nullptr;
}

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
            case ui::ComfortAction::research:
                return open_research_screen(session_);
            default:
                return Unexpected<std::string>{std::string{"no screen for this key"}};
        }
    }();
    if (!screen) {
        OPENMOO2_LOG_WARN("app", "{}", screen.error());
        return;
    }
    stack_.push(std::move(*screen));
}

void Comforts::jump_to_colony() {
    if (!session_.save || !session_.rules) {
        return;
    }
    auto view = save::to_colonies_list_view(*session_.save, session_.viewer, session_.rules->economy);
    if (!view) {
        OPENMOO2_LOG_WARN("app", "next idle colony: {}", view.error().message);
        return;
    }
    const auto colony = next_idle_colony(*view, last_colony_);
    if (!colony) {
        message("Every colony is building something", "Jede Kolonie baut etwas");
        return;
    }
    last_colony_ = colony;
    // The build screen itself, not the colony screen below it: leaving that one fills an empty list.
    auto screen = open_build_screen(session_, *colony);
    if (!screen) {
        OPENMOO2_LOG_WARN("app", "next idle colony: {}", screen.error());
        return;
    }
    stack_.push(std::move(*screen));
}

void Comforts::jump_to_fleet() {
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(back_to_map());
    if (map == nullptr) {
        return;
    }
    const auto icon = next_idle_fleet(map->view(), session_.viewer, last_fleet_star_);
    if (!icon) {
        message("No fleet waits for an order", "Keine Flotte wartet auf einen Befehl");
        return;
    }
    last_fleet_star_ = map->view().fleets[*icon].star;
    stack_.request(map->open_fleet(*icon));
}

void Comforts::tick() {
    layer_.tick();
}

void Comforts::draw(ui::Surface& surface) {
    layer_.draw(surface);
}

}  // namespace openmoo2::app
