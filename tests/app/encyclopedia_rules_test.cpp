// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The encyclopedia's pages about the rules (#2817), the table of the gravity page (#2813) and the texts of the race
// picks without their prices (#2815): their form, and that every number on them is that of the rules a game goes by.
// The numbers are looked at with three sets of rules: the program's and two with other values, as mods make them.
#include "../../src/app/src/encyclopedia_rules.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/sim/src/ship_design_internal.hpp"
#include "../sim/economy_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/colony_breakdown.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/espionage.hpp"
#include "openmoo2/sim/rule_numbers.hpp"
#include "openmoo2/ui/info_own_pages.hpp"
#include "openmoo2/ui/text_input.hpp"

using namespace openmoo2;

namespace {

using Switches = std::set<std::string, std::less<>>;
using Pages = std::map<std::string, app::RulePage>;

// The rules of a game: 0 = the program's tables, 1 and 2 = every number the pages show is another one.
app::PlayRules rules_of(int other) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto read = sim::TurnRules::from_rule_file(*file);
    REQUIRE(read.has_value());
    app::PlayRules r;
    static_cast<sim::TurnRules&>(r) = std::move(*read);
    const auto more = [other](auto& values, int step) {
        for (auto& v : values) {
            v += other * step;
        }
    };
    more(r.economy.buy_rate, 1);
    more(r.economy.pollution_tolerance, 2);
    more(r.economy.size_pop_base, 5);
    more(r.economy.climate_pop_percent, -2);
    more(r.economy.integration_rate, 20);
    more(r.economy.maintenance_percent, 5);
    more(r.economy.government_morale, -1);
    more(r.economy.barracks_morale, 1);
    more(r.economy.no_capital_morale, -1);
    more(r.economy.ai_production_bonus, 4);
    // What buildings, technologies, governments and people give (#2943).
    r.economy.building_food[21] += other;
    r.economy.building_food[9] = other * 3;   // the shipped one gives nothing
    r.economy.building_food[44] = other * 5;  // and no colony keeps this one
    r.economy.building_morale[20] += other;
    r.economy.building_money_percent[39] += other * 10;
    r.economy.building_clean_percent[32] += other * 10;
    r.economy.building_integration += other * 40;
    r.economy.replicator_industry += other;
    r.economy.replicator_money += other;
    r.economy.tech_barren_food += other;
    r.economy.tech_morale += other;
    r.economy.tech_low_government_morale += other;
    r.economy.tech_money_percent += other * 10;
    r.economy.tech_tolerance_percent += other * 25;
    r.economy.government_food[6] += other;
    r.economy.government_research[0] -= other;
    r.economy.government_research[4] += other;
    r.economy.government_ship_price[0] += other;
    r.economy.scientist_research += other;
    r.economy.mixed_races_morale -= other;
    r.economy.head_tax += other;
    r.economy.special_money[4] += other;
    r.economy.pollution_loss_percent += other * 20;
    more(r.economy.trade_goods_percent, 25);
    r.council.first_turn += other * 5;
    r.council.interval += other * 7;
    r.council.vote_divisor += other * 3;
    if (other == 2) {  // a majority of half
        r.council.need_mul = 1;
        r.council.need_add = 1;
        r.council.need_div = 2;
    }
    more(r.espionage.bonus_value, 1);
    more(r.espionage.gov_defence, 2);
    more(r.movement.drive_parsecs, 1);
    r.movement.fuel_range[0] += other;
    r.movement.fast_ships_bonus += other;
    r.leaders.max_per_kind += other;
    r.leaders.offer_lifetime += other * 10;
    more(r.small.treaty_trade_pct, 10);
    more(r.small.treaty_research_pct, 10);
    r.small.crew_xp_cap += other * 10;
    more(r.small.invaders.delay, 13);
    r.small.invaders.wave_ships += other;
    more(r.small.invaders.human_weight_pct, 3);
    for (std::size_t band = 2; band < r.combat.range_to_hit.size(); ++band) {
        r.combat.range_to_hit[band] += other * 2;
        r.combat.range_damage[band] += other * 5;
    }
    for (std::size_t k = 1; k < r.combat.shield_level.size(); ++k) {
        r.combat.shield_level[k] += other;
    }
    r.combat.ground_armour[1][2] += other;
    more(r.tactical.planet_shield, 3);
    for (std::size_t mod = 8; mod < 14; ++mod) {
        r.design.weapon_mod[mod][1] += other * 10;
        r.design.weapon_mod[mod][2] += other * (mod == 9 ? 20 : 10);
    }
    r.events.first_turn += other * 10;
    r.events.late_turn += other * 10;
    r.events.slot_period += other;
    r.endgame.area_points += other;
    r.endgame.conquest_points += other * 10;
    r.endgame.time_base += other * 10;
    r.endgame.pick_unit += other * 2;
    return r;
}

// Whoever reads the pages: names of technologies are "T<n>T", of help records "R<n>R", of words "W<n>W".
struct Reader {
    explicit Reader(const app::PlayRules& of, Language in = Language::english, Switches on = {})
        : rules(of), language(in), options(std::move(on)) {}

    [[nodiscard]] app::RulesBook book() const {
        return {
            .rules = rules,
            .language = language,
            .option_on = [this](std::string_view id) { return options.contains(id); },
            .technology = [this](int app) { return hidden.contains(app) ? std::string{} : std::format("T{}T", app); },
            .modification = [](int number) { return std::format("M{}M", number); },
            .title = [](std::uint16_t record) { return std::format("R{}R", record); },
            .word = [](std::size_t string) { return std::format("W{}W", string); },
            .money = "MC",
            .game = game};
    }
    [[nodiscard]] Pages pages() const {
        Pages out;
        const app::RulesBook mine = book();
        for (app::RuleHeading& heading : app::rule_pages(mine)) {
            for (app::RulePage& p : heading.pages) {
                CAPTURE(p.id);
                CHECK_FALSE(out.contains(p.id));
                const std::string id = p.id;
                out[id] = std::move(p);
            }
        }
        return out;
    }

    const app::PlayRules& rules;
    Language language;
    Switches options;
    std::set<int> hidden{};
    std::optional<app::RulesBook::Game> game{};
};

// All of a page that a reader sees: its table as "label value" lines, then its text.
std::string whole(const app::RulePage& page) {
    std::string out;
    for (const ui::BookFact& f : page.facts) {
        out += f.label + " " + f.value + "\n";
    }
    return out + page.text;
}

bool says(const Pages& pages, const std::string& id, const std::string& part) {
    REQUIRE(pages.contains(id));
    return whole(pages.at(id)).find(render::utf8_to_font_text(part)) != std::string::npos;
}

void has(const Pages& pages, const std::string& id, const std::string& part) {
    INFO(id << " should say: " << part << "\n" << whole(pages.at(id)));
    CHECK(says(pages, id, part));
}

void has_not(const Pages& pages, const std::string& id, const std::string& part) {
    INFO(id << " should not say: " << part << "\n" << whole(pages.at(id)));
    CHECK_FALSE(says(pages, id, part));
}

// One colony of empire 0, a person whose people eat nothing, with its capital, a planet of the third size and normal
// gravity. Democracy: neither food nor industry has a share of the government.
struct Colony {
    explicit Colony(const sim::EconomyRules& r) : rules(r) {
        sim::test::init_base(state);
        state.num_players = 1;
        state.num_colonies = 1;
        state.players.w8(0, 0x28, 100);
        state.players.w8(0, 0x89F, 4);
        state.players.w8(0, 0x8B1, 1);
        state.players.w16(0, 0x29, 0);
        state.colonies.w8(0, 0, 0);
        state.colonies.w16(0, 2, 0);
        state.colonies.w8(0, 0x136 + 9, 1);
        state.planets.w8(0, 5, 2);
        state.planets.w8(0, 6, 1);
        state.planets.w8(0, 8, 9);
        state.planets.w8(0, 0xA, 2);
    }
    // So many workers of its own race.
    void people(int n) {
        state.colonies.w8(0, 0xA, n);
        for (int k = 0; k < n; ++k) {
            state.colonies.w32(0, 0xC + 4 * k, (1U << 7) | (1U << 9));
        }
    }
    sim::EconomyRules rules;
    sim::EconomyState state;
};

bool digit(char c) {
    return c >= '0' && c <= '9';
}

}  // namespace

