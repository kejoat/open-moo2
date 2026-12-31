// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows before the first map of a campaign (campaign_start.hpp). One object holds the answers so far; every
// window changes them and goes on to the next one that has something to ask. Escape goes back by one, as in a new game.
#include "campaign_start.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <utility>
#include <vector>

#include "campaign_boxes.hpp"
#include "game_inputs.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/campaign_note.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "shown_names.hpp"
#include "translated_sentences.hpp"

namespace openmoo2::app {
namespace {

using campaign::StartOption;

enum class Step : std::uint8_t { options, rules, race, own_race, ruler, banner, done };

// Every option of the page with its number there.
constexpr std::array<StartOption, sim::kOptionKinds> kPageOptions{
    StartOption::game_level, StartOption::size, StartOption::age, StartOption::players, StartOption::tech_level};
constexpr std::array<StartOption, 3> kPageSwitches{StartOption::tactical_combat, StartOption::random_events,
                                                   StartOption::invaders};

class CampaignWindows : public std::enable_shared_from_this<CampaignWindows> {
public:
    CampaignWindows(const Options& options, Session& session, std::shared_ptr<const campaign::Package> package,
                    campaign::Level level, std::uint32_t seed, BeginCampaign begin)
        : options_(options),
          session_(session),
          package_(std::move(package)),
          level_(level),
          seed_(seed),
          begin_(std::move(begin)),
          choices_(campaign::first_choices(package_->campaign)),
          banner_(package_->campaign.banner) {
        if (campaign::asks_picks(package_->campaign)) {  // the picks of the game's races, for the conditions
            if (auto data = content::load_new_game_data(*session_.files)) {
                race_picks_ = std::move(data->picks);
            }
        }
        look_at_start();
        guided_ = first_ != nullptr && first_id_ == run_.station && !first_->guide.empty() &&
                  first_->guide.only_marked && !campaign::asks_anything(package_->campaign);
    }

    // The first window, or the campaign itself.
    Expected<ui::Transition, std::string> open() {
        const campaign::Open& races = c().open.at(StartOption::race);
        own_fits_ = !races.allows(campaign::kOwnRace) ||
                    sim::any_race_fits(new_game_race_rules(session_), race_limits(c().open.own));
        if (!own_fits_) {
            OPENMOO2_LOG_WARN("app", "campaign {}: no own race fits {} picks and {} given back", package_->campaign.id,
                              c().open.own.picks, c().open.own.give_back);
            if (races.values.size() == 1) {
                return Unexpected<std::string>{campaign_words(
                    session_,
                    "This campaign wants a race of your own, but no race fits what it allows. It cannot be played.",
                    "Diese Kampagne verlangt ein eigenes Volk, aber keines passt zu dem, was sie erlaubt. Sie ist "
                    "nicht spielbar.")};
            }
        }
        const Step first = next_of(std::nullopt);
        if (first == Step::done) {
            if (const std::string why = lost(); !why.empty()) {
                return Unexpected<std::string>{why};
            }
            return finish();
        }
        auto screen = window(first, false);
        if (!screen) {
            return Unexpected<std::string>{screen.error()};
        }
        session_.campaign.reset();   // of a game that was left for a new one: the guide would follow that one (#2274)
        if (c().new_game_screens) {  // else a guide of the first map begins on the map
            session_.campaign_start =
                std::make_shared<const CampaignStart>(CampaignStart{.package = settled_, .run = run_});
        }
        OPENMOO2_LOG_INFO("app", "campaign {}: begins with the windows of a new game, the first is number {}",
                          package_->campaign.id, static_cast<int>(first));
        if (first == Step::ruler) {
            return ui::Transition::restart(std::move(*screen));
        }
        auto menu = open_main_menu(options_, session_);  // what CANCEL goes back to
        if (!menu) {
            return Unexpected<std::string>{menu.error()};
        }
        return ui::Transition::restart(std::move(*menu), std::move(*screen)).fading(true, false);
    }

