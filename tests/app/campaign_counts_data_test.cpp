// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sample "the-count" (#1814) in the running program: the turn counts, the goals show the numbers in both languages,
// a save keeps them, and a damaged one is refused. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using Count = sim::MapCountKind;

namespace {

struct Program {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};

    Program(const std::string& data, const fs::path& saves, Language language) {
        options.headless = true;
        options.data_dir = data;
        options.seed = 1814;
        options.campaign = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/the-count");
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        session.language = language;
        session.language_chosen = true;
        session.save_dir = saves;
        app::install_campaigns(options, session);
        stack.set_fade_speed(0);
        auto menu = app::open_main_menu(options, session);
        REQUIRE(menu.has_value());
        stack.push(std::move(*menu));
    }
    void start() {
        auto started = app::start_campaign_folder(options, session);
        INFO((started ? std::string{} : started.error()));
        REQUIRE(started.has_value());
        stack.request(std::move(*started));
        REQUIRE(session.campaign);
    }
    void turn() {
        session.pending_reports.clear();
        session.pending_news.clear();
        const std::string error = app::end_turn(session);
        INFO(error);
        REQUIRE(error.empty());
    }
    // The text of the goals window, as key O opens it.
    std::string goals() {
        stack.request(app::open_campaign_goals(session));
        std::string all;
        for (int guard = 0; guard < 50; ++guard) {
            const auto* box = dynamic_cast<const ui::TitledBoxScreen*>(stack.top());
            if (box == nullptr) {
                break;
            }
            all += box->text() + "\n";
            stack.next_key_counts();
            stack.handle(ui::InputEvent{.type = ui::InputEvent::Type::key_down, .key = ui::Key::enter});
        }
        return all;
    }
    // The people of the player work in the factories: nobody farms.
    void leave_the_fields() {
        constexpr std::size_t kPeople = 0x0A, kList = 0x0C, kPlaces = 42;
        auto next = std::make_shared<save::SaveFile>(*session.save);
        for (save::Colony& c : next->colonies) {
            for (std::size_t k = 0; c.raw[0] == 0 && k < c.raw[kPeople] && k < kPlaces; ++k) {
                std::uint8_t& low = c.raw[kList + 4 * k];  // the job stands in the bits 7 and 8
                std::uint8_t& high = c.raw[kList + 4 * k + 1];
                low = static_cast<std::uint8_t>(low | 0x80U);
                high = static_cast<std::uint8_t>(high & 0xFEU);
            }
        }
        session.save = std::move(next);
    }
    [[nodiscard]] std::int64_t hungry() const { return session.campaign->state.counts.sum(Count::hungry_turn, 0, -1); }
};

// The box has broken its lines by itself.
bool contains(std::string text, std::string_view part) {
    std::ranges::replace(text, '\n', ' ');
    for (std::size_t at = text.find("  "); at != std::string::npos; at = text.find("  ")) {
        text.erase(at, 1);
    }
    return text.find(render::utf8_to_font_text(std::string{part})) != std::string::npos;
}

}  // namespace

