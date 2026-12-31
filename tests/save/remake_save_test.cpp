// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake save format (#157, docs/design/remake-save.md): container round trip, refusals, import of an original save
// and export back byte for byte, the pinned compatibility hash and a hand-built version 1.0 file. Synthetic data only;
// the real-save case runs only with MOO2_SAVE_DIR.
#include "openmoo2/save/remake_save.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>

#include "../test_tmp.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/person_numbers.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;
namespace fs = std::filesystem;

namespace {

// A synthetic 1.31 save the turn code accepts (as the app tests build it): free colonies, single player, difficulty 2.
SaveFile original_save(std::uint32_t seed = 7) {
    auto parsed = parse_save(test::synthetic_galaxy_save_bytes(seed), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = kFormatVersion;
    for (Colony& c : parsed->colonies) {
        c.owner = kColonyFreeOwner;
        c.raw[0] = kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->tail[0x32698 - kTailOffset] = 0;  // a byte of the message queue, part of the pinned file below
    parsed->header.raw[kDifficultyOffset] = 2;
    parsed->header.description = "Synthetic, test";
    return std::move(*parsed);
}

// The bytes of an original save.
Bytes original_bytes(const SaveFile& s) {
    auto b = serialize_save(s, "s.gam");
    REQUIRE(b.has_value());
    return std::move(*b);
}

// A sidecar with made-up settings.
Sidecar settings() {
    Sidecar sc;
    sc.remake_version = "0.4.2";
    sc.mode = SidecarMode::modern;
    sc.options = {"fix.popup.colony_ship_count", "opt.galaxy.no_nebulae"};
    sc.rules_hash = std::string(64, 'a');
    sc.journal = {"35000 buy 0 2", "35001 research 0 3 1"};
    return sc;
}

// A Remake save imported from a synthetic original save.
RemakeSave imported(std::uint32_t seed = 7) {
    const SaveFile s = original_save(seed);
    const Bytes b = original_bytes(s);
    auto r = from_original_save(s, settings(), kOriginOriginal131, sha256_hex(b), "s.gam");
    REQUIRE(r.has_value());
    r->meta.remake_version = "0.4.2";
    return std::move(*r);
}

// Writes the Remake save; a failure ends the test.
Bytes serialized(const RemakeSave& r) {
    auto b = serialize_remake_save(r, "r.omsave");
    INFO((b ? std::string{} : b.error().message));
    REQUIRE(b.has_value());
    return std::move(*b);
}

// Recomputes the SUMS section of a file whose body a test changed on purpose.
void fix_sums(Bytes& b) {
    Sha256 sha;
    sha.update(std::span<const std::uint8_t>(b.data(), b.size() - 40));
    const Sha256Digest d = sha.finish();
    std::ranges::copy(d, b.end() - 32);
}

// Byte offset of the first section with `tag`.
std::size_t find_section(const Bytes& b, std::string_view tag) {
    std::size_t pos = 20;
    while (pos + 8 <= b.size()) {
        if (std::equal(tag.begin(), tag.end(), b.begin() + static_cast<std::ptrdiff_t>(pos))) {
            return pos;
        }
        const std::uint32_t len =
            static_cast<std::uint32_t>(b[pos + 4]) | (static_cast<std::uint32_t>(b[pos + 5]) << 8) |
            (static_cast<std::uint32_t>(b[pos + 6]) << 16) | (static_cast<std::uint32_t>(b[pos + 7]) << 24);
        pos += 8 + len;
    }
    FAIL_CHECK("section " << tag << " not found");
    return 0;
}

// The file with another value in the line `turns` (or another `key`) of its section GAME.
Bytes with_turns_line(const Bytes& b, std::string_view value, const std::string& key = "turns") {
    const std::size_t at = find_section(b, "GAME") + 8;
    const std::size_t size = b[at - 4] | (static_cast<std::size_t>(b[at - 3]) << 8);  // a small section
    std::string text(b.begin() + static_cast<std::ptrdiff_t>(at), b.begin() + static_cast<std::ptrdiff_t>(at + size));
    const std::size_t line = text.find("\n" + key + " ");
    REQUIRE(line != std::string::npos);
    const std::size_t from = line + key.size() + 2;
    text.replace(from, text.find('\n', from) - from, value);
    Bytes out(b.begin(), b.begin() + static_cast<std::ptrdiff_t>(at));
    out[at - 4] = static_cast<std::uint8_t>(text.size() & 0xFF);
    out[at - 3] = static_cast<std::uint8_t>(text.size() >> 8);
    out.insert(out.end(), text.begin(), text.end());
    out.insert(out.end(), b.begin() + static_cast<std::ptrdiff_t>(at + size), b.end());
    fix_sums(out);
    return out;
}

// The code with which the bytes are refused.
RemakeErrorCode error_of(const Bytes& b) {
    const auto r = parse_remake_save(b, "x.omsave");
    REQUIRE_FALSE(r.has_value());
    return r.error().code;
}

// The value of an environment variable, empty when it is not set.
std::string env_value(const char* name) {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, name) == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

}  // namespace

TEST_CASE("remake save: the settings that became rules are counted (#940)", "[save][remake]") {
    RemakeSave r = imported();
    CHECK(remake_settings_sidecar(r).moved_settings == 0);
    r.meta.moved_settings = 1;
    const auto back = parse_remake_save(serialized(r), "a.omsave");
    REQUIRE(back.has_value());
    CHECK(back->meta.moved_settings == 1);
    CHECK(back->meta.unknown.empty());
    Sidecar beside = remake_settings_sidecar(*back);
    CHECK(beside.moved_settings == 1);
    // Beside the key of own rule tables (#936), and twice through a file: neither is lost or written twice.
    beside.own_rules = true;
    beside.options = {"opt.combat.ship_initiative"};
    for (int round = 0; round < 2; ++round) {
        CAPTURE(round);
        const auto saved =
            from_original_save(original_save(7), beside, kOriginOriginal131, std::string(64, 'c'), "s.gam");
        REQUIRE(saved.has_value());
        const Bytes file = serialized(*saved);
        const std::string text(file.begin(), file.end());
        for (const std::string_view key : {"moved-settings 1\n", "own-rules yes\n"}) {
            INFO(key);
            CHECK(text.find(key) != std::string::npos);
            CHECK(text.find(key) == text.rfind(key));
        }
        const auto loaded = parse_remake_save(file, "a.omsave");
        REQUIRE(loaded.has_value());
        CHECK(loaded->meta.unknown.empty());
        beside = remake_settings_sidecar(*loaded);
        CHECK(beside.moved_settings == 1);
        CHECK(beside.own_rules);
        CHECK(std::ranges::find(beside.options, "opt.combat.ship_initiative") != beside.options.end());
    }
    const SaveFile game = original_save(7);
    const auto again = from_original_save(game, beside, kOriginOriginal131, std::string(64, 'c'), "s.gam");
    REQUIRE(again.has_value());
    CHECK(again->meta.moved_settings == 1);
}

TEST_CASE("remake save: invaders that left before the update are home after a load, once (#1766)", "[save][remake]") {
    constexpr std::size_t kShip = 2;
    SaveFile game = original_save(7);
    auto state = to_turn_state(game);
    REQUIRE(state.has_value());
    // Two ships of size 2 counted as sent out, one of them still on the map.
    state->invaders.built = {};
    state->invaders.deployed = {};  // the made-up save holds noise there
    state->invaders.built[2] = 3;
    state->invaders.deployed[2] = 3;
    state->num_ships = std::max(state->num_ships, static_cast<int>(kShip) + 1);
    for (int i = 0; i < state->num_ships; ++i) {
        state->ships.w8(i, 0x64, 5);
    }
    state->ships.w8(kShip, 0x5D, 8);  // built by the invaders
    state->ships.w8(kShip, 0x63, 8);
    state->ships.w8(kShip, 0x64, 0);
    state->ships.w8(kShip, 0x10, 2);
    REQUIRE_FALSE(apply_turn_state(game, *state).has_value());

    const auto load = [](const RemakeSave& saved) {
        const auto dir = test::unique_root("openmoo2-invaders-home");
        std::filesystem::create_directories(dir);
        const auto file = dir / "a.omsave";
        const Bytes bytes = serialized(saved);
        std::ofstream(file, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        auto loaded = load_save_with_sidecar(file);
        REQUIRE(loaded.has_value());
        return std::move(*loaded);
    };
    const auto after_load = [&game, &load](std::uint32_t turns, bool in_a_turn = false) {
        Sidecar beside = settings();
        beside.turn_calculation = turns;
        if (in_a_turn) {
            beside.turn = {"council-winner -1"};
        }
        const auto saved = from_original_save(game, beside, kOriginOriginal131, std::string(64, 'c'), "s.gam");
        REQUIRE(saved.has_value());
        std::optional<LoadedSave> loaded = load(*saved);
        CHECK(loaded->sidecar->turn_calculation == turns);
        CHECK(loaded->sidecar->turn == beside.turn);
        CHECK(recount_owed(*loaded) == (in_a_turn && turns < 9 ? std::optional{turns} : std::nullopt));
        const int back = recount_invaders_home(*loaded);
        const auto now = to_turn_state(loaded->save);
        REQUIRE(now.has_value());
        return std::pair<int, int>{back, now->invaders.deployed[2]};
    };
    CHECK(after_load(0) == std::pair<int, int>{2, 1});
    CHECK(after_load(8) == std::pair<int, int>{2, 1});
    CHECK(after_load(9) == std::pair<int, int>{0, 3});  // of this version: left alone
    // Saved in the middle of a turn: that turn runs as it was saved.
    CHECK(after_load(0, true) == std::pair<int, int>{0, 3});
    CHECK(after_load(8, true) == std::pair<int, int>{0, 3});
    CHECK(after_load(9, true) == std::pair<int, int>{0, 3});

    // A raider that a player has captured stays counted as sent out, as in the original: nothing comes back.
    {
        SaveFile captured = game;
        auto taken = to_turn_state(captured);
        REQUIRE(taken.has_value());
        taken->ships.w8(kShip, 0x63, 0);
        taken->invaders.deployed[2] = 1;
        REQUIRE_FALSE(apply_turn_state(captured, *taken).has_value());
        const auto saved = from_original_save(captured, settings(), kOriginOriginal131, std::string(64, 'c'), "s.gam");
        REQUIRE(saved.has_value());
        LoadedSave loaded = load(*saved);
        CHECK(recount_invaders_home(loaded) == 0);
    }

    // The same game exported to the original's format (#2316): its sidecar names no number, so it is counted, too. A
    // save of the original and a game of Classic stay as they are, also when the program takes them over.
    for (const std::string_view kind : {"export", "classic", "bare"}) {
        INFO(kind);
        const auto dir = test::unique_root("openmoo2-invaders-export");
        std::filesystem::create_directories(dir);
        const auto file = dir / "SAVE1.GAM";
        Sidecar beside = settings();
        if (kind == "classic") {
            beside.mode = SidecarMode::classic;
            beside.options.clear();
        }
        const std::string error = write_save_with_sidecar(file, game, beside);
        INFO(error);
        REQUIRE(error.empty());
        if (kind == "bare") {
            std::filesystem::remove(sidecar_path(file));
        }
        auto loaded = load_save_with_sidecar(file);
        REQUIRE(loaded.has_value());
        CHECK(loaded->sidecar.has_value() == (kind != "bare"));
        CHECK(loaded->exported == (kind == "export"));
        CHECK_FALSE(recount_owed(*loaded).has_value());
        if (kind != "export") {
            if (!loaded->sidecar) {
                loaded->sidecar = Sidecar{};
            }
            loaded->sidecar->mode = SidecarMode::modern;
        }
        CHECK(recount_invaders_home(*loaded) == (kind == "export" ? 2 : 0));
        const auto now = to_turn_state(loaded->save);
        REQUIRE(now.has_value());
        CHECK(now->invaders.deployed[2] == (kind == "export" ? 1 : 3));
    }

    // A program of before the key keeps the line as it was and plays on: the date beside the number gives it away. So
    // does a number without a date.
    Sidecar beside = settings();
    beside.turn_calculation = 9;
    const auto saved = from_original_save(game, beside, kOriginOriginal131, std::string(64, 'c'), "s.gam");
    REQUIRE(saved.has_value());
    const std::uint32_t date = saved->stardate_x10;
    const Bytes bytes = serialized(*saved);
    CHECK(with_turns_line(bytes, std::format("9 {}", date)) == bytes);  // what this program writes
    for (const auto& [line, back] : std::vector<std::pair<std::string, int>>{
             {std::format("9 {}", date), 0}, {std::format("9 {}", date - 10), 2}, {"9", 2}}) {
        INFO("turns " << line);
        const auto read = parse_remake_save(with_turns_line(bytes, line), "s.omsave");
        REQUIRE(read.has_value());
        CHECK(read->turn_calculation == (back == 0 ? 9U : 0U));
        LoadedSave loaded = load(*read);
        CHECK(recount_invaders_home(loaded) == back);
    }
    for (const char* bad : {"", "x 1", "9 ", "9 x", "9 1 2", " 9"}) {
        INFO("turns [" << bad << "]");
        CHECK_FALSE(parse_remake_save(with_turns_line(bytes, bad), "s.omsave").has_value());
    }
}

TEST_CASE("remake save: the language of the names holds for the date beside it (#2149)", "[save][remake][names]") {
    auto game = parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(game.has_value());
    game->header.colony_slot_high_water = 10;
    Sidecar beside = settings();
    const auto of = [&] {
        const auto made = from_original_save(*game, beside, kOriginOriginal131, std::string(64, 'c'), "s.gam");
        INFO((made ? std::string{} : made.error().message));
        REQUIRE(made.has_value());
        return *made;
    };
    // A save without it is written as before.
    const std::string key = "\nnames ";
    const Bytes without = serialized(of());
    CHECK(std::ranges::search(without, key).empty());
    beside.names_language = DataLanguage::french;
    const RemakeSave saved = of();
    const std::uint32_t date = saved.stardate_x10;
    const Bytes bytes = serialized(saved);
    CHECK(with_turns_line(bytes, std::format("fr {}", date), "names") == bytes);
    // An older program keeps the line and plays on, perhaps with other data; a language of tomorrow says nothing.
    for (const auto& [line, said] : std::vector<std::pair<std::string, std::optional<DataLanguage>>>{
             {std::format("fr {}", date), DataLanguage::french},
             {std::format("de {}", date), DataLanguage::german},
             {std::format("de {}", date + 10), std::nullopt},
             {std::format("auto {}", date), std::nullopt},
             {std::format("pl {}", date), std::nullopt}}) {
        INFO(line);
        const auto read = parse_remake_save(with_turns_line(bytes, line, "names"), "s.omsave");
        REQUIRE(read.has_value());
        CHECK(read->names_language == said);
        CHECK(remake_settings_sidecar(*read).names_language == said);
        CHECK(to_game_save(*read).value() == to_game_save(saved).value());
    }
    // That nobody knows it holds for every date, and is written again.
    for (const std::uint32_t at : {date, date + 10}) {
        const auto read = parse_remake_save(with_turns_line(bytes, std::format("unknown {}", at), "names"), "s.omsave");
        REQUIRE(read.has_value());
        CHECK_FALSE(read->names_language.has_value());
        CHECK(read->names_unknown);
        CHECK(remake_settings_sidecar(*read).names_unknown);
        CHECK(serialized(*read) == with_turns_line(bytes, std::format("unknown {}", date), "names"));
    }
    for (const char* bad : {"", "fr", "fr x", "fr "}) {
        INFO("names [" << bad << "]");
        CHECK_FALSE(parse_remake_save(with_turns_line(bytes, bad, "names"), "s.omsave").has_value());
    }
}

TEST_CASE("remake save: the lines of a newer sidecar stay when the Remake takes the game over (#1220)",
          "[save][remake][sidecar]") {
    Sidecar beside = settings();
    beside.format_version = kSidecarRulesVersion + 1;
    // The second has the name of a key of META; the last two are nothing a Remake save can hold.
    beside.unknown = {{"later-thing", "a b  c"},
                      {"mod", "no hash"},
                      {"later-empty", ""},
                      {"later-long", std::string(100'000, 'x')},
                      {"later-latin", "\xE4"}};
    const KeptParts::Keys expected = {
        {std::string{kSidecarLineKey}, std::format("{} later-thing a b  c", beside.format_version)},
        {std::string{kSidecarLineKey}, std::format("{} mod no hash", beside.format_version)},
        {std::string{kSidecarLineKey}, std::format("{} later-empty ", beside.format_version)}};
    // Saved, loaded and saved again: always there, and once.
    for (int round = 0; round < 3; ++round) {
        CAPTURE(round);
        const auto saved = from_original_save(original_save(), beside, kOriginOriginal131, "", "s.gam");
        REQUIRE(saved.has_value());
        const auto back = parse_remake_save(serialized(*saved), "r.omsave");
        REQUIRE(back.has_value());
        CHECK(back->meta.unknown == expected);
        CHECK(back->meta.mods.empty());
        beside = remake_settings_sidecar(*back);
        CHECK(beside.unknown.empty());
    }
    // As many as anybody likes: the game can always be saved.
    beside = settings();
    beside.unknown.assign(3000, {"later", std::string(1000, 'y')});
    const auto many = from_original_save(original_save(), beside, kOriginOriginal131, "", "s.gam");
    REQUIRE(many.has_value());
    CHECK(many->meta.unknown.size() > 200);
    CHECK(many->meta.unknown.size() < 300);
    CHECK_FALSE(serialized(*many).empty());
    // Short ones: what stands around each line counts, too.
    beside.unknown.assign(70'000, {"a", ""});
    const auto short_lines = from_original_save(original_save(), beside, kOriginOriginal131, "", "s.gam");
    REQUIRE(short_lines.has_value());
    CHECK(short_lines->meta.unknown.size() > 10'000);
    CHECK_FALSE(serialized(*short_lines).empty());
}

TEST_CASE("remake save: an original save imports, round-trips and exports byte for byte", "[save][remake]") {
    const SaveFile s = original_save();
    const Bytes orig = original_bytes(s);
    const RemakeSave r = imported();
    CHECK(r.meta.origin == kOriginOriginal131);
    CHECK(r.meta.origin_sha256 == sha256_hex(orig));
    CHECK(r.meta.options == sim::saved_options(sim::rule_option_registry(), settings().options));
    CHECK(r.journal == settings().journal);
    CHECK(r.description == "Synthetic, test");
    CHECK(r.tables.size() == 7);
    REQUIRE(r.table("colony") != nullptr);
    CHECK(r.table("colony")->count == 10);
    CHECK(r.table("ship")->slots() == kShipSlots);
    CHECK(r.table("event")->slots() == 36);

    const Bytes file = serialized(r);
    REQUIRE(is_remake_save(file));
    const auto back = parse_remake_save(file, "r.omsave");
    REQUIRE(back.has_value());
    CHECK(*back == r);
    CHECK(serialized(*back) == file);

    const auto exported = to_original_save(*back, "r.omsave");
    REQUIRE(exported.has_value());
    CHECK(original_bytes(*exported) == orig);
    CHECK(serialize_original_save(*exported, "out.gam").has_value());
    const Sidecar sc = remake_settings_sidecar(*back);
    CHECK(sc.mode == SidecarMode::modern);
    CHECK(sc.options == settings().options);
    CHECK(sc.journal == settings().journal);
}

TEST_CASE("remake save: what the Remake always did stays on in a game that does not know its switch (#1030)",
          "[save][remake][rules]") {
    const auto registry = sim::rule_option_registry();
    std::vector<std::string> always;
    for (const sim::RuleOptionDef& d : registry) {
        if (d.remake_always) {
            always.emplace_back(d.id);
        }
    }
    // Off on purpose: the save says so, and it is off after loading.
    RemakeSave none = imported();
    none.meta.options = sim::saved_options(registry, {});
    CHECK(none.meta.options.size() ==
          sim::preset_options(registry, sim::RuleMode::remake, sim::RulePreset::recommended).size());
    auto back = parse_remake_save(serialized(none), "none.omsave");
    REQUIRE(back.has_value());
    CHECK(remake_settings_sidecar(*back).options.empty());
    // A save of an older program does not say it: everything is on that this program did without a switch.
    none.meta.options.clear();
    back = parse_remake_save(serialized(none), "old.omsave");
    REQUIRE(back.has_value());
    CHECK(remake_settings_sidecar(*back).options == always);
}

TEST_CASE("remake save: a game begun with the old switch lets a foreign outpost be settled again (#1062)",
          "[save][remake][rules]") {
    const auto registry = sim::rule_option_registry();
    const auto after_loading = [](const std::vector<std::string>& in_the_file) {
        RemakeSave game = imported();
        game.meta.options = in_the_file;
        const auto back = parse_remake_save(serialized(game), "before.omsave");
        REQUIRE(back.has_value());
        return remake_settings_sidecar(*back).options;
    };
    const auto on = [](const std::vector<std::string>& options, std::string_view id) {
        return std::ranges::find(options, id) != options.end();
    };
    // As batch 138 wrote a game with the recommended rules: the ids alone, nothing about what is off.
    const auto usual = after_loading(preset_options(registry, sim::RuleMode::remake, sim::RulePreset::recommended));
    CHECK(on(usual, "fix.colony.base_needs_place"));
    CHECK_FALSE(on(usual, "fix.colony.foreign_outpost_safe"));
    // A game begun with nothing in which the player had ticked the old switch keeps the rule.
    const auto by_hand = after_loading({"fix.colony.base_needs_place"});
    CHECK(on(by_hand, "fix.colony.foreign_outpost_safe"));
    // Saved and loaded once more, both stay as they are.
    CHECK(on(after_loading(sim::saved_options(registry, by_hand)), "fix.colony.foreign_outpost_safe"));
    CHECK_FALSE(on(after_loading(sim::saved_options(registry, usual)), "fix.colony.foreign_outpost_safe"));
}

TEST_CASE("remake save: a game with as many options as a file may name can be saved again (#1064)",
          "[save][remake][rules]") {
    const auto registry = sim::rule_option_registry();
    std::vector<std::string> unknown;
    std::vector<std::string> twice(kMostRuleNames, "fix.popup.colony_ship_count");
    for (std::size_t k = 0; k < kMostRuleNames; ++k) {
        unknown.push_back(std::format("{}opt.unknown.n{}", k % 2 == 0 ? "" : "-", k));
    }
    for (const std::vector<std::string>& names : {unknown, twice}) {
        RemakeSave game = imported();
        game.meta.options = names;
        const auto back = parse_remake_save(serialized(game), "many.omsave");
        REQUIRE(back.has_value());
        // Loaded, every switch of ours that is off switched on by the player or not, and saved again.
        std::vector<std::string> options = remake_settings_sidecar(*back).options;
        CHECK(std::ranges::count(options, names.front()) == 1);
        for (const bool all_on : {false, true}) {
            for (const sim::RuleOptionDef& d : registry) {
                if (all_on && std::ranges::find(options, d.id) == options.end()) {
                    options.emplace_back(d.id);
                }
            }
            game.meta.options = sim::saved_options(registry, options);
            const auto file = serialize_remake_save(game, "again.omsave");
            REQUIRE(file.has_value());
            CHECK(parse_remake_save(*file, "again.omsave").has_value());
        }
    }
    // The few unknown names of a newer program all stay, in their order.
    RemakeSave game = imported();
    game.meta.options = {"opt.later.one", "-opt.later.two"};
    const std::vector<std::string> kept = remake_settings_sidecar(game).options;
    CHECK(std::ranges::count(kept, "opt.later.one") == 1);
    CHECK(kept.back() == "-opt.later.two");
}

TEST_CASE("remake save: the invaders' tables travel in the GAME section and the settings sidecar (#223)",
          "[save][remake]") {
    const SaveFile s = original_save();
    CHECK(imported().invader_prices.empty());
    Sidecar with = settings();
    with.invader_prices = "5 6 7 8 9 0 0 0 0 1 2 3 4 5 0 0 0 0 1";
    auto r = from_original_save(s, with, kOriginOriginal131, "", "s.gam");
    REQUIRE(r.has_value());
    CHECK(r->invader_prices == with.invader_prices);
    const Bytes file = serialized(*r);
    const auto back = parse_remake_save(file, "r.omsave");
    REQUIRE(back.has_value());
    CHECK(back->invader_prices == with.invader_prices);
    CHECK(back->game_unknown.empty());
    CHECK(remake_settings_sidecar(*back).invader_prices == with.invader_prices);
    // The original's file does not change.
    const auto exported = to_original_save(*back, "r.omsave");
    REQUIRE(exported.has_value());
    CHECK(original_bytes(*exported) == original_bytes(s));
    // A damaged table is refused on reading.
    RemakeSave bad = *r;
    bad.invader_prices = "1 2";
    CHECK_FALSE(serialize_remake_save(bad, "bad").has_value());
}

TEST_CASE("remake save: the turn state of the import equals the original's", "[save][remake]") {
    const SaveFile s = original_save(11);
    const auto exported = to_original_save(*parse_remake_save(serialized(imported(11)), "r"), "r");
    REQUIRE(exported.has_value());
    const auto a = to_turn_state(s, "a");
    const auto b = to_turn_state(*exported, "b");
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    CHECK(a->players.bytes() == b->players.bytes());
    CHECK(a->colonies.bytes() == b->colonies.bytes());
    CHECK(a->planets.bytes() == b->planets.bytes());
    CHECK(a->stars.bytes() == b->stars.bytes());
    CHECK(a->leaders.bytes() == b->leaders.bytes());
    CHECK(a->events.bytes() == b->events.bytes());
    CHECK(a->ships.bytes() == b->ships.bytes());
    CHECK(a->rng.seed() == b->rng.seed());
    CHECK(a->stardate == b->stardate);
    CHECK(a->num_colonies == b->num_colonies);
    CHECK(a->num_ships == b->num_ships);
    CHECK(a->difficulty == b->difficulty);
}

TEST_CASE("remake save: named values are the game, the blocks follow them on export", "[save][remake]") {
    RemakeSave r = imported();
    r.stardate_x10 = 0x0001'0005;  // above 16 bits: the original's field is a u32
    r.rng_state = 0xDEADBEEF;
    r.save_slot = 3;
    r.description = "Caf\xC3\xA9 game";  // UTF-8 e-acute: Latin-1 0xE9 in the original
    const auto out = to_original_save(r, "r");
    REQUIRE(out.has_value());
    const Bytes b = original_bytes(*out);
    CHECK(b[0x29] == 0x05);
    CHECK(b[0x2B] == 0x01);
    CHECK(out->header.rng_seed == 0xDEADBEEF);
    CHECK(out->header.save_counter == 3);
    CHECK(out->header.description == "Caf\xE9 game");
}

TEST_CASE("remake save: export refuses what the original cannot hold", "[save][remake]") {
    RemakeSave r = imported();
    SECTION("more ship slots") {
        auto& ships = *std::ranges::find(r.tables, std::string{"ship"}, &RemakeTable::name);
        ships.records.resize(ships.records.size() + kShipSize * 100);
        // A larger game is a valid Remake save (#163) ...
        const auto parsed = parse_remake_save(serialized(r), "r");
        REQUIRE(parsed.has_value());
        CHECK(parsed->table("ship")->slots() == 600);
        // ... that does not fit the original.
        const auto out = to_original_save(*parsed, "r");
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error().code == RemakeErrorCode::does_not_fit);
        CHECK(out.error().message.find("table ship has 600 slots, the original holds 500") != std::string::npos);
    }
    SECTION("a character outside Latin-1") {
        r.description = "\xE2\x82\xAC";  // euro sign
        const auto out = to_original_save(r, "r");
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error().message.find("U+20AC") != std::string::npos);
    }
    SECTION("a description longer than the field") {
        r.description = std::string(37, 'x');
        CHECK_FALSE(to_original_save(r, "r").has_value());
    }
    SECTION("a missing table") {
        r.tables.pop_back();
        const auto out = to_original_save(r, "r");
        REQUIRE_FALSE(out.has_value());
        CHECK(out.error().message.find("table event is missing") != std::string::npos);
    }
}

TEST_CASE("remake save: damaged and foreign files are refused with a reason", "[save][remake]") {
    const Bytes good = serialized(imported());
    SECTION("not a Remake save") {
        CHECK(error_of(original_bytes(original_save())) == RemakeErrorCode::not_remake_save);
        CHECK(error_of(Bytes{}) == RemakeErrorCode::not_remake_save);
    }
    SECTION("every cut is reported, never a crash") {
        for (std::size_t n : {16U, 19U, 20U, 27U, 200U, 5000U}) {
            CHECK(error_of(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n))) ==
                  RemakeErrorCode::truncated);
        }
        CHECK_FALSE(parse_remake_save(Bytes(good.begin(), good.end() - 1), "x").has_value());
    }
    SECTION("a flipped byte fails the checksum") {
        Bytes b = good;
        b[b.size() / 2] ^= 0x40U;
        CHECK(error_of(b) == RemakeErrorCode::checksum);
    }
    SECTION("a newer major version is refused, a newer minor one is read") {
        Bytes b = good;
        b[16] = 2;
        fix_sums(b);
        const auto r = parse_remake_save(b, "x");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == RemakeErrorCode::newer_format);
        CHECK(r.error().message.find("format 2.0") != std::string::npos);
        b[16] = 1;
        b[18] = 7;
        fix_sums(b);
        const auto minor = parse_remake_save(b, "x");
        REQUIRE(minor.has_value());
        CHECK(minor->from_newer);
        CHECK(minor->format_minor == 7);
    }
    SECTION("bytes after SUMS") {
        Bytes b = good;
        b.push_back(0);
        CHECK(error_of(b) == RemakeErrorCode::bad_structure);
    }
    SECTION("an unknown critical section is refused, an unknown ancillary one kept") {
        Bytes b = good;
        const std::size_t at = find_section(b, "jrnl");
        b[at] = 'J';  // "Jrnl": critical and unknown
        fix_sums(b);
        CHECK(error_of(b) == RemakeErrorCode::unknown_section);
        b[at] = 'x';  // "xrnl": ancillary and unknown
        fix_sums(b);
        const auto r = parse_remake_save(b, "x");
        REQUIRE(r.has_value());
        CHECK(r->journal.empty());
        REQUIRE(r->unknown_sections.size() == 1);
        CHECK(r->unknown_sections[0].payload.size() == 35);
        const auto again = parse_remake_save(serialized(*r), "x");
        REQUIRE(again.has_value());
        CHECK(again->unknown_sections == r->unknown_sections);
    }
    SECTION("more sections than a game has are refused, not read one by one (#1061)") {
        const auto with = [&good](std::size_t more) {
            Bytes b(good.begin(), good.end() - 40);
            for (std::size_t k = 0; k < more; ++k) {
                constexpr std::string_view kEmpty{"xtra\0\0\0\0", 8};
                b.insert(b.end(), kEmpty.begin(), kEmpty.end());
            }
            b.insert(b.end(), good.end() - 40, good.end());
            fix_sums(b);
            return b;
        };
        CHECK(error_of(with(1000)) == RemakeErrorCode::too_large);
        CHECK(error_of(with(901)) == RemakeErrorCode::too_large);
        const auto some = parse_remake_save(with(900), "x");
        REQUIRE(some.has_value());
        CHECK(some->unknown_sections.size() == 900);
        CHECK(serialize_remake_save(*some, "x").has_value());
        RemakeSave many = *some;
        many.unknown_sections.resize(901, many.unknown_sections.front());
        const auto refused = serialize_remake_save(many, "x");
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().code == RemakeErrorCode::too_large);
    }
    SECTION("a newer record layout and a wrong record size") {
        Bytes b = good;
        const std::size_t at = find_section(b, "TABL") + 8 + 1 + 6;  // the layout of the first table (colony)
        b[at] = 3;
        fix_sums(b);
        CHECK(error_of(b) == RemakeErrorCode::newer_layout);
        b[at] = 1;
        b[at + 2] = 0x10;  // record size 0x110 instead of 0x169
        b[at + 3] = 0x01;
        fix_sums(b);
        CHECK(error_of(b) == RemakeErrorCode::bad_value);
    }
}

TEST_CASE("remake save: the writer refuses what would not parse back", "[save][remake]") {
    RemakeSave r = imported();
    SECTION("waiting items, exploring ships and windows larger than their section may be (#1045)") {
        const std::vector<std::string> many(kRemakeMaxTextSection / 8 + 1, "0 12 34");
        for (const auto lines : {&RemakeSave::build_waits, &RemakeSave::scouts, &RemakeSave::windows}) {
            RemakeSave large = r;
            large.*lines = many;
            const auto refused = serialize_remake_save(large, "x");
            REQUIRE_FALSE(refused.has_value());
            CHECK(refused.error().code == RemakeErrorCode::too_large);
            (large.*lines).pop_back();  // exactly as much as may be
            const auto fits = serialize_remake_save(large, "x");
            REQUIRE(fits.has_value());
            CHECK(parse_remake_save(*fits, "x").has_value());
        }
    }
    SECTION("more options or overlays than a game can have (#1064)") {
        for (const auto names : {&RemakeMeta::options, &RemakeMeta::overlays}) {
            RemakeSave many = r;
            (many.meta.*names).assign(kMostRuleNames, "opt.ui.two");
            const auto fits = serialize_remake_save(many, "x");
            REQUIRE(fits.has_value());
            CHECK(parse_remake_save(*fits, "x").has_value());
            (many.meta.*names).emplace_back("opt.ui.three");
            const auto refused = serialize_remake_save(many, "x");
            REQUIRE_FALSE(refused.has_value());
            CHECK(refused.error().code == RemakeErrorCode::too_large);
        }
    }
    SECTION("bad version") {
        r.meta.remake_version = "1.2";
        CHECK_FALSE(serialize_remake_save(r).has_value());
    }
    SECTION("line break in a text") {
        r.description = "two\nlines";
        CHECK_FALSE(serialize_remake_save(r).has_value());
    }
    SECTION("a kept key that is a known one") {
        r.meta.unknown.emplace_back("origin", "x");
        CHECK_FALSE(serialize_remake_save(r).has_value());
    }
    SECTION("unknown generator") {
        r.generator = "other";
        CHECK_FALSE(serialize_remake_save(r).has_value());
    }
    SECTION("a count above the slots") {
        r.tables[0].count = 251;
        CHECK_FALSE(serialize_remake_save(r).has_value());
    }
    SECTION("kept keys and mods round-trip") {
        r.meta.unknown.emplace_back("future-key", "some value");
        r.meta.mods.push_back({.id = "my-mod", .version = "1.0.0", .sha256 = std::string(64, 'b')});
        r.game_unknown.emplace_back("galaxy-shape", "ring");
        const auto back = parse_remake_save(serialized(r), "r");
        REQUIRE(back.has_value());
        CHECK(*back == r);
    }
}

TEST_CASE("remake save: compatibility of format 1.0", "[save][remake][compat]") {
    // Pinned: the writer's output for this fixed game. A change here means the format changed: bump the format or a
    // layout version, add a migration and a new compatibility case (docs/design/remake-save.md "Compatibility").
    // Since #1030 the list `option` also names what is off, with a minus before it: no new format, because an older
    // program keeps such a line and reads nothing from it. Without those lines the file is the one of before.
    // The pinned value is that one, so another marked switch does not look like another format.
    RemakeSave game = imported();
    std::erase_if(game.meta.options, [](const std::string& option) { return option.starts_with('-'); });
    CHECK(sha256_hex(serialized(game)) == "23eeebf7a56345826d3b7e045a15fb95e121f375c299e32fa990215bb80db917");

    // A version 1.0 file built here byte by byte (not by the writer) loads in every later release.
    Bytes b(kRemakeMagic.begin(), kRemakeMagic.end());
    const auto u16 = [&](std::uint16_t v) {
        b.push_back(static_cast<std::uint8_t>(v & 0xFFU));
        b.push_back(static_cast<std::uint8_t>(v >> 8));
    };
    const auto u32 = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
        }
    };
    const auto section = [&](std::string_view tag, std::string_view payload) {
        b.insert(b.end(), tag.begin(), tag.end());
        u32(static_cast<std::uint32_t>(payload.size()));
        b.insert(b.end(), payload.begin(), payload.end());
    };
    u16(1);
    u16(0);
    section("META", "remake 0.1.0\nruleset classic-1.31\noption fix.popup.colony_ship_count\norigin new-game\n");
    section("GAME", "stardate 35012\nsave-slot 2\ndescription A game\n");
    section("RAND", "generator lcg-1.31\nstate 12345\n");
    std::string event{
        "\x05"
        "event"};
    event += std::string{"\x01\x00\x09\x00\x00\x00\x02\x00\x00\x00\x01\x00\x00\x00", 14};
    event += std::string(18, '\x07');
    section("TABL", event);
    section("jrnl", "35010 buy 0 2\n");
    Sha256 sha;
    sha.update(b);
    const Sha256Digest d = sha.finish();
    section("SUMS", std::string_view{reinterpret_cast<const char*>(d.data()), d.size()});  // NOLINT(*-reinterpret-cast)
    const auto r = parse_remake_save(b, "compat-1.0");
    INFO((r ? std::string{} : r.error().message));
    REQUIRE(r.has_value());
    CHECK(r->meta.remake_version == "0.1.0");
    CHECK(r->meta.options == std::vector<std::string>{"fix.popup.colony_ship_count"});
    CHECK(r->meta.origin == kOriginNewGame);
    CHECK(r->stardate_x10 == 35012);
    CHECK(r->save_slot == 2);
    CHECK(r->description == "A game");
    CHECK(r->rng_state == 12345);
    REQUIRE(r->table("event") != nullptr);
    CHECK(r->table("event")->slots() == 2);
    CHECK(r->table("event")->count == 1);
    CHECK(r->journal == std::vector<std::string>{"35010 buy 0 2"});
    CHECK_FALSE(r->from_newer);
}