    // Takes the answers of the command line; the error says what an own race may not have.
    std::string answer(campaign::Choices choices) {
        choices_ = std::move(choices);
        look_at_start();
        if (!choices_.own_race() || !choices_.picks) {
            return {};
        }
        sim::CustomRace race = sim::CustomRace::from_picks(*choices_.picks);
        race.limits = race_limits(c().open.own);
        const sim::RaceRules& rules = new_game_race_rules(session_);
        if (!race.acceptable(rules)) {
            return std::format("the own race costs {} picks, {} are allowed",
                               race.limits.picks - race.picks_left(rules), race.limits.picks);
        }
        return race.gives_too_much(rules) ? std::format(
                                                "the weak sides of the own race give back {} picks, {} are "
                                                "allowed",
                                                race.penalties(rules), race.limits.give_back)
                                          : std::string{};
    }
    ui::Transition finish();
    // Why these answers lead to a map that cannot be won; empty = they do not.
    [[nodiscard]] std::string lost() const {
        const std::string map = c().unsettled ? campaign::lost_map(settled_->campaign, run_.level) : std::string{};
        if (map.empty()) {
            return {};
        }
        OPENMOO2_LOG_WARN("app", "campaign {}: with these answers nobody can win the map {}", package_->campaign.id,
                          map);
        return campaign_words(session_,
                              "With these choices a map of this campaign cannot be won. Go back and take another race, "
                              "other picks or another difficulty.",
                              "Mit dieser Auswahl ist eine Karte dieser Kampagne nicht zu gewinnen. Geh zurück und "
                              "nimm ein anderes Volk, andere Eigenschaften oder einen anderen Schwierigkeitsgrad.");
    }

private:
    [[nodiscard]] const campaign::Campaign& c() const noexcept { return package_->campaign; }

    // The campaign as it would be with the answers so far, for what the windows show.
    void look_at_start() {
        const int race = campaign::value_of(c(), choices_, StartOption::race);
        if (race >= 0 && !choices_.own_race() && static_cast<std::size_t>(race) < race_picks_.size()) {
            choices_.picks = race_picks_[static_cast<std::size_t>(race)];
        }
        run_ = campaign::start_run(*package_, level_, seed_, choices_);
        settled_ = campaign::settled(package_, run_);
        // Of several maps that may follow a story the first one stands for all.
        const std::vector<const campaign::Station*> maps = campaign::first_maps(settled_->campaign, run_.station);
        first_ = maps.empty() ? nullptr : &maps.front()->map;
        first_id_ = maps.empty() ? std::string{} : maps.front()->id;
    }

    [[nodiscard]] bool shown(Step step) const {
        const campaign::StartRules& open = c().open;
        const auto asked = [&](StartOption option) { return open.at(option).asked(); };
        const bool all = c().new_game_screens && first_ != nullptr;
        switch (step) {
            case Step::options:
                return all || std::ranges::any_of(kPageOptions, asked) || std::ranges::any_of(kPageSwitches, asked);
            case Step::rules:
                return all || open.open_rules_all || !open.open_rules.empty();
            case Step::race:
                return all || asked(StartOption::race);
            case Step::own_race:
                return choices_.own_race();
            case Step::ruler:
                return all || c().ask_ruler;
            case Step::banner:
                return all || asked(StartOption::banner);
            case Step::done:
                break;
        }
        return true;
    }
    [[nodiscard]] Step next_of(std::optional<Step> now) const {
        int step = now ? static_cast<int>(*now) + 1 : 0;
        while (!shown(static_cast<Step>(step))) {
            ++step;
        }
        return static_cast<Step>(step);
    }

    static ui::Transition stay(const std::string& error) {
        OPENMOO2_LOG_WARN("app", "campaign: {}", error);
        return ui::Transition::stay();
    }

