// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#305): the book made from the player's own data has every area, every page a name and a text, links that
// lead somewhere, and every page can be drawn at 640 columns and wider. Runs when MOO2_LBX_DIR names the data folder;
// with OPENMOO2_BOOK_DUMP set, chosen pages are written there as pictures (git-ignored folders only).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "../../src/app/src/book_texts.hpp"
#include "../../src/app/src/encyclopedia_rules.hpp"
#include "../save/synthetic_save.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/encyclopedia.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/encyclopedia_screen.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/info_codex.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tech_tree_screen.hpp"
#include "openmoo2/ui/text_input.hpp"
#include "openmoo2/ui/turning_picture.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// OPENMOO2_PICTURES_DIR: the picture as a file there, for looking at it; nothing without it.
void write_picture(const ui::Surface& surface, const std::string& name) {
    const std::string folder = content::environment_variable("OPENMOO2_PICTURES_DIR");
    if (folder.empty()) {
        return;
    }
    const formats::Palette palette = surface.rgb_palette();
    std::vector<std::uint8_t> rgb;
    for (const std::uint8_t i : surface.pixels().pixels()) {
        rgb.insert(rgb.end(), {palette.colors[i].r, palette.colors[i].g, palette.colors[i].b});
    }
    const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(surface.pixels().width()),
                                             static_cast<std::uint32_t>(surface.pixels().height()), rgb);
    std::ofstream(content::from_utf8(folder) / name, std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

// Whether the lines are the value again and no word is cut without a hyphen (#889). Between two words the lines have
// one blank where the data has more (a Spanish text, #2731).
bool cut_well(const std::vector<std::string>& lines, std::string value) {
    std::erase(value, '\b');
    for (std::size_t at = value.find("  "); at != std::string::npos; at = value.find("  ", at)) {
        value.erase(at, 1);
    }
    std::string_view left = value;
    for (const std::string& line : lines) {
        std::string_view text = line;
        if (left.starts_with(text)) {
            left.remove_prefix(text.size());
            if (left.starts_with(' ')) {
                left.remove_prefix(1);
            } else if (!left.empty() && !text.empty() && !text.ends_with('-')) {
                return false;
            }
            continue;
        }
        if (!text.ends_with('-')) {
            return false;
        }
        text.remove_suffix(1);
        if (!left.starts_with(text)) {
            return false;
        }
        left.remove_prefix(text.size());
        if (left.empty() || left.front() == ' ') {
            return false;
        }
    }
    return left.empty();
}

}  // namespace

TEST_CASE("encyclopedia: search finds every renamed race in each data language (needs MOO2_LBX_DIR)",
          "[app][book][names][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules);
    const auto shared = std::make_shared<content::GameRules>(std::move(*rules));
    const auto languages = content::DataFiles(content::from_utf8(dir)).languages();
    REQUIRE_FALSE(languages.empty());
    for (const DataLanguage language : languages) {
        INFO(data_language_word(language).code);
        app::Session session;
        session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
        session.files->choose_language(language);
        session.assets = std::make_unique<ui::Assets>(*session.files);
        session.rules = shared;
        ui::Assets::OwnNames names;
        for (std::size_t race = 0; race < 13; ++race) {
            names.races.emplace(race, std::format("Folk{:02}", race));
        }
        session.assets->set_own_names(names);
        const auto book = app::make_book(session);
        REQUIRE(book);
        for (const auto& [race, name] : names.races) {
            CAPTURE(race);
            const auto page = (*book)->page_of_record(static_cast<std::uint16_t>(630 + race));
            REQUIRE(page);
            CHECK((*book)->pages[*page].name == name);
            CHECK(std::ranges::count((*book)->matches(name), *page) == 1);
        }
    }
}

// German writes "25 %", and the sign never stands alone at the beginning of a line (#2859). Every page of the whole
// book, in the sizes that have the narrowest and the widest columns.
TEST_CASE("encyclopedia: no line of a page begins with a percent sign (needs MOO2_LBX_DIR)", "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.comforts.book_hide = BookHide::nothing;
    const auto alone = [](std::string_view line) {  // the German data write "%70", too: that sign begins a word
        return line.starts_with('%') && (line.size() == 1 || line[1] < '0' || line[1] > '9');
    };
    for (const Language language : {Language::english, Language::german}) {
        session.language = language;
        auto window = app::open_encyclopedia(session, 1);
        REQUIRE(window);
        auto* const screen = dynamic_cast<ui::EncyclopediaScreen*>(window->get());
        REQUIRE(screen != nullptr);
        std::size_t signs = 0;
        for (const render::Size size : {render::Size{640, 480}, {960, 720}, {1280, 540}}) {
            screen->set_canvas(size);
            ui::Surface surface;
            surface.set_size(size);
            for (std::size_t i = 0; i < screen->book().pages.size(); ++i) {
                screen->open(i);
                screen->draw(surface);
                INFO(size.w << "x" << size.h << ", " << screen->book().pages[i].name);
                for (const std::string& line : screen->text_lines()) {
                    INFO(line);
                    CHECK_FALSE(alone(line));
                    signs += line.find(" %") != std::string::npos ? 1U : 0U;
                }
                for (const auto& value : screen->fact_lines()) {
                    for (const std::string& line : value) {
                        INFO(line);
                        CHECK_FALSE(alone(line));
                    }
                }
            }
        }
        CHECK((language == Language::english || signs > 20));
    }
}

// Our page about the breakthrough says what the rules of the running game do with the points above the cost (#706).
TEST_CASE("encyclopedia: the page about the breakthrough follows the rule for surplus research", "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.game_mode = save::SidecarMode::modern;
    session.sidecar = save::Sidecar{};
    session.sidecar->mode = save::SidecarMode::modern;
    const auto page = [&session](Language language) {
        session.language = language;
        const auto book = app::make_book(session);
        REQUIRE(book.has_value());
        for (const ui::BookPage& p : (*book)->pages) {
            if (p.area == ui::BookArea::rules &&
                p.name.find(language == Language::german ? "Durchbruch" : "breakthrough") != std::string::npos) {
                return p.text;
            }
        }
        return std::string{};
    };
    CHECK(page(Language::english).find("the points are used up, also those above the cost.") != std::string::npos);
    CHECK(page(Language::german).find("verbraucht, auch die") != std::string::npos);
    session.sidecar->options = {"opt.research.keep_surplus"};
    CHECK(page(Language::english).find("the points above it count for the next field") != std::string::npos);
    CHECK(page(Language::english).find("also those above the cost") == std::string::npos);
    CHECK(page(Language::german).find("sind nur die Kosten verbraucht") != std::string::npos);
    CHECK(page(Language::german).find("verbraucht, auch die") == std::string::npos);

    // The page beside it does not call the other technologies lost when they are not (#1692).
    const auto pages = [&session](Language language) {
        session.language = language;
        const auto book = app::make_book(session);
        REQUIRE(book.has_value());
        std::string text;
        for (const ui::BookPage& p : (*book)->pages) {
            text += p.area == ui::BookArea::rules ? p.name + ": " + p.text + "\n" : std::string{};
        }
        return text;
    };
    session.sidecar->options.clear();
    CHECK(pages(Language::english).find("can then no longer be researched") != std::string::npos);
    CHECK(pages(Language::german).find("nicht mehr erforschen") != std::string::npos);
    CHECK(pages(Language::english).find("a field stays open") == std::string::npos);
    session.sidecar->options = {"opt.research.repeat_each_tech"};
    CHECK(pages(Language::english).find("can then no longer be researched") == std::string::npos);
    CHECK(pages(Language::german).find("nicht mehr erforschen") == std::string::npos);
    CHECK(pages(Language::english).find("a field stays open until you have all its technologies") != std::string::npos);
    CHECK(pages(Language::german).find("bleibt ein Gebiet offen, bis du alle") != std::string::npos);
    // The page is found by the name of the rule; the German one has to be shorter to fit the list.
    const auto* rule = sim::rule_choice_of("opt.research.repeat_each_tech");
    REQUIRE(rule != nullptr);
    CHECK(pages(Language::english).find(std::string{rule->name_en} + ": ") != std::string::npos);
    CHECK(rule->name_de.starts_with("Alle Technologien"));
    CHECK(pages(Language::german).find("Alle Technologien: ") != std::string::npos);
    CHECK(pages(Language::english).find("Each one costs as much as the whole field.") != std::string::npos);
    CHECK(pages(Language::german).find("Jede kostet so viel wie das ganze Gebiet.") != std::string::npos);
    session.sidecar->options = {"opt.research.repeat_each_tech_half"};
    CHECK(pages(Language::english).find("every further one half of it.") != std::string::npos);
    CHECK(pages(Language::german).find("jede weitere die H") != std::string::npos);
    CHECK(pages(Language::german).find("Jede kostet") == std::string::npos);

    // The price of the first level of a repeatable technology is the one the game asks for (#1016).
    const auto prices = [&session](const std::string& start) {
        const auto book = app::make_book(session);
        REQUIRE(book.has_value());
        int found = 0;
        for (const ui::BookPage& p : (*book)->pages) {
            if (p.area != ui::BookArea::technologies) {  // leaders have levels, too
                continue;
            }
            for (const ui::BookFact& fact : p.facts) {
                if (fact.value.find(session.language == Language::german ? "je Stufe" : "per level") !=
                    std::string::npos) {
                    INFO(fact.value);
                    CHECK(fact.value.starts_with(start));
                    ++found;
                }
            }
        }
        return found;
    };
    for (const Language language : {Language::english, Language::german}) {
        session.language = language;
        session.sidecar->options.clear();
        CHECK(prices("15000 ") == 8);
        session.sidecar->options = {"opt.research.dearer_late_fields"};
        CHECK(prices("25000 ") == 8);
    }
}