TEST_CASE("rule pages: both languages, links that lead somewhere, nothing left of the marks (#2817)", "[app][book]") {
    const app::PlayRules rules = rules_of(0);
    const auto ids_of = [&rules](Language language) {
        std::vector<std::string> out;
        const Reader reader(rules, language);
        const app::RulesBook book = reader.book();
        const auto headings = app::rule_pages(book);
        CHECK(headings.size() == 7);
        for (const auto& heading : headings) {
            CHECK_FALSE(heading.name.empty());
            for (const auto& page : heading.pages) {
                out.push_back(page.id);
            }
        }
        return out;
    };
    const std::vector<std::string> order = ids_of(Language::english);
    CHECK(order.size() == 46);
    CHECK(ids_of(Language::german) == order);  // an open page stays when the language changes
    const Switches ids(order.begin(), order.end());
    for (const Language language : {Language::english, Language::german}) {
        for (const bool with_game : {false, true}) {
            Reader reader(rules, language);
            if (with_game) {
                reader.game = {.stars = 71, .size = 3, .empires = 5, .civilization = 1, .invaders = true};
            }
            for (const auto& [id, page] : reader.pages()) {
                INFO(id << ": " << page.text);
                CHECK_FALSE(page.name.empty());
                CHECK_FALSE(page.also.empty());
                CHECK(page.text.size() > 60);
                CHECK(page.text.size() < 1700);
                CHECK(page.text.find("  ") == std::string::npos);
                CHECK(page.text.back() == '.');
                CHECK(page.text.find_first_of("{}") == std::string::npos);
                CHECK(page.text.find(" BC") == std::string::npos);           // the unit is that of the data
                CHECK(page.text.find("MULTI PLAYER") == std::string::npos);  // the button says it in one word (#3046)
                for (const ui::BookFact& f : page.facts) {
                    CHECK(f.label.find_first_of("{}<>") == std::string::npos);
                    CHECK(f.value.find_first_of("{}<>") == std::string::npos);
                    CHECK(f.value.find(" BC") == std::string::npos);
                    CHECK(f.label.size() < 34);
                }
                // A value that was not given would be left as its mark.
                for (std::size_t at = page.text.find('%'); at != std::string::npos; at = page.text.find('%', at + 1)) {
                    CHECK_FALSE((at + 1 < page.text.size() && digit(page.text[at + 1])));
                }
                for (std::size_t at = page.text.find('<'); at != std::string::npos; at = page.text.find('<', at + 1)) {
                    const std::string mark = page.text.substr(at + 1);
                    const std::string goal = mark.substr(0, mark.find_first_of("|>"));
                    CAPTURE(goal);
                    if (goal.starts_with("rule:")) {
                        CHECK(ids.contains(goal.substr(5)));
                        CHECK(goal.substr(5) != id);
                    } else {
                        REQUIRE(goal.front() == 'r');
                        const int record = std::stoi(goal.substr(1));
                        CHECK(((record >= 212 && record <= 227) || (record >= 339 && record <= 342) ||
                               (record >= 443 && record <= 477)));
                    }
                }
            }
        }
    }
}

// With French, Spanish and Italian data three signs of the marks have other codes; the links are the same with them.
TEST_CASE("rule pages: the marks of the links stay with data that lack their signs (#2817)", "[app][book]") {
    const app::PlayRules rules = rules_of(0);
    const auto marks = [&rules](Language language) {
        std::vector<std::string> out;
        Reader reader(rules, language);
        for (const auto& [id, page] : reader.pages()) {
            for (std::size_t at = page.text.find('<'); at != std::string::npos; at = page.text.find('<', at + 1)) {
                const std::string mark = page.text.substr(at, page.text.find('>', at) + 1 - at);
                out.push_back(id + " " + mark.substr(0, mark.find_first_of("|>") + 1));
            }
        }
        return out;
    };
    for (const Language language : {Language::english, Language::german}) {
        const std::vector<std::string> plain = marks(language);
        CHECK(plain.size() > 40);
        struct Back {
            bool on = render::utf8_to_font_text("#") != "#";
            ~Back() { render::use_own_signs(on); }
        } back;
        render::use_own_signs(true);
        REQUIRE(render::utf8_to_font_text("<") != "<");
        CHECK(marks(language) == plain);
    }
}

// Whoever hides what is unknown learns of no technology from these pages (#2418), and they still say something.
TEST_CASE("rule pages: a hidden technology is not named (#2817)", "[app][book]") {
    const app::PlayRules rules = rules_of(0);
    Reader reader(rules);
    for (int app = 1; app < sim::kResearchApps; ++app) {
        reader.hidden.insert(app);
    }
    for (const Language language : {Language::english, Language::german}) {
        reader.language = language;
        for (const auto& [id, page] : reader.pages()) {
            const std::string text = whole(page);
            INFO(id << ": " << text);
            CHECK(page.text.size() > 60);
            for (std::size_t at = text.find('T'); at != std::string::npos; at = text.find('T', at + 1)) {
                CHECK_FALSE((at + 1 < text.size() && digit(text[at + 1])));
            }
        }
    }
    // One of them known: only what is said of this one comes back.
    reader.language = Language::english;
    reader.hidden.erase(107);
    has(reader.pages(), "growth", "\"T107T\": +25%.");
    has_not(reader.pages(), "growth", "+50%");
}

// Colonies and money: the pages against the rules' own calculation.
TEST_CASE("rule pages: the numbers of colonies and money are those of the rules (#2817)", "[app][book]") {
    for (const int other : {0, 1, 2}) {
        CAPTURE(other);
        const app::PlayRules rules = rules_of(other);
        const auto en = Reader(rules).pages();
        const auto de = Reader(rules, Language::german).pages();
        const sim::EconomyRules& e = rules.economy;
        {  // Buying: an item for 100, as the game asks for it.
            Colony c(e);
            c.rules.building_cost[1] = 100;
            const sim::Economy economy(c.state, c.rules);
            const auto price = [&](int done) { return economy.cost_to_buy(0, 1, done); };
            has(en, "buying",
                std::format("costs {} MC when nothing is done yet, {} MC when a tenth is done, and {} MC when half",
                            price(0), price(10), price(50)));
            has(de, "buying", std::format("kostet {} MC, wenn noch nichts", price(0)));
            has(en, "buying", std::format("First tenth: {} MC a point", price(9) - price(10)));
        }
        {  // Pollution: workers who make 1 each, on a planet of the example's size.
            Colony c(e);
            c.rules.mineral_industry[2] = 1;
            c.rules.government_morale = {};
            const int made = e.pollution_tolerance[2] + 20;
            c.people(made);
            sim::Economy economy(c.state, c.rules);
            economy.colony_pass(0);
            const int left = c.state.colonies.i16(0, 0xE9);
            CHECK(c.state.colonies.u16(0, 8) == made - left);
            has(en, "pollution",
                std::format("the workers make {}. {} does no harm, {} of the rest is lost: {} are left.", made,
                            e.pollution_tolerance[2],
                            other == 0 ? std::string{"half"} : std::format("{}%", e.pollution_loss_percent), left));
            has(de, "pollution", std::format("Es bleiben {}.", left));
            for (const std::int32_t clean : e.pollution_tolerance) {
                has(en, "pollution", std::format(": {} without harm", clean));
            }
        }
        // Growth in a colony with room for 16 of a race without a bonus.
        for (const int people : {2, 8, 14}) {
            CAPTURE(people);
            Colony c(e);
            c.rules.size_pop_base[2] = 16;
            c.rules.climate_pop_percent[9] = 100;
            c.people(people);
            sim::Economy economy(c.state, c.rules);
            economy.colony_pass(0);
            economy.population_growth(0);
            const int grown = c.state.colonies.i16(0, 0xC8);
            REQUIRE(grown > 0);
            has(en, "growth",
                std::format("{} people, room for 16: 1 more in {} turns", people, (1000 + grown - 1) / grown));
        }
        {  // The largest population of the example.
            Colony c(e);
            c.state.planets.w8(0, 8, 7);
            c.people(1);
            sim::Economy economy(c.state, c.rules);
            economy.colony_pass(0);
            has(en, "population",
                std::format("({}), climate W184W ({}%): room for {}.", e.size_pop_base[2], e.climate_pop_percent[7],
                            economy.colony_race_max_pop(0, 0)));
        }
        // Conquered people: the turns until the first of two is assimilated.
        for (const int government : {0, 2, 4, 6}) {
            CAPTURE(government);
            Colony c(e);
            c.state.num_players = 2;
            c.state.players.w8(0, 0x89F, government);
            c.state.players.w8(1, 0x89F, 2);
            c.state.colonies.w8(0, 0xA, 2);
            for (int k = 0; k < 2; ++k) {
                c.state.colonies.w32(0, 0xC + 4 * k, 1U | (1U << 4) | (1U << 7) | (1U << 9) | (1U << 10));
            }
            c.state.colonies.w8(0, 0x12F, 3);
            sim::Economy economy(c.state, c.rules);
            int turns = 0;
            while (turns < 100 && (c.state.colonies.u32(0, 0xC) & c.state.colonies.u32(0, 0x10) & 0x400U) != 0) {
                economy.apply_colony_changes(0, false);
                ++turns;
            }
            has(en, "conquered", std::format("R{}R: one in {} turns", 474 + government / 2, turns));
        }
        // Morale in steps of 5 %, the surcharge of climates.
        // Every government that changes it, as a colony of its own feels it without and with a barracks.
        constexpr std::array<std::string_view, 6> kLabels{"R474R", "T42T", "R475R", "T92T", "R476R", "T65T"};
        for (int government = 0; government < 6; ++government) {
            CAPTURE(government);
            Colony c(e);
            c.people(1);
            c.state.players.w8(0, 0x89F, government);
            const int bare = sim::Economy(c.state, c.rules).morale_breakdown(0).government;
            c.state.colonies.w8(0, 0x136 + 22, 1);
            const int help = sim::Economy(c.state, c.rules).morale_breakdown(0).building22;
            const std::string_view label = kLabels[static_cast<std::size_t>(government)];
            if (help != 0) {
                has(en, "morale", std::format("{}: {:+}%, barracks {:+}%", label, bare * 5, help * 5));
                has(de, "morale", std::format("{}: {:+} %, Kaserne {:+} %", label, bare * 5, help * 5));
            } else if (bare != 0) {
                has(en, "morale", std::format("{}: {:+}%", label, bare * 5));
            } else {
                has_not(en, "morale", std::format("{}: ", label));
            }
        }
        has(en, "morale",
            std::format("Capital lost: {}% to {}%", e.no_capital_morale[2] * 5, e.no_capital_morale[0] * 5));
        has(en, "climate-upkeep", std::format("W539W: +{}%", e.maintenance_percent[0]));
        has(en, "command", "Every empire: 5");
        has(en, "command", "each missing point costs 10 MC a turn.");
        has(de, "command", "jeder fehlende Punkt kostet 10 MC je Spielzug.");
        has(en, "governments", std::format("R475R: spy defence +{}", rules.espionage.gov_defence[2]));
    }
}