    // On to the next window. The page of the options stays below those behind it, the others take each other's place.
    ui::Transition go_on(Step now) {
        const Step next = next_of(now);
        if (next == Step::done) {
            // The window stays below the box, so Escape leads back to the race.
            if (const std::string why = lost(); !why.empty()) {
                if (auto art = ui::load_console_art(*session_.assets)) {
                    return ui::Transition::push(std::make_unique<ui::HelpBoxScreen>(
                        (*art)->help, campaign_words(session_, "No way to win", "Kein Weg zum Sieg"), why));
                }
                return stop_campaign_with(session_, why);
            }
            return finish();
        }
        auto screen = window(next, false);
        if (!screen) {
            return stay(screen.error());
        }
        ui::Transition out = now == Step::options ? ui::Transition::push(std::move(*screen))
                                                  : ui::Transition::replace(std::move(*screen));
        return next == Step::race ? std::move(out).fading(true, true) : std::move(out);
    }
    // Back by one; from the first window to the main menu.
    ui::Transition go_back(Step now) {
        for (int step = static_cast<int>(now) - 1; step >= 0; --step) {
            const Step before = static_cast<Step>(step);
            if (!shown(before) || (before == Step::rules && shown(Step::options))) {
                continue;  // the rules are taken over: behind them stands the page of the options
            }
            if (before == Step::options) {
                return ui::Transition::pop().fading(true, true);
            }
            auto screen = window(before, true);
            return screen ? ui::Transition::replace(std::move(*screen)) : stay(screen.error());
        }
        return leave_campaign(session_);
    }

    using Window = Expected<std::unique_ptr<ui::Screen>, std::string>;
    Window window(Step step, bool back) {
        switch (step) {
            case Step::options:
                return options_page();
            case Step::rules:
                return rules_window();
            case Step::race:
                return races(back);
            case Step::own_race:
                return back || c().open.own.pictures.size() == 1 ? sheet() : pictures();
            case Step::ruler:
                return ruler_box();
            case Step::banner:
                return banners();
            case Step::done:
                break;
        }
        return Unexpected<std::string>{std::string{"there is no such window"}};
    }

    // ---- the page of the options ----
    Window options_page() {
        auto art = ui::load_new_game_options_art(*session_.assets, smallest_galaxy_reads_medium(session_));
        if (!art) {
            return Unexpected<std::string>{art.error()};
        }
        auto screen = std::make_unique<ui::NewGameOptionsScreen>(
            std::move(*art), [self = shared_from_this()](const sim::NewGameSettings& accepted) {
                self->take_options(accepted);
                return self->go_on(Step::options);
            });
        const campaign::Map plain{};
        sim::NewGameSettings settings =
            campaign_map_settings(session_, *settled_, first_ != nullptr ? *first_ : plain, level_, -1);
        const auto value = [&](StartOption option, auto& field) {
            if (const int chosen = campaign::value_of(c(), choices_, option); chosen >= 0) {
                field = static_cast<std::remove_reference_t<decltype(field)>>(chosen);
            }
        };
        value(StartOption::game_level, settings.difficulty);
        value(StartOption::size, settings.galaxy_size);
        value(StartOption::age, settings.galaxy_age);
        value(StartOption::tech_level, settings.tech_level);
        value(StartOption::tactical_combat, settings.tactical_combat);
        value(StartOption::random_events, settings.random_events);
        value(StartOption::invaders, settings.antarans);
        const campaign::Open& players = c().open.at(StartOption::players);
        const int number = campaign::value_of(c(), choices_, StartOption::players);
        settings.random_players = players.drawn || number == campaign::kByLot;
        if (settings.random_players && !players.values.empty()) {
            settings.players = static_cast<std::uint8_t>(std::ranges::max(players.values));  // not the one drawn
        } else if (number > 0) {
            settings.players = static_cast<std::uint8_t>(number);
        }
        settings.players = std::max(settings.players, sim::kMinPlayers);
        screen->set_settings(settings);
        if (guided_ && players.drawn) {
            const int low = players.values.front();
            screen->show_lot({low, std::max(low, std::min(players.values.back(), room_with(settings)))});
        }
        if (!guided_) {
            ui::OptionLimits limits{.language = session_.language, .galaxy = galaxy_options()};
            const auto by_way = campaign::set_by_the_way(c());
            for (std::size_t k = 0; k < kPageOptions.size(); ++k) {
                const campaign::Open& open = c().open.at(kPageOptions[k]);
                limits.values[k] = open.asked() ? open.values : std::vector<int>{};
                limits.by_way[k] = by_way[static_cast<std::size_t>(kPageOptions[k])];
            }
            for (std::size_t k = 0; k < kPageSwitches.size(); ++k) {
                limits.switches[k] = c().open.at(kPageSwitches[k]).asked();
                limits.switches_by_way[k] = by_way[static_cast<std::size_t>(kPageSwitches[k])];
            }
            if (players.drawn) {  // two numbers without a choice between them
                limits.drawn = {players.values.front(), players.values.back()};
            }
            limits.room = [self = shared_from_this()](const sim::NewGameSettings& now) { return self->room_with(now); };
            screen->limit(std::move(limits));
            // The rules behind this page change how many empires a galaxy holds.
            screen->follow(
                [self = shared_from_this()] { return std::pair{self->session_.language, self->galaxy_options()}; });
        }
        return std::unique_ptr<ui::Screen>{std::move(screen)};
    }
    void take_options(const sim::NewGameSettings& s) {
        put_options(s, choices_);
        look_at_start();
    }
    // For how many empires every first map that can come has room, with what the page shows: the number is drawn so.
    [[nodiscard]] int room_with(const sim::NewGameSettings& s) {
        campaign::Choices now = choices_;
        put_options(s, now);
        if (!room_ || room_->first != now) {  // asked with every step of the clock
            const int most = campaign::room_at_start(c(), now, campaign::level_of(now, level_));
            room_ = {std::move(now), most};
        }
        return room_->second;
    }
    // What the page asked for, into the answers.
    void put_options(const sim::NewGameSettings& s, campaign::Choices& out) const {
        const std::array<int, 5> values{s.difficulty, s.galaxy_size, s.galaxy_age,
                                        s.random_players ? campaign::kByLot : int{s.players}, s.tech_level};
        const std::array<bool, 3> switches{s.tactical_combat, s.random_events, s.antarans};
        for (std::size_t k = 0; k < values.size(); ++k) {
            if (c().open.at(kPageOptions[k]).asked()) {
                out.set(kPageOptions[k], values[k]);
            }
        }
        for (std::size_t k = 0; k < switches.size(); ++k) {
            if (c().open.at(kPageSwitches[k]).asked()) {
                out.set(kPageSwitches[k], switches[k] ? 1 : 0);
            }
        }
    }
    [[nodiscard]] sim::GalaxyOptions galaxy_options() const {
        return sim::galaxy_options_from(first_ != nullptr ? campaign::options_for(settled_->campaign, *first_)
                                                          : settled_->campaign.rule_options);
    }