TEST_CASE("remake save: files and loading through the program's entry", "[save][remake]") {
    const fs::path dir = test::unique_root("openmoo2-remake-save");
    fs::create_directories(dir);
    const fs::path path = dir / "GAME.omsave";
    REQUIRE(write_remake_save_file(path, imported()).has_value());
    CHECK_FALSE(fs::exists(dir / "GAME.omsave.tmp"));
    const auto read = read_remake_save_file(path);
    REQUIRE(read.has_value());
    CHECK(*read == imported());

    const auto loaded = load_save_with_sidecar(path);
    REQUIRE(loaded.has_value());
    CHECK(loaded->format == SaveFormat::remake);
    CHECK(loaded->mode() == SidecarMode::modern);
    REQUIRE(loaded->remake.has_value());
    CHECK(loaded->remake->origin == kOriginOriginal131);
    CHECK(loaded->sidecar->journal == settings().journal);
    CHECK(original_bytes(loaded->save) == original_bytes(original_save()));

    // More star slots (a larger Remake galaxy, #163 step 1) load; a table the game cannot hold yet (more ship slots) is
    // refused with the reason, never half loaded.
    RemakeSave big = imported();
    auto& stars = *std::ranges::find(big.tables, std::string{"star"}, &RemakeTable::name);
    stars.records.resize(stars.records.size() + kStarSize * 8);
    REQUIRE(write_remake_save_file(dir / "BIG.omsave", big).has_value());
    const auto larger = load_save_with_sidecar(dir / "BIG.omsave");
    REQUIRE(larger.has_value());
    CHECK(larger->save.stars.size() == 80);
    CHECK(check_original_layout(larger->save, "BIG").has_value());
    auto& ships = *std::ranges::find(big.tables, std::string{"ship"}, &RemakeTable::name);
    ships.records.resize(ships.records.size() + kShipSize * 10);
    REQUIRE(write_remake_save_file(dir / "WIDE.omsave", big).has_value());
    const auto refused = load_save_with_sidecar(dir / "WIDE.omsave");
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().code == SaveErrorCode::remake_save);
    CHECK(refused.error().message.find("table ship has 510 slots") != std::string::npos);

    // write_remake_game: the program's writer (settings + origin).
    REQUIRE(write_remake_game(dir / "NEW.omsave", original_save(), settings(), kOriginNewGame, "").empty());
    const auto fresh = read_remake_save_file(dir / "NEW.omsave");
    REQUIRE(fresh.has_value());
    CHECK(fresh->meta.origin == kOriginNewGame);
    CHECK(fresh->meta.origin_sha256.empty());
    CHECK(fresh->meta.remake_version == "0.4.2");
    CHECK(fresh->meta.rules_hash == std::string(64, 'a'));
}

