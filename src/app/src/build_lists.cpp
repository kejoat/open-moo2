// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/build_lists.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "build_screen_parts.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/sim/build_plan.hpp"
#include "openmoo2/ui/build_lists_screen.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/text_input.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kOutpostByte = 6;           // colony: not 0 = an outpost
constexpr std::size_t kPlayerControlByte = 0x28;  // 100 = a human

// A colony of `empire` that builds.
bool colony_of(const Session& session, std::size_t colony, std::size_t empire) {
    if (!session.save || colony >= session.save->colonies.size()) {
        return false;
    }
    const save::Colony& c = session.save->colonies[colony];
    return c.used() && c.owner == empire && c.raw[kOutpostByte] == 0;
}

bool own_colony(const Session& session, std::size_t colony) {
    return colony_of(session, colony, session.viewer);
}

// The list for new colonies of its planet goes on a colony of the viewer.
void give_new_colony_list(Session& session, std::uint16_t colony) {
    forget_waiting(session, colony);  // of a colony that was here before
    const std::size_t planet = session.save->colonies[colony].planet;
    if (planet >= session.save->planets.size()) {
        return;
    }
    if (const BuildList* list =
            build_list_for_new_colony(session.build_lists, session.save->planets[planet].richness)) {
        const ListResult r = put_on_colony(session, colony, list->items);
        OPENMOO2_LOG_INFO("app", "new colony {}: a build list with {} ordered and {} waiting", colony, r.added,
                          r.waiting);
    }
}

std::optional<sim::ColoniesListView> colonies_of(const Session& session) {
    if (!session.save || !session.rules) {
        return std::nullopt;
    }
    auto view = save::to_colonies_list_view(*session.save, session.viewer, play_rules(session)->economy,
                                            session.save_name, session_view_options(session));
    if (!view) {
        OPENMOO2_LOG_WARN("app", "build lists: {}", view.error().message);
        return std::nullopt;
    }
    return std::move(*view);
}

// A name of the game for the windows: without the hyphenation points and colour codes, umlauts as UTF-8.
std::string printed(const Session& session, std::string_view name) {
    std::string out;
    std::ranges::copy_if(name, std::back_inserter(out),
                         [](char c) { return static_cast<unsigned char>(c) >= 0x20 && c != 0x7F; });
    return data_name(session, out);
}

// The frame, the names of all items and the language of the windows.
std::optional<ui::BuildListsArt> load_art(const Session& session, ui::ColoniesListTexts& texts) {
    auto metal = ui::load_metal_art(*session.assets);
    auto e = session.assets->e_strings();
    auto tech = session.assets->shown_tech_names();
    if (!metal || !e || !tech) {
        OPENMOO2_LOG_WARN("app", "build lists: {}", !metal ? metal.error() : !e ? e.error() : tech.error());
        return std::nullopt;
    }
    texts = {.e = *e, .tech = *tech, .queued = session.assets->queued_ship_names()};
    ui::BuildListsArt art{.metal = std::move(*metal), .names = {}, .language = session.language};
    for (std::int16_t code = kListHousing; code <= kListLastBuilding; ++code) {
        if (build_list_item(code)) {
            sim::ColoniesListRow row;
            row.item = code;
            art.names[code] = printed(session, texts.item_name(row));
        }
    }
    return art;
}

// The line shown after a list was put on colonies.
std::string result_text(const std::string& list, std::size_t colonies, const ListResult& r, bool german) {
    if (colonies == 1) {
        std::string one = german ? std::format("{}: {} bestellt, {} warten", list, r.added, r.waiting)
                                 : std::format("{}: {} ordered, {} waiting", list, r.added, r.waiting);
        if (r.replaced > 0) {
            one += german ? ", Endlosbau ersetzt" : ", endless item replaced";
        }
        return one;
    }
    std::string all = german
                          ? std::format("{}: {} Kolonien, {} bestellt, {} warten", list, colonies, r.added, r.waiting)
                          : std::format("{}: {} colonies, {} ordered, {} waiting", list, colonies, r.added, r.waiting);
    if (r.replaced > 0) {
        all += german ? std::format(", Endlosbau {}x ersetzt", r.replaced)
                      : std::format(", endless item replaced {}x", r.replaced);
    }
    return all;
}

}  // namespace

