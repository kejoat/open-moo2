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

// The ruler name screen of a race, then the banner screen, then the galaxy. The default name is one of the race's
// name list, drawn at random (hypothesis).
ui::Transition choose_ruler(const Options& options, Session& session, const sim::NewGameSettings& settings,
                            std::uint8_t race) {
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
        [&options, &session, settings, race](const std::string& ruler) -> ui::Transition {
            auto banners = ui::load_banner_art(*session.assets, race);
            if (!banners) {
                OPENMOO2_LOG_WARN("app", "{}", banners.error());
                return ui::Transition::stay();
            }
            return ui::Transition::replace(std::make_unique<ui::BannerScreen>(
                std::move(*banners),
                [&options, &session, settings, race, ruler](std::uint8_t banner) -> ui::Transition {
                    auto map = start_new_game(options, session, settings, NewGameChoices{race, ruler, banner});
                    if (!map) {
                        OPENMOO2_LOG_WARN("app", "{}", map.error());
                        return ui::Transition::stay();
                    }
                    return ui::Transition::replace(std::move(*map));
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
    const std::uint8_t human = race < sim::kRaceCount ? race : 0;  // the custom race has no screen yet: race 0 traits
    constexpr std::uint8_t kBanner = 0;  // the banner screen is not made yet: the first colour
    // The computer players' races come from the start-up stream like the original's (docs/re/new-game-sim.md).
    const sim::NewGameStart start =
        sim::new_game_start(session.rules->new_game, settings, human, kBanner, seed, data->picks);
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
    auto art = ui::load_galaxy_map_art(*session.assets, view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    OPENMOO2_LOG_INFO("app", "new game: seed {:#x}, {} stars, {} nebulae, galaxy {}x{}, {} draws", seed,
                      view.stars.size(), view.nebulae.size(), view.width, view.height, galaxy->draws);
    const auto size = static_cast<std::size_t>(settings.galaxy_size % 4);
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::GalaxyMapScreen>(
        std::move(view),
        ui::MapViewport::whole_galaxy(kWholeGalaxyScale[size], static_cast<std::int16_t>(settings.galaxy_size)),
        std::move(*art))};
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
            return ui::Transition::push(std::make_unique<ui::NewGameOptionsScreen>(
                std::move(*options_art), [&options, &session](const sim::NewGameSettings& settings) -> ui::Transition {
                    if (!session.rules) {
                        OPENMOO2_LOG_WARN("app", "new game: the rule tables are not open");
                        return ui::Transition::stay();
                    }
                    auto race_art = ui::load_race_select_art(*session.assets, session.rules->race);
                    if (!race_art) {
                        OPENMOO2_LOG_WARN("app", "{}", race_art.error());
                        return ui::Transition::stay();
                    }
                    return ui::Transition::replace(std::make_unique<ui::RaceSelectScreen>(
                        std::move(*race_art), [&options, &session, settings](std::uint8_t race) -> ui::Transition {
                            return choose_ruler(options, session, settings, race);
                        }));
                }));
        })};
}

}  // namespace openmoo2::app