// The pay of a leader is worked out from what hiring would cost now, so the page names the rank (#2098).
TEST_CASE("encyclopedia: the page about the pay of leaders says that it rises with the rank", "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    for (const auto& [language, name, rank] :
         {std::tuple{Language::english, "Pay of leaders", "rises with the rank"},
          std::tuple{Language::german, "Sold der Anf", "steigt also mit dem Rang"}}) {
        session.language = language;
        const auto book = app::make_book(session);
        REQUIRE(book.has_value());
        const auto found =
            std::ranges::find_if((*book)->pages, [name](const ui::BookPage& p) { return p.name.starts_with(name); });
        REQUIRE(found != (*book)->pages.end());
        CAPTURE(found->text);
        CHECK(found->text.find(rank) != std::string::npos);
    }
}

// With the half price of further technologies a price tells what an empire has: only the one of whoever sits at the
// computer is shown, and in a hot seat that need not be the viewer (#2098).
TEST_CASE("encyclopedia: the price of a technology is that of whoever sits at the computer", "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.language = Language::english;
    session.game_mode = save::SidecarMode::modern;
    session.program_mode = save::SidecarMode::modern;
    session.sidecar = save::Sidecar{};
    session.sidecar->mode = save::SidecarMode::modern;
    session.sidecar->options = {"opt.research.repeat_each_tech_half"};
    save::Bytes bytes = test::loadable_galaxy_save_bytes();
    bytes[0x102] = 1;                 // the difficulty
    bytes[0x25B] = bytes[0x25C] = 0;  // no colonies
    auto parsed = save::parse_save(bytes, "s.gam");
    REQUIRE(parsed.has_value());
    for (std::size_t p = 0; p < 2; ++p) {
        parsed->players[p].raw[save::kSeatEliminatedOffset] = 0;
        parsed->players[p].raw[save::kSeatControlOffset] = save::kHumanControl;
        // The made-up save holds noise: no field done, no technology, and not the trait that gets whole fields.
        std::fill_n(parsed->players[p].raw.begin() + 0xC4, sim::kResearchFields, std::uint8_t{0});
        std::fill_n(parsed->players[p].raw.begin() + 0x117, sim::kResearchApps, std::uint8_t{0});
        parsed->players[p].raw[0x8B5] = 0;
    }
    // A field with two technologies: empire 0 has the second one (`other`), empire 1 has neither.
    const auto held = app::play_rules(session);
    const sim::ResearchRules& research = held->research;
    int app = 0;
    int field = 0;
    int other = 0;
    while (other == 0 && ++app < sim::kResearchApps) {
        field = research.app_field[static_cast<std::size_t>(app)];
        if (field <= 0 || field >= sim::kFirstRepeatField || field == sim::kUnreachableField) {
            continue;
        }
        for (const int one : research.field_apps[static_cast<std::size_t>(field)]) {
            other = one != app && one != 0 ? one : other;
        }
    }
    REQUIRE(other != 0);
    constexpr std::size_t kAppState = 0x117;  // player byte per technology: 3 = the empire has it
    parsed->players[0].raw[kAppState + static_cast<std::size_t>(other)] = 3;
    session.save = std::make_shared<save::SaveFile>(std::move(*parsed));
    session.viewer = 0;
    session.seats = std::make_shared<app::SeatMemory>();
    const std::int64_t full = research.cost_of(field);
    // The set-up is right: empire 0 would pay half for this field and empire 1 the whole.
    const auto state = save::to_research_state(*session.save);
    REQUIRE(state.has_value());
    REQUIRE(sim::next_field_cost(state->players, 0, field, research) == (full + 1) / 2);
    REQUIRE(sim::next_field_cost(state->players, 1, field, research) == full);
    const auto price = [&session, app] {
        const auto book = app::make_book(session);
        REQUIRE(book.has_value());
        const auto at = (*book)->page_of_record(static_cast<std::uint16_t>(app));
        REQUIRE(at.has_value());
        for (const ui::BookFact& fact : (*book)->pages[*at].facts) {
            if (fact.label == "Research:") {
                return fact.value;
            }
        }
        return std::string{};
    };
    const auto points = [](std::int64_t cost) { return std::to_string(cost) + " "; };
    CAPTURE(app, field, full);
    session.seats->window_for = 0;  // the one who has it sits there: half
    CHECK(price().starts_with(points(full / 2)));
    session.seats->window_for = 1;  // another one is called to a battle: nothing about empire 0
    CHECK(price().starts_with(points(full)));
    session.seats->window_for = -1;  // two humans at one battle, or nobody
    CHECK(price().starts_with(points(full)));
    // What each of them has, and nothing about anybody while nobody has sat down (#2418).
    const auto state_of = [&session](int technology) {
        const auto book = app::make_book(session);
        REQUIRE(book.has_value());
        const auto at = (*book)->page_of_record(static_cast<std::uint16_t>(technology));
        REQUIRE(at.has_value());
        return (*book)->pages[*at].state;
    };
    session.seats->window_for = 0;
    CHECK(state_of(other) == ui::BookState::have);
    session.seats->window_for = 1;
    CHECK(state_of(other) != ui::BookState::have);
    CHECK(state_of(other) != ui::BookState::general);
    session.seats->window_for = -1;
    CHECK(state_of(other) == ui::BookState::general);
}

// Our page about the council names the stars the running game needs, with both ways of the rule (#1430).
TEST_CASE("encyclopedia: the page about the council follows the rule for galaxies with more stars",
          "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto tables = std::make_shared<const content::GameRules>(std::move(*rules));
    for (const bool wide : {true, false}) {
        app::Options options;
        options.data_dir = dir;
        options.seed = 7;
        app::Session session;
        session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
        app::open_assets(session);
        session.rules = tables;
        session.game_mode = save::SidecarMode::modern;
        session.program_mode = save::SidecarMode::modern;
        if (wide) {
            session.new_game_rule_options = {"opt.galaxy.shape_32_9"};
        }
        sim::NewGameSettings settings;
        settings.players = 5;
        settings.galaxy_size = 3;
        const auto map = app::start_new_game(options, session, settings, app::NewGameChoices{0, "RULER", 0, {}, {}});
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        REQUIRE(session.sidecar);
        const auto page = [&session](Language language) {
            session.language = language;
            const auto book = app::make_book(session);
            REQUIRE(book.has_value());
            for (const ui::BookPage& p : (*book)->pages) {
                if (p.name.find(language == Language::german ? "Wann der Rat" : "When the council") !=
                    std::string::npos) {
                    REQUIRE(p.facts.size() == 1);
                    return p.facts[0].value + "|" + p.text;
                }
            }
            return std::string{};
        };
        const auto has = [](const std::string& text, std::string_view part) {
            INFO(text);
            CHECK(text.find(part) != std::string::npos);
        };
        const std::vector<std::string> begun = session.sidecar->options;
        has(page(Language::english), wide ? "108 of 217|" : "35 of 71|");
        has(page(Language::english), "At half of all stars there must be");
        has(page(Language::german), "An der ");
        session.sidecar->options.insert(session.sidecar->options.begin(), "opt.council.as_early_as_usual");
        has(page(Language::english), wide ? "35 of 217|" : "35 of 71|");
        has(page(Language::english), wide ? "At 35 stars there must be" : "At half of all stars there must be");
        CHECK((page(Language::english).find("That is half of the stars") != std::string::npos) == wide);
        has(page(Language::german), wide ? "An 35 Sternen" : "An der ");
        session.sidecar->options = begun;
    }
}

// H over a box with a text of our own put the encyclopedia on top of it, and the box was there again afterwards.
TEST_CASE("encyclopedia: every kind of help box gives way to it (#1330, needs MOO2_LBX_DIR)", "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // What lies below the box.
    struct Below final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "settings"; }
        ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
        void draw(ui::Surface& s) override { s.fill(0); }
    };
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.game_mode = save::SidecarMode::modern;
    const app::Options options;
    const ComfortSettings settings = default_comfort_settings();
    const ui::InputEvent h{.type = ui::InputEvent::Type::key_down, .key = ui::Key::character, .character = 'h'};
    for (const bool own_text : {true, false}) {
        INFO((own_text ? "a box with a text of our own" : "a box of the game data"));
        ui::ScreenStack stack;
        stack.push(std::make_unique<Below>());
        if (own_text) {
            stack.push(std::make_unique<ui::HelpBoxScreen>(nullptr, "Title", "Text"));
        } else {
            stack.push(ui::open_help_window(*session.assets, 517, ui::HelpLook::plain, true));
        }
        REQUIRE(stack.top()->name() == "help-box");
        app::Comforts comforts(options, session, stack, settings);
        CHECK(comforts.key(h));
        CHECK(stack.top()->name() == "encyclopedia");
        CHECK(stack.size() == 2);
        stack.request(ui::Transition::pop());
        CHECK(stack.top()->name() == "settings");
    }
}

