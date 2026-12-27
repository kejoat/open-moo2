// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/find_notes.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <optional>
#include <utility>

#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_growth.hpp"
#include "openmoo2/ui/star_system_popup.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

std::string tr(const Session& s, std::string_view english, std::string_view german) {
    return std::string{s.language == Language::german ? german : english};
}

// A star's name is shown only to who has explored it or sees its owner.
bool star_name_known(const sim::GalaxyView& view, std::size_t star) {
    return star < view.stars.size() &&
           (view.stars[star].explored || view.stars[star].name_tone != sim::NameTone::hidden);
}

std::string known_star_name(const Session& s, const sim::GalaxyView& view, std::size_t star) {
    return star_name_known(view, star) ? data_name(s, view.stars[star].name)
                                       : tr(s, "Unknown star", "Unbekannter Stern");
}

// The star a place lies at; nullopt for a place without one.
std::optional<std::size_t> star_of(const Session& s, const TurnEvent& event) {
    const auto n = static_cast<std::size_t>(event.number);
    if (!s.save || event.number < 0) {
        return std::nullopt;
    }
    if (event.place == EventPlace::star) {
        return n;
    }
    if (event.place == EventPlace::colony && n < s.save->colonies.size()) {
        const auto planet = static_cast<std::size_t>(s.save->colonies[n].planet);
        if (planet < s.save->planets.size()) {
            return static_cast<std::size_t>(s.save->planets[planet].star);
        }
    }
    return std::nullopt;
}

// A zoomed-in map moves so that the star is in its middle (as far as the galaxy's borders allow).
void centre_on(Session& session, ui::GalaxyMapScreen& map, std::size_t star) {
    if (session.map_camera.scale == 0 || star >= map.view().stars.size()) {
        return;  // the whole galaxy is shown
    }
    map.centre_on({map.view().stars[star].x, map.view().stars[star].y});
}

std::shared_ptr<const ui::MetalArt> metal(Session& session) {
    if (!session.assets) {
        return nullptr;
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        OPENMOO2_LOG_WARN("app", "find and notes: {}", art.error());
        return nullptr;
    }
    return std::move(*art);
}

// The Find list's leader entries.
void add_leaders(Session& session, const sim::GalaxyView& view, std::vector<ui::FindEntry>& out) {
    if (!session.rules) {
        return;
    }
    const auto leaders =
        save::to_leaders_view(*session.save, session.viewer, play_rules(session)->economy, play_rules(session)->leaders,
                              session.save_name, -1, waiting_heroes(session), session_view_options(session));
    if (!leaders) {
        OPENMOO2_LOG_WARN("app", "find: {}", leaders.error().message);
        return;
    }
    for (std::size_t kind = 0; kind < leaders->rows.size(); ++kind) {
        for (const sim::LeaderRow& row : leaders->rows[kind]) {
            ui::FindEntry entry{.kind = ui::FindKind::leader, .name = data_name(session, row.name)};
            std::string where = data_name(session, row.place);
            if (row.status == 1 && !row.refit_at.empty()) {
                // A ship in a refit belongs to no fleet of the map: the leaders screen opens, which says where it is.
                where +=
                    std::format(", {} {}", tr(session, "refit at", "Umrüsten bei"), data_name(session, row.refit_at));
            } else if (row.status == 1 && row.place_index >= 0) {
                entry.place = kind == 1 ? EventPlace::star : EventPlace::fleet;
                entry.number = row.place_index;
                if (kind == 1) {
                    where = known_star_name(session, view, static_cast<std::size_t>(row.place_index));
                }
            } else {
                where = row.status == 4 ? tr(session, "can be hired", "kann angeheuert werden")
                                        : tr(session, "no post", "ohne Posten");
            }
            entry.detail =
                row.title.empty() ? where : data_name(session, shown_text(session, row.title, false)) + ", " + where;
            out.push_back(std::move(entry));
        }
    }
}