// What buildings, technologies, governments and people give (#2943): as a colony feels it, whatever the numbers are.
TEST_CASE("rule pages: what a colony gets stands on the pages as the rules have it (#2943)", "[app][book]") {
    constexpr int kFood = 0xE7, kResearch = 0xEB, kMoney = 0xED, kMorale = 7, kBuildings = 0x136, kTech = 0x117;
    for (const int other : {0, 1, 2}) {
        CAPTURE(other);
        const app::PlayRules rules = rules_of(other);
        const auto en = Reader(rules).pages();
        const auto de = Reader(rules, Language::german).pages();
        const sim::EconomyRules& e = rules.economy;
        // A field of a colony of eight, one of them a farmer, with a change.
        const auto field = [&](int at, const std::function<void(Colony&)>& change) {
            Colony c(e);
            c.rules.government_morale = {};
            c.rules.barracks_morale = {};
            c.state.players.w8(0, 0x89F, 2);  // no share of work or money
            c.people(8);
            c.state.colonies.w32(0, 0xC, 1U << 9);
            change(c);
            sim::Economy(c.state, c.rules).colony_pass(0);
            return at == kMorale ? c.state.colonies.i8(0, at) : c.state.colonies.i16(0, at);
        };
        const auto gains = [&](int at, const std::function<void(Colony&)>& change) {
            return field(at, change) - field(at, [](Colony&) {});
        };
        const auto building = [](int b) { return [b](Colony& c) { c.state.colonies.w8(0, kBuildings + b, 1); }; };
        const auto technology = [](int t) { return [t](Colony& c) { c.state.players.w8(0, kTech + t, 3); }; };
        const bool shipped = other == 0;
        has(en, "food", std::format("T87T\": {} food a turn without a single farmer", gains(kFood, building(21))));
        has(de, "food", std::format("T178T\": {} Nahrung je Spielzug", gains(kFood, building(43))));
        CHECK(says(en, "food", "\"T32T\": ") == !shipped);  // a building that gives food only with other numbers
        has_not(en, "food", "\"T183T\": ");
        has(en, "food", std::format("farmers harvest {} food", shipped ? "1" : other == 1 ? "1.5" : "2"));
        has(de, "food", std::format("Farmer ernten {} Nahrung", shipped ? "1" : other == 1 ? "1,5" : "2"));
        has(en, "food", std::format("1 food for {} points and {} MC", e.replicator_industry, e.replicator_money));
        has(en, "morale", std::format("T86T: {:+}%", 5 * gains(kMorale, building(20))));
        has(en, "morale", std::format("T141T: {:+}%", 5 * gains(kMorale, building(31))));
        has(en, "morale", std::format("T195T: {:+}% everywhere", 5 * gains(kMorale, technology(195))));
        has(de, "morale", std::format("T147T\": {:+} % unter", 5 * gains(kMorale, technology(147))));
        has(en, "morale", std::format("Several races: {}%", 5 * e.mixed_races_morale));
        has(en, "jobs", std::format("for a scientist {} points.", field(kResearch, [](Colony& c) {
                                        c.state.colonies.w32(0, 0xC, (2U << 7) | (1U << 9));
                                    })));
        has(en, "jobs", std::format("Government: {}% to +100%", -50 - 5 * other));
        has(en, "pollution", shipped ? "half is lost." : std::format("{}% is lost.", e.pollution_loss_percent));
        has(de, "pollution",
            shipped ? "geht die Hälfte verloren." : std::format("gehen {} % verloren.", e.pollution_loss_percent));
        has(en, "pollution", std::format("T142T\": takes {}% of the pollution away.", 50 + 10 * other));
        has(en, "pollution", "T19T\": takes 75% of the pollution away.");
        has(en, "pollution", "T50T\": no loss at all.");
        has(en, "pollution", shipped ? "bears twice as much." : std::format("bears {}% more.", 100 + 25 * other));
        has(en, "conquered", "T5T\": one in 2 turns");  // 240 by 120, 160 and 200
        has(en, "governments",
            std::format("R474R: research {}%, ships at {} of the price", -50 - 5 * other,
                        shipped      ? "2/3"
                        : other == 1 ? "3/4"
                                     : "5/6"));
        has(de, "governments", std::format("R474R: Forschung {} %, Schiffe zu", -50 - 5 * other));
        has(en, "governments", "T42T: research -25%, ships at 1/3 of the price");
        has(en, "governments", "T92T: command points +50%, spy defence ");
        has(en, "governments",
            shipped ? "R476R: research and taxes +50%, spy defence "
                    : std::format("R476R: research +{}%, taxes +50%, spy", 50 + 5 * other));
        has(en, "governments", "T65T: research and taxes +75%");
        has(en, "governments",
            shipped ? "R477R: food and industry +50%" : std::format("R477R: food +{}%, industry +50%", 50 + 5 * other));
        has(de, "governments", "T77T: Nahrung und Industrie +100 %");
        has(en, "income", std::format("Inhabitant: {} MC", shipped ? "1" : other == 1 ? "1.25" : "1.5"));
        has(en, "income", std::format("Gold, gems: {} MC, 10 MC", 5 + other));
        CHECK(gains(kMoney, [](Colony& c) { c.state.planets.w8(0, 0xF, 4); }) == 5 + other);
        has(en, "income", std::format("T164T: +{}% of that", 50 + 10 * other));
        has(en, "income", "T135T: +100% of that");
        has(de, "income", std::format("T75T: +{} % davon, überall", 50 + 10 * other));
        has(en, "trade-goods",
            shipped ? "two points give 1 MC." : std::format("100 points give {} MC.", 50 + 25 * other));
    }
}

