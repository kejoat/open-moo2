// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A game of the Remake that goes on with data of another language keeps the letters of its names (#2149,
// docs/design/data-language.md "Names in a game"). Made-up data with the files of five languages.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/find_notes.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/scouts.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/names.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/ui/assets.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr std::uint16_t kShip = 4;
constexpr std::size_t kDesign = 0x326 + 2 * 99, kLeader = 5 * 0x3B;

struct Game {
    app::Options options;
    app::Session session;
};

// A data folder that can be opened in every language.
fs::path data_folder(const std::string& name) {
    const fs::path dir = test::make_galaxy_data(name);
    for (const char* file : {"ESTRGERM.LBX", "ESTRFREN.LBX", "ESTRSPAN.LBX", "ESTRITAL.LBX"}) {
        fs::copy_file(dir / "ESTRINGS.LBX", dir / file);
    }
    for (const char* file : {"HGSTRNGS.LBX", "HFSTRNGS.LBX", "HSSTRNGS.LBX", "HISTRNGS.LBX"}) {
        fs::copy_file(dir / "HESTRNGS.LBX", dir / file);
    }
    return dir;
}

// The program with this file and the data in this language.
std::unique_ptr<Game> open(const fs::path& data, const fs::path& file, DataLanguage language,
                           save::SidecarMode mode = save::SidecarMode::modern) {
    auto g = std::make_unique<Game>();
    g->options.load = file.string();
    g->options.data_dir = data.string();
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    g->session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    g->session.game_mode = mode;
    g->session.program_mode = mode;
    g->session.comforts = mode == save::SidecarMode::classic ? ComfortFeatures::none() : ComfortFeatures{};
    g->session.data_language = language;
    const auto map = app::open_galaxy_map(g->options, g->session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    REQUIRE(app::names_language(g->session) == language);
    return g;
}

// Writes a name into the bytes of a record.
template <class Bytes>
void put(Bytes& raw, std::size_t at, std::string_view name) {
    for (std::size_t k = 0; k <= name.size(); ++k) {
        raw[at + k] = k < name.size() ? static_cast<std::uint8_t>(name[k]) : std::uint8_t{0};
    }
}
template <class Bytes>
std::string get(const Bytes& raw, std::size_t at) {
    std::string out;
    for (; raw[at] != 0; ++at) {
        out += static_cast<char>(raw[at]);
    }
    return out;
}

// Every kind of name in a game: title, star, ruler, race, design, ship, leader.
std::vector<std::string> names_of(const save::SaveFile& game) {
    return {game.header.description,           game.stars[0].name,     game.players[0].leader,     game.players[0].race,
            get(game.players[0].raw, kDesign), game.ships[kShip].name, get(game.star_gap, kLeader)};
}

// A game begun with data of `language` in which everything is called `codes`, saved by the Remake.
fs::path saved_game(const fs::path& data, DataLanguage language, const std::string& codes) {
    save::Bytes bytes = test::loadable_galaxy_save_bytes();
    bytes[0x102] = 1;
    auto parsed = save::parse_save(bytes, "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    parsed->header.colony_slot_high_water = 10;
    save::set_full_stardate(*parsed, 35000);
    for (save::Colony& c : parsed->colonies) {
        c.owner = c.raw[0] = save::kColonyFreeOwner;
    }
    // The other names are made of any bytes, which no field takes.
    save::change_names(*parsed, [](std::string_view name) { return std::string(name.size(), 'x'); });
    const fs::path original = data / "SAVE1.GAM";
    REQUIRE(save::write_original_save_file(original, *parsed).has_value());
    const auto g = open(data, original, language);
    CHECK(g->session.names_unknown);  // a save of the original; from here on it counts as a game begun in the Remake
    g->session.names_unknown = false;
    g->session.origin = save::kOriginNewGame;
    auto next = std::make_shared<save::SaveFile>(*g->session.save);
    next->header.description = codes;
    next->stars[0].name = next->players[0].leader = next->players[0].race = codes;
    put(next->players[0].raw, kDesign, codes);
    save::Ship& ship = next->ships[kShip];
    ship.name = codes;
    ship.owner = 0;
    ship.mode = 0;
    ship.star_or_trip = 0;
    constexpr std::size_t kKind = 0x11;
    ship.raw[kKind] = 0;  // a warship: only such a one explores
    next->ship_count = std::max<std::uint16_t>(next->ship_count, kShip + 1);
    put(next->star_gap, kLeader, codes);
    g->session.save = std::move(next);
    g->session.scouts = {{.empire = 0, .ship = kShip, .name = scout_name(codes)}};
    const std::string box = std::string{app::kLostPlanetMark} + "1|3|" + codes + "_" + codes;
    g->session.loaded_windows = {{.empire = 3, .news = {{.kind = 1, .intro = codes, .text = codes}}, .reports = {box}}};
    const fs::path file = data / "GAME.omsave";
    const std::string error = app::write_game_save(g->session, *g->session.save, file);
    INFO(error);
    REQUIRE(error.empty());
    return file;
}

// The file with something changed in it.
template <class Change>
void change_file(const fs::path& file, Change change) {
    auto read = save::read_remake_save_file(file);
    REQUIRE(read.has_value());
    change(*read);
    REQUIRE(save::write_remake_save_file(file, *read).has_value());
}

}  // namespace

TEST_CASE("name letters: a game keeps its names with data of another language, there and back (#2149)",
          "[app][saves][names]") {
    struct Case {
        DataLanguage from, to;
        std::string codes, words;
    };
    using enum DataLanguage;
    const std::vector<Case> cases{{german, english, "M#ll", "Müll"},         {german, french, "Gr$n|", "GrÜnß"},
                                  {english, german, "No#1 [x]", "No#1 [x]"}, {french, english, "B]t#", "Bîté"},
                                  {french, german, "t|t &", "tût à"},        {english, french, "A&B|{", "A&B|{"},
                                  {spanish, italian, "$Qu]", "¿Qué"},        {italian, spanish, "cos{ &", "così à"},
                                  {english, spanish, "A&B`", "A&B`"}};
    for (const Case& c : cases) {
        INFO(data_language_word(c.from).code << " to " << data_language_word(c.to).code << ": " << c.words);
        const fs::path data = data_folder(std::format("openmoo2-name-letters-{}", &c - cases.data()));
        const fs::path file = saved_game(data, c.from, c.codes);
        const auto first = open(data, file, c.from);
        CHECK(names_of(*first->session.save) == std::vector<std::string>(7, c.codes));
        const auto other = open(data, file, c.to);
        for (const std::string& name : names_of(*other->session.save)) {
            CHECK(app::data_name(other->session, name) == c.words);
        }
        // The search finds it, and the list of the saves shows it.
        CHECK(std::ranges::any_of(app::find_entries(other->session), [&c](const ui::FindEntry& e) {
            return e.kind == ui::FindKind::star && e.name == c.words;
        }));
        const app::SaveSlot slot = app::read_save_slot(file, 1, app::names_shown(other->session));
        CHECK(app::data_name(other->session, slot.name) == c.words);
        CHECK(app::data_name(other->session, slot.owner) == c.words + ", " + c.words);
        // The page LOAD has the file among the others.
        other->session.save_dir = data;
        bool listed = false;
        for (const app::SaveList& list : app::list_saves(other->session)) {
            for (const app::SaveSlot& one : list.slots) {
                if (one.file.filename() == file.filename()) {
                    listed = true;
                    CHECK(list.kind == app::SaveListKind::others);
                    CHECK(app::data_name(other->session, one.name) == c.words);
                }
            }
        }
        CHECK(listed);
        other->session.save_dir.clear();
        // What the program keeps beside the game follows.
        REQUIRE(other->session.scouts.size() == 1);
        CHECK(other->session.scouts[0].name == scout_name(other->session.save->ships[kShip].name));
        REQUIRE(other->session.loaded_windows.size() == 1);
        const app::WaitingWindows& waits = other->session.loaded_windows[0];
        CHECK(app::data_name(other->session, waits.news.at(0).intro) == c.words);
        CHECK(app::data_name(other->session, waits.news.at(0).text) == c.words);
        REQUIRE(app::is_lost_planet_box(waits.reports.at(0)));
        CHECK(
            waits.reports.at(0).starts_with("\x01"
                                            "1|3|"));
        CHECK(app::data_name(other->session, waits.reports.at(0).substr(app::kLostPlanetHead)) ==
              c.words + "_" + c.words);
        // Saved there and opened as at the beginning: byte for byte the old names.
        const fs::path later = data / "LATER.omsave";
        REQUIRE(app::write_game_save(other->session, *other->session.save, later).empty());
        const auto back = open(data, later, c.from);
        CHECK(*back->session.save == *first->session.save);
        CHECK(back->session.scouts == first->session.scouts);
        CHECK(back->session.loaded_windows.at(0).reports == first->session.loaded_windows.at(0).reports);
        // Both files are saves of one game.
        const auto game_in = [](const fs::path& of) {
            const auto read = save::load_save_with_sidecar(of);
            REQUIRE(read.has_value());
            return app::game_identity(read->save, &*read->sidecar);
        };
        CHECK(game_in(file) == game_in(later));
    }
}

TEST_CASE("name letters: the box about spies who left has a number and no names, the one about a leader has both",
          "[app][saves][names]") {
    using enum DataLanguage;
    const std::string mark{app::kLostPlanetMark};
    for (const char* number : {"1", "12", "123", "12345"}) {
        const std::string spies = mark + app::kLeftSpies + "|" + number;
        INFO(number);
        REQUIRE(app::is_lost_planet_box(spies));
        CHECK(app::turned_report(spies, german, english) == spies);
    }
    const std::string leader = mark + "2|3|M#ll_M#ll";
    REQUIRE(app::is_lost_planet_box(leader));
    const std::string turned = app::turned_report(leader, german, english);
    CHECK(turned.starts_with(mark + "2|3|"));
    CHECK(render::font_text_to_utf8(turned.substr(app::kLostPlanetHead), english) == "Müll_Müll");
}

TEST_CASE("name letters: a save that does not say its language is asked by its recording (#2149)",
          "[app][saves][names][replay]") {
    using enum DataLanguage;
    const fs::path data = data_folder("openmoo2-name-letters-old");
    const fs::path file = saved_game(data, german, "M#ll");
    change_file(file, [](save::RemakeSave& s) {
        CHECK(s.names_language == german);
        CHECK_FALSE(s.replay.empty());
        s.names_language.reset();
    });
    const auto star = [](const Game& g) { return app::data_name(g.session, g.session.save->stars[0].name); };
    CHECK(star(*open(data, file, english)) == "Müll");
    CHECK(star(*open(data, file, german)) == "Müll");
    // Parts in two languages: nobody knows which names came when, and nothing is touched.
    const fs::path mixed = data / "MIXED.omsave";
    {
        const auto g = open(data, file, english);
        REQUIRE(app::write_game_save(g->session, *g->session.save, mixed).empty());
    }
    change_file(mixed, [](save::RemakeSave& s) { s.names_language.reset(); });
    CHECK(open(data, mixed, french)->session.save->stars[0].name == "M\xFCll");
    CHECK(open(data, mixed, english)->session.save->stars[0].name == "M\xFCll");
    // Neither mark nor recording.
    change_file(file, [](save::RemakeSave& s) { s.replay.clear(); });
    CHECK(open(data, file, english)->session.save->stars[0].name == "M#ll");
}

// Whoever opens such a game with other data and saves it must not lose the right letters for good.
TEST_CASE("name letters: a game whose language nobody knows never gets one by itself (#2149)", "[app][saves][names]") {
    using enum DataLanguage;
    const fs::path data = data_folder("openmoo2-name-letters-unknown");
    const fs::path known = saved_game(data, german, "M#ll");
    // The recording as somebody else would have written it.
    const auto recorded_as = [](save::RemakeSave& s, const std::function<void(app::ReplayRecord&)>& change) {
        auto read = app::parse_replay(s.replay);
        REQUIRE(read.has_value());
        change(read->record);
        s.replay = app::encode_replay(read->record, read->end);
    };
    const auto starts_with_names_of_nobody = [](save::RemakeSave& s) { s.names_language.reset(); };
    struct Way {
        std::string what;
        std::function<void(save::RemakeSave&)> change;
    };
    const std::vector<Way> ways{
        {"no recording", [](save::RemakeSave& s) { s.replay.clear(); }},
        {"taken over from the original by an older version with English data",
         [&](save::RemakeSave& s) {
             s.meta.origin = save::kOriginOriginal131;
             recorded_as(s, [](app::ReplayRecord& r) { r.language = static_cast<std::uint32_t>(english); });
         }},
        {"two languages",
         [&](save::RemakeSave& s) {
             recorded_as(s, [](app::ReplayRecord& r) {
                 const app::ReplayPart part{
                     .version = r.version, .rules_hash = r.rules_hash, .language = static_cast<std::uint32_t>(english)};
                 r.entries.push_back({.kind = app::ReplayEntry::Kind::program, .data = app::encode_replay_part(part)});
             });
         }},
        {"recorded with English data from a later day on",
         [&](save::RemakeSave& s) {
             recorded_as(s, [](app::ReplayRecord& r) {
                 r.language = static_cast<std::uint32_t>(english);
                 app::ReplayBytes image(r.tables.image_size, 0);
                 REQUIRE(app::apply_replay_patch(image, r.start));
                 auto game = save::parse_save(image, "start", r.tables.layout());
                 REQUIRE(game.has_value());
                 save::set_full_stardate(*game, 35100);
                 r.start = app::replay_patch(app::ReplayBytes(image.size(), 0), app::replay_image(*game));
             });
         }},
        {"said to be unknown", [](save::RemakeSave& s) { s.names_unknown = true; }},
    };
    std::vector<std::pair<std::string, fs::path>> games;
    for (std::size_t n = 0; n < ways.size(); ++n) {
        const fs::path file = data / std::format("WAY{}.omsave", n);
        fs::copy_file(known, file);
        change_file(file, starts_with_names_of_nobody);
        change_file(file, ways[n].change);
        games.emplace_back(ways[n].what, file);
    }
    const auto read = save::load_save_with_sidecar(known);
    REQUIRE(read.has_value());
    const fs::path original = data / "SAVE3.GAM";
    REQUIRE(save::write_original_save_file(original, read->save).has_value());
    games.emplace_back("a save of the original", original);
    const fs::path converted = data / "CONVERTED.omsave";
    const auto made = save::from_original_save(read->save, std::nullopt, save::kOriginOriginal131, "", "converted");
    REQUIRE(made.has_value());
    REQUIRE(save::write_remake_save_file(converted, *made).has_value());
    games.emplace_back("converted by the tool", converted);

    const auto star = [](const Game& g) { return app::data_name(g.session, g.session.save->stars[0].name); };
    for (const auto& [what, file] : games) {
        INFO(what);
        fs::path last = file;
        // Opened with other data and saved, three times: each save could be the one that says something wrong.
        for (const DataLanguage other : {english, french, english}) {
            const auto g = open(data, last, other);
            CHECK(g->session.save->stars[0].name == "M#ll");
            CHECK(g->session.names_unknown);
            last = data / "AGAIN.omsave";
            REQUIRE(app::write_game_save(g->session, *g->session.save, last).empty());
            const auto saved = save::read_remake_save_file(last);
            REQUIRE(saved.has_value());
            CHECK_FALSE(saved->names_language.has_value());
            CHECK(saved->names_unknown);
        }
        const auto right = open(data, last, german);
        CHECK(star(*right) == "Müll");
        CHECK(names_of(*right->session.save) == std::vector<std::string>(7, "M#ll"));
    }
}

TEST_CASE("name letters: names as long as their fields are turned whole, and nothing beside them (#2149)",
          "[app][save][names]") {
    using enum DataLanguage;
    save::Bytes bytes = test::loadable_galaxy_save_bytes();
    // Every field of a name filled to its last byte, without an end.
    struct Field {
        std::size_t at, size;
    };
    const std::size_t player = save::kPlayerOffset, ship = save::kShipOffset + kShip * save::kShipSize;
    const std::vector<Field> fields{{0x04, 37},          {save::kStarOffset, 15},    {player + 0x01, 20},
                                    {player + 0x15, 15}, {player + 0x326, 16},       {player + 0x326 + 5 * 99, 16},
                                    {ship, 16},          {save::kStarGapOffset, 15}, {save::kStarGapOffset + 0x0F, 20}};
    for (const Field& f : fields) {
        std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(f.at), f.size, std::uint8_t{'#'});
    }
    bytes[ship + 0x64] = 0;  // a ship there is
    auto game = save::parse_save(bytes, "full");
    REQUIRE(game.has_value());
    game->before_orders.ships = {{.slot = kShip, .record = game->ships[kShip]}};  // a ship an order took off the map
    app::turn_names(*game, german, english);
    CHECK(game->before_orders.ships[0].record.name == std::string(16, '\xFC'));
    const auto turned = save::serialize_save(*game, "full");
    INFO((turned ? std::string{} : turned.error().message));
    REQUIRE(turned.has_value());
    for (const Field& f : fields) {
        INFO("field at " << f.at);
        CHECK(std::all_of(turned->begin() + static_cast<std::ptrdiff_t>(f.at),
                          turned->begin() + static_cast<std::ptrdiff_t>(f.at + f.size),
                          [](std::uint8_t c) { return c == 0xFC; }));
    }
    CHECK(turned->size() == bytes.size());
    app::turn_names(*game, english, german);
    const auto back = save::serialize_save(*game, "full");
    REQUIRE(back.has_value());
    for (const Field& f : fields) {
        CHECK(std::equal(back->begin() + static_cast<std::ptrdiff_t>(f.at),
                         back->begin() + static_cast<std::ptrdiff_t>(f.at + f.size),
                         bytes.begin() + static_cast<std::ptrdiff_t>(f.at)));
    }
    // What stands right behind a full field is as before: the place of the star, the marks behind the ship's name.
    CHECK((*back)[save::kStarOffset + 15] == bytes[save::kStarOffset + 15]);
    CHECK((*turned)[save::kStarOffset + 15] == bytes[save::kStarOffset + 15]);
    CHECK((*turned)[ship + 16] == bytes[ship + 16]);
    CHECK((*turned)[player + 0x326 + 16] == bytes[player + 0x326 + 16]);
}

