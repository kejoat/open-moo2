// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A saved game whose rules are not those of the program (#936): what is told, what is refused, and that saving again
// loses nothing of the file. Made-up data only.
#include "openmoo2/app/saved_rules.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

using namespace openmoo2;
using app::RulesAnswer;
namespace fs = std::filesystem;

namespace {

const std::string kHere(64, 'd'), kThere(64, 'a');

// The rules of the running program; `own` = the player's own tables.
std::shared_ptr<const content::GameRules> rules_here(bool own = false) {
    auto rules = std::make_shared<content::GameRules>();
    rules->ruleset = "classic-1.31";
    rules->rules_hash = kHere;
    rules->own = own;
    return rules;
}

// A Remake save on disk, changed by the test, and the options that load it.
struct Saved {
    fs::path file;
    app::Options options;
};
Saved saved_game(const std::string& name, const std::function<void(save::RemakeSave&)>& change) {
    Saved out;
    const fs::path data = test::make_galaxy_data(name + "-data");
    out.file = data / "SAVE1.omsave";
    out.options.data_dir = data.string();
    out.options.load = out.file.string();
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    parsed->header.colony_slot_high_water = 10;
    save::Sidecar settings;
    settings.mode = save::SidecarMode::modern;
    settings.rules_hash = kHere;
    auto remake = save::from_original_save(*parsed, settings, save::kOriginNewGame, "", "s.gam");
    REQUIRE(remake.has_value());
    change(*remake);
    const auto written = save::write_remake_save_file(out.file, *remake);
    INFO((written ? std::string{} : written.error().message));
    REQUIRE(written.has_value());
    return out;
}

// A session of the Remake with these rules.
app::Session remake_session(bool own = false) {
    app::Session s;
    s.game_mode = save::SidecarMode::modern;
    s.rules = rules_here(own);
    return s;
}

// The loaded file as the check sees it, without a file.
save::LoadedSave loaded_with(const std::function<void(save::Sidecar&)>& change) {
    save::LoadedSave out;
    out.format = save::SaveFormat::remake;
    save::Sidecar sc;
    sc.mode = save::SidecarMode::modern;
    const Version v = version();
    sc.remake_version = std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.patch);
    sc.rules_hash = kHere;
    change(sc);
    out.sidecar = std::move(sc);
    return out;
}

RulesAnswer answer(const std::function<void(save::Sidecar&)>& change, bool own = false, bool classic = false) {
    return app::check_saved_rules(loaded_with(change), rules_here(own).get(), Language::english, classic).answer;
}

}  // namespace