// The Find list's fleet entries.
void add_fleets(Session& session, const sim::GalaxyView& view, std::vector<ui::FindEntry>& out) {
    for (const sim::FleetSight& fleet : view.fleets) {
        const auto slot = save::slot_of_fleet(*session.save, fleet);
        if (!slot) {
            continue;
        }
        const std::uint16_t first = *slot;
        ui::FindEntry entry{.kind = ui::FindKind::fleet, .place = EventPlace::fleet, .number = first};
        const bool own = fleet.owner == session.viewer;
        if (own) {
            entry.name = data_name(session, session.save->ships[first].name);
        } else if (fleet.owner < session.save->players.size()) {
            const save::Player& owner = session.save->players[fleet.owner];
            entry.name = data_name(session, shown_race(session, owner));
            entry.also = data_name(session, owner.race);
        } else {
            entry.name = data_name(session, fleet.head_name);
        }
        const std::string ships = fleet.ships == 1 ? tr(session, "1 ship", "1 Schiff")
                                                   : std::format("{} {}", fleet.ships, tr(session, "ships", "Schiffe"));
        const std::string where = fleet.spot == sim::FleetSpot::in_transit || fleet.star >= view.stars.size()
                                      ? tr(session, "in flight", "unterwegs")
                                      : known_star_name(session, view, fleet.star);
        entry.detail = ships + ", " + where;
        out.push_back(std::move(entry));
    }
}

// The rows of the notes screen.
std::vector<ui::NotesScreen::Row> note_rows(Session& session) {
    std::vector<ui::NotesScreen::Row> rows;
    const MapNotes* notes = own_notes(session);
    const auto view = session_galaxy_view(session);
    if (notes == nullptr || !view) {
        return rows;
    }
    for (const MapNote& note : notes->all()) {
        if (note.star < view->stars.size()) {
            rows.push_back({.note = note, .star = known_star_name(session, *view, note.star)});
        }
    }
    return rows;
}

// A star as a click on it: a note may stand at a star without a name yet, which every player sees on the map.
ui::Transition open_star_at(Session& session, ui::GalaxyMapScreen& map, std::size_t star) {
    centre_on(session, map, star);
    return star < map.view().stars.size() ? map.open_star(star) : ui::Transition::stay();
}

// Choosing the star of a new note.
ui::Transition open_star_choice(Session& session) {
    auto art = metal(session);
    if (!art) {
        return ui::Transition::stay();
    }
    std::vector<ui::FindEntry> stars = find_entries(session);
    std::erase_if(stars, [](const ui::FindEntry& e) { return e.kind != ui::FindKind::star; });
    return ui::Transition::push(std::make_unique<ui::FindScreen>(
        std::move(art), std::move(stars), session.language,
        tr(session, "Note for which star?", "Notiz zu welchem Stern?"), [&session](const ui::FindEntry& e) {
            return open_note_editor(session, static_cast<std::uint16_t>(e.number));
        }));
}

}  // namespace

// The viewer's notes; nullptr when notes are off or nobody has sat down (hot seat).
MapNotes* own_notes(Session& session) {
    const auto reader = human_at_computer(session);
    if (!session.comforts.map_notes || !reader || *reader >= session.notes.size()) {
        return nullptr;
    }
    return &session.notes[*reader];
}

// Notes as sidecar lines: "@empire" then its notes.
std::vector<std::string> note_lines(const Session& session) {
    std::vector<std::string> lines;
    for (std::size_t e = 0; e < session.notes.size(); ++e) {
        if (!session.notes[e].empty()) {
            lines.push_back(std::format("@{}", e));
            const std::vector<std::string> own = session.notes[e].to_lines();
            lines.insert(lines.end(), own.begin(), own.end());
        }
    }
    return lines;
}

void restore_map_notes(Session& session) {
    session.notes = {};
    if (!session.sidecar) {
        return;
    }
    std::size_t empire = session.notes.size();  // lines before any marker belong to nobody
    std::size_t odd = 0;                        // told once, not line by line: a file can have very many (#1064)
    for (const std::string& line : session.sidecar->map_notes) {
        if (line.starts_with('@')) {
            const auto [end, ec] = std::from_chars(line.data() + 1, line.data() + line.size(), empire);
            if (ec != std::errc{} || end != line.data() + line.size()) {
                empire = session.notes.size();
            }
        } else if (empire < session.notes.size() && !session.notes[empire].add_line(line)) {
            ++odd;
        }
    }
    if (odd > 0) {
        OPENMOO2_LOG_WARN("app", "map notes: {} of {} lines are not notes and are left out", odd,
                          session.sidecar->map_notes.size());
    }
}