void set_waiting(Session& session, std::uint16_t colony, std::vector<std::int16_t> items) {
    const auto at = std::ranges::find_if(
        session.build_waits, [&](const BuildWait& w) { return w.empire == session.viewer && w.colony == colony; });
    if (at != session.build_waits.end() && !items.empty()) {
        at->items = std::move(items);  // in its place: the same list again is no change for undo (#1922)
        at->new_colony = false;
        return;
    }
    forget_waiting(session, colony);
    if (!items.empty()) {
        session.build_waits.push_back(
            {.empire = static_cast<std::uint8_t>(session.viewer), .colony = colony, .items = std::move(items)});
    }
}

// The items of a colony that wait for a later turn.
const BuildWait* waiting_at(const Session& session, std::uint16_t colony) noexcept {
    const auto it = std::ranges::find_if(
        session.build_waits, [&](const BuildWait& w) { return w.empire == session.viewer && w.colony == colony; });
    return it == session.build_waits.end() ? nullptr : &*it;
}

void forget_waiting(Session& session, std::uint16_t colony) {
    std::erase_if(session.build_waits,
                  [&](const BuildWait& w) { return w.empire == session.viewer && w.colony == colony; });
}

// Orders what of a list the colony can build now; the rest waits.
ListResult put_on_colony(Session& session, std::uint16_t colony, const std::vector<std::int16_t>& items,
                         bool replace_endless) {
    if (!session.rules || !own_colony(session, colony)) {
        return {};
    }
    const auto view = read_build_view(session, colony);
    if (!view) {
        OPENMOO2_LOG_WARN("app", "build list for colony {}: {}", colony, view.error());
        return {};
    }
    const save::Colony& record = session.save->colonies[colony];
    const auto stands = [&](std::int16_t code) {
        return record.raw[save::kColonyBuildingOffset + static_cast<std::size_t>(code)] != 0;
    };
    // What a bigger building has replaced and work on the planet that is done cannot be built any more: it must not
    // wait for ever (#1350, #2283).
    const auto built = [&](std::int16_t code) {
        return stands(code) || sim::building_replaced(code, stands) ||
               std::ranges::find(view->never_ids, code) != view->never_ids.end();
    };
    sim::BuildPlan plan = sim::plan_build_list(*view, items, built, replace_endless);
    if (plan.added > 0) {
        const sim::CommandResult r = issue_command(
            session, sim::Command{.player = session.viewer,
                                  .order = sim::SetBuildQueue{
                                      .colony = colony, .items = plan.queue, .autobuild = view->autobuild}});
        if (!r.ok()) {  // nothing is lost: all of it waits for the next turn
            OPENMOO2_LOG_WARN("app", "build list for colony {} refused: {}", colony, r.message);
            plan = {.queue = {}, .added = 0, .replaced = 0, .waiting = items};
        }
    }
    const ListResult result{
        .added = plan.added, .waiting = static_cast<int>(plan.waiting.size()), .replaced = plan.replaced};
    set_waiting(session, colony, std::move(plan.waiting));
    return result;
}

// At the start of a turn: orders the waiting items that are possible now.
void bring_in_waiting(Session& session) {
    if (!session.save) {
        return;
    }
    if (!session.comforts.build_lists) {
        drop_new_colony_notes(session);  // switched on later it must not come over his own orders
        return;
    }
    std::erase_if(session.build_waits,
                  [&](const BuildWait& w) { return w.empire == session.viewer && !own_colony(session, w.colony); });
    const std::vector<BuildWait> waits = session.build_waits;
    for (const BuildWait& w : waits) {
        if (w.empire == session.viewer && w.new_colony) {
            give_new_colony_list(session, w.colony);
        } else if (w.empire == session.viewer) {
            // Never over an order the player gave since the list was put on.
            const ListResult r = put_on_colony(session, w.colony, w.items, false);
            OPENMOO2_LOG_DEBUG("app", "colony {}: {} waiting items ordered, {} still wait", w.colony, r.added,
                               r.waiting);
        }
    }
}

