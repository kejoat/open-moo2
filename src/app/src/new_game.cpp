// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The new-game flow of the program: main menu -> options -> race selection -> generated galaxy map (issue #135,
// docs/re/new-game.md).
#include "openmoo2/sim/new_game.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <system_error>

#include "game_inputs.hpp"
#include "home_star.hpp"
#include "mod_scripts.hpp"
#include "new_game_draws.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/german_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/advanced_start.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/mod_switches.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "running_session.hpp"
#include "shown_names.hpp"
#include "switch_asks.hpp"
#include "translated_sentences.hpp"

namespace openmoo2::app {

void set_new_game_switches(const std::vector<std::string>& chosen, save::NewGameStateInput& in) {
    const auto on = [&chosen](std::string_view id) { return std::ranges::find(chosen, id) != chosen.end(); };
    in.post_warp_start = on("opt.newgame.post_warp_start");
    in.room_for_ships = on("opt.newgame.room_for_ships");
    in.no_repair_offer = on("fix.research.repair_tech_offer");
}

namespace {

// The texts and records of the player's data that the state of a new game needs (docs/re/new-game-state.md): race names
// (E strings 645 + race), the hull class names (tech name list 542..547), the colony ship's name
// (Assets::support_ship_names), the scout's (KENTEXT1 message 4), the monster ship names (E strings), the leader pool.
constexpr std::size_t kRaceNameString = 645;
constexpr std::array<std::size_t, 6> kHullNameIndex{542, 543, 544, 545, 546, 547};
constexpr std::size_t kScoutNameMessage = 4;
constexpr std::array<std::size_t, save::kMonsterKinds> kMonsterNameString{659, 173, 246, 272, 281, 324};

// Collects what build_new_game_save() needs: the generated galaxy and the texts of the player's data.
Expected<save::NewGameStateInput, std::string> state_input(
    Session& session, const content::NewGameData& data, const sim::NewGameSettings& settings, std::uint32_t seed,
    const sim::NewGameStart& start, const sim::GeneratedGalaxy& galaxy, const sim::GalaxyInputs& inputs,
    std::span<const NewGameChoices> humans, const NewGameSet& rules) {
    save::NewGameStateInput in;
    in.settings = settings;
    in.seed = seed;
    in.start = start;
    in.galaxy = galaxy;
    in.human_ruler = humans.front().ruler_name;
    for (const NewGameChoices& human : humans) {
        in.custom_race_names.push_back(human.custom_picks ? std::optional{human.custom_name} : std::nullopt);
    }
    for (const NewGameChoices& human : humans.subspan(1)) {
        in.more_rulers.push_back(human.ruler_name);
    }
    in.star_names = inputs.star_names;
    in.home_star_names = data.home_star_names;
    in.guarded_star_name = content::kGuardedStarName;
    in.ruler_names = data.ruler_names;
    auto estr = session.assets->data_e_strings();  // the save keeps the names of the data
    if (!estr) {
        return Unexpected<std::string>{estr.error()};
    }
    for (std::size_t r = 0; r < sim::kRaceCount; ++r) {
        auto n = (*estr)->at(kRaceNameString + r);
        in.race_names.push_back(n ? std::string{*n} : std::string{});
    }
    for (std::size_t k = 0; k < save::kMonsterKinds; ++k) {
        auto n = (*estr)->at(kMonsterNameString[k]);
        in.monster_names[k] = n ? std::string{*n} : std::string{};
    }
    auto names = content::load_ship_names(*session.files);
    if (!names) {
        return Unexpected<std::string>{names.error()};
    }
    in.ship_names = std::move(*names);
    auto tech = session.assets->tech_names();
    if (!tech) {
        return Unexpected<std::string>{tech.error()};
    }
    for (const std::size_t k : kHullNameIndex) {
        in.hull_names.push_back(k < (*tech)->size() ? (**tech)[k] : std::string{});
    }
    auto support = session.assets->support_ship_names();
    if (!support) {
        return Unexpected<std::string>{support.error()};
    }
    in.colony_ship_name = std::move(support->colony);
    auto scout = session.assets->data_message("KENTEXT1.LBX", kScoutNameMessage);
    if (!scout) {
        return Unexpected<std::string>{scout.error()};
    }
    in.scout_name = std::move(*scout);
    auto pool = content::load_leader_pool(*session.files, session.assets->language());
    if (!pool) {
        return Unexpected<std::string>{pool.error()};
    }
    in.leader_pool = std::move(*pool);
    set_new_game_switches(session.new_game_rule_options, in);
    in.room_for_planets = session.program_is_remake();
    in.new_game = &rules.new_game;
    in.research = &rules.research;
    in.design = &rules.design;
    in.economy = &rules.economy;
    in.leaders = &rules.leaders;
    in.ai = &rules.ai;
    in.movement = &rules.movement;
    in.turn_small = &rules.small;
    in.diplomacy = &rules.diplomacy;
    return in;
}

// The text for a new game that cannot start, in the player's language: shown over the screen he is on, and the error.
std::string refuse_new_game(Session& session, std::string_view english, std::string_view german) {
    const std::string text{session.language == Language::german ? german : english};
    session.data_notice = render::utf8_to_font_text(text);
    return text;
}

// No game can be made of these rule tables (#937): the player is told, the log has `error` with the table's name. With
// the shipped tables nobody has seen this; the player's own can ask for a galaxy that cannot be.
std::string refuse_tables(Session& session, const std::string& error) {
    if (session.rules.identity().own && !session.new_game_mods.changes.empty()) {  // either may be it (#2157)
        refuse_new_game(
            session,
            "No game can begin with your rule tables and the mods that are switched on. The log file names the "
            "table to look at.",
            "Mit deinen Regeltabellen und den eingeschalteten Mods kann kein Spiel beginnen. Die Logdatei "
            "nennt die Tabelle, um die es geht.");
    } else if (session.rules.identity().own) {
        refuse_new_game(session, "No game can begin with your rule tables. The log file names the table to look at.",
                        "Mit deinen Regeltabellen kann kein Spiel beginnen. Die Logdatei nennt die Tabelle, um die "
                        "es geht.");
    } else if (!session.new_game_mods.changes.empty()) {
        refuse_new_game(session,
                        "No game can begin with the numbers of the mods that are switched on. The log file names the "
                        "table to look at.",
                        "Mit den Zahlen der eingeschalteten Mods kann kein Spiel beginnen. Die Logdatei nennt die "
                        "Tabelle, um die es geht.");
    } else {
        refuse_new_game(session, "This galaxy could not be made. Please start the new game once more.",
                        "Diese Galaxie ließ sich nicht erzeugen. Bitte beginne das neue Spiel noch einmal.");
    }
    return error;
}

// Why a new game could not be opened again from a save; empty = it can.
std::string unreadable_game(const Session& session, const save::SaveFile& game) {
    if (const auto read = save::to_game_state(game, "new game"); !read) {
        return read.error().message;
    }
    if (session.game_is_classic()) {
        if (const auto other = save::check_original_layout(game, "new game")) {
            return other->message;
        }
    }
    return {};
}

// The seed of a game without --seed.
std::uint32_t clock_seed() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

// What the screen of the custom race gives: its picks and the name typed for it.
struct CustomChoice {
    std::array<std::int8_t, sim::kPickBytes> picks{};
    std::string name{};
    bool again = false;  // its sheet was opened with the last race's button, not with a picture
};

using Humans = std::shared_ptr<HotseatHumans>;  // the humans chosen so far, null = a game of one

// What the other humans at the computer have chosen already, and Escape: back to the list of them.
std::array<bool, ui::kRaceButtons> races_taken(const Humans& humans) {
    std::array<bool, ui::kRaceButtons> taken{};
    for (const NewGameChoices& human : humans ? humans->chosen : std::vector<NewGameChoices>{}) {
        taken[human.race % sim::kRaceCount] = true;
    }
    return taken;
}
std::function<ui::Transition()> back_to_humans(const Options& options, Session& session, const Humans& humans) {
    if (!humans) {
        return {};
    }
    return humans->leave ? humans->leave
                         : [&options, &session, humans] { return hotseat_players(options, session, humans); };
}

// Race -> ruler name -> banner; each screen leads to the next, the last one starts the game.
ui::Transition choose_ruler(const Options& options, Session& session, const sim::NewGameSettings& settings,
                            const Humans& humans, std::uint8_t race, const std::optional<CustomChoice>& custom);

// Whether a repair is chosen for the game that is being started.
bool chosen_for_new_game(const Session& session, std::string_view id) {
    return std::ranges::find(session.new_game_rule_options, id) != session.new_game_rule_options.end();
}

}  // namespace

bool last_race_hidden_for_several(const Session& session) {
    return chosen_for_new_game(session, "fix.ui.no_last_race_button_multiplayer");
}

bool custom_button_keeps_label(const Session& session) {
    return chosen_for_new_game(session, "fix.ui.race_selection_custom_button");
}

sim::Halves last_race_halves(const Session& session) {
    return chosen_for_new_game(session, "fix.ui.last_race_text") ? sim::Halves::fixed : sim::Halves::original;
}

namespace {

// The custom race used last: from the session, else from its file; none = no game was started with one.
std::optional<sim::LastRace> last_custom_race(Session& session) {
    if (session.last_race || session.last_race_file.empty()) {
        return session.last_race;
    }
    const auto text = read_file_text(session.last_race_file, kSmallFile, kPatience);
    if (!text) {
        OPENMOO2_LOG_DEBUG("app", "no last custom race yet: {}: {}", log::path_str(session.last_race_file),
                           text.error().text());
        if (const auto why = text.error().why; why != ReadError::Why::missing) {
            session.file_notices.add(
                why == ReadError::Why::unreadable ? FileNotice::Kind::race_unread : FileNotice::Kind::race_damaged,
                session.last_race_file);
        }
        return std::nullopt;
    }
    auto race = sim::parse_last_race(*text);
    if (!race) {
        OPENMOO2_LOG_WARN("app", "'{}' is ignored: {}", log::path_str(session.last_race_file), race.error());
        session.file_notices.add(FileNotice::Kind::race_damaged, session.last_race_file);
        return std::nullopt;
    }
    // The name was typed with data of another language perhaps (#2149).
    if (const auto here = names_shown(session); here && race->letters) {
        race->name = render::turned_name(race->name, *race->letters, *here);
    }
    race->letters.reset();
    session.last_race = std::move(*race);
    return session.last_race;
}

// Keeps a custom race for the next game; as in the original as soon as its banner is chosen.
void keep_custom_race(Session& session, const sim::LastRace& race) {
    session.last_race = race;
    if (session.last_race_file.empty()) {
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories(session.last_race_file.parent_path(), ec);
    sim::LastRace kept = race;
    kept.letters = names_shown(session);
    const std::string text = sim::to_text(kept);
    if (const auto problem = openmoo2::replace_file(session.last_race_file, openmoo2::bytes_of(text))) {
        OPENMOO2_LOG_WARN("app", "last custom race: '{}': {}", log::path_str(session.last_race_file),
                          file_problem_text(*problem, text.size()));
    }
}

// Whether the picture choice offers the last race: not for several people with fix.ui.no_last_race_button_multiplayer.
std::optional<sim::LastRace> offered_last_race(Session& session, const Humans& humans) {
    if (humans && last_race_hidden_for_several(session)) {
        return std::nullopt;
    }
    return last_custom_race(session);
}

// The last race with its name as the screen shows it: one that was never typed is the picture's people's.
sim::LastRace shown_last_race(const Session& session, sim::LastRace race) {
    race.name = shown_race(session, race.name, race.picture);
    return race;
}

// How the race selection is reached: from the options, or back with Escape. `sheet`: from a race sheet that was opened
// with one of the pictures.
enum class RaceWay : std::uint8_t { forward, back, sheet };
ui::Transition choose_race(const Options& options, Session& session, const sim::NewGameSettings& settings,
                           const Humans& humans, RaceWay way = RaceWay::forward);

// The custom race screen with the picture, the picks and the name (`shown` unset = the picture's race) it opens with.
// `again`: these are of the last custom race. Escape in the ruler's name box leads back here with everything the player
// had set (0x5A3BC goes on after 0x5D2BB, seen 2026-12-25).
ui::Transition choose_picks(const Options& options, Session& session, const sim::NewGameSettings& settings,
                            const Humans& humans, std::uint8_t picture,
                            const std::array<std::int8_t, sim::kPickBytes>& start,
                            const std::optional<std::string>& shown, bool again) {
    auto art = ui::load_custom_race_art(*session.assets, new_game_race_rules(session), picture, true, again);
    if (!art) {
        return cannot_open(session, art.error());
    }
    sim::CustomRace opened = sim::CustomRace::from_picks(start);
    if (!session.program_is_classic()) {
        opened.limits = sim::race_limits_of(session.new_game_rule_options);
    }
    auto sheet = std::make_unique<ui::CustomRaceScreen>(
        std::move(*art), opened,
        [&options, &session, settings, humans, picture, again](const std::array<std::int8_t, sim::kPickBytes>& picks,
                                                               const std::string& name) -> ui::Transition {
            return choose_ruler(options, session, settings, humans, picture,
                                CustomChoice{picks, stored_race(session, name, picture), again});
        },
        shown);
    // The slip of the custom button's label after a sheet that was opened with a picture is Classic's alone.
    const RaceWay way = session.program_is_classic() && !again ? RaceWay::sheet : RaceWay::back;
    sheet->set_cancel(
        [&options, &session, settings, humans, way] { return choose_race(options, session, settings, humans, way); });
    return ui::Transition::replace(std::move(sheet));
}

// The custom race: the race pictures first, then the custom race screen with the picks of the picture's race.
ui::Transition choose_custom_picture(const Options& options, Session& session, const sim::NewGameSettings& settings,
                                     const Humans& humans) {
    const std::optional<sim::LastRace> last = offered_last_race(session, humans);
    const sim::Halves halves = last_race_halves(session);
    auto race_art = last ? ui::load_race_select_art(*session.assets, new_game_race_rules(session),
                                                    shown_last_race(session, *last), halves)
                         : ui::load_race_select_art(*session.assets, new_game_race_rules(session));
    if (!race_art) {
        return cannot_open(session, race_art.error());
    }
    auto screen = std::make_unique<ui::RaceSelectScreen>(
        shown_race_buttons(session, std::move(*race_art)),
        [&options, &session, settings, humans, last](std::uint8_t button) -> ui::Transition {
            const bool again = button == sim::kRaceCount && last;
            const std::uint8_t picture = again ? last->picture : button;
            OPENMOO2_LOG_DEBUG("app", "new game: custom race with the picture of race {}, the last one {}", picture,
                               again);
            if (again) {
                return choose_picks(options, session, settings, humans, picture, last->picks,
                                    shown_last_race(session, *last).name, true);
            }
            auto data = content::load_new_game_data(*session.files);
            if (!data) {
                return cannot_open(session, data.error());
            }
            return choose_picks(options, session, settings, humans, picture, data->picks[picture % sim::kRaceCount],
                                std::nullopt, false);
        },
        true);
    // No fade in the original, for several people either (seen 2026-12-30, #2640).
    screen->set_seat(races_taken(humans), [&options, &session, settings, humans] {
        return choose_race(options, session, settings, humans, RaceWay::back);
    });
    return ui::Transition::replace(std::move(screen));
}

// The banner screen; the last page, so the galaxy follows, or the next human, or the room of a network game.
ui::Transition choose_banner(const Options& options, Session& session, const sim::NewGameSettings& settings,
                             const Humans& humans, std::uint8_t race, const std::string& ruler,
                             const std::optional<CustomChoice>& custom) {
    // A random number (#705): the eight banners every game has, or the window would tell of more than eight empires.
    const std::size_t banner_count = settings.random_players ? sim::kBannerCount : sim::banner_count(settings.players);
    auto banners = ui::load_banner_art(*session.assets, race, custom.has_value(), banner_count);
    if (!banners) {
        return cannot_open(session, banners.error());
    }
    auto screen = std::make_unique<ui::BannerScreen>(
        std::move(*banners),
        [&options, &session, settings, humans, race, ruler, custom](std::uint8_t banner) -> ui::Transition {
            OPENMOO2_LOG_DEBUG("app", "new game: race {} with banner {}", race, banner);
            NewGameChoices chosen{.race = race, .ruler_name = ruler, .banner = banner};
            if (custom) {
                chosen.custom_picks = custom->picks;
                chosen.custom_name = custom->name;
                keep_custom_race(session, {.picture = race, .picks = custom->picks, .name = custom->name});
            }
            if (humans && humans->done) {
                return humans->done(chosen);
            }
            if (humans) {
                humans->chosen.push_back(chosen);
                ui::Transition next = hotseat_players(options, session, humans);
                if (next.kind == ui::Transition::Kind::stay) {
                    humans->chosen.pop_back();  // no game and no next window: he may choose again
                }
                return next;
            }
            auto map = start_new_game(options, session, settings, chosen);
            if (!map) {
                OPENMOO2_LOG_WARN("app", "{}", map.error());
                tell_data_stop(session, DataStop::start, map.error());
                return ui::Transition::stay();
            }
            return ui::Transition::replace(std::move(*map)).fading(true, false);
        });
    ui::BannersTaken taken{};
    for (std::size_t k = 0; humans && k < humans->chosen.size(); ++k) {
        taken.at(humans->chosen[k].banner % banner_count) = true;
    }
    // Escape: the name box again, with a newly proposed name, for one human as for several (seen 2026-12-25).
    screen->set_seat(taken, [&options, &session, settings, humans, race, custom] {
        return choose_ruler(options, session, settings, humans, race, custom);
    });
    return ui::Transition::replace(std::move(screen));
}

// The ruler name screen of a race, then the banner screen. The default name is one of the race's name list, drawn at
// random (hypothesis).
ui::Transition choose_ruler(const Options& options, Session& session, const sim::NewGameSettings& settings,
                            const Humans& humans, std::uint8_t race, const std::optional<CustomChoice>& custom) {
    OPENMOO2_LOG_DEBUG("app", "new game: race {} chosen, custom picks {}", race, custom.has_value());
    auto art = ui::load_ruler_name_art(*session.assets, race, custom.has_value());
    auto data = content::load_new_game_data(*session.files);
    if (!art || !data) {
        return cannot_open(session, !art ? art.error() : data.error());
    }
    const std::uint32_t pick = (options.seed.value_or(clock_seed()) >> 7) % content::kRulerNamesPerRace;
    const std::size_t index = static_cast<std::size_t>(race % sim::kRaceCount) * content::kRulerNamesPerRace + pick;
    std::string name = index < data->ruler_names.size() ? data->ruler_names[index] : std::string{};
    auto box = std::make_unique<ui::RulerNameScreen>(
        std::move(*art), std::move(name),
        [&options, &session, settings, humans, race, custom](const std::string& ruler) {
            return choose_banner(options, session, settings, humans, race, ruler, custom);
        });
    box->set_original_field(session.program_is_classic());
    box->set_cancel([&options, &session, settings, humans, race, custom] {
        if (custom) {
            const sim::LastRace mine =
                shown_last_race(session, {.picture = race, .picks = custom->picks, .name = custom->name});
            return choose_picks(options, session, settings, humans, race, mine.picks, mine.name, custom->again);
        }
        ui::Transition races = choose_race(options, session, settings, humans);
        return std::move(races).fading(false, false);  // the original goes back without a fade
    });
    return ui::Transition::replace(std::move(box));
}

// The race selection, also for every further human at the computer.
ui::Transition choose_race(const Options& options, Session& session, const sim::NewGameSettings& settings,
                           const Humans& humans, RaceWay way) {
    auto race_art = ui::load_race_select_art(*session.assets, new_game_race_rules(session));
    if (!race_art) {
        return cannot_open(session, race_art.error());
    }
    session.right_button = true;
    if (way == RaceWay::sheet && !custom_button_keeps_label(session)) {
        // The original makes the custom button anew with the label of the last race (0x5CAF8).
        auto slip = ui::load_race_select_art(*session.assets, new_game_race_rules(session), {}, sim::Halves::original);
        if (slip) {
            auto art = std::make_shared<ui::RaceSelectArt>(**race_art);
            art->buttons.back() = (*slip)->last_race_button;
            *race_art = std::move(art);
        }
    }
    auto race_screen = std::make_unique<ui::RaceSelectScreen>(
        shown_race_buttons(session, std::move(*race_art)),
        [&options, &session, settings, humans](std::uint8_t race) -> ui::Transition {
            if (race == sim::kRaceCount) {
                return choose_custom_picture(options, session, settings, humans);
            }
            return choose_ruler(options, session, settings, humans, race, std::nullopt);
        });
    if (humans) {
        race_screen->set_seat(races_taken(humans), back_to_humans(options, session, humans));
    } else {  // a game for one: the options are below (0x5C510)
        race_screen->set_seat({}, [] { return ui::Transition::pop().fading(true, true); });
    }
    if (way != RaceWay::forward) {
        return ui::Transition::replace(std::move(race_screen));  // the same screen in the original: no fade
    }
    race_screen->hide_portrait_until_tick();
    return ui::Transition::replace(std::move(race_screen)).fading(true, true);
}

static_assert(LastNewGame::kMostPlayers == sim::kMostPlayers);

// What the page before a new game opens with: the choices accepted last, also in an earlier run of the program (#952).
sim::NewGameSettings last_new_game(const Session& session, bool classic) {
    const LastNewGame& last = session.options.new_game;
    const int most = classic ? sim::kMaxPlayersChoice : sim::kMostPlayers;
    sim::NewGameSettings out;
    out.difficulty = static_cast<std::uint8_t>(std::clamp(last.difficulty, 0, sim::kDifficultyCount - 1));
    out.galaxy_size = static_cast<std::uint8_t>(std::clamp(last.galaxy_size, 0, sim::kGalaxySizeCount - 1));
    out.galaxy_age = static_cast<std::uint8_t>(std::clamp(last.galaxy_age, 0, sim::kGalaxyAgeCount - 1));
    out.players = static_cast<std::uint8_t>(std::clamp(last.players, int{sim::kMinPlayers}, most));
    out.random_players = !classic && last.random_players;
    out.tech_level = static_cast<std::uint8_t>(std::clamp(last.tech_level, 0, sim::kTechLevelCount - 1));
    out.tactical_combat = last.tactical_combat;
    out.random_events = last.random_events;
    out.antarans = last.antarans;
    return out;
}

// The number of empires that Classic keeps: its page ends at eight, so a higher number wished in the Remake stays as
// long as the page is left at eight.
std::uint8_t classic_wish(const Session& session, std::uint8_t accepted) {
    const int last = std::min(session.options.new_game.players, LastNewGame::kMostPlayers);
    return accepted == sim::kMaxPlayersChoice && last > accepted ? static_cast<std::uint8_t>(last) : accepted;
}

// Keeps accepted choices for the next new game. `players`: as many empires as the player wished, which can be more than
// the chosen galaxy holds.
void remember_new_game(Session& session, const sim::NewGameSettings& accepted, std::uint8_t players) {
    // Classic does not offer the random number: what was chosen in the Remake stays.
    const bool classic = session.program_is_classic();
    const LastNewGame now{.difficulty = accepted.difficulty,
                          .galaxy_size = accepted.galaxy_size,
                          .galaxy_age = accepted.galaxy_age,
                          .players = players,
                          .random_players = classic ? session.options.new_game.random_players : accepted.random_players,
                          .tech_level = accepted.tech_level,
                          .tactical_combat = accepted.tactical_combat,
                          .random_events = accepted.random_events,
                          .antarans = accepted.antarans};
    if (session.options.new_game == now) {
        return;
    }
    session.options.new_game = now;
    if (session.remember_options) {
        session.remember_options(session.options);
    }
}

// Remembers where the accepted rules of the new game are not as a mod wants them.
void keep_against_mods(Session& session, const sim::ModSwitches& by_mods) {
    if (session.program_is_classic()) {
        return;
    }
    std::vector<std::string> now = by_mods.against(session.new_game_rule_options, by_mods.remembered());
    if (now == session.rules_against_mods) {
        return;
    }
    session.rules_against_mods = std::move(now);
    if (session.remember_against_mods) {
        session.remember_against_mods(session.rules_against_mods);
    }
}

// The Rules window over the options screen; ACCEPT goes on to the race selection. `room` = the number of empires and
// what the galaxy holds, null in Classic.
ui::Transition open_new_game_rules(const Options& options, Session& session, const Humans& humans,
                                   const std::shared_ptr<sim::EmpireRoom>& room, const sim::NewGameSettings& accepted) {
    if (!session.rules) {
        OPENMOO2_LOG_WARN("app", "new game: the rule tables are not open");
        return ui::Transition::stay();
    }
    auto rules_art = ui::load_console_art(*session.assets);
    if (!rules_art) {
        return cannot_open(session, rules_art.error());
    }
    const sim::RuleMode mode = session.program_is_classic() ? sim::RuleMode::classic : sim::RuleMode::remake;
    const auto registry = sim::rule_option_registry();
    // A copy: BACK returns to the options screen with the number chosen there; ACCEPT takes the one of this window
    // along, for whoever comes back to that page with Escape.
    const auto empires = room ? std::make_shared<sim::EmpireRoom>(*room) : nullptr;
    sim::RememberedRules remembered = remembered_choice(session, mode);
    // The mods are read now: the screens behind this one show their numbers, and what is read here is what the game
    // begins with, whatever happens to the files.
    if (const std::string told = take_mods(options, session); !told.empty()) {
        session.data_notice = render::utf8_to_font_text(told);
    }
    // What the mods switch lies over the player's own choice, which stays as it is in the settings (#2942).
    const auto by_mods = std::make_shared<sim::ModSwitches>(session.new_game_mods.switches);
    by_mods->remember(session.rules_against_mods);
    auto window = std::make_unique<ui::RulesScreen>(
        std::move(*rules_art), registry, mode, std::move(remembered.enabled),
        [&options, &session, accepted, humans, mode, registry, room, empires,
         by_mods](const std::vector<std::string>& chosen) -> ui::Transition {
            auto valid = sim::validate_rule_options(registry, mode, chosen);
            if (!valid) {
                OPENMOO2_LOG_WARN("app", "{}", valid.error());
                return ui::Transition::stay();
            }
            session.new_game_rule_options = std::move(*valid);
            OPENMOO2_LOG_INFO("app", "new game: rule options [{}]", [&] {
                std::string ids;
                for (const std::string& id : session.new_game_rule_options) {
                    ids += ids.empty() ? id : ' ' + id;
                }
                return ids;
            }());
            if (session.remember_rules) {
                session.remember_rules(
                    mode == sim::RuleMode::classic,
                    sim::remembered_form(registry, mode, by_mods->own(session.new_game_rule_options)));
            }
            keep_against_mods(session, *by_mods);
            sim::NewGameSettings settings = accepted;
            if (empires) {
                settings.players = empires->players();
                settings.random_players = empires->random;
                *room = *empires;
                remember_new_game(session, settings, empires->wanted);  // the window can change the number
                OPENMOO2_LOG_INFO("app", "new game: {} empires, {} wanted, random {}, the galaxy has room for {}",
                                  settings.players, empires->wanted, empires->random, empires->most);
            }
            // --empires counts from here on, so that the windows behind this one show as many.
            if (options.empires > 0 && mode != sim::RuleMode::classic) {
                settings.players = static_cast<std::uint8_t>(options.empires);
                settings.random_players = false;
            }
            if (humans) {
                humans->settings = settings;
            }
            return choose_race(options, session, settings, humans);
        },
        session.language);
    window->set_newer(std::move(remembered.newer));
    window->set_mods(new_game_mod_names(session));
    window->set_mod_switches(by_mods, session.rules_against_mods);
    window->follow_mods([&options, &session, seen = std::make_shared<std::vector<std::string>>(session.mods),
                         switched = std::make_shared<unsigned>(
                             session.mods_switched)]() -> std::optional<ui::RulesWindowParts::ModsNow> {
        if (*seen == session.mods && *switched == session.mods_switched) {
            return std::nullopt;
        }
        *switched = session.mods_switched;
        if (const std::string told = take_mods(options, session); !told.empty()) {
            session.data_notice = render::utf8_to_font_text(told);
        }
        *seen = session.mods;  // those that are gone were struck off
        return ui::RulesWindowParts::ModsNow{.names = new_game_mod_names(session),
                                             .lines = session.new_game_mods.switches,
                                             .dimensions = dimensions_of(session)};
    });
    window->offer_galaxy_settings(empires, accepted.galaxy_size);  // Remake only (#169)
    window->follow_language([&session] { return session.language; });
    window->follow_dimensions(dimensions_of(session));
    if (humans) {
        window->no_council();  // several people at one computer
    }
    window->offer_own_sets([&session] { return &session.own_rules; }, true, keep_own_rules(session));
    return ui::Transition::push(std::move(window));
}

}  // namespace

// What a Rules window outside of the settings does with the player's own sets when it is accepted (#1686, #1687).
std::function<void(const OwnRuleSets&)> keep_own_rules(Session& session) {
    return [&session](const OwnRuleSets& sets) {
        session.own_rules = sets;
        if (session.remember_own_rules) {
            session.remember_own_rules(sets);
        }
    };
}

// How large a galaxy of a size (0..3) with these options is, by the tables of the session.
sim::DimensionsOf dimensions_of(const Session& session) {
    return [rules = new_game_rules(session)](std::uint8_t size, const sim::GalaxyOptions& options) {
        return rules ? sim::galaxy_dimensions(rules->galaxy, size, options) : sim::GalaxyDimensions{};
    };
}

// The next human of a hot seat chooses a race.
ui::Transition choose_next_human(const Options& options, Session& session, std::shared_ptr<HotseatHumans> humans) {
    const sim::NewGameSettings settings = humans->settings;
    return choose_race(options, session, settings, humans);
}

ui::Transition choose_other_banner(const Options& options, Session& session, std::shared_ptr<HotseatHumans> humans,
                                   const NewGameChoices& chosen) {
    const sim::NewGameSettings settings = humans->settings;
    const auto custom = chosen.custom_picks
                            ? std::optional{CustomChoice{*chosen.custom_picks, chosen.custom_name, true}}
                            : std::nullopt;
    return choose_banner(options, session, settings, humans, chosen.race, chosen.ruler_name, custom);
}

// Generates the galaxy, builds the new game's save and returns its first screen; one entry of `humans` per human.
Expected<std::unique_ptr<ui::Screen>, std::string> start_new_game(const Options& options, Session& session,
                                                                  const sim::NewGameSettings& settings,
                                                                  const NewGameChoices& choices) {
    return start_new_game(options, session, settings, std::span{&choices, 1});
}

Expected<std::unique_ptr<ui::Screen>, std::string> start_new_game(const Options& options, Session& session,
                                                                  const sim::NewGameSettings& chosen,
                                                                  std::span<const NewGameChoices> humans,
                                                                  const PrepareCampaign& prepare) {
    // --empires (tests only) goes past what the windows allow, also into a galaxy without room (#585, #647).
    sim::NewGameSettings settings = chosen;
    // The map of a campaign has the empires the campaign names (#2669).
    if (options.empires > 0 && !prepare) {
        settings.players = static_cast<std::uint8_t>(options.empires);
        settings.random_players = false;
    }
    // A game for people at several computers has no seed: every draw gets a number of its own (#2595).
    const std::shared_ptr<sim::DrawSource> draws = draws_of_new_game(options, session);
    std::uint32_t seed = draws ? 0U : options.seed.value_or(clock_seed());
    const std::string seed_told = draws ? "none, every draw has its own number" : std::format("{:#x}", seed);
    // A random number of empires (Remake, #705): drawn here and told nowhere. From here on the game is like any other.
    const bool secret = settings.random_players && session.program_is_remake();
    if (secret) {
        const auto least = static_cast<std::uint8_t>(std::max<std::size_t>(sim::kMinPlayers, humans.size()));
        settings.players = sim::draw_players(draws ? draws->next() : seed, least, settings.players);
        OPENMOO2_LOG_DEBUG(
            "app", "new game: the player shall not know it: {} empires were drawn; this detailed log names them",
            settings.players);
    }
    settings.random_players = false;
    // The number as the log's usual level tells it (#1263).
    const bool untold = secret || settings.secret_players;
    const std::string players_told = untold ? "a secret number of" : std::to_string(settings.players);
    // Classic stays at the original's eight empires (docs/design/more-empires.md).
    if (session.program_is_classic() && settings.players > sim::kMaxPlayersChoice) {
        OPENMOO2_LOG_WARN("app", "new game: refused, Classic plays no game with {} empires", settings.players);
        return Unexpected<std::string>{
            refuse_new_game(session, "Classic has 8 empires at most: a game with more is only possible in the Remake.",
                            "Classic hat höchstens 8 Reiche: Ein Spiel mit mehr gibt es nur im Remake.")};
    }
    if (humans.empty() || humans.size() > settings.players) {
        return Unexpected<std::string>{
            std::format("new game: {} humans for {} players", humans.size(), settings.players)};
    }
    const NewGameChoices& choices = humans.front();
    OPENMOO2_LOG_SCOPE("app::start_new_game", "race={} banner={} size={} players={} humans={}", choices.race,
                       choices.banner, settings.galaxy_size, players_told, humans.size());
    if (!session.files || !session.assets || !session.rules) {
        return Unexpected<std::string>{"new game: the data folder or the rule tables are not open"};
    }
    auto rules = new_game_rules(session);
    if (const std::string error = sim::player_count_error(rules->new_game, settings.players); !error.empty()) {
        if (untold) {  // the box and the log name the table, not the number
            return Unexpected<std::string>{refuse_tables(
                session, std::format("new game: the rule table {} has too few entries for the empires",
                                     rules->new_game.races < settings.players ? "newgame.races" : "newgame.banners"))};
        }
        return Unexpected<std::string>{refuse_tables(session, std::format("new game: {}", error))};
    }
    look_for_missing_file(session);
    auto data = content::load_new_game_data(*session.files);
    if (!data) {
        return Unexpected<std::string>{std::format("new game: {}", data.error())};
    }
    auto inputs = content::load_galaxy_inputs(*session.files);
    if (!inputs) {
        return Unexpected<std::string>{std::format("new game: {}", inputs.error())};
    }
    if (const std::string error = check_report_data(session); !error.empty()) {
        return Unexpected<std::string>{std::format("new game: {}", error)};
    }
    // The computer players' races come from the start-up stream like the original's (docs/re/new-game-sim.md); a
    // custom race has the picture of a race and picks of its own, which only this human gets.
    std::vector<sim::HumanSetup> seats;
    for (const NewGameChoices& human : humans) {
        const std::uint8_t race = human.race < sim::kRaceCount ? human.race : 0;  // slot 0 with its own pick bytes
        seats.push_back({.race = race,
                         .banner = static_cast<std::uint8_t>(human.banner % sim::banner_count(settings.players)),
                         .picks = human.custom_picks});
    }
    const sim::NewGameStart start =
        sim::new_game_start(rules->new_game, settings, seats, seed, data->picks, draws.get());
    OPENMOO2_LOG_INFO("app", "new game: difficulty {}, galaxy size {} age {}, {} players, {} humans, seed {}",
                      static_cast<int>(settings.difficulty), static_cast<int>(settings.galaxy_size),
                      static_cast<int>(settings.galaxy_age), players_told, humans.size(), seed_told);
    std::vector<std::uint8_t> races;
    for (const sim::PlayerSetup& p : start.players) {
        races.push_back(p.race);
    }
    // The kind of every leader of the data: a mod's many start offers stay within the places of each kind (#2117).
    const auto pool = content::load_leader_pool(*session.files, session.assets->language());
    if (!pool) {
        return Unexpected<std::string>{std::format("new game: {}", pool.error())};
    }
    std::vector<std::uint8_t> kinds;
    for (const auto& record : *pool) {
        kinds.push_back(record[0x23]);
    }
    sim::GalaxySettings gs = sim::new_game_galaxy_settings(settings, start, rules->leaders, seed, kinds);
    gs.secret_players = untold;
    gs.options = rules->galaxy_options;
    gs.draws = draws.get();
    gs.limit_as_before = gs.limit_as_before || session.program_is_classic();
    auto galaxy = sim::generate_galaxy(rules->galaxy, *inputs, gs);
    if (!galaxy && galaxy.error() == sim::kNoPlaceForHomes) {
        OPENMOO2_LOG_WARN("app", "new game: {} ({} empires, galaxy size {})", galaxy.error(), players_told,
                          settings.galaxy_size);
        if (untold) {
            return Unexpected<std::string>{refuse_new_game(
                session, "No galaxy with room for the empires was found. Please choose a larger galaxy or more stars.",
                "Es wurde keine Galaxie gefunden, in der die Reiche Platz haben. Bitte wähle eine größere Galaxie oder "
                "mehr Sterne.")};
        }
        return Unexpected<std::string>{refuse_new_game(
            session,
            std::format("No galaxy with room for {} empires was found. Please choose a larger galaxy, more stars or "
                        "fewer empires.",
                        settings.players),
            std::format("Es wurde keine Galaxie gefunden, in der {} Reiche Platz haben. Bitte wähle eine größere "
                        "Galaxie, mehr Sterne oder weniger Reiche.",
                        settings.players))};
    }
    if (!galaxy) {
        return Unexpected<std::string>{
            refuse_tables(session, std::format("new game: the galaxy generator failed: {}", galaxy.error()))};
    }
    // The game state of the new game (issue #182): the same records as a loaded save, so the TURN button ends turns on
    // it and --save-to writes it.
    if (draws) {
        seed = draws->next();  // where the first turn starts: nothing of the set-up leads there
    }
    auto state = state_input(session, *data, settings, seed, start, *galaxy, *inputs, humans, *rules);
    if (!state) {
        return Unexpected<std::string>{std::format("new game: {}", state.error())};
    }
    state->draws = draws.get();
    std::uint32_t setup_end = 0;
    auto built = save::build_new_game_save(*state, "new game", &setup_end);
    if (!built) {
        return Unexpected<std::string>{built.error().message};
    }
    if (draws && draws->failed()) {
        return Unexpected<std::string>{"new game: the operating system gave no random numbers"};
    }
    if (session.options.auto_select_colony) {
        for (std::size_t p = 0; p < humans.size(); ++p) {
            save::note_first_colonies(*built, static_cast<int>(p));
        }
    }
    std::shared_ptr<const CampaignGame> campaign;
    if (prepare) {
        auto prepared = prepare(*built);
        if (!prepared) {
            return Unexpected<std::string>{prepared.error()};
        }
        campaign = std::move(*prepared);
    }
    // The scripts of the switched-on mods hear of the first turn (#2801). In a campaign only the author's counts.
    NewModScripts scripts;
    if (!campaign) {
        const bool alone = humans.size() == 1 && !session.net_game;
        auto begun = begin_mod_scripts(session, *built, alone);
        if (!begun) {
            return Unexpected<std::string>{std::format("new game: the scripts of the mods: {}", begun.error())};
        }
        scripts = std::move(*begun);
    }
    // Numbers of a mod or of own tables can make a galaxy that no save holds, or that Classic cannot write. Looked at
    // while the game of before still stands: this one would be written over its automatic save.
    if (const std::string why = unreadable_game(session, *built); !why.empty()) {
        return Unexpected<std::string>{
            refuse_tables(session, std::format("new game: nobody could open this game again (galaxy.size?): {}", why))};
    }
    // From here on the new game stands in the session. Whatever still fails, the game of before is put back whole and
    // the player is told why (#2000).
    RunningGame before(session);
    const auto save_to_before = session.save_to;
    // `unwritten`: the save could not be written; its reason (partly English) stands behind a sentence in the player's
    // language. The other reasons are the program's own and go to the log alone (#2077).
    const auto taken_back = [&session, &before, &save_to_before](const std::string& why, bool unwritten = false) {
        OPENMOO2_LOG_ERROR("app", "new game not started, the game of before goes on: {}", why);
        std::move(before).restore(session);
        session.save_to = save_to_before;
        if (unwritten) {
            refuse_new_game(session, "The new game could not be saved: " + why,
                            "Das neue Spiel ließ sich nicht speichern: " + why);
        } else {
            refuse_new_game(session, "The new game could not be opened. The log file says why.",
                            "Das neue Spiel ließ sich nicht öffnen. Die Logdatei nennt den Grund.");
        }
        return Unexpected<std::string>{why};
    };
    session.in_game = true;
    session.save = std::make_shared<const save::SaveFile>(std::move(*built));
    session.save_name = "new game";
    session.forget_game();
    session.names_unknown = choices.names_unknown;
    session.campaign = std::move(campaign);
    session.mod_scripts = std::move(scripts.scripts);
    session.rules_notice = std::move(scripts.told);
    session.pending_reports = std::move(scripts.reports);  // from here on a save holds them
    for (const std::string& order : scripts.journal) {
        std::ranges::move(save::journal_lines(save::full_stardate(*session.save), order),
                          std::back_inserter(session.journal));
    }
    session.origin = std::string{save::kOriginNewGame};
    session.origin_sha256.clear();
    // The chosen rule options go into the sidecar ("modified rules"). The Remake has one without any, too: its rules
    // can be changed while the game runs (#1508).
    if (session.game_is_remake() || !session.new_game_rule_options.empty()) {
        save::Sidecar sc;
        sc.mode = session.game_mode;
        sc.options = session.new_game_rule_options;
        if (session.game_is_remake()) {
            sc.options.emplace_back(sim::kOriginalWays);  // where no switch says otherwise, the original's way (#1813)
        }
        // From here on the game has its numbers itself and needs none of the files (docs/design/mods.md section 7).
        sc.rule_changes = session.new_game_mods.changes;
        sc.mods = session.new_game_mods.mods;
        session.sidecar = std::move(sc);
    }
    // fix.invaders.tables_in_save: a new game starts with the rule tables; the original's cut costs stay in the
    // session.
    if (invader_tables_saved(session)) {
        session.invader_prices.reset();
    }
    session.viewer = 0;
    session.save_to = content::from_utf8(options.save_to);
    if (!session.save_to.empty()) {
        if (const std::string err = write_game_save(session, *session.save, session.save_to); !err.empty()) {
            return taken_back(err, true);
        }
        OPENMOO2_LOG_INFO("app", "new game written to {}", log::path_str(session.save_to));
    }
    // The original writes its automatic save at once, also with automatic saves switched off (docs/re/new-game-state.md
    // "Autosave of a new game"). In the Remake slot 10 stays the game of before until the first turn.
    if (session.program_is_classic() && !(session.auto_save_dir.empty() && session.save_dir.empty())) {
        session.clock.count();
        if (const std::string err = write_new_game_save(session, setup_end); !err.empty()) {
            OPENMOO2_LOG_WARN("app", "the automatic save of the new game was not written: {}", err);
        }
    }
    if (session.net_game) {
        session.net_game->game_changed();  // before anything asks who sits where, as after a load
    }
    if (humans.size() > 1 || played_by_seats(session)) {
        auto next = open_next_player(session, session.save_name);
        if (!next) {
            return taken_back(next.error());
        }
        return next;
    }
    std::vector<std::string> home_names;
    for (const std::uint8_t r : races) {
        home_names.push_back(r < data->home_star_names.size() ? data->home_star_names[r] : std::string{});
    }
    sim::GalaxyView view = sim::new_game_galaxy_view(*galaxy, inputs->star_names, home_names, seats.front().banner);
    OPENMOO2_LOG_INFO("app", "new game: seed {}, {} stars, {} nebulae, galaxy {}x{}, {} draws", seed_told,
                      view.stars.size(), view.nebulae.size(), view.width, view.height, galaxy->draws);
    std::string home_name;
    std::size_t own_star = 0;
    for (std::size_t s = 0; s < view.stars.size(); ++s) {
        if (view.stars[s].name_tone == sim::NameTone::owner) {
            home_name = view.stars[s].name;
            own_star = s;
        }
    }
    // The map is built from the new game's save like the map of a loaded game, so the buttons, the fleet icons and the
    // orders work in turn 0 as well (#200); only the home star name prompt is added.
    auto built_map = build_galaxy_map(session, session.save_name);
    if (!built_map) {
        return taken_back(built_map.error());
    }
    // The home star name prompt opens over the map at once (docs/re/new-game.md).
    if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(built_map->get())) {
        ask_behind_reports(session, *map, [&session, own_star, home_name](ui::GalaxyMapScreen& self) {
            ask_home_star_name(session, self, own_star, home_name);
        });
    }
    // A new game starts without a research target: the question comes right after the first turn (the TURN button of
    // build_galaxy_map arms it).
    return std::move(*built_map);
}

// The main menu of the player's data and what its buttons lead to.
Expected<std::unique_ptr<ui::Screen>, std::string> open_main_menu(const Options& options, Session& session) {
    if (!session.files) {
        std::filesystem::path dir;
        try {
            dir = data_folder(options);
        } catch (const content::ImportError& e) {
            return Unexpected<std::string>{std::format("no data folder: {} (give one with --data)", e.what())};
        }
        session.files = open_data_files(session, dir);
        if (!session.files->error().empty()) {
            auto error = session.files->error();
            session.files.reset();
            return Unexpected<std::string>{std::move(error)};
        }
        session.start_edition_check(dir);
    }
    if (!session.assets) {
        open_assets(session);
    }
    const auto language = session.program_is_remake() ? std::optional{session.language} : std::nullopt;
    auto art = ui::load_main_menu_art(*session.assets, language);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    session.game_takes_program_mode();  // not before: without the menu the game that runs goes on
    session.in_game = false;
    if (session.seats) {
        session.seats->window_for = -1;  // the menu belongs to nobody
    }
    auto menu = std::make_unique<ui::MainMenuScreen>(
        std::move(*art), [&options, &session](ui::MenuButton button) -> ui::Transition {
            OPENMOO2_LOG_DEBUG("app", "main menu: button {}", static_cast<int>(button));
            if (button == ui::MenuButton::quit_game) {
                return quit_program(session);
            }
            if (button == ui::MenuButton::hall_of_fame) {
                auto hall = open_hall_of_fame(session);
                if (!hall) {
                    return cannot_open(session, hall.error());
                }
                return ui::Transition::push(std::move(*hall)).fading(true, false);
            }
            if (button == ui::MenuButton::multi_player) {
                auto setup = open_multiplayer_setup(options, session);
                if (!setup) {
                    return cannot_open(session, setup.error());
                }
                return ui::Transition::push(std::move(*setup)).fading(true, true);
            }
            if (button == ui::MenuButton::continue_game) {
                return continue_game(options, session);
            }
            if (button == ui::MenuButton::campaign || button == ui::MenuButton::options) {
                const bool campaign = button == ui::MenuButton::campaign;
                auto screen = campaign ? open_campaign_list(options, session) : open_options_screen(session);
                if (!screen) {
                    return cannot_open(session, screen.error());
                }
                return ui::Transition::push(std::move(*screen)).fading(!campaign, !campaign);
            }
            if (button == ui::MenuButton::mods) {
                return open_menu_page(session, ui::MenuWord::mods);
            }
            auto next = button == ui::MenuButton::load_game ? open_load_list(options, session)
                                                            : open_new_game_options(options, session);
            if (!next) {
                return cannot_open(session, next.error());
            }
            return ui::Transition::push(std::move(*next)).fading(button == ui::MenuButton::new_game, false);
        });
    const MainMenuSaves saves = main_menu_saves(session);
    menu->set_enabled(ui::MenuButton::continue_game, saves.can_continue);
    menu->set_enabled(ui::MenuButton::load_game, saves.can_load);
    if (language) {
        menu->set_explain([&session](ui::MenuWord word) { return explain_menu_word(session, word); });
        menu->set_art_source([&session]() -> std::shared_ptr<const ui::MainMenuArt> {
            auto again = ui::load_main_menu_art(*session.assets, session.language);
            return again ? std::move(*again) : nullptr;
        });
    }
    menu->set_credits_behind(session.program_is_remake());
    if (std::exchange(session.menu_opening, false)) {
        menu->start_opening([&session](const audio::EffectOrder& order) { session.pending_effects.push_back(order); },
                            session.program_is_remake());
    }
    return std::unique_ptr<ui::Screen>{std::move(menu)};
}

// The last choice of this mode is offered again (#194, #1027); ids that no longer exist or cannot be enabled any more
// are dropped, and the default preset is the fallback.
sim::RememberedRules remembered_choice(const Session& session, sim::RuleMode mode) {
    const auto registry = sim::rule_option_registry();
    const auto& remembered = mode == sim::RuleMode::classic ? session.last_rules_classic : session.last_rules_remake;
    sim::RememberedRules out =
        remembered ? sim::read_remembered(registry, mode, *remembered)
                   : sim::RememberedRules{.enabled = sim::preset_options(registry, mode, sim::default_preset(mode))};
    if (out.dropped > 0) {
        OPENMOO2_LOG_DEBUG("app", "remembered rule choice: {} option(s) no longer available were dropped", out.dropped);
    }
    if (mode == sim::RuleMode::remake) {
        out.enabled = with_moved_settings(session, std::move(out.enabled));
    }
    return out;
}

std::vector<std::string> remembered_rules(const Session& session, sim::RuleMode mode) {
    return remembered_choice(session, mode).enabled;
}

// The galaxy the Rules window will begin with: the player's own choice with what the switched-on mods set over it
// (#2942). The folder of the mods is looked at once for each change in the window Mods, and not at all without one.
static std::function<sim::GalaxyOptions()> galaxy_to_come(const Options& options, const Session& session) {
    struct Seen {
        std::optional<std::vector<std::string>> mods{};
        unsigned switched = 0;
        sim::ModSwitches layer{};
    };
    return [&options, &session, seen = std::make_shared<Seen>()] {
        if (seen->mods != session.mods || seen->switched != session.mods_switched) {
            seen->mods = session.mods;
            seen->switched = session.mods_switched;
            seen->layer = sim::ModSwitches{switched_on_switches(options, session)};
        }
        return sim::galaxy_options_from(seen->layer.with_against(
            seen->layer.over(remembered_rules(session, sim::RuleMode::remake)), session.rules_against_mods));
    };
}

// The new-game options screen; after it the rules window, then the race selection.
Expected<std::unique_ptr<ui::Screen>, std::string> open_new_game_options(const Options& options, Session& session) {
    return open_new_game_options(options, session, nullptr);
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_new_game_options(const Options& options, Session& session,
                                                                         std::shared_ptr<HotseatHumans> humans) {
    auto options_art = ui::load_new_game_options_art(*session.assets, smallest_galaxy_reads_medium(session));
    if (!options_art) {
        return Unexpected<std::string>{options_art.error()};
    }
    // Remake: the number of empires follows the room of the galaxy (#647). Classic has none and keeps 2 to 8, also
    // when the game that runs until now is one of the Remake.
    const bool classic = session.program_is_classic();
    const auto room = classic ? nullptr : std::make_shared<sim::EmpireRoom>();
    auto screen = std::make_unique<ui::NewGameOptionsScreen>(
        std::move(*options_art), [&options, &session, humans, room](const sim::NewGameSettings& accepted) {
            remember_new_game(session, accepted, room ? room->wanted : classic_wish(session, accepted.players));
            return open_new_game_rules(options, session, humans, room, accepted);
        });
    screen->start_with(last_new_game(session, classic));
    if (room) {
        const auto galaxy = galaxy_to_come(options, session);
        screen->offer_more_empires(room, galaxy(), session.language);
        screen->follow([&session, galaxy] { return std::pair{session.language, galaxy()}; });
    }
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

// The rules chosen for an imported original save go into its sidecar; false when the choice is not valid.
bool store_import_rules(Session& session, const std::vector<std::string>& chosen) {
    auto valid = sim::validate_rule_options(sim::rule_option_registry(), sim::RuleMode::remake, chosen);
    if (!valid) {
        OPENMOO2_LOG_WARN("app", "{}", valid.error());
        return false;
    }
    if (!session.sidecar) {
        session.sidecar = save::Sidecar{};
        session.sidecar->mode = save::SidecarMode::modern;
    }
    // What the window does not show stays: the lines of the game it does not know (#1813).
    std::ranges::copy_if(session.sidecar->options, std::back_inserter(*valid),
                         [](const std::string& id) { return id.starts_with('-'); });
    if (session.sidecar->options != *valid) {
        session.sidecar->options = *valid;
        session.replay.load(session, {});  // nothing was played yet: the recording starts with the chosen rules
        ++session.revision;                // the map behind the window was built with the rules of before (#2276)
    }
    OPENMOO2_LOG_INFO("app", "imported save: {} rule option(s) chosen", valid->size());
    return true;
}

// The rules window after an original save was imported into the Remake format.
Expected<std::unique_ptr<ui::Screen>, std::string> open_import_rules_screen(Session& session) {
    session.rules_choice_pending = false;
    if (!session.assets || !session.rules) {
        return Unexpected<std::string>{"the data or the rule tables are not open"};
    }
    auto rules_art = ui::load_console_art(*session.assets);
    if (!rules_art) {
        return Unexpected<std::string>{rules_art.error()};
    }
    const auto registry = sim::rule_option_registry();
    // An existing game keeps the rules it was played with; only what the Remake always did is on (#203, #1030), and
    // ship initiative when the player has it switched on (take_over_settings). The player may add fixes, and "None"
    // takes these away too.
    std::vector<std::string> active;  // the switches only: the window does not show the game's other lines
    std::ranges::copy_if(active_rule_options(session), std::back_inserter(active),
                         [](const std::string& id) { return !id.starts_with('-'); });
    const auto standing = std::make_shared<int>(0);  // lives as long as the window
    session.rules_window = standing;
    auto window = std::make_unique<ui::RulesScreen>(
        std::move(*rules_art), registry, sim::RuleMode::remake, std::move(active),
        [&session, standing](const std::vector<std::string>& chosen) -> ui::Transition {
            return store_import_rules(session, chosen) ? ui::Transition::pop() : ui::Transition::stay();
        },
        session.language);
    window->offer_own_sets([&session] { return &session.own_rules; }, false, keep_own_rules(session));
    return std::unique_ptr<ui::Screen>{std::move(window)};
}

}  // namespace openmoo2::app