    // ---- the rules ----
    Window rules_window() {
        auto art = ui::load_console_art(*session_.assets);
        if (!art) {
            return Unexpected<std::string>{art.error()};
        }
        const auto help = (*art)->help;
        const campaign::Campaign& now = settled_->campaign;
        auto screen = std::make_unique<ui::RulesScreen>(
            std::move(*art), sim::rule_option_registry(), sim::RuleMode::remake,
            first_ != nullptr ? campaign::options_for(now, *first_) : now.rule_options,
            [self = shared_from_this(), help](const std::vector<std::string>& chosen) {
                return self->take_rules(chosen, help);
            },
            session_.language);
        screen->follow_language([&session = session_] { return session.language; });
        if (!guided_) {
            screen->set_open(
                [self = shared_from_this()](std::string_view id) { return campaign::rule_is_open(self->c(), id); });
            if (c().open.open_rules_all && !campaign::has_fixed_stars(c())) {
                screen->offer_galaxy_settings();
                screen->follow_dimensions(dimensions_of(session_));
            }
            screen->offer_own_sets([&session = session_] { return &session.own_rules; }, false,
                                   keep_own_rules(session_));
        }
        return std::unique_ptr<ui::Screen>{std::move(screen)};
    }
    [[nodiscard]] std::uint8_t size() const { return static_cast<std::uint8_t>(first_ != nullptr ? first_->size : 0); }
    ui::Transition take_rules(const std::vector<std::string>& chosen,
                              const std::shared_ptr<const ui::HelpBoxArt>& help) {
        if (guided_ || (!c().open.open_rules_all && c().open.open_rules.empty())) {
            return go_on(Step::rules);  // nothing could be changed
        }
        const bool german = session_.language == Language::german;
        auto valid = sim::validate_rule_options(sim::rule_option_registry(), sim::RuleMode::remake, chosen);
        if (!valid) {
            OPENMOO2_LOG_WARN("app", "campaign: the rules are not taken over: {}", valid.error());
            return ui::Transition::push(std::make_unique<ui::HelpBoxScreen>(
                help, german ? "Diese Regeln passen nicht zusammen" : "These rules do not fit together",
                german ? std::format("Technischer Grund: {}", valid.error()) : valid.error()));
        }
        campaign::Choices now = choices_;
        campaign::note_rules(first_ != nullptr ? campaign::options_for(c(), *first_) : c().rule_options, *valid, now);
        const int number = campaign::value_of(c(), choices_, StartOption::players);
        // How many empires there are to be, against the room these rules leave on every first map that can come: a
        // smaller one behind a story would take fewer without a word (#2686).
        const int most = campaign::room_at_start(c(), now, campaign::level_of(now, level_));
        const int wanted = number > 0 ? number : campaign::fewest_players(c());
        if (wanted > most) {
            OPENMOO2_LOG_DEBUG("app", "campaign: the rules leave room for {} empires, {} are wanted", most, wanted);
            return ui::Transition::push(std::make_unique<ui::HelpBoxScreen>(
                help, german ? "Zu wenig Platz" : "Not enough room", no_room(most, wanted, *valid)));
        }
        choices_ = std::move(now);
        look_at_start();
        return go_on(Step::rules);
    }
    // The words of the box: the galaxy that was chosen is too small, or another one this campaign can begin with.
    [[nodiscard]] std::string no_room(int most, int wanted, const std::vector<std::string>& rules) const {
        const bool german = session_.language == Language::german;
        if (first_ != nullptr && first_size_counts() &&
            sim::most_empires(size(), sim::galaxy_options_from(rules)) <= most) {
            return german ? std::format(
                                "Mit diesen Regeln fasst die Galaxie nur {} Reiche, es sollen aber {} sein. Wähle mehr "
                                "Sterne, oder geh zurück und nimm eine größere Galaxie oder weniger Reiche.",
                                most, wanted)
                          : std::format(
                                "With these rules the galaxy holds only {} empires, but there are to be {}. Choose "
                                "more stars, or go back and take a larger galaxy or fewer empires.",
                                most, wanted);
        }
        return german ? std::format(
                            "Diese Kampagne kann mit verschiedenen Galaxien beginnen. Mit diesen Regeln fasst eine "
                            "davon nur {} Reiche, es sollen aber {} sein. Wähle mehr Sterne, oder geh zurück und nimm "
                            "weniger Reiche.",
                            most, wanted)
                      : std::format(
                            "This campaign can begin with different galaxies. With these rules one of them holds only "
                            "{} empires, but there are to be {}. Choose more stars, or go back and take fewer empires.",
                            most, wanted);
    }
    // Whether the number of empires on the first map is the chosen one.
    [[nodiscard]] bool first_size_counts() const {
        const campaign::Station* station = c().station(first_id_);
        return station != nullptr && station->map.others == campaign::kOthersAsChosen;
    }

