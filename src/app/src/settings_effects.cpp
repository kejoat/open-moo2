// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "settings_effects.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "battle_questions.hpp"
#include "door_seat.hpp"
#include "game_inputs.hpp"
#include "job_memory.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/growing_box.hpp"
#include "openmoo2/ui/map_zoom.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kHOutpostNotice = 0xD9;  // "<planet> is an outpost": there is no colony screen

// The same mark once more, after an order before it was taken back.
template <typename Change>
UndoHistory::Again mark_again(Change change) {
    return [change = std::move(change)](Session& session) {
        auto next = std::make_shared<save::SaveFile>(*session.save);
        (void)change(*next);
        session.save = std::move(next);
    };
}

// Many looks at the same place in a turn are one to repeat, not hundreds (#2268).
UndoHistory::Same same_mark(const ScreenMark& what) {
    return {.own = UndoHistory::Own::mark,
            .number = static_cast<std::uint64_t>(what.kind) << 32U | static_cast<std::uint64_t>(what.value) << 16U |
                      what.number};
}

// Changes the running game outside a command: a mark of the screens, nothing a rule reads and no playing (note_look).
// `change` is kept for later: it must own what it uses. `what`: the same for the computer that decides, when that is
// another one (door.hpp). `by_player`: he has set something himself, so it is kept like an order. `again`: how it is
// made once more after an order before it was taken back, when that is not simply the same.
template <typename Change>
auto mark(Session& session, const ScreenMark& what, Change change, bool by_player = false,
          UndoHistory::Again again = {}) {
    session.undo.observe(session);
    if (session.door) {
        const auto far = [&session, &what, &again] {
            session.door->mark(session, what);
            session.undo.absorb(session,
                                again ? again
                                      : [what](Session& s) {
                                            if (s.door) {
                                                s.door->mark(s, what);
                                            }
                                        },
                                same_mark(what));
        };
        if constexpr (std::is_void_v<decltype(change(std::declval<save::SaveFile&>()))>) {
            far();
            return;
        } else {
            save::SaveFile shown = *session.save;  // the answer to the click stands in his copy
            auto result = change(shown);
            far();
            return result;
        }
    }
    const std::shared_ptr<const save::SaveFile> before = session.save;
    const bool look = !by_player && only_looked(session);
    auto next = std::make_shared<save::SaveFile>(*session.save);
    const auto store = [&] {
        session.save = std::move(next);
        keep_jobs(session, before);
        session.undo.absorb(session, again ? again : mark_again(change), same_mark(what));
        if (look) {
            note_look(session);
        }
    };
    if constexpr (std::is_void_v<decltype(change(*next))>) {
        change(*next);
        store();
    } else {
        auto result = change(*next);
        store();
        return result;
    }
}

}  // namespace

// See the header.
std::optional<ui::Transition> outpost_notice(Session& session, std::uint16_t colony) {
    if (!session.save || !session.assets || colony >= session.save->colonies.size() ||
        session.save->colonies[colony].raw[save::kColonyOutpostOffset] == 0) {
        return std::nullopt;
    }
    const std::uint16_t planet = session.save->colonies[colony].planet;
    if (planet >= session.save->planets.size()) {
        OPENMOO2_LOG_WARN("app", "outpost notice: colony {} on planet {} of {}", colony, planet,
                          session.save->planets.size());
        return ui::Transition::stay();
    }
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    auto h = session.assets->h_strings();
    if (!art || !fonts || !h) {
        return cannot_open(session, !art ? art.error() : !fonts ? fonts.error() : h.error());
    }
    OPENMOO2_LOG_DEBUG("app", "outpost notice: colony {}, planet {}", colony, planet);
    const std::string name = printed_planet_name(session, session.save->planets[planet].star, planet);
    const auto format = (*h)->at(kHOutpostNotice);
    return ui::Transition::push(
        std::make_unique<ui::NoticeBoxScreen>(*art, *fonts,
                                              format_game_text(format ? std::string_view{*format} : std::string_view{},
                                                               std::array<FormatArg, 1>{std::string_view{name}}),
                                              ui::kNoticeTextBase));
}