// How fast conquered people are assimilated, from not at all to several in a turn: as a colony lives it (#3031).
TEST_CASE("rule pages: assimilation is never, slow, or several in a turn, as the rules have it (#3031)",
          "[app][book][mods]") {
    for (const auto& [rate, english, german] : {std::tuple{0, "never", "nie"},
                                                {100, "one in 3 turns", "einer in 3 Spielzügen"},
                                                {239, "one in 2 turns", "einer in 2 Spielzügen"},
                                                {300, "one every turn", "einer in jedem Spielzug"},
                                                {720, "3 every turn", "3 in jedem Spielzug"}}) {
        CAPTURE(rate);
        app::PlayRules rules = rules_of(0);
        rules.economy.building_integration = rate;
        rules.economy.integration_rate[2] = rate;
        const auto en = Reader(rules).pages();
        const auto de = Reader(rules, Language::german).pages();
        has(en, "conquered", std::format("T5T\": {}, whatever the government.", english));
        has(de, "conquered", std::format("T5T\": {}, egal bei welcher Regierung.", german));
        has(en, "conquered", std::format("R475R: {}", english));
        has(de, "conquered", std::format("R475R: {}", german));
        // Nine conquered people under the third government: how many are loyal after six turns.
        for (const bool building : {false, true}) {
            Colony c(rules.economy);
            c.state.num_players = 2;
            c.state.players.w8(0, 0x89F, 2);
            c.state.players.w8(1, 0x89F, 2);
            c.state.players.w8(1, 0x8B1, 1);
            c.state.colonies.w8(0, 0xA, 9);
            c.state.colonies.w8(0, 0x136 + 1, building ? 1 : 0);
            for (int k = 0; k < 9; ++k) {
                c.state.colonies.w32(0, 0xC + 4 * k, 1U | (1U << 4) | (1U << 7) | (1U << 9) | (1U << 10));
            }
            c.state.colonies.w8(0, 0x12F, 3);
            sim::Economy economy(c.state, c.rules);
            const int turns = rate == 720 ? 2 : 6;
            for (int turn = 0; turn < turns; ++turn) {
                economy.apply_colony_changes(0, false);
            }
            int loyal = 0;
            for (int k = 0; k < 9; ++k) {
                loyal += (c.state.colonies.u32(0, 0xC + 4 * k) & 0x400U) == 0 ? 1 : 0;
            }
            CHECK(loyal == rate * turns / 240);
        }
    }
}

// The fixed numbers of the texts that stand in no table: a colony that lives them.
TEST_CASE("rule pages: hunger, housing and shares of a colony are as the pages say (#2817)", "[app][book]") {
    const app::PlayRules rules = rules_of(0);
    const auto en = Reader(rules).pages();
    // 1 missing food takes a twentieth of an inhabitant; the colony is full, so nobody is born.
    Colony hungry(rules.economy);
    hungry.state.players.w8(0, 0x8B1, 0);
    hungry.rules.size_pop_base[2] = 1;
    hungry.people(1);
    sim::Economy starving(hungry.state, hungry.rules);
    starving.colony_pass(0);
    starving.population_growth(0);
    const int lost = -hungry.state.colonies.i16(0, 0xC8);
    REQUIRE(lost > 0);
    has(en, "food",
        std::format("costs an inhabitant about every {} turns, 4 missing food one about every {} turns", 1000 / lost,
                    1000 / (4 * lost)));
    // Housing: 10 points of industry for 10 people give 40 % more.
    const auto grown = [&rules](bool housing) {
        Colony c(rules.economy);
        c.rules.mineral_industry[2] = 1;
        c.rules.pollution_tolerance[2] = 1000;
        c.rules.size_pop_base[2] = 25;
        c.people(10);
        c.state.colonies.w16(0, 0x115, housing ? 0xFFFD : 0xFFFE);
        sim::Economy economy(c.state, c.rules);
        economy.colony_pass(0);
        CHECK(c.state.colonies.i16(0, 0xE9) == 10);
        economy.population_growth(0);
        return c.state.colonies.i16(0, 0xC8);
    };
    CHECK(grown(true) == grown(false) * 140 / 100);
    has(en, "growth", "10 points for 10 inhabitants give +40%, 10 points for 20 give +20%.");
    // The worker of the example: basis 4, morale +20 %, gravity -25 % is 3.8, so five of them make 19.
    Colony c(rules.economy);
    c.rules.mineral_industry[2] = 4;
    c.rules.pollution_tolerance[2] = 1000;
    c.state.players.w8(0, 0x8A9, 1);        // used to less gravity, on a normal planet
    c.state.colonies.w8(0, 0x136 + 20, 1);  // +20 % morale
    c.people(5);
    sim::Economy economy(c.state, c.rules);
    economy.colony_pass(0);
    CHECK(c.state.colonies.i8(0, 7) * 5 == 20);
    CHECK(c.state.colonies.i16(0, 0xE9) == 19);
    has(en, "jobs", "basis 4, morale +20% and wrong gravity -25% makes 95% of 4, so 3.8.");
    has(en, "morale", "T86T: +20%");
}

TEST_CASE("rule pages: the numbers of empires, ships and leaders are those of the rules (#2817)", "[app][book]") {
    for (const int other : {0, 1, 2}) {
        CAPTURE(other);
        const app::PlayRules rules = rules_of(other);
        const auto en = Reader(rules).pages();
        const auto de = Reader(rules, Language::german).pages();
        // Spies: their strength as the contest counts it, and what each technology adds.
        for (const int n : {1, 5, 10, 20}) {
            has(en, "spies",
                std::format("{} {}: {} points", n, n == 1 ? "spy" : "spies", sim::Espionage::spy_power(n)));
        }
        has(en, "spies", std::format("T182T: +{}", rules.espionage.bonus_value[4]));
        has(en, "spies", std::format("holds {} at most", sim::kMaxSpies));
        // The council.
        const sim::CouncilRules& c = rules.council;
        has(en, "council",
            std::format("in turn {} at the earliest, at most every {} turns, and only while at least {} ",
                        ui::shown_turn(c.first_turn), c.interval, c.min_empires));
        has(en, "votes", std::format("for every {} inhabitants begun", c.vote_divisor));
        has(en, "votes", std::format("With {} people: 5 votes", 4 * c.vote_divisor + 1));
        has(de, "votes", std::format("Von 30 Stimmen: {} wählen", (30 * c.need_mul + c.need_add) / c.need_div));
        // Trade: half of the smaller empire's 40 people, a fifth of it each turn.
        has(en, "trade", "begins at -20 MC a turn and gets better by 4 every turn.");
        has(en, "trade", std::format("Trade, R476R: {}% of the value", rules.small.treaty_trade_pct[4]));
        has(en, "trade", std::format("Research, R474R: {}% of the value", rules.small.treaty_research_pct[0]));
        // Ships on the map.
        const sim::MovementRules& m = rules.movement;
        has(en, "speed", std::format("T{}T: {} parsecs a turn", m.drive_tech[0], m.drive_parsecs[0]));
        has(en, "speed", std::format("T{}T: range {} parsecs", m.fuel_tech[0], m.fuel_range[0]));
        has(en, "speed", std::format("adds {} parsecs a turn", m.fast_ships_bonus));
        has(en, "obstacles", "no way closer than 1.5 parsecs");
        has(de, "obstacles", "kein Weg näher als 1,5 Parsec");
        has(en, "obstacles", "on the last 3 parsecs.");
        // Crews and leaders.
        const sim::TurnSmallRules& s = rules.small;
        has(en, "crews",
            std::format("From {} experience: attack +{}, defence +{}", s.crew_level_start[3], rules.crew[3][1],
                        rules.crew[3][2]));
        has(en, "crews", std::format("up to {}.", s.crew_xp_cap));
        has_not(en, "crews", std::format("From {} experience", s.crew_level_start[4]));  // no ship gets there
        has(en, "crews",
            std::format("R473R: one level higher, up to attack +{}, defence +{}", rules.crew[4][1], rules.crew[4][2]));
        has(de, "crews", std::format("R473R: eine Stufe höher, bis Angriff +{}", rules.crew[4][1]));
        has(en, "leaders", std::format("Level 2: from {} experience", rules.leaders.level_start[1]));
        has(en, "leaders", std::format("have {0} ship officers and {0} colony leaders", rules.leaders.max_per_kind));
        has(en, "leaders", std::format("open for {} turns", rules.leaders.offer_lifetime + 1));
    }
}