    // ---- the race ----
    // `back` = come here by Escape: the portrait is there at once.
    Window races(bool back) {
        auto art = ui::load_race_select_art(*session_.assets, new_game_race_rules(session_));
        if (!art) {
            return Unexpected<std::string>{art.error()};
        }
        const campaign::Open& open = c().open.at(StartOption::race);
        auto screen = std::make_unique<ui::RaceSelectScreen>(shown_race_buttons(session_, std::move(*art)),
                                                             [self = shared_from_this()](std::uint8_t race) {
                                                                 if (self->c().open.at(StartOption::race).asked()) {
                                                                     self->take_race(race);
                                                                 }
                                                                 return self->go_on(Step::race);
                                                             });
        const int race = campaign::value_of(c(), choices_, StartOption::race);
        screen->set_highlight(static_cast<std::size_t>(std::max(race, 0)));
        screen->set_seat({}, [self = shared_from_this()] { return self->go_back(Step::race); });
        if (!guided_) {
            std::array<bool, ui::kRaceButtons> closed{};
            for (std::size_t r = 0; r < closed.size(); ++r) {
                closed[r] = !open.allows(static_cast<int>(r)) || (r == campaign::kOwnRace && !own_fits_);
            }
            screen->set_closed(closed, ui::kRaceNotHere);
        }
        if (!back) {
            screen->hide_portrait_until_tick();
        }
        return std::unique_ptr<ui::Screen>{std::move(screen)};
    }
    void take_race(int race) {
        if (race != choices_.at(StartOption::race)) {
            ruler_.reset();  // the name was one for the other race
        }
        if (race == campaign::kOwnRace) {
            if (!choices_.own_race()) {  // else the sheet keeps what was set
                campaign::Campaign own = c();
                own.open.at(StartOption::race).begins = campaign::kOwnRace;
                const campaign::Choices first = campaign::first_choices(own);
                choices_.picture = first.picture;
                choices_.picks = first.picks;
            }
        } else {
            choices_.picture = -1;
            choices_.picks.reset();
        }
        if (race != campaign::kOwnRace) {
            sheet_of_ = -1;
            race_name_.reset();  // with one picture only no window would forget it (#2638)
            stored_name_.clear();
        }
        choices_.set(StartOption::race, race);
        look_at_start();
    }