std::optional<std::uint16_t> colony_of_star(Session& session, std::size_t star) {
    return mark(
        session, {.kind = ScreenMark::Kind::star_opened, .number = static_cast<std::uint16_t>(star)},
        [star, viewer = session.viewer](save::SaveFile& game) { return save::colony_to_open(game, star, viewer); });
}

// With "auto select colony" on, a click on a star opens a colony there at once; none = show the star.
std::optional<ui::Transition> open_colony_at_once(Session& session, std::size_t star) {
    constexpr std::uint8_t kBlackHole = 6;
    if (!session.options.auto_select_colony || !session.save || !session.assets || star >= session.save->stars.size() ||
        session.save->stars[star].color == kBlackHole) {
        return std::nullopt;
    }
    const auto colony = colony_of_star(session, star);
    if (!colony) {
        return std::nullopt;
    }
    OPENMOO2_LOG_DEBUG("app", "auto select colony: colony {} at star {}", *colony, star);
    if (auto notice = outpost_notice(session, *colony)) {
        return notice->next ? std::move(notice) : std::nullopt;  // without its pictures: the star
    }
    auto screen = open_colony_screen(session, *colony);
    if (!screen) {
        OPENMOO2_LOG_WARN("app", "{}", screen.error());
        return std::nullopt;
    }
    return ui::Transition::push(std::move(*screen));
}

// Opens a window with the growing frame when "expanding help" is on.
ui::Transition grow_open(const Session& session, render::Point from, render::Rect box, ui::Transition opened,
                         render::Point frame_shift) {
    if (!session.options.expanding_help || opened.kind != ui::Transition::Kind::push || !opened.next || !session.save) {
        return opened;
    }
    auto frame =
        std::make_unique<ui::GrowingBoxScreen>(from, box, session.save->header.rng_seed, std::move(opened.next));
    frame->set_frame_shift(frame_shift.x, frame_shift.y);
    return ui::Transition::push(std::move(frame));
}

namespace {

// The classic map as it is seen now: its scale and its corner.
ui::MapViewport classic_view(const Session& session, const save::GalaxyBlock& block) {
    ui::MapViewport view = ui::MapViewport::whole_galaxy(block.whole_galaxy_scale, block.zoom_cap);
    if (session.map_zoom.scale != 0) {
        view.scale = session.map_zoom.scale;
        view.x = static_cast<std::int16_t>(session.map_zoom.corner.x);
        view.y = static_cast<std::int16_t>(session.map_zoom.corner.y);
    }
    return view;
}

// Whether a star stands inside the map's window there (0x8A188).
bool in_sight(render::Point at) noexcept {
    constexpr int kLeft = 21, kRight = 527, kTop = 21, kBottom = 421;
    return at.x > kLeft && at.x < kRight && at.y > kTop && at.y < kBottom;
}

// Goes to the star when the original does, and returns its place in the window; none = no window of a star here.
std::optional<render::Point> go_to_star(Session& session, int star, bool grows) {
    if (session.program_is_remake() || !session.save || star < 0 ||
        static_cast<std::size_t>(star) >= session.save->stars.size()) {
        return std::nullopt;
    }
    const auto block = save::read_galaxy_block(*session.save, session.save_name);
    if (!block) {
        OPENMOO2_LOG_WARN("app", "the window of star {}: {}", star, block.error().message);
        return std::nullopt;
    }
    const save::Star& s = session.save->stars[static_cast<std::size_t>(star)];
    render::Point at = classic_view(session, *block).to_screen(s.x, s.y);
    if (session.map_zoom.scale != 0 && (in_sight(at) || grows) && !rule_option_on(session, "fix.ui.map_stays")) {
        session.map_zoom = ui::centred_at(
            session.map_zoom, {s.x, s.y},
            {.width = block->galaxy_width, .height = block->galaxy_height, .whole_scale = block->whole_galaxy_scale});
        at = classic_view(session, *block).to_screen(s.x, s.y);
        OPENMOO2_LOG_DEBUG("app", "the map goes to star {}: corner {},{}", star, session.map_zoom.corner.x,
                           session.map_zoom.corner.y);
    }
    return at;
}

}  // namespace

void show_star_of_window(Session& session, int star) {
    (void)go_to_star(session, star, false);
}