// Everything the viewer may find by name: stars, colonies, fleets, leaders.
std::vector<ui::FindEntry> find_entries(Session& session) {
    std::vector<ui::FindEntry> out;
    const auto view = session_galaxy_view(session);
    if (!view || !session.save) {
        return out;
    }
    for (std::size_t i = 0; i < view->stars.size(); ++i) {
        if (star_name_known(*view, i)) {
            out.push_back({.kind = ui::FindKind::star,
                           .name = data_name(session, view->stars[i].name),
                           .place = EventPlace::star,
                           .number = static_cast<std::int32_t>(i)});
        }
    }
    if (session.rules) {
        if (const auto colonies =
                save::to_colonies_list_view(*session.save, session.viewer, play_rules(session)->economy,
                                            session.save_name, session_view_options(session))) {
            for (const sim::ColoniesListRow& row : colonies->rows) {
                out.push_back({.kind = ui::FindKind::colony,
                               .name = data_name(session, row.planet_name),
                               .place = EventPlace::colony,
                               .number = row.colony});
            }
        }
    }
    add_fleets(session, *view, out);
    add_leaders(session, *view, out);
    OPENMOO2_LOG_TRACE("app", "find_entries: {} entries for player {}", out.size(), session.viewer);
    return out;
}

// Goes to the place of a turn event or a find entry.
ui::Transition jump_to_place(Session& session, ui::GalaxyMapScreen& map, const TurnEvent& target) {
    OPENMOO2_LOG_DEBUG("app", "jump to place kind {} number {}", static_cast<int>(target.place), target.number);
    const auto view = session_galaxy_view(session);
    if (!view) {
        return ui::Transition::stay();
    }
    const TurnEvent event = place_now(session, *view, target);
    if (!event_place_known(session, *view, event)) {
        return ui::Transition::stay();  // also a place stored in a save is checked now
    }
    if (const auto star = star_of(session, event)) {
        centre_on(session, map, *star);
    }
    switch (event.place) {
        case EventPlace::star:
            return static_cast<std::size_t>(event.number) < map.view().stars.size()
                       ? map.open_star(static_cast<std::size_t>(event.number))
                       : ui::Transition::stay();
        case EventPlace::colony: {
            auto screen = open_colony_screen(session, static_cast<std::uint16_t>(event.number));
            if (!screen) {
                OPENMOO2_LOG_WARN("app", "jump: {}", screen.error());
                return ui::Transition::stay();
            }
            return ui::Transition::push(std::move(*screen));
        }
        case EventPlace::fleet: {
            const auto icon =
                session.save ? save::fleet_of_slot(*session.save, map.view(), static_cast<std::uint16_t>(event.number))
                             : std::nullopt;
            return icon ? map.open_fleet(*icon) : ui::Transition::stay();
        }
        case EventPlace::empire: {
            auto screen = open_diplomacy_screen(session);
            return screen ? ui::Transition::push(std::move(*screen)) : ui::Transition::stay();
        }
        case EventPlace::none:
            break;
    }
    return ui::Transition::stay();
}

// The "Find by name" list.
ui::Transition open_find(Session& session, ui::GalaxyMapScreen& map) {
    auto art = session.comforts.find_by_name ? metal(session) : nullptr;
    if (!art) {
        return ui::Transition::stay();
    }
    auto pick = [&session, &map](const ui::FindEntry& e) -> ui::Transition {
        if (e.place == EventPlace::none) {  // a leader without a post, or whose ship is in a refit
            auto screen = open_leaders_screen(session);
            return screen ? ui::Transition::push(std::move(*screen)) : ui::Transition::stay();
        }
        return jump_to_place(session, map, {.place = e.place, .number = e.number});
    };
    return ui::Transition::push(
        std::make_unique<ui::FindScreen>(std::move(art), find_entries(session), session.language,
                                         tr(session, "Find by name", "Nach Namen suchen"), std::move(pick)));
}

// The editor of the note at a star.
ui::Transition open_note_editor(Session& session, std::uint16_t star) {
    const MapNotes* notes = own_notes(session);
    const auto view = session_galaxy_view(session);
    auto art = notes != nullptr && view && star < view->stars.size() ? metal(session) : nullptr;
    if (!art) {
        return ui::Transition::stay();
    }
    const MapNote* old = notes->at(star);
    const std::uint8_t viewer = static_cast<std::uint8_t>(session.viewer);
    auto done = [&session, star, viewer](std::optional<MapNote> note) {
        if (viewer >= session.notes.size()) {
            return;
        }
        OPENMOO2_LOG_DEBUG("app", "note at star {} of player {}: {}", star, viewer, note ? "set" : "erased");
        if (note) {
            session.notes[viewer].set(std::move(*note));
        } else {
            session.notes[viewer].erase(star);
        }
    };
    return ui::Transition::push(std::make_unique<ui::NoteEditScreen>(
        std::move(art), session.language, known_star_name(session, *view, star),
        old != nullptr ? *old : MapNote{.star = star}, old != nullptr, std::move(done)));
}