    // ---- an own race: its picture, then its picks ----
    Window pictures() {
        auto art = ui::load_race_select_art(*session_.assets, new_game_race_rules(session_));
        if (!art) {
            return Unexpected<std::string>{art.error()};
        }
        auto screen = std::make_unique<ui::RaceSelectScreen>(
            shown_race_buttons(session_, std::move(*art)),
            [self = shared_from_this()](std::uint8_t picture) -> ui::Transition {
                auto data = content::load_new_game_data(*self->session_.files);
                if (!data) {
                    return stay(data.error());
                }
                if (picture != self->choices_.picture) {
                    self->ruler_.reset();
                }
                if (picture != self->sheet_of_) {  // else the sheet of this picture keeps what was set on it (#1784)
                    self->choices_.picks = data->picks[picture % sim::kRaceCount];  // the sheet closes what is closed
                    self->race_name_.reset();
                    self->stored_name_.clear();
                }
                self->choices_.picture = picture;
                self->look_at_start();
                auto sheet = self->sheet();
                return sheet ? ui::Transition::replace(std::move(*sheet)) : stay(sheet.error());
            },
            true);
        std::array<bool, ui::kRaceButtons> closed{};
        for (std::size_t r = 0; r < sim::kRaceCount; ++r) {
            closed[r] = std::ranges::count(c().open.own.pictures, static_cast<int>(r)) == 0;
        }
        screen->set_closed(closed, ui::kPictureNotHere);
        screen->set_seat({}, [self = shared_from_this()] { return self->go_back(Step::own_race); });
        return std::unique_ptr<ui::Screen>{std::move(screen)};
    }
    Window sheet() {
        const auto picture = static_cast<std::uint8_t>(std::max(choices_.picture, 0));
        auto art = ui::load_custom_race_art(*session_.assets, new_game_race_rules(session_), picture);
        if (!art) {
            return Unexpected<std::string>{art.error()};
        }
        sim::CustomRace start = sim::CustomRace::from_picks(choices_.picks.value_or(campaign::RacePicks{}));
        start.limits = race_limits(c().open.own);
        start.drop_closed();
        auto screen = std::make_unique<ui::CustomRaceScreen>(
            std::move(*art), start,
            [self = shared_from_this()](const campaign::RacePicks& picks, const std::string& name) {
                self->choices_.picks = picks;
                self->race_name_ = name;
                self->stored_name_ =
                    stored_race(self->session_, name, static_cast<std::uint8_t>(self->choices_.picture));
                self->look_at_start();
                return self->go_on(Step::own_race);
            },
            race_name_);
        screen->set_language(session_.language);
        sheet_of_ = picture;
        // The screen owns this function, so it is alive whenever the function runs.
        screen->set_cancel([self = shared_from_this(), window = screen.get()]() -> ui::Transition {
            self->choices_.picks = window->state().race.to_picks();  // Escape keeps the sheet as it is (#1784)
            self->race_name_ = window->state().name;
            self->look_at_start();
            if (self->c().open.own.pictures.size() == 1) {
                return self->go_back(Step::own_race);
            }
            auto choice = self->pictures();
            return choice ? ui::Transition::replace(std::move(*choice)) : stay(choice.error());
        });
        return std::unique_ptr<ui::Screen>{std::move(screen)};
    }