TEST_CASE("rule pages: the numbers of battles and of the end are those of the rules (#2817)", "[app][book]") {
    for (const int other : {0, 1, 2}) {
        CAPTURE(other);
        const app::PlayRules rules = rules_of(other);
        Reader reader(rules);
        const auto en = reader.pages();
        for (std::size_t band = 1; band < 8; ++band) {
            int hits = 0;  // the throws of 1 to 100 that reach what the distance asks for
            for (int thrown = 1; thrown <= 100; ++thrown) {
                hits += thrown > 95 || thrown >= std::min(40 - rules.combat.range_to_hit[band], 95) ? 1 : 0;
            }
            has(en, "hitting",
                std::format("{} to {} squares: {}% hit, damage {}%", 3 * band - 2, 3 * band, hits,
                            100 + rules.combat.range_damage[band]));
        }
        for (std::size_t k = 1; k < rules.combat.shield_level.size(); ++k) {
            has(en, "damage",
                std::format("T{}T: takes {} off every hit", rules.tactical.shield_tech[k],
                            rules.combat.shield_level[k]));
        }
        const auto& mirv = rules.design.weapon_mod[9];
        has(en, "missile-modifications",
            other == 0
                ? std::format("M9M: 4 warheads, each with its own damage; cost and space +{}%", mirv[1])
                : std::format("M9M: 4 warheads, each with its own damage; cost +{}%, space +{}%", mirv[1], mirv[2]));
        has(en, "missile-modifications",
            std::format("M13M: strikes the drive, past the armour; cost and space +{}%",
                        rules.design.weapon_mod[13][1]));
        has(en, "bombing", std::format("T134T: takes {} off", rules.tactical.planet_shield[0]));
        has(en, "bombing", std::format("T129T: takes {} off", rules.tactical.planet_shield[1]));
        has(en, "bombing", std::format("T130T: takes {} off", rules.tactical.planet_shield[2]));
        has(en, "ground", std::format("T187T: +{}", rules.combat.ground_armour[1][2]));
        has(en, "ground", std::format("T124T: +{}", rules.combat.ground_shield[1][2]));
        has_not(en, "ground", "T145T");  // the first rifle adds nothing
        has(en, "events", std::format("begin in turn {} at the earliest.", ui::shown_turn(rules.events.first_turn)));
        has(en, "events", std::format("Exploding stars come from turn {} on.", ui::shown_turn(rules.events.late_turn)));
        const sim::InvaderRules& i = rules.small.invaders;
        has(en, "invaders",
            std::format("Average start: first means in turn {}", ui::shown_turn(i.delay[1] + i.period)));
        has(en, "invaders", std::format("Up to {} ships", i.wave_ships));
        has(en, "invaders",
            std::format("on the easiest {}%, on the middle one {}%, on the hardest {}%", i.human_weight_pct[0],
                        i.human_weight_pct[2], i.human_weight_pct[4]));
        // Twentieths of a point (docs/re/economy.md "Job output").
        const auto& bonus = rules.economy.ai_production_bonus;
        has(en, "difficulty", std::format("W328W: +{} industry", bonus[4] / 20.0));
        has(en, "difficulty", std::format("W545W: {} industry", bonus[0] / 20.0));
        const sim::EndgameRules& e = rules.endgame;
        has(en, "score", std::format("Field of research: {}", e.area_points));
        has(en, "score", std::format("Empire you beat: {}", e.conquest_points));
        has(en, "score", std::format("{}% for each point you did not spend", e.pick_unit));
        // In a running game the pages speak of this one.
        reader.game = {.stars = 71, .size = 3, .empires = 5, .civilization = 2, .invaders = false};
        const auto mine = reader.pages();
        const int time = (4 * e.time_per_size + e.time_base) * 5;
        has(mine, "score", std::format("in this game you begin with {} and lose one every turn.", time));
        has(mine, "council", "Stars it needs: 35 of 71");
        has(mine, "invaders", "In this game they are switched off.");
        has(mine, "invaders", std::format("Their first means: in turn {}", ui::shown_turn(i.delay[2] + i.period)));
    }
}

// The rules' own routines for what the page about modifications says: bit n of the word is modification n.
TEST_CASE("rule pages: the modifications of missiles do what the page says (#2817)", "[app][book]") {
    const app::PlayRules rules = rules_of(0);
    constexpr int kFast = 1 << 12, kOverloaded = 1 << 14, kHalfEvasion = 1 << 10, kMissile = 14, kTorpedo = 18;
    sim::CombatState state(2, 1, 1, 1);
    sim::Combat combat(state, rules.combat);
    combat.hooks.best_drive = [](int) { return 1; };
    state.ordnance[0] = 100;
    CHECK(combat.missile_speed(kMissile, kFast, 0) == combat.missile_speed(kMissile, 0, 0) + 4);
    CHECK(combat.missile_start_damage(kTorpedo, kOverloaded, 0) ==
          combat.missile_start_damage(kTorpedo, 0, 0) * 150 / 100);
    state.ships.w16(1, sim::sf::missile_defence, 70);
    CHECK(combat.missile_evasion(1, 0, 0, kMissile) == 70);
    CHECK(combat.missile_evasion(1, 0, kHalfEvasion, kMissile) == 35);
    // Which weapons take which: as the design screen offers them to an empire that has researched everything.
    sim::DesignState known;
    known.players = sim::RecordTable(sim::kDesignPlayerRecord, 1);
    for (int field = 0xC4; field <= 0x116; ++field) {  // every field is finished
        known.players.w8(0, field, 3);
    }
    for (int tech = 1; tech < sim::kResearchApps; ++tech) {
        known.players.w8(0, 0x117 + tech, 3);
    }
    for (int last = 0; last < 8; ++last) {  // and the field at the end of every branch some times over
        known.players.w8(0, 0x21C + last, 5);
    }
    const sim::ShipDesign design(rules.design, known);
    const std::string text = whole(Reader(rules).pages().at("missile-modifications"));
    const auto listed = [&text](std::string_view before) {  // the numbers the sentence names
        std::set<int> out;
        const std::size_t begin = text.find(before);
        REQUIRE(begin != std::string::npos);
        const std::string line = text.substr(begin, text.find('.', begin) - begin);
        for (int number = 1; number < 15; ++number) {
            if (line.find(std::format("\"M{}M\"", number)) != std::string::npos) {
                out.insert(number);
            }
        }
        return out;
    };
    const auto offered = [&](int kind, bool by_all) {
        std::set<int> some, all;
        for (int number = 1; number < 15; ++number) {
            all.insert(number);
        }
        for (int weapon = 1; weapon < sim::kDesignWeapons; ++weapon) {
            const auto& row = rules.design.weapon[static_cast<std::size_t>(weapon)];
            if (row[0] <= 0 || row[1] != kind) {
                continue;
            }
            const int mods = sim::dsg::offered_mods(rules.design, design, known.players, 0, weapon);
            for (int number = 1; number < 15; ++number) {
                if ((mods >> number & 1) != 0) {
                    some.insert(number);
                } else {
                    all.erase(number);
                }
            }
        }
        return by_all ? all : some;
    };
    CHECK(listed("Missiles take ") == offered(1, false));
    CHECK(listed("Torpedoes take ") == offered(2, true));
    CHECK(listed("Only some torpedoes take ") == std::set<int>{5});
    CHECK(offered(2, false).contains(5));
    CHECK_FALSE(offered(2, false).contains(12));
}

TEST_CASE("review 3028: the book gives the modded speed of fast missiles in both languages", "[app][book]") {
    app::PlayRules rules = rules_of(0);
    rules.combat.missile_speed[3] = 7;
    CHECK(whole(Reader(rules).pages().at("missile-modifications")).find("7 squares faster") != std::string::npos);
    CHECK(whole(Reader(rules, Language::german).pages().at("missile-modifications")).find("7 Felder schneller") !=
          std::string::npos);
}