// What the choices of the running game leave out has no cost on its page; without a game every page is general (#1159).
TEST_CASE("encyclopedia: technologies the running game leaves out", "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto whole = std::make_shared<content::GameRules>(std::move(*rules));
    session.rules = whole;
    session.language = Language::english;
    const auto left_out = [&session] {
        const auto book = app::make_book(session);
        REQUIRE(book.has_value());
        return std::ranges::count_if((*book)->pages, [](const ui::BookPage& p) {
            return p.area == ui::BookArea::technologies && std::ranges::any_of(p.facts, [](const ui::BookFact& f) {
                       return f.value == "cannot be researched in this game";
                   });
        });
    };
    CHECK(left_out() == 0);
    save::Bytes bytes = test::loadable_galaxy_save_bytes();
    bytes[0x102] = 1;                 // the difficulty
    bytes[0x25B] = bytes[0x25C] = 0;  // no colonies
    for (const auto& [by_hand_off, invaders, expected] :
         {std::tuple{0, 1, 0}, std::tuple{1, 1, 22}, std::tuple{1, 0, 23}, std::tuple{0, 0, 1}}) {
        CAPTURE(by_hand_off, invaders);
        bytes[save::kTacticalOffOffset] = static_cast<std::uint8_t>(by_hand_off);
        bytes[save::kInvadersOffset] = static_cast<std::uint8_t>(invaders);
        auto parsed = save::parse_save(bytes, "s.gam");
        REQUIRE(parsed.has_value());
        session.save = std::make_shared<save::SaveFile>(std::move(*parsed));
        CHECK(left_out() == expected);
    }

    // A mod can cut a field off its branch: its technologies then cannot be researched and have no price (#2297).
    constexpr std::size_t kBranch = 5;
    auto cut = std::make_shared<content::GameRules>(*whole);
    const int field = cut->research.column_chain_start[kBranch];
    cut->research.column_chain_start[kBranch] = cut->research.field_next[static_cast<std::size_t>(field)];
    session.save = nullptr;
    for (const auto& [language, never] :
         {std::pair{Language::english, "cannot be researched"}, std::pair{Language::german, "nicht erforschbar"}}) {
        session.language = language;
        const auto research = [&](const std::shared_ptr<content::GameRules>& of) {
            session.rules = of;
            const auto book = app::make_book(session);
            REQUIRE(book.has_value());
            std::vector<std::string> out;  // the research line of each technology of that field
            for (const ui::BookPage& p : (*book)->pages) {
                if (p.area == ui::BookArea::technologies &&
                    std::ranges::find(whole->research.field_apps[static_cast<std::size_t>(field)],
                                      std::int32_t{p.record}) !=
                        whole->research.field_apps[static_cast<std::size_t>(field)].end()) {
                    const auto line = std::ranges::find_if(p.facts, [](const ui::BookFact& f) {
                        return f.label == "Research:" || f.label == "Forschung:";
                    });  // below it may stand what the technology gives (#2470)
                    REQUIRE(line != p.facts.end());
                    out.push_back(line->value);
                }
            }
            return out;
        };
        const std::vector<std::string> before = research(whole);
        const std::vector<std::string> after = research(cut);
        REQUIRE_FALSE(before.empty());
        CHECK(std::ranges::find(before, never) == before.end());
        CHECK(after == std::vector<std::string>(before.size(), never));
    }
}

TEST_CASE("encyclopedia: the book of the player's data (needs MOO2_LBX_DIR)", "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    for (const Language language : {Language::english, Language::german}) {
        session.language = language;
        auto book = app::make_book(session);
        INFO((book ? std::string{} : book.error()));
        REQUIRE(book.has_value());
        const ui::Book& b = **book;
        CHECK(b.in_area(ui::BookArea::technologies).size() > 190);
        CHECK(b.in_area(ui::BookArea::buildings).size() == 47);
        CHECK(b.in_area(ui::BookArea::ship_parts).size() > 80);
        CHECK(b.in_area(ui::BookArea::planets).size() == 4);
        CHECK(b.in_area(ui::BookArea::races).size() == 13);
        CHECK(b.in_area(ui::BookArea::abilities).size() == 35);
        CHECK(b.in_area(ui::BookArea::how_to).size() == 16);
        CHECK(b.in_area(ui::BookArea::rules).size() == 46);
        if (language == Language::german) {  // our own pages are found by their umlauts too
            CHECK(std::ranges::any_of(b.pages, [](const ui::BookPage& p) {
                return ui::text_matches(p.key,
                                        "Gr\xC3\xB6\xC3\x9F"
                                        "te Bev");
            }));
        }
        // A technology no branch leads to cannot be researched, so its page names no field and no cost (#1159).
        std::size_t out_of_reach = 0;
        for (const ui::BookPage& p : b.pages) {
            const bool unused = p.area == ui::BookArea::technologies && p.record < sim::kResearchApps &&
                                app::play_rules(session)->research.app_field[p.record] == sim::kUnreachableField;
            if (unused) {
                ++out_of_reach;
                // What it gives may stand below, with what a part of a ship costs (#2470), but no field.
                CHECK(std::ranges::none_of(p.facts, [](const ui::BookFact& f) {
                    return f.label.starts_with("Field") || f.label.starts_with("Gebiet");
                }));
            }
        }
        CHECK(out_of_reach == 8);
        // The page of a technology says what it gives (#2470): the building with cost and upkeep, the part of a ship
        // with its numbers, and the data's own short line where there is one.
        const auto facts_named = [&b](ui::BookArea area, std::string_view one, std::string_view two) {
            std::size_t n = 0;
            for (const ui::BookPage& p : b.pages) {
                n += p.area == area
                         ? static_cast<std::size_t>(std::ranges::count_if(
                               p.facts, [&](const ui::BookFact& f) { return f.label == one || f.label == two; }))
                         : std::size_t{0};
            }
            return n;
        };
        CHECK(facts_named(ui::BookArea::technologies, "Building:", render::utf8_to_font_text("Gebäude:")) > 30);
        const std::size_t parts = facts_named(ui::BookArea::technologies, "Ship part:", "Schiffsteil:");
        CHECK(parts > 60);
        CHECK(facts_named(ui::BookArea::ship_parts, "In short:", "Kurz:") > 60);
        CHECK(facts_named(ui::BookArea::technologies, "In short:", "Kurz:") ==
              facts_named(ui::BookArea::ship_parts, "In short:", "Kurz:"));
        // Our own sentences stand below the data's text on every page about the technology, with the data's names in
        // them (#2470).
        std::array<std::size_t, 3> with_sentences{};
        for (const ui::BookPage& p : b.pages) {
            if (p.turns == 0) {
                continue;
            }
            CAPTURE(p.name, p.turns);
            std::size_t missing = 0;
            const auto mine = app::own_sentences_of(p.turns);
            for (const app::OwnSentence* const s : mine) {
                const std::string_view words = language == Language::german ? s->german : s->english;
                missing += words.find('{') == std::string_view::npos &&
                                   p.text.find(render::utf8_to_font_text(words)) == std::string::npos
                               ? std::size_t{1}
                               : std::size_t{0};
            }
            CHECK(missing == 0);
            with_sentences.at(static_cast<std::size_t>(p.area)) += mine.empty() ? std::size_t{0} : std::size_t{1};
            for (std::size_t at = p.text.find('{'); at != std::string::npos; at = p.text.find('{', at + 1)) {
                CHECK_FALSE((at + 1 < p.text.size() && p.text[at + 1] >= '0' && p.text[at + 1] <= '9'));
            }
        }
        // The picks: the price of the data's text is gone, that of the running rules stands above it (#2815). The page
        // about gravity has a line for each class (#2813).
        // Our list of races stands below it, with what each of them has (#2917).
        const std::string races = render::utf8_to_font_text(
            language == Language::german ? "\n\nVölker mit dieser Eigenschaft: " : "\n\nRaces with this trait: ");
        std::size_t with_amounts = 0;
        for (const std::size_t i : b.in_area(ui::BookArea::abilities)) {
            CAPTURE(b.pages[i].name, b.pages[i].text);
            const std::size_t own = b.pages[i].text.find(races);
            const std::string text = b.pages[i].text.substr(0, own);
            CHECK(text.size() > 40);
            CHECK(text == app::without_pick_prices(text));
            CHECK(text.find("]:") == std::string::npos);
            CHECK(text.find("):") == std::string::npos);
            CHECK(text.find_first_of("[(") != 0);
            const std::string list = own == std::string::npos ? std::string{} : b.pages[i].text.substr(own);
            with_amounts += list.find(" (+") != std::string::npos || list.find(" (-") != std::string::npos
                                ? std::size_t{1}
                                : std::size_t{0};
        }
        CHECK(with_amounts == 9);  // every group of amounts
        // Our pages name the modifications of weapons as the data does, the right one in each place: the long mount
        // halves the distance (1), point defence doubles it (2), auto fire shoots three times (7), one has four
        // warheads (9).
        const auto mod_names = session.assets->tech_names();
        REQUIRE(mod_names);
        const auto says = [&](int number, std::string_view english_words, std::string_view german_words) {
            std::string name = (**mod_names)[466 + static_cast<std::size_t>(number)];
            name.erase(name.find_last_not_of(' ') + 1);
            const std::string words =
                name + render::utf8_to_font_text(language == Language::german ? german_words : english_words);
            CAPTURE(words);
            CHECK(std::ranges::any_of(b.pages, [&words](const ui::BookPage& p) {
                return p.area == ui::BookArea::rules &&
                       (p.text.find(words) != std::string::npos ||
                        std::ranges::any_of(p.facts, [&words](const ui::BookFact& f) {
                            return (f.label + " " + f.value).find(words) != std::string::npos;
                        }));
            }));
        };
        says(1, "\": only half of the distance", "\": Nur die halbe Entfernung");
        says(2, "\": 25 points easier", "\": trifft um 25 Punkte leichter");
        says(7, "\": three shots", "\": drei Schüsse");
        says(9, ": 4 warheads", ": 4 Sprengköpfe");
        CHECK(std::ranges::any_of(b.matches(render::font_text_to_utf8(
                                      (**mod_names)[466 + 9], static_cast<DataLanguage>(session.assets->language()))),
                                  [&b](std::size_t i) { return b.pages[i].id == "missile-modifications"; }));
        // The page about capturing ships means the boarding device (190), which the German text calls by the name of
        // the troop ship (189, #2915).
        const auto capture = b.page_of_record(218);
        REQUIRE(capture);
        const auto leads_to = [&](int technology) {
            return std::ranges::any_of(b.pages[*capture].links, [&](const ui::BookLink& link) {
                return b.pages[link.page].area == ui::BookArea::technologies && b.pages[link.page].turns == technology;
            });
        };
        CHECK(leads_to(190));
        CHECK_FALSE(leads_to(189));
        const auto gravity = b.page_of_record(340);
        REQUIRE(gravity);
        CHECK(b.pages[*gravity].facts.size() == 3);
        // The German data calls it otherwise than most people do.
        CHECK((language != Language::german || std::ranges::count(b.matches("schwerkraft"), *gravity) == 1));
        // A word that a page's own search words begin with leads there first, before pages that have it inside another.
        const bool german = language == Language::german;
        for (const auto& [words, id] :
             {std::pair{german ? "frieden" : "peace", "treaties"}, std::pair{german ? "flucht" : "flee", "retreat"}}) {
            CAPTURE(words);
            const auto found = b.matches(words);
            const auto at = std::ranges::find_if(found, [&b, id](std::size_t i) { return b.pages[i].id == id; });
            REQUIRE(at != found.end());
            CHECK(at - found.begin() < 3);
        }
        CHECK(with_sentences[0] > 200);  // technologies
        CHECK(with_sentences[1] > 35);   // buildings
        CHECK(with_sentences[2] > 60);   // parts of ships
        // Every technology, building and part stands in a category with a name (#2469).
        for (const ui::BookPage& p : b.pages) {
            INFO(p.name);
            const bool grouped =
                ui::book_area_sorted(p.area) || p.area == ui::BookArea::rules;  // the rules, too (#2817)
            CHECK(grouped == (p.group >= 0));
            CHECK((!grouped || !b.groups.at(static_cast<std::size_t>(p.group)).empty()));
        }
        std::size_t costs = 0;  // the tree writes the same unit (#876)
        for (const ui::TreeBranch& branch : app::tree_branches(session, b)) {
            for (const ui::TreeLine& line : branch.lines) {
                if (line.kind == ui::TreeLineKind::cost) {
                    INFO(line.text);
                    // The other languages have units of their own.
                    const bool known = session.assets->language() <= 1;
                    CHECK((!known ||
                           line.text.find(session.assets->language() == 1 ? " FP" : " RP") != std::string::npos));
                    ++costs;
                }
            }
        }
        CHECK(costs > 70);
        auto art = ui::load_metal_art(*session.assets);
        REQUIRE(art.has_value());
        ui::EncyclopediaScreen screen(*art, *book, language);
        for (const std::int32_t width : {640, 960, 1280}) {
            screen.set_canvas_width(width);
            ui::Surface surface;
            surface.set_width(width);
            for (std::size_t i = 0; i < b.pages.size(); ++i) {
                const ui::BookPage& page = b.pages[i];
                INFO("page " << i << " of record " << page.record);
                CHECK_FALSE(page.name.empty());
                CHECK_FALSE(page.key.empty());
                CHECK_FALSE(page.text.empty());
                const std::string other = session.assets->language() == 1 ? " BC" : " MC";
                const bool own = page.area == ui::BookArea::rules;  // the other texts are the game's
                // Every mark has become a link (#2816, #2817); without the sign before it, which has another code with
                // some data.
                CHECK(page.text.find("rule:") == std::string::npos);
                for (std::size_t at = 0; own && (at = page.text.find("<r", at)) != std::string::npos; ++at) {
                    // The sign alone is a letter in the French and the Spanish data.
                    CHECK_FALSE((at + 2 < page.text.size() && page.text[at + 2] >= '0' && page.text[at + 2] <= '9'));
                }
                CHECK_FALSE((own && page.text.find(other) != std::string::npos));
                CHECK(page.record != 228);  // the placeholder "no modification"
                for (const ui::BookFact& fact : page.facts) {
                    CHECK_FALSE((page.area == ui::BookArea::ship_parts && fact.value.starts_with("255")));
                    INFO(fact.label << " " << fact.value);
                    CHECK(fact.value.find(other) == std::string::npos);
                    const std::string points = session.assets->language() == 1 ? " RP" : " FP";  // the other's (#876)
                    CHECK(fact.value.find(points) == std::string::npos);
                    const std::string tenths = session.assets->language() == 1 ? "0.5" : "0,5";  // the other's (#873)
                    const bool known = session.assets->language() <= 1;  // the other languages write a comma, too
                    CHECK((!known || page.area != ui::BookArea::abilities ||
                           fact.label.find(tenths) == std::string::npos));
                    CHECK_FALSE((page.area == ui::BookArea::ship_parts && fact.value.starts_with("0")));  // free
                    // A building and a part cost industry; money is only their upkeep and the price of buying (#1159).
                    const bool price = fact.label.starts_with("Cost") || fact.label.starts_with("Kosten");
                    const std::string money = session.assets->language() == 1 ? " MC" : " BC";
                    CHECK_FALSE(
                        (price && page.area != ui::BookArea::abilities && fact.value.find(money) != std::string::npos));
                }
                for (const ui::BookLink& link : page.links) {
                    CHECK(link.page < b.pages.size());
                    CHECK(link.page != i);
                }
                screen.open(i);
                screen.draw(surface);
                // A divided word has one hyphen at the end of its line and no mark is left inside (#877).
                for (const std::string& line : screen.text_lines()) {
                    INFO(line);
                    CHECK(line.find('\b') == std::string::npos);
                    CHECK((!line.ends_with("--") || page.text.find("--") != std::string::npos));
                }
                const auto values = screen.fact_lines();
                REQUIRE(values.size() == page.facts.size());
                for (std::size_t f = 0; f < values.size(); ++f) {
                    INFO(page.facts[f].label << " " << page.facts[f].value);
                    CHECK(cut_well(values[f], page.facts[f].value));
                }
                // The search knows the undivided word, whatever marks the data's name has.
                CHECK(std::ranges::all_of(page.key, [](char c) { return static_cast<unsigned char>(c) >= 0x20; }));
                std::string undivided = page.name;
                std::erase(undivided, '\b');
                CHECK(page.key ==
                      render::font_text_to_utf8(undivided, static_cast<DataLanguage>(session.assets->language())));
                CHECK(std::ranges::count(b.matches(page.key), i) == 1);
            }
        }
    }
}

