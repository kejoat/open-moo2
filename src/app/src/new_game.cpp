// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The new-game flow of the program: main menu -> options -> race selection -> generated galaxy map (issue #135,
// docs/re/new-game.md).
#include "openmoo2/sim/new_game.hpp"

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
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/new_game_screens.hpp"

namespace openmoo2::app {
namespace {

// Map scale that shows the whole galaxy, by galaxy size (docs/re/galaxy-generator.md).
constexpr std::array<std::uint16_t, 4> kWholeGalaxyScale{10, 15, 20, 30};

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
    const sim::GalaxySettings gs = sim::make_galaxy_settings(settings, start.traits, seed);
    auto galaxy = sim::generate_galaxy(session.rules->galaxy, *inputs, gs);
    if (!galaxy) {
        return Unexpected<std::string>{std::format("new game: the galaxy generator failed: {}", galaxy.error())};
    }
    std::vector<std::string> home_names;
    for (const std::uint8_t r : races) {
        home_names.push_back(r < data->home_star_names.size() ? data->home_star_names[r] : std::string{});
    }
    sim::GalaxyView view = sim::new_game_galaxy_view(*galaxy, inputs->star_names, home_names,
                                                     static_cast<std::uint8_t>(choices.banner % sim::kBannerCount));
    view.stardate_x10 = static_cast<std::uint32_t>(session.rules->new_game.start_stardate_x10);
    auto art = ui::load_galaxy_map_art(*session.assets, view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    OPENMOO2_LOG_INFO("app", "new game: seed {:#x}, {} stars, {} nebulae, galaxy {}x{}, {} draws", seed,
                      view.stars.size(), view.nebulae.size(), view.width, view.height, galaxy->draws);
    const auto size = static_cast<std::size_t>(settings.galaxy_size % 4);
    std::string home_name;
    for (const sim::StarSight& star : view.stars) {
        if (star.name_tone == sim::NameTone::owner) {
            home_name = star.name;
        }
    }
    auto map = std::make_unique<ui::GalaxyMapScreen>(
        std::move(view),
        ui::MapViewport::whole_galaxy(kWholeGalaxyScale[size], static_cast<std::int16_t>(settings.galaxy_size)),
        std::move(*art));
    // The home star name prompt opens over the map at once (docs/re/new-game.md).
    auto prompt_art = ui::load_home_prompt_art(*session.assets);
    if (!prompt_art) {
        OPENMOO2_LOG_WARN("app", "{}", prompt_art.error());
    } else {
        map->set_start_prompt([prompt = std::move(*prompt_art), home_name](ui::GalaxyMapScreen& self) {
            return ui::Transition::push(std::make_unique<ui::HomeStarPromptScreen>(
                prompt, home_name, [&self](const std::string& name) -> ui::Transition {
                    self.rename_own_star(name);
                    return ui::Transition::pop();
                }));
        });
    }
    // The TURN button of a new game (issue #178): the new-game path builds the galaxy view only, not the game's tables
    // (planets, colonies, fleets, leaders, empires; issues #149 and #171), so no turn can run yet. The button answers
    // with a clear message instead of doing nothing; this is the hook to replace once the new-game state exists
    // (build the save, set Session::save, then call end_turn as the loaded game's button does).
    map->set_turn_handler([]() -> ui::Transition {
        OPENMOO2_LOG_WARN("app",
                          "TURN: a new game has no turn state yet (the new-game set-up stops at the galaxy map)");
        return ui::Transition::stay();
    });
    return std::unique_ptr<ui::Screen>{std::move(map)};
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
                           }))
                .fading(true, false);
        })};
}

}  // namespace openmoo2::app