TEST_CASE("remake save: real saves convert and export byte for byte (needs MOO2_SAVE_DIR)", "[save][remake][data]") {
    const std::string dir_env = env_value("MOO2_SAVE_DIR");
    if (dir_env.empty()) {
        SKIP("MOO2_SAVE_DIR is not set");
    }
    std::size_t done = 0;
    for (const auto& e : fs::recursive_directory_iterator(dir_env)) {
        std::string ext = e.path().extension().string();
        std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!e.is_regular_file() || ext != ".gam") {
            continue;
        }
        INFO(e.path().generic_string());
        std::ifstream in(e.path(), std::ios::binary);
        const Bytes data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        const auto parsed = parse_save(data, "real");
        REQUIRE(parsed.has_value());
        const auto r = from_original_save(*parsed, std::nullopt, kOriginOriginal131, sha256_hex(data), "real");
        REQUIRE(r.has_value());
        const auto back = parse_remake_save(serialized(*r), "real");
        REQUIRE(back.has_value());
        const auto out = to_original_save(*back, "real");
        REQUIRE(out.has_value());
        CHECK(original_bytes(*out) == data);
        ++done;
    }
    CHECK(done > 0);
}

// The numbers of people at other computers (#1722) in the largest game: they are more than the other lines may be.
TEST_CASE("remake save: the numbers of thirteen people who know everything", "[save][remake][person-numbers]") {
    RemakeSave r = imported();
    for (std::uint8_t person = 0; person < 13; ++person) {
        PersonNumbers numbers;
        for (std::uint16_t n = 0; n < 360; ++n) {
            numbers.planets.push_back(n);
        }
        for (std::uint16_t n = 0; n < 1275; ++n) {
            numbers.colonies.push_back({.planet = static_cast<std::uint16_t>(n % 360), .known = true});
        }
        for (std::uint16_t n = 0; n < 2000; ++n) {
            numbers.ships.push_back({.slot = n, .owner = 12, .builder = 12, .built = 35000, .look = ~std::uint64_t{n}});
        }
        std::ranges::move(number_lines(person, numbers), std::back_inserter(r.person_numbers));
    }
    std::size_t size = 0;
    for (const std::string& line : r.person_numbers) {
        size += line.size() + 1;
    }
    REQUIRE(size > kRemakeMaxTextSection);
    Bytes b = serialized(r);
    const auto back = parse_remake_save(b, "r.omsave");
    INFO((back ? std::string{} : back.error().message));
    REQUIRE(back.has_value());
    CHECK(back->person_numbers == r.person_numbers);
    // A program that does not know the section keeps it whole and writes it back.
    const std::size_t at = find_section(b, "nums");
    b[at] = 'x';
    fix_sums(b);
    const auto older = parse_remake_save(b, "r.omsave");
    REQUIRE(older.has_value());
    REQUIRE(older->unknown_sections.size() == 1);
    CHECK(older->unknown_sections[0].payload.size() == size);
    CHECK(serialized(*older).size() == b.size());
    // The people of a network game (#2766): as they are, and kept by a program that does not know them.
    RemakeSave seats = r;
    seats.net_seats = {"1 elsewhere", "2 elsewhere", "1 news 35010 8 00ff"};
    Bytes with_seats = serialized(seats);
    const auto again = parse_remake_save(with_seats, "r.omsave");
    REQUIRE(again.has_value());
    CHECK(again->net_seats == seats.net_seats);
    CHECK(again->unknown_sections.empty());
    with_seats[find_section(with_seats, "seat")] = 'x';
    fix_sums(with_seats);
    const auto without = parse_remake_save(with_seats, "r.omsave");
    REQUIRE(without.has_value());
    CHECK(without->net_seats.empty());
    CHECK(without->unknown_sections.size() == 1);
    seats.net_seats = {"1 else\nwhere"};
    CHECK_FALSE(serialize_remake_save(seats, "r.omsave").has_value());
    // More than any game has: said with the numbers, by the writer and by the reader.
    const std::vector<std::string> once = r.person_numbers;
    for (std::size_t all = size; all <= kRemakeMaxNumbersSection; all += size) {
        std::ranges::copy(once, std::back_inserter(r.person_numbers));
    }
    const auto refused = serialize_remake_save(r, "r.omsave");
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().code == RemakeErrorCode::too_large);
    INFO(refused.error().message);
    CHECK(refused.error().message.find("numbers of people of ") != std::string::npos);
    CHECK(refused.error().message.find(" bytes, at most 8388608") != std::string::npos);
}