    // ---- the ruler and the banner ----
    // The name the ruler gets without a question: the author's, else one of the race's list. A map with a seed of its
    // own is the same every time, the name of its ruler too.
    [[nodiscard]] Expected<std::string, std::string> proposed_name() const {
        const campaign::Campaign& now = settled_->campaign;
        if (!now.ruler.empty()) {
            return campaign_field_text(session_, *settled_, now.ruler, campaign::kRulerLetters);
        }
        auto data = content::load_new_game_data(*session_.files);
        if (!data) {
            return Unexpected<std::string>{data.error()};
        }
        const std::uint32_t seed = first_ != nullptr ? campaign::map_seed(run_, *now.station(first_id_)) : run_.seed;
        const std::size_t at = static_cast<std::size_t>(now.race) * content::kRulerNamesPerRace +
                               (seed >> 7U) % content::kRulerNamesPerRace;
        return at < data->ruler_names.size() ? data->ruler_names[at] : std::string{};
    }
    // Escape keeps what stands in the field (#1784). Nothing but blanks, or the proposed name, is nobody's own name:
    // the proposal then follows the choices again.
    void keep_typed_name(const std::string& typed) {
        const auto proposed = proposed_name();
        if (typed.find_first_not_of(' ') == std::string::npos || (proposed && typed == *proposed)) {
            ruler_.reset();
        } else {
            ruler_ = typed;
        }
    }
    [[nodiscard]] std::uint8_t picture_race() const { return static_cast<std::uint8_t>(settled_->campaign.race); }
    Window ruler_box() {
        auto name = ruler_ ? Expected<std::string, std::string>{*ruler_} : proposed_name();
        auto art = ui::load_ruler_name_art(*session_.assets, picture_race(), choices_.own_race());
        if (!art || !name) {
            return Unexpected<std::string>{!art ? art.error() : name.error()};
        }
        auto screen = std::make_unique<ui::RulerNameScreen>(std::move(*art), std::move(*name),
                                                            [self = shared_from_this()](const std::string& ruler) {
                                                                self->ruler_ = ruler;
                                                                return self->go_on(Step::ruler);
                                                            });
        // The screen owns this function, so it is alive whenever the function runs.
        screen->set_cancel([self = shared_from_this(), window = screen.get()] {
            self->keep_typed_name(window->state().name);
            return self->go_back(Step::ruler);
        });
        return std::unique_ptr<ui::Screen>{std::move(screen)};
    }
    // As many banners as a game with this number of empires has; a number left to the lot must not be told by them.
    [[nodiscard]] std::size_t banner_places() const {
        const bool secret = c().open.at(StartOption::players).drawn ||
                            choices_.at(StartOption::players) == campaign::kByLot || first_ == nullptr;
        return sim::banner_count(secret ? sim::kMinPlayers : static_cast<std::uint8_t>(first_->empires.size()));
    }
    Window banners() {
        const std::size_t count = banner_places();
        auto art = ui::load_banner_art(*session_.assets, picture_race(), choices_.own_race(), count);
        if (!art) {
            return Unexpected<std::string>{art.error()};
        }
        auto screen =
            std::make_unique<ui::BannerScreen>(std::move(*art), [self = shared_from_this()](std::uint8_t banner) {
                self->banner_ = banner;
                if (self->c().open.at(StartOption::banner).asked()) {
                    self->choices_.set(StartOption::banner, banner);
                }
                return self->go_on(Step::banner);
            });
        // With "screens" alone the banner is the player's, whatever the file says (the tutorial).
        ui::BannersTaken taken{};
        const campaign::Open& open = c().open.at(StartOption::banner);
        for (std::size_t b = 0; open.asked() && b < taken.size(); ++b) {
            taken.at(b) = !open.allows(static_cast<int>(b));
        }
        screen->set_seat(taken, [self = shared_from_this()] { return self->go_back(Step::banner); });
        return std::unique_ptr<ui::Screen>{std::move(screen)};
    }