TEST_CASE("campaign counts: hunger is counted, shown with its numbers, saved and loaded (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        INFO((german ? "de" : "en"));
        const fs::path saves = test::unique_root("campaign-counts") / "saves";
        Program p{dir, saves, language};
        p.start();
        REQUIRE(p.session.campaign->state.bases.size() == 1);
        const std::int64_t people = p.session.campaign->state.bases[0];
        CHECK(people > 0);
        std::string text = p.goals();
        {
            INFO(text);
            const std::string now = std::to_string(people);
            CHECK(contains(text, german ? "150 % der Bevölkerung vom Anfang haben (jetzt " + now + " von"
                                        : "Have 150% of the population of the start (now " + now + " of"));
            CHECK(contains(text, german ? "Keine Kolonie hungern lassen, in den ersten 25 Spielzügen"
                                        : "Let no colony go hungry, in the first 25 turns"));
            CHECK(contains(text, german ? "hungernde Kolonie (jetzt 0 von 8)" : "in at least 8 turns (now 0 of 8)"));
        }
        for (int turns = 0; turns < 8 && p.hungry() < 3; ++turns) {
            p.leave_the_fields();
            p.turn();
        }
        CHECK(p.hungry() == 3);
        text = p.goals();
        INFO(text);
        CHECK(contains(text, german ? "hungernde Kolonie (jetzt 3 von 8)" : "in at least 8 turns (now 3 of 8)"));
        CHECK(contains(text, german ? "in den ersten 25 Spielzügen (nicht mehr möglich)"
                                    : "in the first 25 turns (no longer possible)"));

        // Saved, loaded into another program, and played on from there.
        REQUIRE(app::save_to_slot(p.session, 3, "count").empty());
        Program second{dir, saves, language};
        auto game = app::load_game(second.options, second.session, app::game_save_path(second.session, saves, "SAVE3"));
        INFO((game ? std::string{} : game.error()));
        REQUIRE(game.has_value());
        second.stack.request(std::move(*game).transition());
        REQUIRE(second.session.campaign);
        CHECK(second.session.campaign->state == p.session.campaign->state);
        for (Program* const of : {&p, &second}) {
            of->leave_the_fields();
            of->turn();
        }
        CHECK(second.hungry() == 4);
        CHECK(second.session.campaign->state == p.session.campaign->state);

        // Damaged: a count that is none, one of a star that is not there, a number of the start that is missing.
        using Lines = std::vector<std::string>;
        const auto refused = [&](auto change) {
            save::Sidecar sidecar;
            app::write_campaign(p.session, p.session.save.get(), sidecar);
            change(sidecar.campaign_map);
            save::SaveFile copy = *p.session.save;
            return !app::read_campaign_game(p.session, sidecar, copy).has_value();
        };
        CHECK_FALSE(refused([](Lines&) {}));
        CHECK(refused([](Lines& l) { l.emplace_back("count hungry_turn 1 -1 -1 0"); }));
        CHECK(refused([](Lines& l) { l.insert(l.begin(), "count battle_won 0 1 9999 1"); }));
        CHECK(refused(
            [](Lines& l) { std::erase_if(l, [](const std::string& line) { return line.starts_with("start "); }); }));
    }
}

TEST_CASE(
    "campaign counts: a battle of the running program reaches the counts of a campaign that asks (needs MOO2_LBX_DIR)",
    "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    enum class Kind { counts, asks_nothing, no_campaign };
    for (const Kind kind : {Kind::counts, Kind::asks_nothing, Kind::no_campaign}) {
        INFO("kind " << static_cast<int>(kind));
        const bool campaign = kind != Kind::no_campaign, counts = kind == Kind::counts;
        Program p{dir, test::unique_root("campaign-counts-battle") / "saves", Language::english};
        p.start();
        const auto game = std::make_shared<app::CampaignGame>(*p.session.campaign);
        CHECK(game->mission.counts);
        game->mission.counts = counts;  // as in a campaign that asks for none
        p.session.campaign = game;
        // One of the player's two scouts at home belongs to the neighbour now, and the other one attacks it.
        constexpr std::size_t kKind = 0x11, kOwner = 0x63, kMode = 0x64;
        auto next = std::make_shared<save::SaveFile>(*p.session.save);
        std::vector<save::Ship*> scouts;
        for (save::Ship& ship : next->ships) {
            if (ship.raw[kOwner] == 0 && ship.raw[kMode] == 0 && ship.raw[kKind] == 0) {
                scouts.push_back(&ship);
            }
        }
        REQUIRE(scouts.size() >= 2);
        scouts.front()->raw[kOwner] = 1;
        p.session.save = std::move(next);
        if (!campaign) {
            p.session.campaign.reset();
        }
        std::size_t reported = 0;
        sim::TurnHooks hooks;
        hooks.battle_target = [](sim::TurnState&, sim::EconomyState&, int, int) { return std::pair{1, -1}; };
        hooks.after_step = [&reported](sim::TurnState& s, const sim::StepRun& run) {
            if (run.step == sim::kStepTurnBattleSearch) {
                for (const sim::TurnEffect& e : s.effects) {
                    reported += e.source == sim::kMapCountEffect ? std::size_t{1} : std::size_t{0};
                }
            }
        };
        const std::string error = app::end_turn(p.session, hooks);
        INFO(error);
        REQUIRE(error.empty());
        CHECK(reported > 0);  // in every game of the Remake: the records of the empires need it, too (#2416)
        if (campaign) {
            sim::MissionCondition fought;
            fought.kind = sim::ConditionKind::battle_fought;
            fought.who = 0;
            fought.whom = 1;
            const auto state = std::make_unique<sim::TurnState>();
            state->num_players = 2;
            CHECK(sim::condition_value(*state, p.session.campaign->mission, p.session.campaign->state, fought) ==
                  (counts ? 1 : 0));
            CHECK(p.session.campaign->state.counts.rows().empty() == !counts);
        } else {
            CHECK(game->state.counts.rows().empty());
        }
    }
}