TEST_CASE("saved rules: an update of the program is no question, own tables and newer versions are told (#936)",
          "[app][rules]") {
    const auto same = [](save::Sidecar&) {};
    const auto other = [](save::Sidecar& sc) { sc.rules_hash = kThere; };
    const auto other_own = [](save::Sidecar& sc) {
        sc.rules_hash = kThere;
        sc.own_rules = true;
    };
    const auto none = [](save::Sidecar& sc) { sc.rules_hash.clear(); };
    // The same number, or none (an import): nothing, whoever's tables they are.
    CHECK(answer(same) == RulesAnswer::silent);
    CHECK(answer(same, true) == RulesAnswer::silent);
    CHECK(answer([](save::Sidecar& sc) { sc.own_rules = true; }) == RulesAnswer::silent);
    CHECK(answer(none) == RulesAnswer::silent);
    CHECK(answer(none, true) == RulesAnswer::silent);
    // The shipped tables changed between two versions: every save of yesterday. Only the log knows.
    CHECK(answer(other) == RulesAnswer::log);
    // Own tables then or now.
    CHECK(answer(other_own) == RulesAnswer::tell);
    CHECK(answer(other, true) == RulesAnswer::tell);
    CHECK(answer(other_own, true) == RulesAnswer::tell);
    // Saved by a newer version of the program: with other tables, or with a switch this one does not have.
    const auto newer = [](save::Sidecar& sc) { sc.remake_version = "999.0.0"; };
    CHECK(answer(newer) == RulesAnswer::silent);
    CHECK(answer([&](save::Sidecar& sc) {
              newer(sc);
              other(sc);
          }) == RulesAnswer::tell);
    CHECK(answer([&](save::Sidecar& sc) {
              newer(sc);
              sc.options = {"fix.made.up_later"};
          }) == RulesAnswer::tell);
    // A switch this program does not know is told by its name, whatever the version numbers say: two builds of one
    // version can differ, and one of before may have had it.
    const Version v = version();
    const std::string here = std::format("{}.{}.{}", v.major, v.minor, v.patch);
    for (const std::string& by : {here, std::string{"0.0.1"}, std::string{"999.0.0"}}) {
        INFO("saved by " << by);
        const save::LoadedSave strange = loaded_with([&by](save::Sidecar& sc) {
            sc.remake_version = by;
            sc.options = {"fix.made.up_elsewhere"};
        });
        const auto told = app::check_saved_rules(strange, rules_here().get(), Language::english, false);
        CHECK(told.answer == RulesAnswer::tell);
        CHECK(told.log.find("fix.made.up_elsewhere") != std::string::npos);
        CHECK(told.text.find("does not know: fix.made.up_elsewhere") != std::string::npos);
        const auto german = app::check_saved_rules(strange, rules_here().get(), Language::german, false);
        CHECK(german.text.find("nicht kennt: fix.made.up_elsewhere") != std::string::npos);
        CHECK(app::check_saved_rules(strange, rules_here().get(), Language::english, true).answer == RulesAnswer::log);
    }
    // One that was taken out because it did nothing is no news (#1150).
    CHECK(answer([](save::Sidecar& sc) { sc.options = {"fix.events.arrival_without_zoom"}; }) == RulesAnswer::silent);
    // With other tables too, both are said.
    const auto both = app::check_saved_rules(loaded_with([&](save::Sidecar& sc) {
                                                 other_own(sc);
                                                 sc.options = {"fix.made.up_elsewhere"};
                                             }),
                                             rules_here().get(), Language::english, false);
    CHECK(both.text.find("rule tables of its own") != std::string::npos);
    CHECK(both.text.find("fix.made.up_elsewhere") != std::string::npos);
    // Classic has no messages of ours.
    CHECK(answer(other, true, true) == RulesAnswer::log);
    CHECK(answer(other_own, false, true) == RulesAnswer::log);
    // No sidecar at all: a save of the original.
    CHECK(app::check_saved_rules(save::LoadedSave{}, rules_here().get(), Language::english, false).answer ==
          RulesAnswer::silent);
}