// The list of names often writes a technology otherwise than its page is called, and one of these names is the title of
// another page (#2678).
TEST_CASE("encyclopedia: every quoted name is the title of its page with any data (needs MOO2_LBX_DIR)",
          "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    std::set<int> quoted;
    for (const app::OwnSentence& s : app::own_sentences()) {
        for (std::size_t at = s.english.find('{'); at != std::string_view::npos; at = s.english.find('{', at + 1)) {
            if (s.english[at + 1] != 'm' && s.english[at + 1] != '?') {
                quoted.insert(std::stoi(std::string{s.english.substr(at + 1)}));
            }
        }
    }
    REQUIRE(quoted.size() > 50);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared = std::make_shared<content::GameRules>(std::move(*rules));
    const auto languages = content::DataFiles(content::from_utf8(dir)).languages();
    REQUIRE_FALSE(languages.empty());
    for (const DataLanguage language : languages) {
        INFO(data_language_word(language).code);
        app::Session session;
        session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
        session.files->choose_language(language);
        session.assets = std::make_unique<ui::Assets>(*session.files);
        session.rules = shared;
        const auto book = app::make_book(session);
        REQUIRE(book.has_value());
        std::map<int, const ui::BookPage*> pages;
        for (const ui::BookPage& p : (*book)->pages) {
            if (p.area == ui::BookArea::technologies) {
                pages.emplace(p.record, &p);
            }
        }
        // The modifications have the names of the data, too (#2677); one stands on this page.
        const auto names = session.assets->tech_names();
        REQUIRE(names);
        std::string enveloping = (**names)[474];
        enveloping.erase(enveloping.find_last_not_of(' ') + 1);
        CHECK(pages.at(70)->text.find("\"" + enveloping + "\"") != std::string::npos);
        for (const int tech : quoted) {
            CAPTURE(tech);
            REQUIRE(pages.contains(tech));
            const std::string title = "\"" + pages.at(tech)->name + "\"";
            for (const auto& [app, page] : pages) {
                const auto mine = app::own_sentences_of(app);
                const auto place = std::format("{{{}}}", tech);
                if (std::ranges::any_of(mine, [&](const app::OwnSentence* s) {
                        return s->english.find(place) != std::string_view::npos;
                    })) {
                    CAPTURE(app);
                    CHECK(page->text.find(title) != std::string::npos);
                }
            }
        }
    }
}

TEST_CASE("review 3028: the book gives the full range of modded rack sizes and costs (needs MOO2_LBX_DIR)",
          "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules);
    for (auto& weapon : rules->design.weapon) {
        if (weapon[1] == 1) {
            weapon[2] = 2;
            weapon[3] = 3;
        }
    }
    rules->design.rack_space = {20, 8, 24, 78, 40};
    rules->design.rack_cost = {10, 2, 20, 37, 30};
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    for (const Language language : {Language::english, Language::german}) {
        session.language = language;
        const auto book = app::make_book(session);
        REQUIRE(book);
        const bool de = language == Language::german;
        int missiles = 0;
        for (const auto& page : (*book)->pages) {
            if (page.area != ui::BookArea::ship_parts) {
                continue;
            }
            const auto space =
                std::ranges::find(page.facts, de ? "Platz je Vorrat:" : "Space by shots:", &ui::BookFact::label);
            if (space == page.facts.end()) {
                continue;
            }
            CHECK(space->value == (de ? "10 bis 80" : "10 to 80"));
            CHECK(std::ranges::any_of(page.facts, [de](const ui::BookFact& f) {
                return f.value == (de ? "5 bis 40 Industrie" : "5 to 40 industry");
            }));
            ++missiles;
        }
        CHECK(missiles == 4);
    }
}

// A sentence that rests on the rule tables is not said with tables of the player's own (#2676).
TEST_CASE("encyclopedia: with other rule tables the sentences about their values are left out (needs MOO2_LBX_DIR)",
          "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto said = [&](bool own) {
        auto tables = std::make_shared<content::GameRules>(*rules);
        tables->own = own;
        session.rules = tables;
        const auto book = app::make_book(session);
        REQUIRE(book.has_value());
        const auto page = std::ranges::find_if((*book)->pages, [](const ui::BookPage& p) {
            return p.area == ui::BookArea::technologies && p.record == 47;
        });
        REQUIRE(page != (*book)->pages.end());
        return page->text.find("is already built in") != std::string::npos;
    };
    CHECK(said(false));
    CHECK_FALSE(said(true));
}