TEST_CASE("name letters: the recording goes on in a part with the turned names (#2149)", "[app][names][replay]") {
    using enum DataLanguage;
    const fs::path data = data_folder("openmoo2-name-letters-replay");
    const fs::path file = saved_game(data, german, "M#ll");
    const auto g = open(data, file, english);
    const app::ReplayRecord* record = g->session.replay.record();
    REQUIRE(record != nullptr);
    CHECK(record->language == static_cast<std::uint32_t>(german));
    REQUIRE_FALSE(record->entries.empty());
    const auto part = app::parse_replay_part(record->entries.back().data);
    REQUIRE(part.has_value());
    CHECK(part->language == static_cast<std::uint32_t>(english));
    app::ReplayBytes image(record->tables.image_size, 0);
    REQUIRE(app::apply_replay_patch(image, part->start));
    const auto game = save::parse_save(image, "part", record->tables.layout());
    REQUIRE(game.has_value());
    CHECK(game->stars[0].name == "M\xFCll");
}

// That the battle goes on in every language: battle_save_data_test.cpp.
TEST_CASE("name letters: a game saved in the middle of its turn gets the turned names, too (#2149)",
          "[app][saves][names][battle-save]") {
    using enum DataLanguage;
    const fs::path data = data_folder("openmoo2-name-letters-turn");
    const fs::path file = saved_game(data, german, "M#ll");
    const std::vector<std::string> turn{"options 0", "council-winner -1", "answer 0 1 -1"};
    change_file(file, [&turn](save::RemakeSave& s) { s.turn = turn; });
    const auto g = open(data, file, english);
    CHECK(g->session.save->stars[0].name == "M\xFCll");
}