TEST_CASE("saved rules: what the program does not have is named, however long the list is (#936)", "[app][rules]") {
    const auto text = [](const std::function<void(save::Sidecar&)>& change, Language language) {
        const auto r = app::check_saved_rules(loaded_with(change), nullptr, language, false);
        CHECK(r.answer == RulesAnswer::refuse);
        CHECK_FALSE(r.log.empty());
        return r.text;
    };
    const auto mod = [](save::Sidecar& sc) {
        save::KeptParts kept;
        kept.mods.push_back({.id = "busy-yards", .version = "1.0.0", .sha256 = std::string(64, 'b')});
        sc.kept = std::make_shared<const save::KeptParts>(std::move(kept));
    };
    CHECK(text(mod, Language::english).find("the mod busy-yards 1.0.0") != std::string::npos);
    CHECK(text(mod, Language::german).find("den Mod busy-yards 1.0.0") != std::string::npos);
    CHECK(
        text([](save::Sidecar& sc) { sc.overlays = {"opt-ring"}; }, Language::english).find("the rule set opt-ring") !=
        std::string::npos);
    CHECK(text([](save::Sidecar& sc) { sc.ruleset = "classic-9"; }, Language::german).find("den Regelsatz classic-9") !=
          std::string::npos);
    // A stranger's file with ten thousand long names: the sentence still fits a box.
    const std::string crowd = text(
        [](save::Sidecar& sc) {
            sc.overlays.assign(10'000, std::string(64, 'x'));
            save::KeptParts kept;
            kept.mods.assign(10'000, {.id = std::string(64, 'y'), .version = std::string(64, '9'), .sha256 = {}});
            sc.kept = std::make_shared<const save::KeptParts>(std::move(kept));
        },
        Language::german);
    CHECK(crowd.size() < 600);
    CHECK(crowd.find("und 9997 weitere") != std::string::npos);
}

TEST_CASE("app: a save that needs a mod or a rule set of its own is refused, the running game goes on (#936)",
          "[app][rules][sidecar]") {
    const std::vector<std::pair<std::string, std::function<void(save::RemakeSave&)>>> cases{
        {"busy-yards 1.0.0",
         [](save::RemakeSave& r) {
             r.meta.mods.push_back({.id = "busy-yards", .version = "1.0.0", .sha256 = std::string(64, 'b')});
         }},
        {"opt-ring", [](save::RemakeSave& r) { r.meta.overlays = {"opt-ring"}; }},
        {"classic-9", [](save::RemakeSave& r) { r.meta.ruleset = "classic-9"; }}};
    for (const auto& [named, change] : cases) {
        INFO(named);
        const Saved needs = saved_game("openmoo2-rules-needs", change);
        const Saved plain = saved_game("openmoo2-rules-plain", [](save::RemakeSave&) {});
        for (const Language language : {Language::english, Language::german}) {
            app::Session s = remake_session();
            s.language = language;
            s.language_chosen = true;  // else it follows the data
            REQUIRE(app::load_into_session(plain.options, s, plain.file).has_value());
            const auto running = s.save;
            const auto refused = app::load_into_session(needs.options, s, needs.file);
            REQUIRE_FALSE(refused.has_value());
            CHECK(refused.error().find(named) != std::string::npos);
            CHECK(refused.error().find(language == Language::german ? "Dieses Spiel braucht" : "This game needs") !=
                  std::string::npos);
            CHECK(s.save == running);
            CHECK(s.rules_notice[0].empty());
        }
        // The list says so before anybody clicks, and still names the game.
        const app::SaveSlot slot = app::read_save_slot(needs.file, 1);
        CHECK(slot.state == app::SlotState::damaged);
        CHECK(slot.needs[0].find(named) != std::string::npos);
        CHECK(slot.needs[1].find("Dieses Spiel braucht") != std::string::npos);
        CHECK(slot.stardate_x10 == app::read_save_slot(plain.file, 1).stardate_x10);
        CHECK(app::read_save_slot(plain.file, 1).state == app::SlotState::ready);
        CHECK(app::read_save_slot(plain.file, 1).needs[0].empty());
    }
}

TEST_CASE("app: a game of yesterday's version loads without a word, a game with own tables says so (#936)",
          "[app][rules][sidecar]") {
    const auto other = [](save::RemakeSave& r) { r.meta.rules_hash = kThere; };
    const Saved yesterday = saved_game("openmoo2-rules-yesterday", other);
    app::Session s = remake_session();
    REQUIRE(app::load_into_session(yesterday.options, s, yesterday.file).has_value());
    CHECK(s.rules_notice[0].empty());
    CHECK(s.data_notice.empty());

    const Saved own = saved_game("openmoo2-rules-own", [&](save::RemakeSave& r) {
        other(r);
        r.meta.own_rules = true;
    });
    app::Session t = remake_session();
    REQUIRE(app::load_into_session(own.options, t, own.file).has_value());
    CHECK(t.rules_notice[0].find("rule tables of its own") != std::string::npos);
    CHECK(t.rules_notice[1].find("mit eigenen Regeltabellen gespielt") != std::string::npos);
    CHECK(t.data_notice.empty());  // this one would hold the windows after a turn back

    // Once is enough while the program runs; a game with yet other tables is another matter.
    t.rules_notice = {};
    REQUIRE(app::load_into_session(own.options, t, own.file).has_value());
    CHECK(t.rules_notice[0].empty());
    const Saved more = saved_game("openmoo2-rules-own-more", [](save::RemakeSave& r) {
        r.meta.rules_hash = std::string(64, 'c');
        r.meta.own_rules = true;
    });
    REQUIRE(app::load_into_session(more.options, t, more.file).has_value());
    CHECK_FALSE(t.rules_notice[0].empty());
    REQUIRE(app::load_into_session(own.options, t, own.file).has_value());
    CHECK(t.rules_notice[0].empty());  // that of the other game is gone with it

    // Saved with the program's tables, the game is an ordinary one again: no sentence at the next load.
    REQUIRE(app::write_game_save(t, *t.save, own.file).empty());
    app::Session again = remake_session();
    REQUIRE(app::load_into_session(own.options, again, own.file).has_value());
    CHECK(again.rules_notice[0].empty());

    // The other way round: the program runs with the player's tables. The mark goes into the save and only then.
    app::Session mine = remake_session(true);
    REQUIRE(app::load_into_session(yesterday.options, mine, yesterday.file).has_value());
    CHECK(mine.rules_notice[0].find("rule tables of your own") != std::string::npos);
    REQUIRE(app::write_game_save(mine, *mine.save, yesterday.file).empty());
    const auto marked = save::read_remake_save_file(yesterday.file);
    REQUIRE(marked.has_value());
    CHECK(marked->meta.own_rules);
    CHECK(marked->meta.rules_hash == kHere);
    const auto unmarked = save::read_remake_save_file(own.file);
    REQUIRE(unmarked.has_value());
    CHECK_FALSE(unmarked->meta.own_rules);

    // Classic shows nothing.
    app::Session classic = remake_session();
    classic.game_mode = save::SidecarMode::classic;
    classic.program_mode = save::SidecarMode::classic;
    const Saved for_classic = saved_game("openmoo2-rules-classic", [&](save::RemakeSave& r) {
        other(r);
        r.meta.own_rules = true;
    });
    REQUIRE(app::load_into_session(for_classic.options, classic, for_classic.file).has_value());
    CHECK(classic.rules_notice[0].empty());
}

TEST_CASE("app: what a newer program left in a save is still there after loading and saving (#936)",
          "[app][rules][sidecar]") {
    const Saved newer = saved_game("openmoo2-rules-kept", [](save::RemakeSave& r) {
        r.meta.unknown = {{"season", "winter"}, {"season", "summer"}};
        r.game_unknown = {{"galaxy-shape", "ring"}};
        r.rand_unknown = {{"second-state", "77"}};
        r.unknown_sections = {{.tag = {'n', 'e', 'w', '1'}, .payload = {1, 2, 3}},
                              {.tag = {'n', 'e', 'w', '2'}, .payload = {}}};
        r.meta.options = {"fix.made.up_later"};
    });
    const auto before = save::read_remake_save_file(newer.file);
    REQUIRE(before.has_value());
    app::Session s = remake_session();
    const auto map = app::load_into_session(newer.options, s, newer.file);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    // Twice: a save of a save, and of a session that was loaded from it.
    for (int round = 0; round < 2; ++round) {
        REQUIRE(app::write_game_save(s, *s.save, newer.file).empty());
        const auto after = save::read_remake_save_file(newer.file);
        REQUIRE(after.has_value());
        CHECK(after->meta.unknown == before->meta.unknown);
        CHECK(after->game_unknown == before->game_unknown);
        CHECK(after->rand_unknown == before->rand_unknown);
        CHECK(after->unknown_sections == before->unknown_sections);
        // The switch this program does not know; those the Remake always had are on besides (#1030).
        CHECK(std::ranges::count(after->meta.options, "fix.made.up_later") == 1);
        s = remake_session();
        REQUIRE(app::load_into_session(newer.options, s, newer.file).has_value());
    }
    // Another game does not inherit them.
    const Saved plain = saved_game("openmoo2-rules-kept-plain", [](save::RemakeSave&) {});
    REQUIRE(app::load_into_session(plain.options, s, plain.file).has_value());
    REQUIRE(app::write_game_save(s, *s.save, plain.file).empty());
    const auto other = save::read_remake_save_file(plain.file);
    REQUIRE(other.has_value());
    CHECK(other->meta.unknown.empty());
    CHECK(other->unknown_sections.empty());
}

TEST_CASE("app: the newer lines of a sidecar beside a Classic save go back into it (#936)", "[app][rules][sidecar]") {
    const fs::path data = test::make_galaxy_data("openmoo2-rules-sidecar-data");
    const fs::path file = data / "SAVE1.GAM";
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    parsed->header.colony_slot_high_water = 10;
    app::Session writer = remake_session();
    writer.game_mode = save::SidecarMode::classic;
    REQUIRE(app::write_game_save(writer, *parsed, file).empty());
    const auto plain = save::read_sidecar_file(save::sidecar_path(file));
    REQUIRE((plain.has_value() && plain->has_value()));
    CHECK((*plain)->format_version == save::kSidecarFormatVersion);  // as before
    // The same with a line of a later version.
    save::Sidecar later = **plain;
    later.format_version = save::kSidecarFormatVersion + 4;
    later.unknown = {{"view.zoom", "3"}};
    REQUIRE_FALSE(save::write_sidecar_file(save::sidecar_path(file), later).has_value());
    app::Options o;
    o.data_dir = data.string();
    o.load = file.string();
    app::Session s;
    s.game_mode = save::SidecarMode::classic;
    s.rules = rules_here();
    REQUIRE(app::load_into_session(o, s, file).has_value());
    REQUIRE(app::write_game_save(s, *s.save, file).empty());
    const auto kept = save::read_sidecar_file(save::sidecar_path(file));
    REQUIRE((kept.has_value() && kept->has_value()));
    CHECK((*kept)->unknown == later.unknown);
    CHECK((*kept)->format_version == later.format_version);
}

namespace {

// The file with other text in its section META and a right checksum: what no writer of ours would make.
std::vector<std::uint8_t> with_meta(const std::vector<std::uint8_t>& file, std::string_view meta) {
    constexpr std::size_t kStart = 20, kHead = 8;  // magic and version; tag and length of a section
    const auto put32 = [](std::vector<std::uint8_t>& out, std::size_t n) {
        for (int k = 0; k < 4; ++k) {
            out.push_back(static_cast<std::uint8_t>(n >> (8 * k)));
        }
    };
    std::size_t old = 0;
    for (std::size_t k = 0; k < 4; ++k) {
        old |= std::size_t{file[kStart + 4 + k]} << (8 * k);
    }
    std::vector<std::uint8_t> out(file.begin(), file.begin() + kStart + 4);
    put32(out, meta.size());
    out.insert(out.end(), meta.begin(), meta.end());
    out.insert(out.end(), file.begin() + static_cast<std::ptrdiff_t>(kStart + kHead + old), file.end() - 32 - kHead);
    Sha256 sha;
    sha.update(out);
    const Sha256Digest sum = sha.finish();
    for (const char c : std::string_view{"SUMS"}) {
        out.push_back(static_cast<std::uint8_t>(c));
    }
    put32(out, sum.size());
    out.insert(out.end(), sum.begin(), sum.end());
    return out;
}

}  // namespace

TEST_CASE("app: a switch that a newer program has off stays in the save, and nobody is told (#936, #1030)",
          "[app][rules][sidecar]") {
    const std::string off = "-fix.made.up_later";
    const std::string known_off = "-fix.ui.lone_repeat";
    const auto holds = [](const std::vector<std::string>& list, const std::string& id) {
        return std::ranges::count(list, id) == 1;
    };
    // A Remake save.
    const Saved newer = saved_game("openmoo2-rules-off-later", [&](save::RemakeSave& r) {
        r.meta.options = {"fix.ui.queue_moves", off, known_off};
    });
    app::Session s = remake_session();
    for (int round = 0; round < 2; ++round) {
        REQUIRE(app::load_into_session(newer.options, s, newer.file).has_value());
        CHECK(s.rules_notice[0].empty());
        CHECK_FALSE(app::rule_option_on(s, "fix.made.up_later"));
        CHECK_FALSE(app::rule_option_on(s, "fix.ui.lone_repeat"));
        CHECK(app::rule_option_on(s, "fix.ui.queue_moves"));
        REQUIRE(app::write_game_save(s, *s.save, newer.file).empty());
        const auto again = save::read_remake_save_file(newer.file);
        REQUIRE(again.has_value());
        CHECK(holds(again->meta.options, off));
        CHECK(holds(again->meta.options, known_off));
    }
    // An original save with the companion file of a Remake game.
    const fs::path file = newer.file.parent_path() / "WITH.GAM";
    save::Sidecar settings = *s.sidecar;
    settings.mode = save::SidecarMode::modern;
    settings.remake_version = "0.1.0";
    settings.rules_hash = std::string(64, 'a');
    REQUIRE(holds(settings.options, off));
    for (int round = 0; round < 2; ++round) {
        REQUIRE(save::write_save_with_sidecar(file, *s.save, settings).empty());
        const auto read = save::read_sidecar_file(save::sidecar_path(file));
        REQUIRE((read.has_value() && read->has_value()));
        CHECK(holds((*read)->options, off));
        CHECK(holds((*read)->options, known_off));
        const auto loaded = save::load_save_with_sidecar(file);
        REQUIRE((loaded.has_value() && loaded->sidecar.has_value()));
        CHECK(holds(loaded->sidecar->options, off));
        CHECK_FALSE(holds(loaded->sidecar->options, known_off));  // the program knows it: simply off
        settings.options = loaded->sidecar->options;
    }
}

TEST_CASE("app: damaged and hostile rule lines never stop the program or the running game (#936)",
          "[app][rules][sidecar]") {
    std::mt19937 rng(936);
    const auto word = [&rng](std::string_view signs, std::size_t most) {
        std::string out;
        for (std::size_t n = 1 + rng() % most; n > 0; --n) {
            out += signs[rng() % signs.size()];
        }
        return out;
    };
    const auto name = [&] { return word("abz09._-", 64); };
    const auto rubbish = [&] { return word("ab9._- %{}\t\xC3\xA4\xFF\x01", 90); };
    const Saved plain = saved_game("openmoo2-rules-hostile-plain", [](save::RemakeSave&) {});
    std::ifstream in(plain.file, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    app::Session s = remake_session();
    REQUIRE(app::load_into_session(plain.options, s, plain.file).has_value());
    const fs::path hostile = plain.file.parent_path() / "HOSTILE.omsave";
    int loaded = 0, needs = 0, damaged = 0;
    for (int round = 0; round < 400; ++round) {
        // A head that is right, then lines of every kind; now and then one that no name can be.
        std::string meta = "remake " + std::to_string(rng() % 3) + ".0." + std::to_string(rng() % 1'000'000'000U) +
                           "\nruleset " + (rng() % 8 == 0 ? name() : "classic-1.31") + "\norigin new-game\n";
        for (std::size_t n = rng() % 12; n > 0; --n) {
            const std::string text = rng() % 20 == 0 ? rubbish() : name();
            switch (rng() % 7) {
                case 0:
                    meta += rng() % 6 == 0 ? "overlay " + text + "\n" : "";
                    break;
                case 1:
                    meta += rng() % 6 == 0 ? "mod " + text + " " + name() + " " + kThere + "\n" : "";
                    break;
                case 2:
                    meta += "option fix." + text + "\n";
                    break;
                case 3:
                    meta += (rng() % 2 == 0 ? "rules-hash " + kThere : "own-rules " + (rng() % 9 != 0 ? "yes" : text)) +
                            "\n";
                    break;
                case 4:
                    meta += "later-" + std::to_string(rng() % 5) + " " + word("ab %{}s", 3000) + "\n";
                    break;
                default:
                    for (std::size_t more = rng() % 400; more > 0; --more) {
                        meta += "option opt.made.up" + std::to_string(more) + "\n";
                    }
                    break;
            }
        }
        const std::vector<std::uint8_t> file = with_meta(bytes, meta);
        std::ofstream(hostile, std::ios::binary | std::ios::trunc)
            .write(reinterpret_cast<const char*>(file.data()),  // NOLINT(*-reinterpret-cast)
                   static_cast<std::streamsize>(file.size()));
        const app::SaveSlot slot = app::read_save_slot(hostile, 1);
        app::Options o = plain.options;
        const auto map = app::load_into_session(o, s, hostile);
        REQUIRE(s.save != nullptr);
        CHECK(map.has_value() == (slot.state == app::SlotState::ready));
        if (map) {
            ++loaded;
            CHECK(s.rules_notice[0].size() < 600);
            CHECK(s.rules_notice[1].size() < 600);
            // It can always be saved again, with everything it brought.
            const auto before = save::read_remake_save_file(hostile);
            REQUIRE(app::write_game_save(s, *s.save, hostile).empty());
            const auto after = save::read_remake_save_file(hostile);
            REQUIRE((before.has_value() && after.has_value()));
            CHECK(after->meta.unknown == before->meta.unknown);
            // Every switch the file has, also with a minus one this program does not know (#1030).
            for (const std::string& id : before->meta.options) {
                INFO(id);
                CHECK(std::ranges::find(after->meta.options, id) != after->meta.options.end());
            }
        } else {
            (slot.needs[0].empty() ? damaged : needs) += 1;
            CHECK(slot.needs[0].size() < 700);
            CHECK(slot.needs[1].size() < 700);
        }
    }
    INFO(loaded << " loaded, " << needs << " need something, " << damaged << " damaged");
    CHECK(loaded > 50);
    CHECK(needs > 50);
    CHECK(damaged > 20);
}