// The sign before a link is ours: with French, Spanish and Italian data the fonts have a letter on the code of ">".
// OPENMOO2_PICTURES_DIR: a folder for a list of all links, for reading them.
TEST_CASE("encyclopedia: the links are the names of pages in the texts, with any data (#2816, needs MOO2_LBX_DIR)",
          "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.comforts.book_hide = BookHide::nothing;
    CAPTURE(session.assets->language());
    const std::string folder = content::environment_variable("OPENMOO2_PICTURES_DIR");
    for (const Language language : {Language::english, Language::german}) {
        session.language = language;
        auto window = app::open_encyclopedia(session, 1);
        REQUIRE(window);
        auto* const screen = dynamic_cast<ui::EncyclopediaScreen*>(window->get());
        REQUIRE(screen != nullptr);
        const auto& pages = screen->book().pages;
        std::ofstream list;
        if (!folder.empty()) {
            list.open(content::from_utf8(folder) / (language == Language::german ? "links-de.txt" : "links-en.txt"));
        }
        ui::Surface surface;
        std::size_t in_texts = 0;
        std::size_t between_rules = 0;
        std::set<ui::BookArea> from;
        for (std::size_t i = 0; i < pages.size(); ++i) {
            const ui::BookPage& page = pages[i];
            CAPTURE(i, page.name);
            for (std::size_t at = 0; (at = page.text.find("<r", at)) != std::string::npos; ++at) {  // no mark is left
                CHECK_FALSE((at + 2 < page.text.size() && page.text[at + 2] >= '0' && page.text[at + 2] <= '9'));
            }
            std::size_t end = 0;
            for (const ui::BookLink& link : page.links) {
                REQUIRE(link.at >= end);  // in order, none over another
                REQUIRE(link.size > 0);
                end = link.at + link.size;
                REQUIRE(end <= page.text.size());
                CHECK(link.page != i);
                const std::size_t before = std::min<std::size_t>(link.at, 25);
                std::string round = page.text.substr(link.at - before, before + link.size + 25);
                std::ranges::replace(round, '\n', '/');
                list << static_cast<int>(page.area) << " " << page.name << " -> " << pages.at(link.page).name << " ("
                     << static_cast<int>(pages.at(link.page).area) << "): " << round << "\n";
                from.insert(page.area);
            }
            in_texts += page.links.size();
            CHECK(page.text.find("rule:") == std::string::npos);  // in whatever code its sign is
            if (page.area == ui::BookArea::rules) {
                between_rules += static_cast<std::size_t>(std::ranges::count_if(
                    page.links, [&](const ui::BookLink& l) { return pages.at(l.page).area == ui::BookArea::rules; }));
            }
            screen->open(i);
            screen->draw(surface);
            const auto words = screen->link_words();
            REQUIRE(words.size() == page.links.size());
            for (std::size_t n = 0; n < words.size(); ++n) {
                const auto letters = [](std::string text) {
                    std::erase_if(text, [](char c) { return static_cast<unsigned char>(c) <= ' ' || c == '-'; });
                    return text;
                };
                const ui::BookLink& link = page.links[n];
                CHECK(letters(words[n]) == letters(page.text.substr(link.at, link.size)));
            }
        }
        CHECK(in_texts > 900);
        CHECK(between_rules > 30);
        // The pages about planets hold no help for the columns of a list, only the sentence of ours; the one about
        // gravity says how its numbers count before that (#2813).
        for (const ui::BookPage& page : pages) {
            if (page.area == ui::BookArea::planets) {
                CAPTURE(page.name, page.text);
                const std::size_t more = page.text.find(render::utf8_to_font_text(
                    language == Language::german ? "Mehr über Planeten" : "More about planets"));
                CHECK((page.record == 340 ? more != std::string::npos && more > 100 : more == 0));
                CHECK_FALSE(page.text.starts_with('\n'));
                std::set<std::size_t> others;
                for (const ui::BookLink& link : page.links) {
                    if (pages.at(link.page).area == ui::BookArea::planets) {
                        others.insert(link.page);
                    }
                }
                CHECK(others.size() == 3);
            }
        }
        // The words of a missile's text for modifications without a page of their own lead to our page about them, and
        // are plain words in a book without that page.
        const auto rule = std::ranges::find(pages, "missile-modifications", &ui::BookPage::id);
        const auto missile = std::ranges::find_if(
            pages, [](const ui::BookPage& p) { return p.area == ui::BookArea::technologies && p.record == 121; });
        REQUIRE(missile != pages.end());
        const auto to_rule = std::ranges::count_if(missile->links, [&](const ui::BookLink& link) {
            return rule != pages.end() && link.page == static_cast<std::size_t>(rule - pages.begin());
        });
        // The Spanish text calls the guidance otherwise than the list of the data does, so that stays a word.
        const int named = session.assets->language() == 3 ? 2 : 3;
        CHECK(to_rule >= (rule != pages.end() ? named : 0));
        // The first weapon of every empire: all modifications its text names have a page, and all are links.
        const auto beam = std::ranges::find_if(
            pages, [](const ui::BookPage& p) { return p.area == ui::BookArea::technologies && p.record == 100; });
        REQUIRE(beam != pages.end());
        CHECK(std::ranges::count_if(beam->links, [&pages](const ui::BookLink& link) {
                  return pages.at(link.page).record >= 229 && pages.at(link.page).record <= 240;
              }) == 6);
        for (const ui::BookArea area : {ui::BookArea::technologies, ui::BookArea::buildings, ui::BookArea::ship_parts,
                                        ui::BookArea::planets, ui::BookArea::races, ui::BookArea::abilities}) {
            CHECK(from.contains(area));
        }
    }
}

// The portraits of the race selection and the globes of the battles (#2812, #2814).
TEST_CASE("encyclopedia: races and planets have their pictures (needs MOO2_LBX_DIR)", "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    const auto window = app::open_encyclopedia(session, 630);
    REQUIRE(window);
    auto* const screen = dynamic_cast<ui::EncyclopediaScreen*>(window->get());
    REQUIRE(screen != nullptr);
    const auto& pages = screen->book().pages;
    for (const render::Size canvas : {render::Size{640, 480}, {960, 720}, {1280, 540}}) {
        CAPTURE(canvas.w, canvas.h);
        screen->set_canvas(canvas);
        ui::Surface surface;
        surface.set_size(canvas);
        std::size_t portraits = 0;
        std::map<std::uint16_t, std::size_t> names;
        std::set<std::vector<std::uint8_t>> different;
        for (std::size_t i = 0; i < pages.size(); ++i) {
            if (pages[i].area != ui::BookArea::races && pages[i].area != ui::BookArea::planets) {
                continue;
            }
            CAPTURE(pages[i].name);
            screen->open(i);
            screen->draw(surface);
            const render::Rect room = screen->layout().room;
            names[pages[i].record] = screen->picture_names().size();
            for (const auto& name : screen->picture_names()) {
                CHECK_FALSE(name.words.empty());
                CHECK(name.at.x > room.x);
                CHECK(name.at.x + name.at.w < room.x + room.w);
            }
            if (pages[i].area == ui::BookArea::races) {
                CHECK(screen->room_rect() == room);
                CHECK(
                    (screen->picture_rect().h >= room.h * 3 / 4 - 1 || screen->picture_rect().w >= room.w * 2 / 3 - 1));
                ++portraits;
                std::vector<std::uint8_t> dots;
                for (std::int32_t y = room.y; y < room.y + room.h; ++y) {
                    for (std::int32_t x = room.x; x < room.x + room.w; ++x) {
                        dots.push_back(surface.pixels().at({x, y}));
                    }
                }
                different.insert(std::move(dots));
            }
        }
        CHECK(portraits == 13);
        CHECK(different.size() == 13);
        CHECK(names[339] == 10);  // climates
        CHECK(names[342] == 5);   // sizes
    }
}