TEST_CASE("name letters: Classic and the saves of the original keep every byte (#2149)",
          "[app][saves][names][classic]") {
    using enum DataLanguage;
    const fs::path data = data_folder("openmoo2-name-letters-classic");
    const fs::path file = saved_game(data, german, "M#ll");
    {
        // A game of the Remake in Classic: as it is, and its next save still says German.
        const auto g = open(data, file, english, save::SidecarMode::classic);
        CHECK(g->session.save->stars[0].name == "M#ll");
        CHECK(app::read_save_slot(file, 1, app::names_shown(g->session)).name == "M#ll");
        CHECK(app::make_sidecar(g->session).names_language == german);
        // Its recording goes on with the names as they are, so its next turn is played again as it was.
        const app::ReplayRecord* record = g->session.replay.record();
        REQUIRE(record != nullptr);
        REQUIRE_FALSE(record->entries.empty());
        const auto part = app::parse_replay_part(record->entries.back().data);
        REQUIRE(part.has_value());
        app::ReplayBytes image(record->tables.image_size, 0);
        REQUIRE(app::apply_replay_patch(image, part->start));
        CHECK(save::parse_save(image, "part", record->tables.layout()).value().stars[0].name == "M#ll");
    }
    // A save of the original does not say its language, in neither mode.
    auto read = save::load_save_with_sidecar(file);
    REQUIRE(read.has_value());
    const fs::path original = data / "SAVE2.GAM";
    REQUIRE(save::write_original_save_file(original, read->save).has_value());
    for (const save::SidecarMode mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const auto g = open(data, original, english, mode);
        CHECK(names_of(*g->session.save) == std::vector<std::string>(7, "M#ll"));
        CHECK_FALSE(app::make_sidecar(g->session).names_language.has_value());
        CHECK(g->session.names_unknown);
    }
}