// The sentences follow the switches of the game, as the older pages did (#706, #1692).
TEST_CASE("rule pages: they say what the switches of the game make of the rules (#2817)", "[app][book]") {
    const app::PlayRules rules = rules_of(0);
    const auto with = [&rules](const Switches& options) { return Reader(rules, Language::english, options).pages(); };
    const auto none = with({});
    has(none, "votes", "counts against you here.");
    has(with({"fix.diplomacy.council_memory"}), "votes", "count for you.");
    has_not(with({"fix.diplomacy.council_memory"}), "votes", "against you here");
    has_not(none, "treaties", "for the rest of the game");
    has(with({"fix.diplomacy.treaty_end_penalty"}), "treaties", "for the rest of the game");
    has(none, "events", "at most once in a game");
    has(with({"opt.events.come_again"}), "events", "a rest of 20 turns");
    has_not(none, "events", "comets");
    has(with({"fix.events.flux_test"}), "events",
        "The same goes for comets. Wandering monsters come from turn 101 on.");
    has(none, "retreat", "first all ships of the attacker act");
    has(with({"opt.combat.ship_initiative"}), "retreat", "by their initiative");
    has(none, "breakthrough", "also those above the cost.");
    has(with({"opt.research.keep_surplus"}), "breakthrough", "count for the next field");
    has(none, "score", "Guardian of Orion beaten: 100");
    // The counter of a game begins at 0, the screens call its first turn 1.
    has(none, "council", "It meets in turn 26 at the earliest, at most every 25 turns");
    has(none, "events", "begin in turn 51 at the earliest");
    has(Reader(rules, Language::german).pages(), "council", "frühestens in Spielzug 26, höchstens alle 25 Spielzüge");
    has(none, "votes", "The colony on the planet of Orion helps whoever owns it.");
    has(Reader(rules, Language::german).pages(), "votes", "Die Kolonie auf dem Planeten von Orion hilft dem");
    // What a loser may keep, who stops a take-over, and what a captured ship may do.
    has(none, "retreat", "one that the battle destroyed still counts");
    has_not(with({"fix.combat.lost_colony_retreat"}), "retreat", "still counts");
    has(none, "ground", "who hunts spies");
    has(with({"fix.leaders.mind_reader_guard"}), "ground", "who reads minds");
    has_not(none, "boarding", "rests until the battle is over");
    has(with({"fix.combat.captured_ship_rests"}), "boarding", "rests until the battle is over");
    app::PlayRules changed = rules;
    changed.endgame.no_orion = true;
    has_not(Reader(changed).pages(), "score", "Orion");
    changed.council.no_orion = true;
    has_not(Reader(changed).pages(), "votes", "Orion");
    // The distance counts in five steps: the table is that of the step.
    has(none, "hitting", "From 22 squares: 6% hit");
    changed.combat.distance = sim::DistanceWeight::very_weak;
    has(Reader(changed).pages(), "hitting", "From 22 squares: 43% hit");
    has_not(Reader(changed).pages(), "hitting", "as its rules say");
    changed.combat.distance = sim::DistanceWeight::strong;
    has(Reader(changed).pages(), "hitting", "only by half, as its rules say.");
}

TEST_CASE("review 2948 again: the beam table ends at the modded range", "[app][book]") {
    app::PlayRules rules = rules_of(0);
    rules.combat.reach[0] = 3;
    const auto en = Reader(rules).pages();
    const auto de = Reader(rules, Language::german).pages();
    has(en, "hitting", "7 to 9 squares");
    has_not(en, "hitting", "10 to 12 squares");
    has_not(en, "hitting", "From 22 squares");
    has(de, "hitting", "7 bis 9 Felder");
    has_not(de, "hitting", "10 bis 12 Felder");
    rules.combat.reach[0] = 10;
    has(Reader(rules).pages(), "hitting", "22 to 30 squares");
}

TEST_CASE("rule pages: the small gaps are closed in both languages (#2903)", "[app][book]") {
    app::PlayRules rules = rules_of(0);
    const auto en = Reader(rules).pages();
    const auto de = Reader(rules, Language::german).pages();
    has(en, "conquered", "have them killed, one a turn, but then the danger is twice as large.");
    has(de, "conquered", "auch töten lassen, einen je Spielzug, aber dann ist die Gefahr doppelt so groß.");
    has(en, "bombing", "Without tactical combat these weapons do nothing.");
    has(de, "bombing", "Ohne taktische Kämpfe wirken diese Waffen nicht.");
    has(en, "boarding", "the lower one is hit, on a tie both.");
    has(de, "boarding", "wer weniger hat, wird getroffen, bei Gleichstand beide.");
    has(en, "events", "Only an exploding star can strike anybody.");
    has(de, "events", "Nur ein explodierender Stern kann jeden treffen.");
    has(en, "one-technology", "captured ships you scrap, leaders, events or finds at stars.");
    has(de, "one-technology", "verschrottete erbeutete Schiffe, Anführer, Ereignisse oder Funde bei Sternen.");
    // The crews count in a capture only with the repair.
    has(en, "boarding", "experienced crews> add up to +20, in a capture nothing.");
    has(de, "boarding", "erfahrene Mannschaften> bis zu +20, bei einer Eroberung nichts.");
    const auto repaired = Reader(rules, Language::english, {"fix.combat.capture_crew"}).pages();
    has(repaired, "boarding", "Experienced crews> add up to +20.");
    has_not(repaired, "boarding", "in a capture nothing");
    // Past a black hole: only what the reader knows is named.
    has(en, "obstacles",
        "A wormhole leads past a black hole, too. Between your own stars so does \"T99T\", \"T170T\".");
    has(de, "obstacles", "Zwischen deinen Sternen kann das auch \"T99T\", \"T170T\".");
    Reader hides(rules);
    hides.hidden = {170};
    has(hides.pages(), "obstacles", "so does \"T99T\".");
    hides.hidden = {99, 170};
    has_not(hides.pages(), "obstacles", "so does");
    // The divisor is the one of the rules; 1 divides nothing.
    has(en, "invaders", "<r469>\" that is divided by 3.");
    has(de, "invaders", "<r469>\" wird das durch 3 geteilt.");
    rules.small.invaders.lucky_divisor = 1;
    has_not(Reader(rules).pages(), "invaders", "divided by");
    rules.endgame.pick_flat = 150;  // a mod may also make it more
    has(Reader(rules).pages(), "score", "In this game the sum counts as 150% before that.");
    has(Reader(rules, Language::german).pages(), "score", "zählt die Summe davor als 150 %.");
}