void drop_new_colony_notes(Session& session) {
    std::erase_if(session.build_waits, [&](const BuildWait& w) { return w.empire == session.viewer && w.new_colony; });
}

// A new colony gets the build list meant for its planet.
void start_new_colony(Session& session, std::uint16_t planet) {
    if (!session.comforts.build_lists || session.build_lists.empty() || !session.save ||
        planet >= session.save->planets.size()) {
        return;
    }
    const std::uint16_t colony = session.save->planets[planet].colony;
    if (!own_colony(session, colony)) {
        return;
    }
    session.undo.end_chain(UndoEnd::settled);
    give_new_colony_list(session, colony);
}

void forget_lost_waits(Session& session, const save::SaveFile* before) {
    if (!session.save) {
        return;
    }
    const auto lost = [&](const BuildWait& w) {
        // Another planet in the same record is another colony.
        return !colony_of(session, w.colony, w.empire) ||
               (before != nullptr && w.colony < before->colonies.size() && before->colonies[w.colony].used() &&
                before->colonies[w.colony].planet != session.save->colonies[w.colony].planet);
    };
    if (const auto n = std::erase_if(session.build_waits, lost); n != 0) {
        OPENMOO2_LOG_DEBUG("app", "waiting build items of {} lost colonies forgotten", n);
    }
}

void note_joined_colonies(Session& session, const std::vector<std::uint16_t>& colonies) {
    if (!session.save) {
        return;
    }
    for (const std::uint16_t colony : colonies) {
        if (colony >= session.save->colonies.size()) {
            continue;
        }
        const std::uint8_t empire = session.save->colonies[colony].owner;
        if (!colony_of(session, colony, empire) || empire >= session.save->players.size() ||
            session.save->players[empire].raw[kPlayerControlByte] != 100) {
            continue;
        }
        // A player at another computer has lists and switches of his own there.
        if (!session.comforts.build_lists && !session.far_people.contains(empire)) {
            continue;
        }
        std::erase_if(session.build_waits, [&](const BuildWait& w) { return w.colony == colony; });
        session.build_waits.push_back({.empire = empire, .colony = colony, .items = {}, .new_colony = true});
        OPENMOO2_LOG_DEBUG("app", "colony {} of empire {} is new: the list for new colonies waits for its turn", colony,
                           empire);
    }
}

// Waiting items as sidecar lines, and back.
std::vector<std::string> build_wait_lines(const Session& session) {
    std::vector<std::string> lines;
    for (const BuildWait& w : session.build_waits) {
        lines.push_back(format_build_wait(w));
    }
    return lines;
}

void restore_build_waits(Session& session) {
    session.build_waits.clear();
    if (!session.sidecar) {
        return;
    }
    // One entry for a colony, the last one: more would only put the same work on it again and again (#1064).
    std::map<std::pair<std::uint8_t, std::uint16_t>, std::size_t> known;
    std::size_t odd = 0;
    std::size_t again = 0;
    for (const std::string& line : session.sidecar->build_waits) {
        auto wait = parse_build_wait(line);
        if (!wait) {
            ++odd;
            continue;
        }
        const auto [at, fresh] = known.try_emplace({wait->empire, wait->colony}, session.build_waits.size());
        if (fresh) {
            session.build_waits.push_back(std::move(*wait));
        } else {
            session.build_waits[at->second] = std::move(*wait);
            ++again;
        }
    }
    if (odd + again > 0) {
        OPENMOO2_LOG_WARN("app", "waiting build items: {} lines not understood, {} for a colony that had one already",
                          odd, again);
    }
}

