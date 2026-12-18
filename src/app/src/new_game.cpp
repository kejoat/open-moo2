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

#include "openmoo2/app/app.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/rules_screen.hpp"

namespace openmoo2::app {
namespace {

// The texts and records of the player's data that the state of a new game needs (docs/re/new-game-state.md): race names
// (E strings 645 + race), the six start design names (tech name list 542..546 and 124), the monster ship names (E
// strings), the leader pool.
constexpr std::size_t kRaceNameString = 645;
constexpr std::array<std::size_t, 6> kHullNameIndex{542, 543, 544, 545, 546, 124};
constexpr std::array<std::size_t, save::kMonsterKinds> kMonsterNameString{659, 173, 246, 272, 281, 324};

Expected<save::NewGameStateInput, std::string> state_input(Session& session, const content::NewGameData& data,
                                                           const sim::NewGameSettings& settings, std::uint32_t seed,
                                                           const sim::NewGameStart& start,
                                                           const sim::GeneratedGalaxy& galaxy,
                                                           const sim::GalaxyInputs& inputs, const std::string& ruler) {
    save::NewGameStateInput in;
    in.settings = settings;
    in.seed = seed;
    in.start = start;
    in.galaxy = galaxy;
    in.human_ruler = ruler;
    in.star_names = inputs.star_names;
    in.home_star_names = data.home_star_names;
    in.ruler_names = data.ruler_names;
    auto estr = session.assets->e_strings();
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
    if (auto names = content::load_ship_names(*session.files)) {
        in.ship_names = std::move(*names);
    }
    auto tech = session.assets->tech_names();
    if (!tech) {
        return Unexpected<std::string>{tech.error()};
    }
    for (const std::size_t k : kHullNameIndex) {
        in.hull_names.push_back(k < (*tech)->size() ? (**tech)[k] : std::string{});
    }
    auto pool = content::load_leader_pool(*session.files);
    if (!pool) {
        return Unexpected<std::string>{pool.error()};
    }
    in.leader_pool = std::move(*pool);
    const auto& chosen = session.new_game_rule_options;
    in.post_warp_start = std::find(chosen.begin(), chosen.end(), "opt.newgame.post_warp_start") != chosen.end();
    in.new_game = &session.rules->new_game;
    in.research = &session.rules->research;
    in.design = &session.rules->design;
    in.economy = &session.rules->economy;
    in.leaders = &session.rules->leaders;
    in.ai = &session.rules->ai;
    return in;
}

// The renamed home star of the human also goes into the session's save (copy: the session only holds a const save).
void rename_star(Session& session, std::size_t star, const std::string& name) {
    if (!session.save || star >= session.save->stars.size()) {
        return;
    }
    auto next = std::make_shared<save::SaveFile>(*session.save);
    next->stars[star].name = name.substr(0, 14);
    session.save = std::move(next);
}

std::uint32_t clock_seed() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

ui::Transition choose_ruler(const Options& options, Session& session, const sim::NewGameSettings& settings,
                            std::uint8_t race,
                            const std::optional<std::array<std::int8_t, sim::kPickBytes>>& custom_picks);

// The custom race: the race pictures first, then the custom race screen with the picks of the picture's race.
ui::Transition choose_custom_picture(const Options& options, Session& session, const sim::NewGameSettings& settings) {
    auto race_art = ui::load_race_select_art(*session.assets, session.rules->race);
    if (!race_art) {
        OPENMOO2_LOG_WARN("app", "{}", race_art.error());
        return ui::Transition::stay();
    }
    return ui::Transition::replace(std::make_unique<ui::RaceSelectScreen>(
        std::move(*race_art),
        [&options, &session, settings](std::uint8_t picture) -> ui::Transition {
            auto art = ui::load_custom_race_art(*session.assets, session.rules->race, picture);
            auto data = content::load_new_game_data(*session.files);
            if (!art || !data) {
                OPENMOO2_LOG_WARN("app", "{}", !art ? art.error() : data.error());
                return ui::Transition::stay();
            }
            return ui::Transition::replace(std::make_unique<ui::CustomRaceScreen>(
                std::move(*art), sim::CustomRace::from_picks(data->picks[picture % sim::kRaceCount]),
                [&options, &session, settings, picture](const std::array<std::int8_t, sim::kPickBytes>& picks,
                                                        const std::string&) -> ui::Transition {
                    return choose_ruler(options, session, settings, picture, picks);
                }));
        },
        true));
}

// The ruler name screen of a race, then the banner screen, then the galaxy. The default name is one of the race's
// name list, drawn at random (hypothesis).
ui::Transition choose_ruler(const Options& options, Session& session, const sim::NewGameSettings& settings,
                            std::uint8_t race,
                            const std::optional<std::array<std::int8_t, sim::kPickBytes>>& custom_picks) {
    auto art = ui::load_ruler_name_art(*session.assets, race);
    auto data = content::load_new_game_data(*session.files);
    if (!art || !data) {
        OPENMOO2_LOG_WARN("app", "{}", !art ? art.error() : data.error());
        return ui::Transition::stay();
    }
    const std::uint32_t pick = (options.seed.value_or(clock_seed()) >> 7) % content::kRulerNamesPerRace;
    const std::size_t index = static_cast<std::size_t>(race % sim::kRaceCount) * content::kRulerNamesPerRace + pick;
    std::string name = index < data->ruler_names.size() ? data->ruler_names[index] : std::string{};
    return ui::Transition::replace(std::make_unique<ui::RulerNameScreen>(
        std::move(*art), std::move(name),
        [&options, &session, settings, race, custom_picks](const std::string& ruler) -> ui::Transition {
            auto banners = ui::load_banner_art(*session.assets, race);
            if (!banners) {
                OPENMOO2_LOG_WARN("app", "{}", banners.error());
                return ui::Transition::stay();
            }
            return ui::Transition::replace(std::make_unique<ui::BannerScreen>(
                std::move(*banners),
                [&options, &session, settings, race, ruler, custom_picks](std::uint8_t banner) -> ui::Transition {
                    auto map =
                        start_new_game(options, session, settings, NewGameChoices{race, ruler, banner, custom_picks});
                    if (!map) {
                        OPENMOO2_LOG_WARN("app", "{}", map.error());
                        return ui::Transition::stay();
                    }
                    return ui::Transition::replace(std::move(*map)).fading(true, false);
                }));
        }));
}

}  // namespace

Expected<std::unique_ptr<ui::Screen>, std::string> start_new_game(const Options& options, Session& session,
                                                                  const sim::NewGameSettings& settings,
                                                                  const NewGameChoices& choices) {
    const std::uint8_t race = choices.race;
    OPENMOO2_LOG_SCOPE("app::start_new_game", "race={} banner={} size={} players={}", race, choices.banner,
                       settings.galaxy_size, settings.players);
    if (!session.files || !session.assets || !session.rules) {
        return Unexpected<std::string>{"new game: the data folder or the rule tables are not open"};
    }
    auto data = content::load_new_game_data(*session.files);
    if (!data) {
        return Unexpected<std::string>{std::format("new game: {}", data.error())};
    }
    auto inputs = content::load_galaxy_inputs(*session.files);
    if (!inputs) {
        return Unexpected<std::string>{std::format("new game: {}", inputs.error())};
    }
    const std::uint32_t seed = options.seed.value_or(clock_seed());
    const std::uint8_t human = race < sim::kRaceCount ? race : 0;  // a custom race uses slot 0 with its own pick bytes
    // The computer players' races come from the start-up stream like the original's (docs/re/new-game-sim.md); a
    // custom race replaces the pick bytes of the human's race slot.
    std::vector<sim::PickBlock> picks = data->picks;
    if (choices.custom_picks && human < picks.size()) {
        picks[human] = *choices.custom_picks;
    }
    const sim::NewGameStart start =
        sim::new_game_start(session.rules->new_game, settings, human,
                            static_cast<std::uint8_t>(choices.banner % sim::kBannerCount), seed, picks);
    std::vector<std::uint8_t> races;
    for (const sim::PlayerSetup& p : start.players) {
        races.push_back(p.race);
    }
    sim::GalaxySettings gs = sim::make_galaxy_settings(settings, start.traits, seed);
    gs.options = sim::galaxy_options_from(session.new_game_rule_options);
    auto galaxy = sim::generate_galaxy(session.rules->galaxy, *inputs, gs);
    if (!galaxy) {
        return Unexpected<std::string>{std::format("new game: the galaxy generator failed: {}", galaxy.error())};
    }
    // The game state of the new game (issue #182): the same records as a loaded save, so the TURN button ends turns on
    // it and --save-to writes it.
    auto state = state_input(session, *data, settings, seed, start, *galaxy, *inputs, choices.ruler_name);
    if (!state) {
        return Unexpected<std::string>{std::format("new game: {}", state.error())};
    }
    auto built = save::build_new_game_save(*state, "new game");
    if (!built) {
        return Unexpected<std::string>{built.error().message};
    }
    // No council winner yet: the original's load routine and its new game both set the winner word to "none"
    // (docs/re/council.md section 1; the file holds 0 there), or the end-of-game checks would read it as empire 0.
    constexpr std::size_t kWinnerAt = save::kCouncilWinnerOffset - save::kTailOffset;
    if (kWinnerAt + 1 < built->tail.size()) {
        built->tail[kWinnerAt] = 0xFF;
        built->tail[kWinnerAt + 1] = 0xFF;
    }
    session.save = std::make_shared<const save::SaveFile>(std::move(*built));
    session.save_name = "new game";
    session.drop_pending_notices();
    session.map_camera = {};
    session.origin = std::string{save::kOriginNewGame};
    session.origin_sha256.clear();
    // The chosen rule options go into the sidecar ("modified rules"); none = no sidecar content beyond the defaults.
    session.sidecar.reset();
    if (!session.new_game_rule_options.empty()) {
        save::Sidecar sc;
        sc.mode = session.game_mode;
        sc.options = session.new_game_rule_options;
        session.sidecar = std::move(sc);
    }
    // fix.invaders.tables_in_save: a new game starts with the rule tables; the original's cut costs stay in the
    // session.
    if (invader_tables_saved(session)) {
        session.invader_prices.reset();
    }
    session.viewer = 0;
    session.save_to = content::from_utf8(options.save_to);
    session.auto_save_dir = content::from_utf8(options.auto_save_dir);
    if (!session.save_to.empty()) {
        if (const std::string err = write_game_save(session, *session.save, session.save_to); !err.empty()) {
            return Unexpected<std::string>{err};
        }
        OPENMOO2_LOG_INFO("app", "new game written to {}", log::path_str(session.save_to));
    }
    std::vector<std::string> home_names;
    for (const std::uint8_t r : races) {
        home_names.push_back(r < data->home_star_names.size() ? data->home_star_names[r] : std::string{});
    }
    sim::GalaxyView view = sim::new_game_galaxy_view(*galaxy, inputs->star_names, home_names,
                                                     static_cast<std::uint8_t>(choices.banner % sim::kBannerCount));
    OPENMOO2_LOG_INFO("app", "new game: seed {:#x}, {} stars, {} nebulae, galaxy {}x{}, {} draws", seed,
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
        return Unexpected<std::string>{built_map.error()};
    }
    // The home star name prompt opens over the map at once (docs/re/new-game.md).
    auto prompt_art = ui::load_home_prompt_art(*session.assets);
    if (!prompt_art) {
        OPENMOO2_LOG_WARN("app", "{}", prompt_art.error());
    } else if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(built_map->get())) {
        map->set_start_prompt(
            [prompt = std::move(*prompt_art), home_name, &session, own_star](ui::GalaxyMapScreen& self) {
                return ui::Transition::push(std::make_unique<ui::HomeStarPromptScreen>(
                    prompt, home_name, [&self, &session, own_star](const std::string& name) -> ui::Transition {
                        self.rename_own_star(name);
                        rename_star(session, own_star, name);
                        return ui::Transition::pop();
                    }));
            });
    }
    // A new game starts without a research target: the question comes right after the first turn (the TURN button of
    // build_galaxy_map arms it).
    return std::move(*built_map);
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_main_menu(const Options& options, Session& session) {
    if (!session.files) {
        std::filesystem::path dir;
        try {
            dir = options.data_dir.empty() ? content::default_data_dir() : content::from_utf8(options.data_dir);
        } catch (const content::ImportError& e) {
            return Unexpected<std::string>{std::format("no data folder: {} (give one with --data)", e.what())};
        }
        session.files = std::make_unique<content::DataFiles>(dir);
        if (!session.files->error().empty()) {
            auto error = session.files->error();
            session.files.reset();
            return Unexpected<std::string>{std::move(error)};
        }
        session.start_edition_check(dir);
    }
    if (!session.assets) {
        session.assets = std::make_unique<ui::Assets>(*session.files);
    }
    auto art = ui::load_main_menu_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::MainMenuScreen>(
        std::move(*art), [&options, &session](ui::MenuButton button) -> ui::Transition {
            if (button == ui::MenuButton::quit_game) {
                return ui::Transition::quit();
            }
            if (button == ui::MenuButton::hall_of_fame) {
                auto hall = open_hall_of_fame(session);
                if (!hall) {
                    OPENMOO2_LOG_WARN("app", "{}", hall.error());
                    return ui::Transition::stay();
                }
                return ui::Transition::push(std::move(*hall));
            }
            if (button != ui::MenuButton::new_game) {
                return ui::Transition::stay();  // the other buttons are not made yet
            }
            auto options_art = ui::load_new_game_options_art(*session.assets);
            if (!options_art) {
                OPENMOO2_LOG_WARN("app", "{}", options_art.error());
                return ui::Transition::stay();
            }
            return ui::Transition::push(
                       std::make_unique<ui::NewGameOptionsScreen>(
                           std::move(*options_art),
                           [&options, &session](const sim::NewGameSettings& settings) -> ui::Transition {
                               if (!session.rules) {
                                   OPENMOO2_LOG_WARN("app", "new game: the rule tables are not open");
                                   return ui::Transition::stay();
                               }
                               auto rules_art = ui::load_console_art(*session.assets);
                               if (!rules_art) {
                                   OPENMOO2_LOG_WARN("app", "{}", rules_art.error());
                                   return ui::Transition::stay();
                               }
                               const sim::RuleMode mode = session.game_mode == save::SidecarMode::classic
                                                              ? sim::RuleMode::classic
                                                              : sim::RuleMode::remake;
                               const auto registry = sim::rule_option_registry();
                               // The last choice of this mode is offered again (#194); ids that no longer exist or
                               // cannot be enabled any more are dropped, and the default preset is the fallback.
                               const auto& remembered = mode == sim::RuleMode::classic ? session.last_rules_classic
                                                                                       : session.last_rules_remake;
                               std::vector<std::string> initial;
                               if (remembered) {
                                   std::size_t dropped = 0;
                                   initial = sim::sanitize_rule_options(registry, mode, *remembered, &dropped);
                                   if (dropped > 0) {
                                       OPENMOO2_LOG_INFO("app",
                                                         "remembered rule choice: {} option(s) no longer "
                                                         "available were dropped",
                                                         dropped);
                                   }
                               } else {
                                   initial = sim::preset_options(registry, mode, sim::default_preset(mode));
                               }
                               // The Rules window opens over the options screen; Accept goes on to the race selection.
                               return ui::Transition::push(std::make_unique<ui::RulesScreen>(
                                   std::move(*rules_art), registry, mode, std::move(initial),
                                   [&options, &session, settings, mode,
                                    registry](const std::vector<std::string>& chosen) -> ui::Transition {
                                       auto valid = sim::validate_rule_options(registry, mode, chosen);
                                       if (!valid) {
                                           OPENMOO2_LOG_WARN("app", "{}", valid.error());
                                           return ui::Transition::stay();
                                       }
                                       session.new_game_rule_options = std::move(*valid);
                                       if (session.remember_rules) {
                                           session.remember_rules(mode == sim::RuleMode::classic,
                                                                  session.new_game_rule_options);
                                       }
                                       auto race_art = ui::load_race_select_art(*session.assets, session.rules->race);
                                       if (!race_art) {
                                           OPENMOO2_LOG_WARN("app", "{}", race_art.error());
                                           return ui::Transition::stay();
                                       }
                                       auto race_screen = std::make_unique<ui::RaceSelectScreen>(
                                           std::move(*race_art),
                                           [&options, &session, settings](std::uint8_t race) -> ui::Transition {
                                               if (race == sim::kRaceCount) {
                                                   return choose_custom_picture(options, session, settings);
                                               }
                                               return choose_ruler(options, session, settings, race, std::nullopt);
                                           });
                                       race_screen->hide_portrait_until_tick();
                                       return ui::Transition::replace(std::move(race_screen)).fading(true, true);
                                   },
                                   session.language));
                           }))
                .fading(true, false);
        })};
}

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
    // An existing game keeps the rules it was played with: nothing is selected, the player may add fixes (#203).
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::RulesScreen>(
        std::move(*rules_art), registry, sim::RuleMode::remake, std::vector<std::string>{},
        [&session, registry](const std::vector<std::string>& chosen) -> ui::Transition {
            auto valid = sim::validate_rule_options(registry, sim::RuleMode::remake, chosen);
            if (!valid) {
                OPENMOO2_LOG_WARN("app", "{}", valid.error());
                return ui::Transition::stay();
            }
            if (!session.sidecar) {
                session.sidecar = save::Sidecar{};
                session.sidecar->mode = save::SidecarMode::modern;
            }
            session.sidecar->options = *valid;
            OPENMOO2_LOG_INFO("app", "imported save: {} rule option(s) chosen", valid->size());
            if (session.remember_rules) {
                session.remember_rules(false, *valid);
            }
            return ui::Transition::pop();
        },
        session.language)};
}

}  // namespace openmoo2::app