// What a careful reading of every sentence against the rules found (#2893 to #2903).
TEST_CASE("rule pages: what is easily left out stands there in both languages (#2893)", "[app][book]") {
    const app::PlayRules rules = rules_of(0);
    const auto en = Reader(rules).pages();
    const auto de = Reader(rules, Language::german).pages();
    // Who cannot flee ("battles: ..." in tests/sim/battles_test.cpp holds the rule).
    has(en, "retreat", "without a warship cannot flee: they are all destroyed, unless the battle was about a colony");
    has(de, "retreat", "ohne Kriegsschiff können nicht fliehen: Sie werden alle zerstört, außer wenn");
    // Repairs without a technology: a trait of the race, and an officer for the whole fleet.
    has(en, "crews",
        "<r460>\" repair themselves during and after a battle without any technology. So does a whole fleet with an "
        "officer who is an engineer.");
    has(de, "crews",
        "reparieren sich im Kampf und danach ohne jede Technologie, ebenso eine ganze Flotte mit einem Offizier, der "
        "Ingenieur ist.");
    // Ten people give two militia units; five natives, androids or conquered people beside five others only one.
    has(en, "ground", "one for every 5 inhabitants, without natives, androids and conquered ones.");
    has(de, "ground", "je einen auf 5 Einwohner, ohne Eingeborene, Androiden und Eroberte.");
    constexpr std::uint32_t kWorker = (1U << 7) | (1U << 9), kConquered = 0x400;
    for (const std::uint32_t other :
         {0U, sim::EmpireLayout{}.native() + 0U, sim::EmpireLayout{}.android() + 0U, kConquered}) {
        CAPTURE(other);
        Colony c(rules.economy);
        c.people(10);
        for (int k = 0; k < 5; ++k) {
            c.state.colonies.w32(0, 0xC + 4 * k, kWorker | other);
        }
        const sim::Economy economy(c.state, c.rules);
        CHECK(sim::ground::word(sim::garrison_block(c.state, economy, rules.combat, 0), 0xE) == (other == 0 ? 2 : 1));
    }
    // A leader with that gift: a colony at his star loses less.
    has(en, "pollution", "A leader with a gift for it lowers pollution in all your colonies at the star.");
    has(de, "pollution", "Ein Anführer mit Talent dafür senkt die Verschmutzung in allen deinen Kolonien");
    const auto left = [&rules](bool leader) {
        constexpr int kLeader = 5;
        Colony c(rules.economy);
        c.rules.mineral_industry[2] = 1;
        c.people(36);
        c.state.stars.w8(c.state.planets.i16(0, 2), 0x42, kLeader);
        c.state.leaders.w8(kLeader, 0x3A, 0);
        c.state.leaders.w8(kLeader, 0x2A, leader ? 1 : 0);
        sim::Economy economy(c.state, c.rules);
        REQUIRE(economy.colony_officer(0) == kLeader);
        economy.colony_pass(0);
        return c.state.colonies.i16(0, 0xE9);
    };
    CHECK(left(true) > left(false));
    // The level does change something about colonies: how often conquered people rise.
    has_not(en, "difficulty", "nothing about your colonies");
    has_not(de, "difficulty", "nichts an deinen Kolonien");
    has(en, "difficulty", "Conquered people> of computer empires rise a little more often.");
    has(de, "difficulty", "Eroberte> aus Computerreichen erheben sich etwas öfter.");
    // A throw of 100 catches every spy (the parity cases of the espionage hold the rule).
    has(en, "spies", "Here, too, a throw of 100 always succeeds, so even the best spy can be caught.");
    has(de, "spies", "Auch hier gelingt ein Wurf von 100 immer, also kann es auch den besten Spion treffen.");
    // Whoever is elected: a refusal brings the others to the other candidate, and war with him.
    has(en, "votes",
        "all other empires join the one elected, or the other candidate if that was you, and he is at war");
    has(de, "votes", "alle anderen Reiche dem Gewählten an, oder dem anderen Kandidaten, wenn du das warst, und er");
    for (const int session : {sim::council_human_elected, sim::council_other_elected}) {
        CAPTURE(session);
        constexpr int kMe = 0, kOther = 1, kThird = 2;
        sim::CouncilState s;
        s.num_players = 3;
        s.current = kMe;
        s.session = session;
        s.cand = {kMe, kOther};
        s.side = session == sim::council_human_elected ? 0 : 1;
        for (int p = 0; p < 3; ++p) {
            s.players.w8(p, 0xE72, 0xFF);  // nobody's vassal
        }
        sim::Council(s, rules.council).answer_result(1);
        CHECK(std::ranges::count(s.effects, sim::CouncilEffect{sim::CouncilEffectKind::absorb, {kThird, kOther}}) == 1);
        REQUIRE_FALSE(s.effects.empty());
        CHECK(s.effects.back() == sim::CouncilEffect{sim::CouncilEffectKind::declare_war, {kOther, kMe}});
    }
}

// What a game does not have is not promised: the council with several people, invaders, battles by hand.
TEST_CASE("rule pages: they promise only what the running game has (#2817)", "[app][book]") {
    const app::PlayRules rules = rules_of(0);
    Reader reader(rules);
    has(reader.pages(), "ending", "|council> elects you");
    has(reader.pages(), "ending", "home.");
    has_not(reader.pages(), "boarding", "In this game");
    reader.game = {.stars = 71, .size = 3, .empires = 5, .invaders = false, .tactical = false, .several_people = true};
    const auto few = reader.pages();
    has(few, "ending", "You win when no other empire is left.");
    has_not(few, "ending", "elect");
    has_not(few, "ending", "|invaders'> home");
    for (const std::string id : {"hitting", "damage", "missiles", "retreat", "boarding"}) {
        has(few, id, "In this game all battles are <rule:computed|worked out at once>");
    }
    has(few, "missile-modifications", "In this game ships are designed by themselves");
}

// Values only a mod has: the page says nothing false.
TEST_CASE("rule pages: odd numbers of a mod make no sentence false (#2817)", "[app][book]") {
    app::PlayRules rules = rules_of(0);
    rules.economy.integration_rate[0] = 0;
    rules.economy.buy_rate = {2, 2, 2};
    rules.economy.ai_production_bonus[1] = -1;
    rules.economy.barracks_morale[0] = 0;
    rules.economy.size_pop_base[2] = 100;
    rules.endgame.pick_flat = 50;
    rules.small.treaty_trade_pct[1] = 80;
    const auto en = Reader(rules).pages();
    has(en, "conquered", "R474R: never");
    has_not(en, "buying", "it pays to wait");
    has(en, "difficulty", "W280W: -0.05 industry");
    has(en, "morale", "R474R: -20%\n");
    has(en, "morale", "R475R: -20%, barracks +20%");
    // A mod whose governments change nothing: no promise of a table, no "below zero".
    app::PlayRules even = rules;
    even.economy.government_morale = {};
    has(Reader(even).pages(), "morale", "R475R: +0%, barracks +20%");
    has_not(Reader(even).pages(), "morale", "below zero");
    even.economy.barracks_morale = {};
    has_not(Reader(even).pages(), "morale", "barracks");
    has(en, "score", "the sum counts as 50%");
    has(en, "trade", "Trade, T42T: 80% of the value");
    // No more people than a colony has places, as the game counts.
    Colony c(rules.economy);
    c.state.planets.w8(0, 8, 7);
    c.people(1);
    sim::Economy economy(c.state, c.rules);
    economy.colony_pass(0);
    CHECK(economy.max_population(0, 0) == sim::kMostPeople);
    has(en, "population", std::format("room for {}.", economy.max_population(0, 0)));
    has(en, "population", std::format("More than {} never fit", sim::kMostPeople));
}

// #2813: the page about gravity names every class with the numbers of the rules, also for those used to another one.
TEST_CASE("rule pages: the gravity of a planet and what it costs (#2813)", "[app][book]") {
    const app::PlayRules rules = rules_of(0);
    const Reader reader(rules);
    const app::RulesBook book = reader.book();
    const app::RulePage en = app::gravity_lines(book);
    REQUIRE(en.facts.size() == 3);
    CHECK(en.facts[0].label == "W687W:");
    CHECK(en.facts[0].value == "-25% (R452R: 0%)");
    CHECK(en.facts[1].value == "0% (R452R: -25%)");
    CHECK(en.facts[2].value == "-50% (R453R: 0%)");
    CHECK(en.text.find("\"T131T\"") != std::string::npos);
    Reader hides(rules, Language::german);
    hides.hidden = {131};
    const app::RulesBook without = hides.book();
    CHECK(app::gravity_lines(without).text.find("T131T") == std::string::npos);
    // The same as in a colony.
    for (const bool light : {false, true}) {
        for (const bool heavy : {false, true}) {
            for (int gravity = 0; gravity < 3; ++gravity) {
                Colony c(rules.economy);
                c.state.planets.w8(0, 6, gravity);
                c.state.players.w8(0, 0x8A9, light ? 1 : 0);
                c.state.players.w8(0, 0x8AA, heavy ? 1 : 0);
                CHECK(sim::Economy(c.state, c.rules).gravity_factor(0, 0, 4) ==
                      sim::gravity_quarters(gravity, light, heavy));
            }
        }
    }
}

// #2815: the price stands in the table above the text, so the text has none; made-up texts in the forms of the data.
TEST_CASE("rule pages: the text of a race pick loses the prices of the data (#2815)", "[app][book]") {
    using app::without_pick_prices;
    CHECK(without_pick_prices("Cost[8]:  They know (2 things) more.") == "They know (2 things) more.");
    CHECK(without_pick_prices("Kosten (-5): Leicht. Sie wiegen 3.") == "Leicht. Sie wiegen 3.");
    CHECK(without_pick_prices("Co|t(10):une race.") == "une race.");
    CHECK(without_pick_prices("(Costo: 6) Le razze.") == "Le razze.");
    CHECK(without_pick_prices("(Costo: -5) Le razze (2).") == "Le razze (2).");
    CHECK(without_pick_prices("They grow. Never below 1. Steps are -0.5 a [-4], +1 b [3].  ") ==
          "They grow. Never below 1.");
    CHECK(without_pick_prices("They grow. Two (2) survive. Keep them.") == "They grow. Two (2) survive. Keep them.");
    CHECK(without_pick_prices("They grow. One (1) or two (2). Keep them.") ==
          "They grow. One (1) or two (2). Keep them.");
    CHECK(without_pick_prices("Sie wachsen.\nStufen: -10 (-2), 10 (2).") == "Sie wachsen.");
    // Nothing of that kind: as it is, also a text of a mod.
    for (const std::string text : {"", "Plain words.", "Two of 10 (or more): fine.", "[4] stars", "Cost[8]:"}) {
        CHECK(without_pick_prices(text) == text);
    }
}

