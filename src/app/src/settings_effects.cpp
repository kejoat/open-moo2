// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "settings_effects.hpp"

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "battle_questions.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/growing_box.hpp"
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

// Changes the running game outside a command: a mark of the screens, nothing a rule reads. `change` is kept for later:
// it must own what it uses.
template <typename Change>
auto mark(Session& session, Change change) {
    session.undo.observe(session);
    auto next = std::make_shared<save::SaveFile>(*session.save);
    if constexpr (std::is_void_v<decltype(change(*next))>) {
        change(*next);
        session.save = std::move(next);
        session.undo.absorb(session, mark_again(change));
    } else {
        auto result = change(*next);
        session.save = std::move(next);
        session.undo.absorb(session, mark_again(change));
        return result;
    }
}

}  // namespace

std::optional<ui::Transition> open_colony_at_once(Session& session, std::size_t star) {
    constexpr std::uint8_t kBlackHole = 6;
    if (!session.options.auto_select_colony || !session.save || !session.assets || star >= session.save->stars.size() ||
        session.save->stars[star].color == kBlackHole) {
        return std::nullopt;
    }
    const auto colony = mark(session, [star, viewer = session.viewer](save::SaveFile& game) {
        return save::colony_to_open(game, star, viewer);
    });
    if (!colony) {
        return std::nullopt;
    }
    const save::Colony& record = session.save->colonies[*colony];
    if (record.raw[save::kColonyOutpostOffset] != 0) {
        auto art = ui::load_notice_box_art(*session.assets);
        auto fonts = session.assets->fonts();
        auto h = session.assets->h_strings();
        if (!art || !fonts || !h) {
            OPENMOO2_LOG_WARN("app", "outpost notice: {}", !art ? art.error() : !fonts ? fonts.error() : h.error());
            return std::nullopt;
        }
        const std::string planet = printed_planet_name(session, static_cast<std::uint16_t>(star), record.planet);
        const auto format = (*h)->at(kHOutpostNotice);
        return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(
            *art, *fonts,
            format_game_text(format ? std::string_view{*format} : std::string_view{},
                             std::array<FormatArg, 1>{std::string_view{planet}}),
            ui::kNoticeTextBase));
    }
    auto screen = open_colony_screen(session, *colony);
    if (!screen) {
        OPENMOO2_LOG_WARN("app", "{}", screen.error());
        return std::nullopt;
    }
    return ui::Transition::push(std::move(*screen));
}

ui::Transition grow_open(const Session& session, render::Point from, render::Rect box, ui::Transition opened,
                         std::int32_t frame_shift) {
    if (!session.options.expanding_help || opened.kind != ui::Transition::Kind::push || !opened.next || !session.save) {
        return opened;
    }
    auto frame =
        std::make_unique<ui::GrowingBoxScreen>(from, box, session.save->header.rng_seed, std::move(opened.next));
    frame->set_frame_shift(frame_shift);
    return ui::Transition::push(std::move(frame));
}

ui::Transition box_at_once(ui::Transition opened) {
    if (auto* frame = dynamic_cast<ui::GrowingBoxScreen*>(opened.next.get())) {
        opened.next = frame->take_box();
    }
    return opened;
}

void note_colony_opened(Session& session, std::uint16_t colony) {
    mark(session,
         [colony, viewer = session.viewer](save::SaveFile& game) { save::note_colony_opened(game, colony, viewer); });
}

void leave_colonists_in_hand(Session& session, std::uint16_t colony, std::uint8_t pop) {
    std::shared_ptr<const sim::TurnRules> rules = session_turn_rules(session);
    if (!rules) {
        return;
    }
    mark(session, [rules, colony, pop, viewer = session.viewer](save::SaveFile& game) {
        if (auto left = save::with_colonists_put_back(game, *rules, viewer, colony, pop)) {
            game = std::move(*left);
        } else {
            OPENMOO2_LOG_WARN("app", "colonists of colony {} put back: {}", colony, left.error().message);
        }
    });
}

void calculate_colony(Session& session, std::uint16_t colony) {
    std::shared_ptr<const sim::TurnRules> rules = session_turn_rules(session);
    if (!rules) {
        return;
    }
    mark(session, [rules, colony, viewer = session.viewer](save::SaveFile& game) {
        if (auto done = save::with_colony_calculated(game, *rules, viewer, colony)) {
            game = std::move(*done);
        } else {
            OPENMOO2_LOG_WARN("app", "colony {} calculated: {}", colony, done.error().message);
        }
    });
}

void clear_colony_notice(Session& session, std::uint16_t colony) {
    mark(session, [colony](save::SaveFile& game) { save::clear_colony_notice(game, colony); });
}

ui::InfoScreen::Keep keep_info_screen(Session& session) {
    return {.graphs =
                [&session](const std::array<bool, sim::kHistoryGraphs>& graphs) {
                    mark(session, [graphs, viewer = session.viewer](save::SaveFile& game) {
                        save::set_info_graphs(game, viewer, graphs);
                    });
                },
            .page =
                [&session](ui::InfoPage page) {
                    mark(session, [page, viewer = session.viewer](save::SaveFile& game) {
                        save::set_info_page(game, viewer, static_cast<std::size_t>(page));
                    });
                }};
}

}  // namespace openmoo2::app