// The build lists window over the build screen, the colony screen or the colonies list.
ui::Transition open_build_lists(Session& session, ui::Screen& top,
                                std::function<void(const std::string&, const std::string&)> say) {
    if (!session.comforts.build_lists || !session.save || !session.assets || !session.rules) {
        return ui::Transition::stay();
    }
    // The colony the window belongs to; the colonies list has none, so the player chooses there.
    auto* build = dynamic_cast<ui::BuildScreen*>(&top);
    std::optional<std::uint16_t> colony;
    if (build != nullptr) {
        colony = build->editor().command().colony;
    } else if (const auto* screen = dynamic_cast<const ui::ColonyScreen*>(&top)) {
        colony = screen->view().colony;
        if (!own_colony(session, *colony)) {
            return ui::Transition::stay();  // an outpost, or a colony of another empire
        }
    }
    const auto view = colonies_of(session);
    ui::ColoniesListTexts texts;
    auto art = load_art(session, texts);
    if (!view || !art) {
        return ui::Transition::stay();
    }

    ui::BuildListsScreen::Place place;
    if (colony) {
        const auto row = std::ranges::find(view->rows, *colony, &sim::ColoniesListRow::colony);
        place.where = row != view->rows.end() ? printed(session, row->planet_name) : std::string{};
        const auto& saved = session.save->colonies[*colony].queue;
        if (build != nullptr) {
            const auto& queue = build->editor().queue();
            place.queue.assign(queue.begin(), queue.end());
        } else {
            place.queue.assign(saved.begin(), saved.begin() + sim::kQueueSlots);
        }
        if (const BuildWait* wait = waiting_at(session, *colony)) {
            place.waiting = wait->items;
        }
    }

    ui::BuildListsScreen::Hooks hooks;
    hooks.changed = [&session](const std::vector<BuildList>& lists) {
        session.build_lists = lists;
        if (session.remember_build_lists) {
            session.remember_build_lists(lists);
        }
    };
    const auto put = [&session, say = std::move(say)](const BuildList& list, const std::vector<std::uint16_t>& on) {
        ListResult all;
        for (const std::uint16_t c : on) {
            const ListResult r = put_on_colony(session, c, list.items);
            all.added += r.added;
            all.waiting += r.waiting;
            all.replaced += r.replaced;
        }
        say(result_text(list.name, on.size(), all, false), result_text(list.name, on.size(), all, true));
        OPENMOO2_LOG_DEBUG("app", "build list put on {} colonies: {} ordered, {} waiting", on.size(), all.added,
                           all.waiting);
    };
    if (colony) {
        hooks.forget = [&session, c = *colony] { forget_waiting(session, c); };
        hooks.use = [&session, build, put, c = *colony](const BuildList& list) -> ui::Transition {
            if (build == nullptr) {
                put(list, {c});
                return ui::Transition::pop();
            }
            // The edits of the build screen count as if OK had been pressed, with its question about endless orders
            // (#1711); it then shows the new queue.
            return build->settle_endless([&session, build, put, c, list] {
                if (store_build_edits(session, *build)) {
                    put(list, {c});
                    show_build_queue(session, *build);
                }
            });
        };
    } else if (!view->rows.empty()) {
        std::vector<ui::BuildTargetsScreen::Colony> rows;
        for (const sim::ColoniesListRow& row : view->rows) {
            rows.push_back({.colony = row.colony,
                            .name = printed(session, row.planet_name),
                            .note = printed(session, texts.item_name(row))});
        }
        std::ranges::sort(rows, {}, [](const auto& row) { return ui::fold_for_search(row.name, false); });
        hooks.use = [art = *art, rows = std::move(rows), put](const BuildList& list) -> ui::Transition {
            return ui::Transition::replace(std::make_unique<ui::BuildTargetsScreen>(
                art, list.name, rows, [put, list](const std::vector<std::uint16_t>& on) {
                    put(list, on);
                    return ui::Transition::pop();
                }));
        };
    }
    return ui::Transition::push(std::make_unique<ui::BuildListsScreen>(std::move(*art), session.build_lists,
                                                                       std::move(place), std::move(hooks)));
}

}  // namespace openmoo2::app