// The tree of a real game: what this empire never gets has its own sign (#1237), and the window speaks another language
// as soon as the player has chosen it (#1296). OPENMOO2_BOOK_DUMP: a folder for pictures of the tree.
TEST_CASE("encyclopedia: the tree of a real game and another language in open windows (needs MOO2_LBX_DIR)",
          "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
    if (dir.empty() || saves.empty()) {
        SKIP("MOO2_LBX_DIR or MOO2_SAVE_DIR is not set");
    }
    struct Back {
        ~Back() { ui::set_access_look({}, Language::english); }
    } back;
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(content::from_utf8(saves))) {
        if (entry.path().extension() == ".GAM") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    app::Session session;
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.program_mode = save::SidecarMode::modern;
    session.language_chosen = true;
    ui::set_access_look({}, Language::english);
    app::Options options;
    options.data_dir = dir;
    bool loaded = false;
    for (const fs::path& file : files) {
        options.load = content::to_utf8(file);
        loaded = app::open_galaxy_map(options, session).has_value();
        if (loaded) {
            break;
        }
    }
    REQUIRE(loaded);
    session.comforts.encyclopedia = true;  // else no help box has the button
    session.comforts.book_hide = BookHide::nothing;
    const auto book = app::make_book(session);
    REQUIRE(book.has_value());
    const auto count = [](const std::vector<ui::TreeBranch>& tree, ui::TreeLineKind kind) {
        std::ptrdiff_t n = 0;
        for (const ui::TreeBranch& b : tree) {
            n += std::ranges::count(b.lines, kind, &ui::TreeLine::kind);
        }
        return n;
    };
    // No sentence of ours names a hidden technology, for each choice (#2470).
    std::array<std::size_t, 3> left_out{};
    for (const BookHide hide : {BookHide::nothing, BookHide::future, BookHide::unknown}) {
        session.comforts.book_hide = hide;
        const auto now = app::make_book(session);
        REQUIRE(now.has_value());
        REQUIRE((*now)->pages.size() == (*book)->pages.size());
        std::set<int> hidden;
        for (const ui::BookPage& p : (*now)->pages) {
            if (p.area == ui::BookArea::technologies && ui::book_hidden(p.state, hide)) {
                hidden.insert(p.turns);
            }
        }
        const bool androids = !hidden.contains(6) || !hidden.contains(7) || !hidden.contains(8);
        const bool torpedoes = std::ranges::any_of(app::play_rules(session)->design.weapon, [&](const auto& row) {
            return row[0] > 0 && row[1] == 2 && !hidden.contains(row[0]);
        });
        for (const ui::BookPage& p : (*now)->pages) {
            for (const app::OwnSentence* const s : app::own_sentences_of(p.turns)) {
                // The sentence cut at its names, the longest piece of it, and whether one of the names is hidden.
                const auto visible = s->words(Language::english, androids, torpedoes);
                std::string_view rest = visible;
                std::string_view longest;
                bool names_hidden = false;
                while (true) {
                    const std::size_t open = rest.find('{');
                    const std::string_view piece = rest.substr(0, open);
                    longest = piece.size() > longest.size() ? piece : longest;
                    if (open == std::string_view::npos) {
                        break;
                    }
                    const std::size_t close = rest.find('}', open);
                    if (rest[open + 1] != 'm') {  // the name of a modification is never hidden (#2677)
                        names_hidden =
                            names_hidden || hidden.contains(std::stoi(std::string{rest.substr(open + 1, close)}));
                    }
                    rest.remove_prefix(close + 1);
                }
                if (s->of_tables || !s->untrue_with.empty()) {
                    continue;
                }
                CAPTURE(static_cast<int>(hide), p.name, s->english);
                CHECK((p.text.find(longest) == std::string::npos) == names_hidden);
                left_out.at(static_cast<std::size_t>(hide)) += names_hidden ? std::size_t{1} : std::size_t{0};
            }
        }
    }
    CHECK(left_out[static_cast<std::size_t>(BookHide::nothing)] == 0);
    CHECK(left_out[static_cast<std::size_t>(BookHide::future)] > 10);
    CHECK(left_out[static_cast<std::size_t>(BookHide::unknown)] >=
          left_out[static_cast<std::size_t>(BookHide::future)]);
    // The same in an open window when the player changes the choice.
    session.comforts.book_hide = BookHide::future;
    auto window_of_texts = app::open_encyclopedia(session, 0);
    REQUIRE(window_of_texts);
    auto* const of_texts = dynamic_cast<ui::EncyclopediaScreen*>(window_of_texts->get());
    REQUIRE(of_texts != nullptr);
    const auto letters = [of_texts] {
        std::size_t n = 0;
        for (const ui::BookPage& p : of_texts->book().pages) {
            n += p.text.size();
        }
        return n;
    };
    ui::Surface seen_there;
    of_texts->draw(seen_there);
    const std::size_t with_future_hidden = letters();
    session.comforts.book_hide = BookHide::nothing;
    of_texts->draw(seen_there);
    CHECK(letters() > with_future_hidden);
    session.comforts.book_hide = BookHide::future;
    of_texts->draw(seen_there);
    CHECK(letters() == with_future_hidden);
    session.comforts.book_hide = BookHide::nothing;
    // What each choice leaves of the book and the tree (#2418): the general pages always stay, and no name of a hidden
    // technology stands anywhere.
    std::array<std::size_t, 3> technologies{};
    for (const BookHide hide : {BookHide::nothing, BookHide::future, BookHide::unknown}) {
        CAPTURE(static_cast<int>(hide));
        session.comforts.book_hide = hide;
        for (const ui::BookArea area : {ui::BookArea::planets, ui::BookArea::races, ui::BookArea::abilities,
                                        ui::BookArea::how_to, ui::BookArea::rules}) {
            CHECK((*book)->in_area(area, hide).size() == (*book)->in_area(area).size());
        }
        const std::size_t shown = (*book)->in_area(ui::BookArea::technologies, hide).size();
        technologies.at(static_cast<std::size_t>(hide)) = shown;
        CHECK(shown > 0);
        const auto lines = app::tree_branches(session, **book);
        CHECK(lines.size() == 8);
        for (const ui::TreeBranch& b : lines) {
            for (const ui::TreeLine& l : b.lines) {
                if (l.page) {
                    INFO(l.text);
                    CHECK_FALSE(ui::book_hidden((*book)->pages[*l.page].state, hide));
                    CHECK((hide != BookHide::unknown || l.kind == ui::TreeLineKind::known));
                }
            }
        }
        // The button under a help box leads only to a page one may see.
        for (std::uint16_t record = 1; record < sim::kResearchApps; record += 7) {
            const auto page = (*book)->page_of_record(record);
            const auto box = ui::open_help_window(*session.assets, record, ui::HelpLook::plain, true);
            if (page && box) {
                app::add_book_button(session, box.get(), record);
                const bool button = dynamic_cast<const ui::HelpWindow&>(*box).record() == record;
                CHECK(button == !ui::book_hidden((*book)->pages[*page].state, hide));
            }
        }
    }
    CHECK(technologies[static_cast<std::size_t>(BookHide::nothing)] >
          technologies[static_cast<std::size_t>(BookHide::future)]);
    CHECK(technologies[static_cast<std::size_t>(BookHide::future)] >
          technologies[static_cast<std::size_t>(BookHide::unknown)]);
    session.comforts.book_hide = BookHide::nothing;
    const auto tree = app::tree_branches(session, **book);
    CHECK(count(tree, ui::TreeLineKind::never) >= 3);  // the other forms of government at least
    CHECK(count(tree, ui::TreeLineKind::open) > 20);

    auto window = app::open_encyclopedia(session, 0);
    REQUIRE(window.has_value());
    auto* open_book = dynamic_cast<ui::EncyclopediaScreen*>(window->get());
    REQUIRE(open_book != nullptr);
    const auto own_page = open_book->book().in_area(ui::BookArea::rules).front();
    open_book->open(own_page);
    ui::Surface surface;
    open_book->draw(surface);
    const std::string english = open_book->book().pages[own_page].name;
    session.language = Language::german;
    ui::set_access_look({}, Language::german);
    open_book->draw(surface);
    CHECK(open_book->page() == own_page);
    CHECK(open_book->book().pages[own_page].name != english);

    // CODEX beside RETURN on the information screen (#2480): the picture has a second plate there and nothing else in
    // the page's field changes; it opens the encyclopedia, a right click its help box.
    for (const render::Size canvas : {render::Size{640, 480}, {720, 480}, {854, 480}, {1280, 540}}) {
        CAPTURE(canvas.w, canvas.h);
        const auto shown = [&](bool with_book) {
            session.comforts.encyclopedia = with_book;
            auto info = app::open_info_screen(session, 0);
            REQUIRE(info);
            (*info)->set_canvas(canvas);
            ui::Surface out;
            out.set_size(canvas);
            (*info)->draw(out);
            return std::pair{std::move(*info), std::move(out)};
        };
        const auto [without, plain] = shown(false);
        const auto [with, codex] = shown(true);
        const std::int32_t extra = canvas.w - 640;
        const std::int32_t down = canvas.h - 480;
        const render::Rect plate{442 + extra, 418 + down, 104, 62};
        // The pipes above and below the plates, from the plain columns of CODEX up to RETURN's old joint.
        const std::array<render::Rect, 2> pipes{{{489 + extra, 418 + down, 75, 17}, {489 + extra, 461 + down, 75, 19}}};
        const render::Rect row{214, 411 + down, 285, 45};  // the history's buttons, which make room at 640 columns
        std::size_t beside = 0;
        std::size_t dark = 0;  // dots of the word
        for (std::int32_t y = 0; y < canvas.h; ++y) {
            for (std::int32_t x = 212; x < canvas.w; ++x) {  // left of it the menu has other words
                const std::uint8_t now = codex.pixels().at({x, y});
                const bool other = now != plain.pixels().at({x, y});
                const bool moved = canvas.w == 640 && row.contains({x, y});
                const bool pipe = pipes[0].contains({x, y}) || pipes[1].contains({x, y});
                beside += other && !moved && !pipe && !plate.contains({x, y}) ? std::size_t{1} : std::size_t{0};
                const formats::Vga6 c = codex.palette()[now];
                const bool word = y >= 444 + down && y < 453 + down && x >= 474 + extra && x < 535 + extra;
                dark += other && word && c.r + c.g + c.b < 30 ? std::size_t{1} : std::size_t{0};
            }
        }
        CHECK(beside == 0);
        CHECK(dark > 100);
        // No joint between the two plates: a row of the pipes has only the colours of its plain columns there, also
        // while RETURN is held down.
        ui::Surface held;
        held.set_size(canvas);
        with->draw(held);
        const ui::HeldButton pressed = with->held_buttons().front();
        REQUIRE(pressed.picture != nullptr);
        const render::ClipRect whole{0, 0, canvas.w - 1, canvas.h - 1};
        render::draw_sprite(held.pixels(), *pressed.picture, pressed.at, &whole);
        for (const render::Rect& pipe : pipes) {
            for (std::int32_t y = pipe.y; y < pipe.y + pipe.h; ++y) {
                CAPTURE(y - down);
                constexpr std::int32_t kPlain = 32;
                std::vector<std::uint8_t> plain_colours;
                std::size_t strange = 0;
                for (std::int32_t x = pipe.x; x < pipe.x + pipe.w; ++x) {
                    const std::uint8_t now = codex.pixels().at({x, y});
                    if (x < pipe.x + kPlain) {
                        plain_colours.push_back(now);
                    }
                    strange +=
                        std::ranges::find(plain_colours, now) == plain_colours.end() || held.pixels().at({x, y}) != now
                            ? std::size_t{1}
                            : std::size_t{0};
                }
                CHECK(strange == 0);
            }
        }
        // Each of the four is drawn whole where it stands now.
        const ui::InfoPlaces places = ui::InfoPlaces::for_canvas(canvas);
        ui::InfoPlaces now_places = places;
        now_places.codex = true;
        constexpr std::array<std::int32_t, 4> kWide{86, 77, 49, 41};
        for (std::size_t g = 0; g < kWide.size(); ++g) {
            const render::Point was = ui::graph_button_at(places, g);
            const render::Point is = ui::graph_button_at(now_places, g);
            std::size_t different = 0;
            for (std::int32_t y = 0; y < 19; ++y) {
                for (std::int32_t x = 0; x < kWide.at(g); ++x) {
                    different += plain.pixels().at({was.x + x, was.y + y}) != codex.pixels().at({is.x + x, is.y + y})
                                     ? std::size_t{1}
                                     : std::size_t{0};
                }
            }
            CAPTURE(g);
            CHECK(different == 0);
        }
        auto* const screen = dynamic_cast<ui::InfoScreen*>(with.get());
        REQUIRE(screen != nullptr);
        ui::InputEvent press;
        press.type = ui::InputEvent::Type::mouse_down;
        press.pos = {498 + extra, 449 + down};
        CHECK(screen->codex_at(press.pos));
        const auto open = screen->handle(press);
        REQUIRE(open.next);
        CHECK(open.next->name() == "encyclopedia");
        press.button = ui::MouseButton::right;
        const auto box = screen->handle(press);
        REQUIRE(box.next);
        CHECK(box.next->name() == "help-box");
    }

    // No page writes over the frame of the two buttons, in either language: it looks the same on all of them.
    for (const Language language : {Language::english, Language::german}) {
        session.language = language;
        ui::set_access_look({}, language);
        for (const render::Size canvas : {render::Size{640, 480}, {720, 480}, {854, 480}, {1280, 540}}) {
            std::optional<std::vector<std::uint8_t>> first;
            for (const ui::InfoPage page : {ui::InfoPage::history, ui::InfoPage::races, ui::InfoPage::summary,
                                            ui::InfoPage::over_time, ui::InfoPage::game_wars}) {
                for (const std::size_t turns : {std::size_t{1}, std::size_t{30}}) {
                    CAPTURE(canvas.w, canvas.h, static_cast<int>(page), turns, static_cast<int>(language));
                    auto opened = app::open_info_screen(session, static_cast<int>(page));
                    REQUIRE(opened);
                    auto* const info = dynamic_cast<ui::InfoScreen*>(opened->get());
                    REQUIRE(info != nullptr);
                    REQUIRE(info->state().own);
                    auto own = std::make_shared<ui::OwnPages>(*info->state().own);
                    own->turns.clear();
                    for (std::size_t t = 0; t < turns; ++t) {
                        own->turns.push_back({.turn = static_cast<std::int32_t>(1000 + t), .income = 10});
                    }
                    info->set_own_pages(own);
                    info->set_canvas(canvas);
                    for (const bool looked : {false, true}) {  // the line below the curves has another text then
                        if (looked) {
                            ui::InputEvent home;
                            home.type = ui::InputEvent::Type::key_down;
                            home.key = ui::Key::home;
                            info->handle(home);
                        }
                        ui::Surface out;
                        out.set_size(canvas);
                        info->draw(out);
                        std::vector<std::uint8_t> frame;
                        for (std::int32_t y = canvas.h - 62; y < canvas.h; ++y) {
                            for (std::int32_t x = canvas.w - 198; x < canvas.w; ++x) {
                                frame.push_back(out.pixels().at({x, y}));
                            }
                        }
                        if (!first) {
                            first = frame;
                        }
                        CHECK((frame == *first));
                    }
                }
            }
        }
    }

    // Three ways to show the lines, for the question about looks.
    const std::string folder = content::environment_variable("OPENMOO2_BOOK_DUMP");
    if (folder.empty()) {
        return;
    }
    auto art = ui::load_metal_art(*session.assets);
    REQUIRE(art.has_value());
    for (const Language language : {Language::english, Language::german}) {
        session.language = language;
        ui::set_access_look({}, language);
        for (const std::string way : {"sign", "left-out", "open"}) {
            auto lines = app::tree_branches(session, **book);
            for (ui::TreeBranch& b : lines) {
                if (way == "left-out") {
                    std::erase_if(b.lines, [](const ui::TreeLine& l) { return l.kind == ui::TreeLineKind::never; });
                }
                for (ui::TreeLine& l : b.lines) {
                    l.kind = way == "open" && l.kind == ui::TreeLineKind::never ? ui::TreeLineKind::open : l.kind;
                }
            }
            ui::TechTreeScreen screen(*art, std::move(lines), language, {});
            screen.draw(surface);
            const formats::Palette pal = surface.rgb_palette();
            std::vector<std::uint8_t> rgb;
            for (const std::uint8_t i : surface.pixels().pixels()) {
                rgb.insert(rgb.end(), {pal.colors[i].r, pal.colors[i].g, pal.colors[i].b});
            }
            const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(surface.pixels().width()),
                                                     static_cast<std::uint32_t>(surface.pixels().height()), rgb);
            std::ofstream(
                content::from_utf8(folder) / ("tree-" + way + (language == Language::german ? "-de.png" : "-en.png")),
                std::ios::binary)
                .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
        }
    }
}