    static sim::RaceLimits race_limits(const campaign::OwnRace& own) {
        sim::RaceLimits out{.picks = own.picks, .give_back = own.give_back, .strict = true};
        for (const campaign::ClosedPick& c : own.closed) {
            out.close(c.pick, c.option == campaign::kWholePick ? std::nullopt : std::optional{c.option});
        }
        return out;
    }

    const Options& options_;
    Session& session_;
    std::shared_ptr<const campaign::Package> package_;  // as the author wrote it
    campaign::Level level_;
    std::uint32_t seed_;
    BeginCampaign begin_;
    campaign::Choices choices_;
    campaign::Run run_{};                                 // with the answers so far
    std::shared_ptr<const campaign::Package> settled_{};  // the campaign with them
    const campaign::Map* first_ = nullptr;                // its first map ...
    std::string first_id_{};                              // ... and the station it stands at
    // The guide of the first map leads through windows in which nothing is open (the tutorial): it lets only the marked
    // place react and says why, so they look as always.
    bool guided_ = false;
    std::optional<std::pair<campaign::Choices, int>> room_{};  // room_with() with these answers
    bool own_fits_ = true;                                     // some own race keeps to the limits
    std::vector<campaign::RacePicks> race_picks_{};            // of the game's races, when a condition asks for them
    std::optional<std::string> ruler_{};
    std::optional<std::string> race_name_{};  // of an own race, as its sheet shows it ...
    std::string stored_name_{};               // ... and as the game keeps it
    int banner_ = 0;
    int sheet_of_ = -1;  // the picture whose own race stands on the sheet; -1 = no sheet yet
};

// Everything is answered: the run begins.
ui::Transition CampaignWindows::finish() {
    look_at_start();
    if (campaign::asks_picks(c()) && !choices_.picks) {
        auto data = content::load_new_game_data(*session_.files);
        return stop_campaign_with(session_, data ? "the picks of the race are missing" : data.error());
    }
    // What a save of this run would refuse must not begin.
    if (const std::string error = campaign::check_new_run(*package_, run_); !error.empty()) {
        return stop_campaign_with(session_, error);
    }
    CampaignSeat seat{.banner = choices_.at(StartOption::banner) >= 0 ? choices_.at(StartOption::banner) : banner_,
                      // Who went back from his own race to one of the game's has none of its name (#2375).
                      .race_name = choices_.own_race() ? stored_name_ : std::string{}};
    if (ruler_) {
        seat.ruler = *ruler_;
    } else {
        auto name = proposed_name();
        if (!name) {
            return stop_campaign_with(session_, name.error());
        }
        seat.ruler = std::move(*name);
    }
    if (choices_.own_race() && seat.race_name.empty() && session_.assets) {
        constexpr std::size_t kRaceNameString = 645;  // an own race without a name has that of its picture
        const auto strings = session_.assets->data_e_strings();
        const auto name = strings ? (*strings)->at(kRaceNameString + picture_race())
                                  : Expected<std::string_view, formats::TextError>{Unexpected{formats::TextError{}}};
        seat.race_name = name ? std::string{*name} : std::string{};
    }
    return begin_(settled_, run_, seat);
}

}  // namespace

Expected<ui::Transition, std::string> open_campaign_windows(const Options& options, Session& session,
                                                            std::shared_ptr<const campaign::Package> package,
                                                            campaign::Level level, std::uint32_t seed,
                                                            BeginCampaign begin) {
    return std::make_shared<CampaignWindows>(options, session, std::move(package), level, seed, std::move(begin))
        ->open();
}

Expected<ui::Transition, std::string> begin_campaign_with(const Options& options, Session& session,
                                                          std::shared_ptr<const campaign::Package> package,
                                                          campaign::Level level, std::uint32_t seed,
                                                          campaign::Choices choices, const BeginCampaign& begin) {
    const auto windows = std::make_shared<CampaignWindows>(options, session, std::move(package), level, seed, begin);
    if (const std::string error = windows->answer(std::move(choices)); !error.empty()) {
        return Unexpected<std::string>{std::format("--campaign-choices: {}", error)};
    }
    if (const std::string why = windows->lost(); !why.empty()) {
        return Unexpected<std::string>{std::format("--campaign-choices: {}", why)};
    }
    return windows->finish();
}

}  // namespace openmoo2::app