// What the independent test of version 0.168.0 found (#2909 to #2915).
TEST_CASE("rule pages: what was missing or wrong in play (#2909)", "[app][book]") {
    const app::PlayRules rules = rules_of(0);
    Reader reader(rules);
    Reader german(rules, Language::german);
    const auto en = reader.pages();
    const auto de = german.pages();
    // A black hole in between (Movement::near_supply asks for it in contact and range alike).
    has(en, "contact", "nor does a colony when a black hole lies close to the straight line to it.");
    has(de, "contact", "ebenso wenig eine Kolonie, zu der die gerade Linie nahe an einem Schwarzen Loch vorbeiführt.");
    has(en, "speed", "That does not work when a black hole lies close to the straight line between them.");
    has(de, "speed", "Das geht nicht, wenn ein Schwarzes Loch nahe der geraden Linie dazwischen liegt.");
    // The German data have one name for both.
    has(de, "missile-modifications", "\"M13M\" braucht die Technologie \"T59T\".");
    for (const Language language : {Language::english, Language::german}) {
        const Reader same(rules, language);
        app::RulesBook book = same.book();
        book.modification = [](int number) {
            return number == 13 ? std::string{"Guided"} : std::format("M{}M", number);
        };
        book.technology = [](int app) { return app == 59 ? std::string{"Guided"} : std::format("T{}T", app); };
        std::string text;
        for (const auto& heading : app::rule_pages(book)) {
            for (const auto& page : heading.pages) {
                text += page.id == "missile-modifications" ? page.text : std::string{};
            }
        }
        INFO(text);
        const std::string wanted = language == Language::german
                                       ? "\"Guided\" braucht eine eigene Technologie, die genauso heißt."
                                       : "\"Guided\" needs a technology of its own, which has the same name.";
        CHECK(text.find(render::utf8_to_font_text(wanted)) != std::string::npos);
    }
    // Androids, torpedoes and the guided missiles: no word of them before one is known.
    for (const Language language : {Language::english, Language::german}) {
        Reader hides(rules, language);
        for (const auto& row : rules.design.weapon) {
            if (row[1] == 2) {
                hides.hidden.insert(row[0]);
            }
        }
        hides.hidden.insert({6, 7, 8, 59});
        auto all = hides.pages();
        all["gravity"] = app::gravity_lines(hides.book());  // a page of the planets, not in the list of rule pages
        for (const auto& [id, page] : all) {
            INFO(id << ": " << whole(page));
            for (const std::string word : {"ndroid", "orpedo", "M13M", "M14M", "M5M", "?a", "?t"}) {
                CHECK(whole(page).find(word) == std::string::npos);
            }
        }
        hides.hidden.erase(7);
        has(hides.pages(), "morale",
            language == Language::german ? "Eingeborene und Androiden" : "natives and androids");
        CHECK(app::gravity_lines(hides.book())
                  .text.find(language == Language::german
                                 ? "Eingeborenen und Androiden macht die Schwerkraft nichts aus"
                                 : "Natives and androids do not mind gravity") != std::string::npos);
    }
    has(en, "missiles", "Missiles and torpedoes need no aim");
    has(de, "missiles", "Raketen und Torpedos brauchen kein Zielen");
    // A game without events, invaders and a council: nothing of them is promised.
    has_not(en, "events", "In this game");
    has(en, "score", "Invaders' home beaten");
    has(en, "score", "Elected ruler");
    reader.game = {.stars = 71, .size = 3, .empires = 2, .invaders = false, .events = false};
    german.game = reader.game;
    has(reader.pages(), "events", "In this game they are switched off.");
    has(german.pages(), "events", "In diesem Spiel sind sie ausgeschaltet.");
    has_not(reader.pages(), "score", "Invaders' home beaten");
    has_not(reader.pages(), "score", "Elected ruler");
    has_not(reader.pages(), "ending", "elect");
    reader.game = {.stars = 71, .size = 3, .empires = rules.council.min_empires, .invaders = true, .events = true};
    has_not(reader.pages(), "events", "In this game");
    has(reader.pages(), "score", "Invaders' home beaten");
    has(reader.pages(), "ending", "elects you");
    has(en, "speed", "If one end of a wormhole is in range and you have been there, the other end is in range, too.");
    has(de, "speed", "Ende eines Wurmlochs in Reichweite und warst du schon dort, gilt das auch für das andere Ende.");
    has(en, "speed", "or of those of an ally. That does not work when");  // not said of the slowest ship
    has(de, "speed", "oder zu denen eines Verbündeten. Das geht nicht, wenn");
    has(en, "speed", "is in range, too. The ship with the shortest range counts for the whole fleet.");
    // Fifty points of the table, not half of it: as the rules work it out in every band.
    has(en, "hitting", "and the damage in the table is 50 higher.");
    has(en, "hitting", "and the damage in the table is 50 lower. So it does next to nothing far away.");
    has(de, "hitting", "und der Schaden in der Tabelle ist um 50 höher.");
    has(de, "hitting", "und der Schaden in der Tabelle ist um 50 niedriger.");
    {
        constexpr int kHeavy = 2, kPoint = 4, kWeapon = 3, kLastBand = 8;
        sim::CombatState state(2, 1, 1, 1);
        const sim::Combat combat(state, rules.combat);
        for (int band = 1; band <= kLastBand; ++band) {
            CAPTURE(band);
            const auto table = [&rules](int at) {
                return 100 + rules.combat.range_damage[static_cast<std::size_t>(at)];
            };
            CHECK(combat.beam_modifiers(0, band, kHeavy, kWeapon).second == table(band / 2) + 50);
            CHECK(combat.beam_modifiers(0, band, kPoint, kWeapon).second == table(std::min(2 * band, kLastBand)) - 50);
        }
    }
}

// Players look for a rule by many words; each finds its page (the list shows the name).
TEST_CASE("rule pages: the search finds them by the words players use (#2817)", "[app][book]") {
    using Words = std::vector<std::pair<std::string, std::string>>;
    const app::PlayRules rules = rules_of(0);
    const auto check = [&rules](Language language, const Words& words) {
        const auto pages = Reader(rules, language).pages();
        for (const auto& [word, id] : words) {
            CAPTURE(word, id);
            const app::RulePage& p = pages.at(id);
            CHECK((ui::text_matches(render::font_text_to_utf8(p.name, DataLanguage::english), word) ||
                   ui::text_matches(p.also, word)));
        }
    };
    check(Language::english, {{"starv", "food"},        {"tax", "income"},         {"buy", "buying"},
                              {"assimil", "conquered"}, {"rebel", "conquered"},    {"debt", "deficit"},
                              {"nebula", "obstacles"},  {"wormhole", "obstacles"}, {"invasion", "ground"},
                              {"militia", "ground"},    {"fuel", "speed"},         {"sabotage", "spies"},
                              {"alliance", "treaties"}, {"victory", "ending"},     {"antares", "invaders"},
                              {"comet", "events"},      {"jammer", "missiles"},    {"warhead", "missile-modifications"},
                              {"marines", "boarding"},  {"housing", "growth"},     {"waste", "pollution"}});
    CHECK(Reader(rules).pages().at("missile-modifications").names.find(" M9M") != std::string::npos);
    check(Language::german,
          {{"hunger", "food"},        {"steuer", "income"},    {"kaufen", "buying"},    {"assimil", "conquered"},
           {"aufstand", "conquered"}, {"schulden", "deficit"}, {"nebel", "obstacles"},  {"wurmloch", "obstacles"},
           {"invasion", "ground"},    {"miliz", "ground"},     {"treibstoff", "speed"}, {"sabotage", "spies"},
           {"bündnis", "treaties"},   {"sieg", "ending"},      {"antares", "invaders"}, {"komet", "events"},
           {"entern", "boarding"},    {"wohn", "growth"},      {"umwelt", "pollution"}, {"schwer", "difficulty"}});
}