// Names of the data with a blank at an end stand where they belong (#1841, French data have one), and a name too wide
// for the list ends in dots (#1870).
TEST_CASE("encyclopedia: the names of its list have no blanks at an end and a cut one says so (needs MOO2_LBX_DIR)",
          "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.game_mode = save::SidecarMode::modern;
    session.sidecar = save::Sidecar{};
    session.sidecar->mode = save::SidecarMode::modern;
    const auto book = app::make_book(session);
    REQUIRE(book.has_value());
    for (const ui::BookPage& p : (*book)->pages) {
        INFO('"' << p.name << '"');
        CHECK_FALSE(p.name.starts_with(' '));
        CHECK_FALSE(p.name.ends_with(' '));
    }
    const auto art = ui::load_metal_art(*session.assets);
    REQUIRE(art.has_value());
    ui::Surface surface;
    surface.set_palette((*art)->palette);
    ui::EncyclopediaScreen screen(*art, *book, Language::english);
    screen.draw(surface);
    write_picture(surface, "encyclopedia.png");

    // Two pages, the long name is that of the one that is not open: only its row of the list differs.
    const auto drawn = [&art](const std::string& name) {
        auto two = std::make_shared<ui::Book>();
        two->pages = {{.name = "Aaa", .key = "Aaa", .text = "a"}, {.name = name, .key = "Www", .text = "b"}};
        // The longest name of all areas makes the list's width (#2411): this one keeps it the same.
        two->pages.push_back({.area = ui::BookArea::races, .name = std::string(90, 'W'), .key = "Long", .text = "c"});
        ui::EncyclopediaScreen list(*art, two, Language::english);
        ui::Surface shown;
        shown.set_palette((*art)->palette);  // else every colour is the background's
        list.draw(shown);
        const auto pixels = shown.pixels().pixels();
        return std::vector<std::uint8_t>(pixels.begin(), pixels.end());
    };
    const auto cut = drawn(std::string(90, 'W'));
    REQUIRE(drawn("W") != cut);  // the row is on the page
    bool dots = false;
    for (std::size_t n = 1; n < 90 && !dots; ++n) {
        const std::string whole = std::string(n, 'W') + "...";
        // The same picture, and one that is drawn to its last sign: without that sign it looks different.
        dots = drawn(whole) == cut && drawn(whole.substr(0, whole.size() - 1)) != cut;
    }
    CHECK(dots);
}

// How much the light of a picture changes from a dot to the next one, along the rows or down, measured by how far its
// light spreads at all: a blurred picture has a small value.
static double fineness(const ui::PixelImage& image, const formats::PalettePart& colours, bool down) {
    const auto light = [&](std::int32_t x, std::int32_t y) {
        const formats::Vga6& c = colours.colours.at(static_cast<std::size_t>(image.at(x, y) - colours.start));
        return (c.r + c.g + c.b) / 3.0;
    };
    const std::int32_t right = down ? 0 : 1;
    const std::int32_t below = down ? 1 : 0;
    double steps = 0;
    double pairs = 0;
    double sum = 0;
    double squares = 0;
    double count = 0;
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w; ++x) {
            if (image.at(x, y) == ui::PixelImage::kClear) {
                continue;
            }
            const double here = light(x, y);
            sum += here;
            squares += here * here;
            count += 1;
            if (x + right < image.size.w && y + below < image.size.h &&
                image.at(x + right, y + below) != ui::PixelImage::kClear) {
                steps += std::abs(here - light(x + right, y + below));
                pairs += 1;
            }
        }
    }
    const double spread = std::sqrt(std::max(squares / count - sum / count * (sum / count), 0.0));
    return pairs > 0 && spread > 0 ? steps / pairs / spread : 0;
}