ui::Transition open_at_star(Session& session, int star, render::Size picture, ui::Transition opened) {
    if (opened.kind != ui::Transition::Kind::push || !opened.next) {
        return opened;
    }
    const auto from = go_to_star(session, star, session.options.expanding_help);
    if (!from || !in_sight(*from)) {  // the map stayed where it was: there is no star the window could grow out of
        return opened;
    }
    const render::Rect box{ui::kScreenSize.w / 2 - picture.w / 2, ui::kScreenSize.h / 2 - picture.h / 2, picture.w,
                           picture.h};
    return grow_open(session, *from, box, std::move(opened), {});
}

std::unique_ptr<ui::Screen> open_at_star(Session& session, int star, render::Size picture,
                                         std::unique_ptr<ui::Screen> opened) {
    return std::move(open_at_star(session, star, picture, ui::Transition::push(std::move(opened))).next);
}

int star_of_tax_box(const Session& session) {
    if (!session.save || session.viewer >= session.save->players.size()) {
        return -1;
    }
    constexpr std::size_t kHomePlanet = 0x29;
    const auto& raw = session.save->players[session.viewer].raw;
    const int planet = static_cast<std::int16_t>(raw[kHomePlanet] | (raw[kHomePlanet + 1] << 8));
    // Without a home world the first star of the table.
    return planet < 1 || static_cast<std::size_t>(planet) >= session.save->planets.size()
               ? 0
               : session.save->planets[static_cast<std::size_t>(planet)].star;
}

int star_of_leader_offer(const Session& session) {
    constexpr std::size_t kCapital = 0x13F;
    if (!session.save) {
        return -1;
    }
    const save::SaveFile& game = *session.save;
    int colony = -1;
    // The capital, else one of the empire's colonies by lot (0xC5F5C): the last one whose draw is a 1. A copy of the
    // generator tells which, for the same draws are made in the game when the offer is answered (#1399).
    sim::Rng rng(game.header.rng_seed);
    std::uint32_t own = 0;
    const std::size_t count = std::min<std::size_t>(game.header.colony_slot_high_water, game.colonies.size());
    for (std::size_t c = 0; c < count; ++c) {
        if (game.colonies[c].owner != session.viewer) {
            continue;
        }
        if (game.colonies[c].raw[kCapital] != 0) {
            colony = static_cast<int>(c);
            break;
        }
        if (rng.rnd(++own) == 1) {
            colony = static_cast<int>(c);
        }
    }
    // The number of the colony is taken for that of a planet, as in the original (seen there 2026-12-29, #2277).
    return colony < 0 || static_cast<std::size_t>(colony) >= game.planets.size()
               ? -1
               : game.planets[static_cast<std::size_t>(colony)].star;
}

// Takes the growing frame off again.
ui::Transition box_at_once(ui::Transition opened) {
    if (auto* frame = dynamic_cast<ui::GrowingBoxScreen*>(opened.next.get())) {
        opened.next = frame->take_box();
    }
    return opened;
}

// Remembers which colony was opened last.
void note_colony_opened(Session& session, std::uint16_t colony) {
    OPENMOO2_LOG_TRACE("app", "colony {} noted as opened", colony);
    mark(session, {.kind = ScreenMark::Kind::colony_opened, .number = colony},
         [colony, viewer = session.viewer](save::SaveFile& game) { save::note_colony_opened(game, colony, viewer); });
}