// The list of the viewer's notes.
ui::Transition open_notes(Session& session, ui::GalaxyMapScreen& map) {
    auto art = own_notes(session) != nullptr ? metal(session) : nullptr;
    if (!art) {
        return ui::Transition::stay();
    }
    ui::NotesScreen::Hooks hooks{
        .go = [&session, &map](std::uint16_t star) { return open_star_at(session, map, star); },
        .edit = [&session](std::uint16_t star) { return open_note_editor(session, star); },
        .add = [&session] { return open_star_choice(session); },
        .erase =
            [&session](std::uint16_t star) {
                if (MapNotes* notes = own_notes(session)) {
                    OPENMOO2_LOG_DEBUG("app", "note at star {} erased", star);
                    notes->erase(star);
                }
                return note_rows(session);
            },
        .rows = [&session] { return note_rows(session); },
    };
    return ui::Transition::push(
        std::make_unique<ui::NotesScreen>(std::move(art), session.language, note_rows(session), std::move(hooks)));
}

// Draws the note marks over the map and the words of the one under the pointer.
void decorate_map(Session& session, ui::GalaxyMapScreen& map) {
    auto art = std::make_shared<std::shared_ptr<const ui::MetalArt>>();  // loaded at the first note
    auto last = std::make_shared<MapNotes>();  // drawn last: they stay while the map fades out (#1453)
    map.set_decoration([&session, art, last](ui::Surface& surface, const ui::GalaxyMapScreen& self,
                                             std::optional<render::Point> pointer) {
        if (!self.fading_out()) {
            const MapNotes* now = own_notes(session);
            *last = now != nullptr ? *now : MapNotes{};
        }
        const MapNotes* notes = last.get();
        if (notes->empty() || (!*art && !(*art = metal(session)))) {
            return;
        }
        ui::NativePainter painter(surface, (*art)->palette, (*art)->fonts.get());
        const render::ClipRect area = self.map_area();
        const ui::MapViewport& viewport = self.viewport();
        const std::optional<std::size_t> under = pointer ? self.star_at(*pointer) : std::nullopt;
        const MapNote* told = nullptr;
        render::Point told_at{};
        for (const MapNote& note : notes->all()) {
            if (note.star >= self.view().stars.size()) {
                continue;
            }
            const sim::StarSight& star = self.view().stars[note.star];
            const render::Point centre = viewport.to_screen(star.x, star.y);
            const render::Point mark{centre.x + ui::shown_star_side(viewport, self.view(), note.star) / 2,
                                     centre.y - 1};
            if (mark.x < area.x1 || mark.y < area.y1 || mark.x + ui::kNoteMarkSize.w > area.x2 ||
                mark.y + ui::kNoteMarkSize.h > area.y2) {
                continue;
            }
            ui::draw_note_mark(painter, mark, note.sign, session.language);
            const render::Rect rect{mark.x, mark.y, ui::kNoteMarkSize.w, ui::kNoteMarkSize.h};
            if (pointer && (under == note.star || rect.contains(*pointer))) {
                told = &note;
                told_at = {centre.x, centre.y + 14};
            }
        }
        if (told != nullptr) {
            ui::draw_note_words(painter, told_at, area, *told, session.language);
        }
    });
}

// The note strip under a star's popup.
void add_note_footer(Session& session, ui::StarSystemPopup& popup, std::uint16_t star) {
    if (own_notes(session) == nullptr) {
        return;
    }
    auto art = metal(session);
    if (!art) {
        return;
    }
    constexpr std::int32_t kHeight = 18;
    const render::Point origin = popup.origin();
    const std::int32_t below = origin.y + ui::kPopupSize.h + 1;
    const std::int32_t y = below + kHeight <= ui::kScreenSize.h ? below
                           : origin.y - kHeight - 1 >= 0        ? origin.y - kHeight - 1
                                                                : ui::kScreenSize.h - kHeight;
    const render::Rect strip{origin.x, y, ui::kPopupSize.w, kHeight};
    popup.set_footer({.rect = strip,
                      .draw =
                          [&session, art, strip, star](ui::Surface& surface) {
                              const MapNotes* notes = own_notes(session);
                              if (notes == nullptr) {
                                  return;
                              }
                              surface.clear_clip();
                              ui::NativePainter painter(surface, art->palette, art->fonts.get());
                              ui::draw_note_strip(painter, *art, strip, notes->at(star), session.language,
                                                  session.keys);
                          },
                      .open = [&session, star] { return open_note_editor(session, star); }});
}

}  // namespace openmoo2::app
