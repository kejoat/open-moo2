// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A save holds the changed numbers of its game (#158, docs/design/mods.md section 7): the section RULE of a Remake
// save, the lines beside an original save, and a game without a mod whose files stay as they were. Synthetic data only.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;

namespace {

const RuleChangeLines kNumbers{{"council.interval 0 0 20", "economy.building_cost 0 7 45"}};

SaveFile original() {
    auto parsed = parse_save(test::synthetic_galaxy_save_bytes(7), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = kFormatVersion;
    for (Colony& c : parsed->colonies) {
        c.owner = kColonyFreeOwner;
        c.raw[0] = kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    return std::move(*parsed);
}
Sidecar settings(bool with_mod) {
    Sidecar sc;
    sc.remake_version = "0.4.2";
    sc.mode = SidecarMode::modern;
    sc.rules_hash = std::string(64, 'a');
    if (with_mod) {
        sc.rule_changes = kNumbers;
        // The longest id a mod may have is longer than the other names of a save.
        sc.mods = {{.id = "a." + std::string(78, 'b'), .version = "1.0.0", .sha256 = std::string(64, 'c')}};
    }
    return sc;
}
RemakeSave remake(bool with_mod) {
    auto r = from_original_save(original(), settings(with_mod), kOriginNewGame, "", "s.gam");
    INFO((r ? std::string{} : r.error().message));
    REQUIRE(r.has_value());
    return std::move(*r);
}
Bytes written(const RemakeSave& r) {
    auto b = serialize_remake_save(r, "r.omsave");
    INFO((b ? std::string{} : b.error().message));
    REQUIRE(b.has_value());
    return std::move(*b);
}
bool holds(const Bytes& bytes, std::string_view text) {
    return !std::ranges::search(bytes, text, {}, {}, [](char c) { return static_cast<std::uint8_t>(c); }).empty();
}

}  // namespace

TEST_CASE("changed numbers: a Remake save keeps them and names the mods", "[save][remake][mods]") {
    const RemakeSave made = remake(true);
    const Bytes bytes = written(made);
    CHECK(holds(bytes, "RULE"));
    CHECK(holds(bytes, "economy.building_cost 0 7 45\n"));
    const auto read = parse_remake_save(bytes, "r.omsave");
    REQUIRE(read.has_value());
    CHECK(*read == made);
    CHECK(written(*read) == bytes);
    const Sidecar back = remake_settings_sidecar(*read);
    CHECK(back.rule_changes == kNumbers);
    CHECK(back.mods == settings(true).mods);
    CHECK_FALSE(back.kept);  // nothing of the file is unknown here
}

TEST_CASE("changed numbers: a game without a mod has the bytes it always had", "[save][remake][mods]") {
    const Bytes bytes = written(remake(false));
    CHECK_FALSE(holds(bytes, "RULE"));
    CHECK_FALSE(holds(bytes, "mod "));
    const auto text = serialize_sidecar([] {
        Sidecar sc = settings(false);
        sc.save_sha256 = std::string(64, 'b');
        return sc;
    }());
    REQUIRE(text.has_value());
    CHECK(text->starts_with("openmoo2-sidecar 4\n"));
}

TEST_CASE("changed numbers: a mod without its numbers is still one this program cannot give", "[save][remake][mods]") {
    RemakeSave r = remake(false);
    r.meta.mods = settings(true).mods;
    const auto read = parse_remake_save(written(r), "r.omsave");
    REQUIRE(read.has_value());
    const Sidecar back = remake_settings_sidecar(*read);
    CHECK(back.mods.empty());
    REQUIRE(back.kept);
    CHECK(back.kept->mods.size() == 1);
    CHECK_FALSE(to_original_save(*read).has_value());
}

TEST_CASE("changed numbers: lines that are none are refused, in both directions", "[save][remake][mods]") {
    RemakeSave r = remake(true);
    for (const std::vector<std::string>& lines : {std::vector<std::string>{"council.interval 0 0"},
                                                  {"council.interval 0 0 2", "council.interval 0 0 3"},
                                                  {"b 0 0 1", "a 0 0 1"},
                                                  {"COUNCIL 0 0 1"}}) {
        r.rule_changes = RuleChangeLines{lines};
        CHECK_FALSE(serialize_remake_save(r).has_value());
    }
    // The same in a file: a letter of the section is changed, and the reader does not look at the sum.
    Bytes bytes = written(remake(true));
    const auto at = std::ranges::search(bytes, std::string_view{"council.interval"}, {}, {},
                                        [](char c) { return static_cast<std::uint8_t>(c); });
    REQUIRE_FALSE(at.empty());
    *at.begin() = 'X';
    const auto read = parse_remake_save(bytes, "r.omsave", {.check_integrity = false});
    REQUIRE_FALSE(read.has_value());
    CHECK(read.error().message.find("RULE") != std::string::npos);
}

TEST_CASE("changed numbers: a game given back to the original keeps them beside it", "[save][sidecar][mods]") {
    const auto file = to_original_save(remake(true));
    REQUIRE(file.has_value());
    const auto root = test::unique_root("openmoo2-changed-numbers");
    std::filesystem::create_directories(root);
    const auto path = root / "SAVE1.GAM";
    CHECK(write_save_with_sidecar(path, *file, settings(true)).empty());
    const auto text = read_sidecar_text(sidecar_path(path));
    REQUIRE(text.has_value());
    REQUIRE(text->has_value());
    CHECK((*text)->starts_with("openmoo2-sidecar 5\n"));
    const auto loaded = load_save_with_sidecar(path);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->sidecar);
    CHECK(loaded->sidecar->rule_changes == kNumbers);
    CHECK(loaded->sidecar->mods == settings(true).mods);
    std::filesystem::remove_all(root);

    // Classic has none, and mods without a number are a damaged file.
    const auto parse = [&](std::string_view from, std::string_view to) {
        std::string t = **text;
        const std::size_t found = t.find(from);
        REQUIRE(found != std::string::npos);
        t.replace(found, from.size(), to);
        return parse_sidecar(t);
    };
    CHECK(parse("mode modern", "mode modern").has_value());
    CHECK_FALSE(parse("mode modern", "mode classic").has_value());
    CHECK_FALSE(parse("rule council.interval 0 0 20\nrule economy.building_cost 0 7 45\n", "").has_value());
    CHECK_FALSE(parse("rule council.interval 0 0 20", "rule council.interval 0 0 020").has_value());
}