// Colonists still in hand when the colony screen closes go back.
void leave_colonists_in_hand(Session& session, std::uint16_t colony, std::uint8_t pop) {
    std::shared_ptr<const sim::TurnRules> rules = play_rules(session);
    if (!rules) {
        return;
    }
    OPENMOO2_LOG_DEBUG("app", "colony {}: colonists in hand put back, pop {}", colony, pop);
    const auto put_back = [rules, colony, viewer = session.viewer](save::SaveFile& game, std::uint8_t from) {
        if (auto left = save::with_colonists_put_back(game, *rules, viewer, colony, from)) {
            game = std::move(*left);
        } else {
            OPENMOO2_LOG_WARN("app", "colonists of colony {} put back: {}", colony, left.error().message);
        }
    };
    // Who they are: an order that is taken back later can have changed the list, and others stand at that place then
    // (#2259). The place comes from another computer, too, so it may be none.
    std::uint32_t word = 0;
    std::size_t count = 0;
    const std::size_t at = save::kColonyPopOffset + 4 * std::size_t{pop};
    if (colony < session.save->colonies.size() && at + 1 < session.save->colonies[colony].raw.size()) {
        const auto& raw = session.save->colonies[colony].raw;
        word = raw[at] | static_cast<std::uint32_t>(raw[at + 1]) << 8U;
        count = save::colonists_like(*session.save, colony, pop, word);
    }
    mark(
        session, {.kind = ScreenMark::Kind::colonists_back, .number = colony, .value = pop},
        [put_back, pop](save::SaveFile& game) { put_back(game, pop); }, false,
        [put_back, colony, word, count](Session& s) {
            const auto now = save::last_colonists_like(*s.save, colony, word, count);
            if (!now) {
                return;
            }
            if (s.door) {
                s.door->mark(s, {.kind = ScreenMark::Kind::colonists_back, .number = colony, .value = *now});
                return;
            }
            mark_again([put_back, from = *now](save::SaveFile& game) { put_back(game, from); })(s);
        });
}

// Recalculates one colony after a change on its screen.
void calculate_colony(Session& session, std::uint16_t colony) {
    std::shared_ptr<const sim::TurnRules> rules = play_rules(session);
    if (!rules) {
        return;
    }
    OPENMOO2_LOG_TRACE("app", "colony {} calculated again", colony);
    auto memory = std::make_shared<sim::JobMemory>();
    if (!rules->small.fix_job_memory) {
        if (const auto state = save::to_turn_state(*session.save, session.save_name)) {
            *memory = jobs_remembered(session, *state, *rules);
        }
    }
    mark(session, {.kind = ScreenMark::Kind::colony_calculated, .number = colony},
         [rules, colony, memory, viewer = session.viewer](save::SaveFile& game) {
             if (auto done = save::with_colony_calculated(game, *rules, viewer, colony, "<save>", memory.get())) {
                 game = std::move(*done);
             } else {
                 OPENMOO2_LOG_WARN("app", "colony {} calculated: {}", colony, done.error().message);
             }
         });
    if (!session.door) {
        remember_jobs(session, session.save, *memory);
    }
}

// The colony's notice has been seen.
void clear_colony_notice(Session& session, std::uint16_t colony) {
    OPENMOO2_LOG_TRACE("app", "colony {}: notice cleared", colony);
    mark(session, {.kind = ScreenMark::Kind::notice_read, .number = colony},
         [colony](save::SaveFile& game) { save::clear_colony_notice(game, colony); });
}

// The info screen's chosen graphs and page stay in the game.
ui::InfoScreen::Keep keep_info_screen(Session& session) {
    return {.graphs =
                [&session](const std::array<bool, sim::kHistoryGraphs>& graphs, bool clicked) {
                    OPENMOO2_LOG_DEBUG("app", "info screen: graphs chosen by the player: {}", clicked);
                    unsigned bits = 0;
                    for (std::size_t g = 0; g < graphs.size(); ++g) {
                        bits |= graphs[g] ? 1U << g : 0U;
                    }
                    mark(
                        session, {.kind = ScreenMark::Kind::info_graphs, .value = static_cast<std::uint8_t>(bits)},
                        [graphs, viewer = session.viewer](save::SaveFile& game) {
                            save::set_info_graphs(game, viewer, graphs);
                        },
                        clicked);
                },
            .page =
                [&session](ui::InfoPage shown) {
                    const ui::InfoPage page = ui::kept_page(shown);  // a save knows the original's pages only
                    OPENMOO2_LOG_DEBUG("app", "info screen: page {}", static_cast<int>(page));
                    mark(session, {.kind = ScreenMark::Kind::info_page, .value = static_cast<std::uint8_t>(page)},
                         [page, viewer = session.viewer](save::SaveFile& game) {
                             save::set_info_page(game, viewer, static_cast<std::size_t>(page));
                         });
                }};
}

}  // namespace openmoo2::app