// Every picture the book lets turn can be read, and what one of its passes costs in the largest window (#2471).
TEST_CASE("encyclopedia: the picture of every technology turns (needs MOO2_LBX_DIR)", "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    const auto book = app::make_book(session);
    REQUIRE(book.has_value());
    const auto art = ui::load_metal_art(*session.assets);
    REQUIRE(art.has_value());
    std::set<int> apps;
    std::set<int> with_scene;   // those that use colours of the scene
    std::set<int> still;        // those that do not turn
    double largest_change = 0;  // of the brightness from one picture to the next, where one of them was disturbed
    std::array<std::vector<double>, 2> fine{};  // of the disturbed frames, along the rows and down (#3051)
    std::size_t glints = 0;                     // larger changes between two clear ones: light on a surface that turns
    std::chrono::steady_clock::duration loading{};
    std::chrono::steady_clock::duration calming{};
    std::chrono::steady_clock::duration drawing{};
    ui::EncyclopediaScreen screen(*art, *book, Language::english);
    screen.set_canvas(ui::kBookLargest);
    ui::Surface surface;
    surface.set_size(ui::kBookLargest);
    screen.set_turning(
        [&](int app) -> std::shared_ptr<const ui::TurningPicture> {
            const auto start = std::chrono::steady_clock::now();
            auto picture = ui::load_turning_picture(*session.assets, app);
            loading += std::chrono::steady_clock::now() - start;
            INFO("technology " << app << ": " << (picture ? std::string{} : picture.error()));
            REQUIRE(picture);
            CHECK((*picture)->frames.size() == 30);
            CHECK((*picture)->whole);
            // Every dot has a colour of the picture or of its scene, never one of the window.
            const formats::PalettePart& own = (*picture)->palette;
            const int end = own.start + static_cast<int>(own.colours.size());
            std::vector<ui::PixelImage> frames;
            const auto calm = std::chrono::steady_clock::now();
            for (std::size_t f = 0; f < (*picture)->frames.size(); ++f) {
                frames.push_back((*picture)->shown(f));
            }
            calming += std::chrono::steady_clock::now() - calm;
            CHECK(std::ranges::all_of(frames, [&](const ui::PixelImage& image) {
                for (std::int32_t y = 0; y < image.size.h; ++y) {
                    for (std::int32_t x = 0; x < image.size.w; ++x) {
                        const int colour = image.at(x, y);
                        if (colour != ui::PixelImage::kClear && (colour < own.start || colour >= end)) {
                            return false;
                        }
                    }
                }
                return true;
            }));
            const auto header = session.assets->picture(std::format("TANM_{:03}.LBX", app), 0);
            REQUIRE(header);
            REQUIRE((*header)->palette);
            if (own.colours.size() > (*header)->palette->colours.size()) {
                with_scene.insert(app);
            }
            session.files->let_go(std::format("TANM_{:03}.LBX", app));
            apps.insert(app);
            if (!(*picture)->turns) {
                still.insert(app);
                return nullptr;
            }
            // How fine each disturbed frame is drawn, 1 = as the clear ones of the same picture (#3051).
            for (std::size_t way = 0; way < fine.size(); ++way) {
                std::vector<double> clear;
                for (std::size_t f = ui::kDisturbedFrames; f < 30; ++f) {
                    clear.push_back(fineness(frames.at(f), own, way == 1));
                }
                std::ranges::sort(clear);
                for (std::size_t f = 0; f < ui::kDisturbedFrames; ++f) {
                    fine.at(way).push_back(fineness(frames.at(f), own, way == 1) / clear.at(clear.size() / 2));
                }
            }
            // How bright each frame is, 0 to 63 with the weights of the eye; what jumps would flicker.
            std::vector<double> light;
            for (const ui::PixelImage& frame : frames) {
                double sum = 0;
                double pixels = 0;
                for (const std::int16_t pixel : frame.pixels) {
                    if (pixel != ui::PixelImage::kClear) {
                        const formats::Vga6& c = own.colours.at(static_cast<std::size_t>(pixel - own.start));
                        sum += 0.299 * c.r + 0.587 * c.g + 0.114 * c.b;
                        pixels += 1;
                    }
                }
                light.push_back(sum / pixels);
            }
            for (std::size_t step = 0; step < (*picture)->round(); ++step) {
                const std::size_t now = (*picture)->frame_at(step);
                const std::size_t next = (*picture)->frame_at(step + 1);
                const double change = std::abs(light.at(next) - light.at(now));
                if (std::min(now, next) < ui::kDisturbedFrames) {
                    largest_change = std::max(largest_change, change);
                } else if (change > 5) {
                    ++glints;
                }
            }
            return std::move(*picture);
        },
        nullptr);
    for (std::size_t i = 0; i < (*book)->pages.size(); ++i) {
        CHECK(((*book)->pages[i].turns > 0) == ((*book)->pages[i].picture != nullptr));
        screen.open(i);
        const auto start = std::chrono::steady_clock::now();
        screen.draw(surface);
        drawing += std::chrono::steady_clock::now() - start;
        const int of = (*book)->pages[i].turns;
        CHECK(screen.turning_frame().has_value() == (of > 0 && !still.contains(of)));
        // Nothing of the picture stays in memory but the frames of the open page (review of #2471).
        if (const int app = (*book)->pages[i].turns; app > 0) {
            CHECK_FALSE(session.files->is_open(std::format("TANM_{:03}.LBX", app)));
        }
    }
    CHECK(apps.size() > 190);
    CHECK(with_scene.size() == 5);
    CHECK(still.size() == 39);
    CHECK(largest_change < 2.5);  // as they are in the data it was 12.6
    // As fine as the clear frames (#3051); mixed with all dots round them it was .72 along the rows and .47 down.
    for (std::vector<double>& one : fine) {
        REQUIRE(one.size() > 1500);
        std::ranges::sort(one);
    }
    const auto part = [&fine](std::size_t way, std::size_t percent) {
        return fine.at(way).at((fine.at(way).size() - 1) * percent / 100);
    };
    WARN("fineness of the disturbed frames, lowest, 5 %, 25 %, middle: along the rows "
         << part(0, 0) << " " << part(0, 5) << " " << part(0, 25) << " " << part(0, 50) << ", down " << part(1, 0)
         << " " << part(1, 5) << " " << part(1, 25) << " " << part(1, 50));
    // The frames as the data has them: 1.4 and 1.3, by the noise and the stripes.
    CHECK(part(0, 50) > .85);
    CHECK(part(0, 50) < 1.2);
    CHECK(part(1, 50) > .8);
    CHECK(part(1, 50) < 1.15);
    CHECK(glints <= 4);  // two technologies, each perhaps seen on two pages
    // The window as the game opens it: one that turns, one that does not, and the switch, also while it is open.
    REQUIRE(still.size() < apps.size());
    const int turns = *std::ranges::find_if(apps, [&still](int app) { return !still.contains(app); });
    const auto frame_of = [&](int app) {
        auto window = app::open_encyclopedia(session, static_cast<std::uint16_t>(app));
        REQUIRE(window);
        auto* const opened = dynamic_cast<ui::EncyclopediaScreen*>(window->get());
        REQUIRE(opened != nullptr);
        opened->draw(surface);
        REQUIRE(opened->page());
        CHECK(opened->book().pages[*opened->page()].turns == app);
        // Whether time changes the frame; first as it is, then after a click on the picture.
        const auto turns_now = [&] {
            const auto first = opened->turning_frame();
            for (int tick = 0; tick < 10; ++tick) {
                opened->tick();
            }
            opened->draw(surface);
            return opened->turning_frame() != first;
        };
        const bool before = turns_now();
        const auto shown = opened->turning_frame();
        if (const auto button = opened->motion_rect()) {
            ui::InputEvent press;
            press.type = ui::InputEvent::Type::mouse_down;
            press.button = ui::MouseButton::left;
            press.pos = {button->x + button->w / 2, button->y + button->h / 2};
            opened->handle(press);
            CHECK(session.comforts.book_still);
        }
        CHECK(opened->turning_frame() == shown);  // no jump
        const bool after = turns_now();
        session.comforts.book_still = false;
        return std::pair{before, after};
    };
    session.remember_comforts = [&session](const ComfortFeatures& now) { session.comforts = now; };
    session.comforts.book_hide = BookHide::nothing;
    session.options.animations = true;
    CHECK(frame_of(turns) == std::pair{true, false});
    CHECK(frame_of(*still.begin()) == std::pair{false, false});
    session.options.animations = false;
    CHECK(frame_of(turns) == std::pair{false, false});
    CHECK_FALSE(session.comforts.book_still);
    // The same page again and again, as while its picture turns: nothing is laid out anew.
    screen.open((*book)->in_area(ui::BookArea::technologies).front());
    screen.draw(surface);
    constexpr std::size_t kAgain = 100;
    const auto again = std::chrono::steady_clock::now();
    for (std::size_t n = 0; n < kAgain; ++n) {
        screen.tick();
        screen.draw(surface);
    }
    const std::chrono::steady_clock::duration turning = std::chrono::steady_clock::now() - again;
    const auto micros = [](std::chrono::steady_clock::duration d, std::size_t n) {
        return std::chrono::duration_cast<std::chrono::microseconds>(d).count() / static_cast<std::int64_t>(n);
    };
    WARN("microseconds: reading a picture " << micros(loading, apps.size()) << " (some twice), calming one frame "
                                            << micros(calming, apps.size() * ui::kDisturbedFrames)
                                            << ", drawing the window " << micros(drawing, (*book)->pages.size())
                                            << ", again while it turns " << micros(turning, kAgain));
}

// In the smallest window the turning picture leaves long German words little room (#2601). The divided lines go into
// a file of OPENMOO2_PICTURES_DIR, for reading them.
TEST_CASE("encyclopedia: beside a turning picture words are divided well (needs MOO2_LBX_DIR)", "[app][book][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::string folder = content::environment_variable("OPENMOO2_PICTURES_DIR");
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.comforts.book_hide = BookHide::nothing;
    for (const Language language : {Language::english, Language::german}) {
        session.language = language;
        std::ofstream list;
        if (!folder.empty()) {
            list.open(content::from_utf8(folder) /
                      (language == Language::german ? "divided-de.txt" : "divided-en.txt"));
        }
        auto window = app::open_encyclopedia(session, 1);
        REQUIRE(window);
        auto* const screen = dynamic_cast<ui::EncyclopediaScreen*>(window->get());
        REQUIRE(screen != nullptr);
        ui::Surface surface;
        std::size_t turning = 0;
        for (std::size_t i = 0; i < screen->book().pages.size(); ++i) {
            const ui::BookPage& page = screen->book().pages[i];
            screen->open(i);
            screen->draw(surface);
            turning += screen->turning_frame() ? 1U : 0U;
            const auto facts = screen->fact_lines();
            REQUIRE(facts.size() == page.facts.size());
            for (std::size_t f = 0; f < facts.size(); ++f) {
                const std::string& value = page.facts[f].value;
                CHECK(cut_well(facts[f], value));
                for (std::size_t k = 1; k < facts[f].size(); ++k) {
                    const std::string& before = facts[f][k - 1];
                    const std::string& after = facts[f][k];
                    if (!before.ends_with('-') || value.find(before) != std::string::npos) {
                        continue;  // not divided, or at a hyphen of its own
                    }
                    list << before << after << "\n";
                    INFO(before << " / " << after);
                    // At least three letters below, and no linking s at their beginning.
                    CHECK((value.find('\b') != std::string::npos || std::min(after.find(' '), after.size()) >= 3));
                    CHECK_FALSE((before.ends_with("ung-") && after.starts_with('s')));
                }
            }
        }
        CHECK(turning > 100);
    }
}
