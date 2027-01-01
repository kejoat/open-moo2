// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A game of a campaign in the Remake save (#620, sections `CAMP`, `MISN`, `CDEF`): written and read back; without a
// campaign no byte of a save changes; the original's format refuses it.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string_view>

#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;

namespace {

// A Remake save, with the lines and files of a campaign or without.
RemakeSave game(bool campaign) {
    auto parsed = parse_save(test::synthetic_galaxy_save_bytes(3), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = kFormatVersion;
    for (Colony& c : parsed->colonies) {
        c.owner = kColonyFreeOwner;
        c.raw[0] = kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->header.description = "Synthetic, test";
    Sidecar settings;
    settings.mode = SidecarMode::modern;
    settings.remake_version = "0.4.2";
    settings.rules_hash = std::string(64, 'a');
    if (campaign) {
        settings.campaign_run = {"campaign test.small 1.0.0 ab", "seed 7", "level hard", "station first 2"};
        settings.campaign_map = {"goal open 1 3", "variable -4"};
        settings.campaign_files = {1, 0, 0, 0, 255};
    }
    auto r = from_original_save(*parsed, settings, kOriginNewGame, "", "s.gam");
    REQUIRE(r.has_value());
    return *r;
}

bool has_tag(const Bytes& bytes, std::string_view tag) {
    return std::ranges::search(bytes, tag, [](std::uint8_t a, char b) {
               return a == static_cast<std::uint8_t>(b);
           }).begin() != bytes.end();
}

}  // namespace

TEST_CASE("remake save: what a briefing was told with stands in a part that older programs pass over (#2365)",
          "[save][campaign]") {
    RemakeSave save = game(true);
    const auto plain = serialize_remake_save(save, "c.omsave");
    REQUIRE(plain.has_value());
    CHECK_FALSE(has_tag(*plain, "brif"));
    save.campaign_briefing = {"map first 2 0", "value -4"};
    const auto bytes = serialize_remake_save(save, "c.omsave");
    REQUIRE(bytes.has_value());
    CHECK(has_tag(*bytes, "brif"));  // a small first letter: who does not know the part keeps it
    const auto back = parse_remake_save(*bytes, "c.omsave");
    REQUIRE(back.has_value());
    CHECK(back->campaign_briefing == save.campaign_briefing);
    CHECK(back->campaign_map == save.campaign_map);
    CHECK(back->unknown_sections.empty());
    const Sidecar settings = remake_settings_sidecar(*back);
    CHECK(settings.campaign_briefing == save.campaign_briefing);
    // The same for what came later (#2702).
    save.campaign_more = {"map first 2 0", "hired 0 4", "opening"};
    const auto more = serialize_remake_save(save, "c.omsave");
    REQUIRE(more.has_value());
    CHECK(has_tag(*more, "camx"));
    const auto again = parse_remake_save(*more, "c.omsave");
    REQUIRE(again.has_value());
    CHECK(again->campaign_more == save.campaign_more);
    CHECK(again->campaign_briefing == save.campaign_briefing);
    CHECK(again->unknown_sections.empty());
    CHECK(remake_settings_sidecar(*again).campaign_more == save.campaign_more);
    // The ships that came along have a section of their own: a program that does not know it keeps the other (#2885).
    save.campaign_came = {"map first 2 0", "ship 5"};
    const auto came = serialize_remake_save(save, "c.omsave");
    REQUIRE(came.has_value());
    CHECK(has_tag(*came, "came"));
    const auto with_came = parse_remake_save(*came, "c.omsave");
    REQUIRE(with_came.has_value());
    CHECK(with_came->campaign_came == save.campaign_came);
    CHECK(with_came->campaign_more == save.campaign_more);
    CHECK(remake_settings_sidecar(*with_came).campaign_came == save.campaign_came);
    save.campaign_briefing = {"value\n"};
    CHECK_FALSE(serialize_remake_save(save, "c.omsave").has_value());
}

TEST_CASE("remake save: the choice of leaders has its own optional section (#2524)", "[save][campaign]") {
    RemakeSave save = game(true);
    const auto old = serialize_remake_save(save, "c.omsave");
    REQUIRE(old);
    CHECK(parse_remake_save(*old, "c.omsave")->campaign_pick.empty());
    save.campaign_pick = {"map first 2 0", "leader 12"};
    const auto bytes = serialize_remake_save(save, "c.omsave");
    REQUIRE(bytes);
    CHECK(has_tag(*bytes, "pick"));
    const auto back = parse_remake_save(*bytes, "c.omsave");
    REQUIRE(back);
    CHECK(back->campaign_map == save.campaign_map);
    CHECK(back->campaign_run == save.campaign_run);
    CHECK(remake_settings_sidecar(*back).campaign_pick == save.campaign_pick);
    save.campaign_pick = {"leader 12\n"};
    CHECK_FALSE(serialize_remake_save(save, "c.omsave"));
}

TEST_CASE("remake save: a large fleet fits into a campaign run and map", "[save][campaign]") {
    auto save = game(true);
    const std::string line(1024, 's');
    save.campaign_run.assign(1025, line);
    save.campaign_map = save.campaign_run;
    const auto bytes = serialize_remake_save(save, "fleet.omsave");
    REQUIRE(bytes);
    const auto read = parse_remake_save(*bytes, "fleet.omsave");
    REQUIRE(read);
    CHECK(read->campaign_map == save.campaign_map);
    CHECK(read->campaign_run == save.campaign_run);
}

TEST_CASE("remake save: a long campaign keeps repeated designs under the section limit", "[save][campaign]") {
    auto save = game(true);
    sim::FleetShip ship{.design = {.name = "Veteran"}, .drive = 3, .captured = true};
    ship.design.weapons.fill({.weapon = 14, .count = 11, .arc = 16, .mods = 15360, .ammo = 10});
    campaign::Bag bag;
    bag.ships.assign(static_cast<std::size_t>(campaign::kMostWaiting), ship);
    bag.ships.back().design.name = "Last";
    bag.ships.back().experience = 300;
    save.campaign_run = campaign::bag_lines(campaign::kBagWord, bag);
    const auto bytes = serialize_remake_save(save, "fleet.omsave");
    REQUIRE(bytes);
    const auto read = parse_remake_save(*bytes, "fleet.omsave");
    REQUIRE(read);
    campaign::Bag again;
    for (const auto& line : read->campaign_run) {
        if (!campaign::read_bag_line(line, again)) {
            FAIL("bad fleet line: " << line);
        }
    }
    CHECK(again.ships == bag.ships);
}

TEST_CASE("remake save: a game of a campaign is kept", "[save][campaign]") {
    const RemakeSave save = game(true);
    const auto bytes = serialize_remake_save(save, "c.omsave");
    INFO((bytes ? std::string{} : bytes.error().message));
    REQUIRE(bytes.has_value());
    const auto read = parse_remake_save(*bytes, "c.omsave");
    REQUIRE(read.has_value());
    CHECK(read->campaign_run == save.campaign_run);
    CHECK(read->campaign_map == save.campaign_map);
    CHECK(read->campaign_files == save.campaign_files);
    const Sidecar settings = remake_settings_sidecar(*read);
    CHECK(settings.campaign_run == save.campaign_run);
    CHECK(settings.campaign_map == save.campaign_map);
    CHECK(settings.campaign_files == save.campaign_files);
    // The original could play on without the goals: the export says why it cannot.
    const auto original = to_original_save(*read, "c.omsave");
    REQUIRE_FALSE(original.has_value());
    CHECK(original.error().message.find("campaign") != std::string::npos);

    // A run begun again (#2103) has its number in a critical part that programs from before it do not know.
    CHECK_FALSE(has_tag(*bytes, "AGIN"));
    RemakeSave again = save;
    again.campaign_run.emplace_back("again 3");
    const auto numbered = serialize_remake_save(again, "c.omsave");
    REQUIRE(numbered.has_value());
    CHECK(has_tag(*numbered, "AGIN"));
    CHECK_FALSE(has_tag(*numbered, "station first 2\nagain 3"));
    const auto number_read = parse_remake_save(*numbered, "c.omsave");
    REQUIRE(number_read.has_value());
    CHECK(number_read->campaign_run == again.campaign_run);
    CHECK(serialize_remake_save(*number_read, "c.omsave").value() == *numbered);
    // The number of the file it was started from (#465) stands before it, in a critical part of its own, too.
    RemakeSave packed = save;
    packed.campaign_run.push_back("file " + std::string(64, 'c'));
    const auto one = serialize_remake_save(packed, "c.omsave");
    packed.campaign_run.emplace_back("again 3");
    const auto both = serialize_remake_save(packed, "c.omsave");
    REQUIRE((one.has_value() && both.has_value()));
    CHECK_FALSE(has_tag(*bytes, "FILE"));
    CHECK(has_tag(*one, "FILE"));
    CHECK_FALSE(has_tag(*one, "station first 2\nfile"));
    const auto both_read = parse_remake_save(*both, "c.omsave");
    REQUIRE(both_read.has_value());
    CHECK(both_read->campaign_run == packed.campaign_run);
    CHECK(serialize_remake_save(*both_read, "c.omsave").value() == *both);
    // So does the count of ships that nobody builds (#2860), before the other two.
    RemakeSave rare = packed;
    rare.campaign_run.insert(rare.campaign_run.end() - 2, "prizes 2");
    const auto three = serialize_remake_save(rare, "c.omsave");
    REQUIRE(three.has_value());
    CHECK_FALSE(has_tag(*both, "PRIZ"));
    CHECK(has_tag(*three, "PRIZ"));
    CHECK_FALSE(has_tag(*three, "station first 2\nprizes"));
    const auto three_read = parse_remake_save(*three, "c.omsave");
    REQUIRE(three_read.has_value());
    CHECK(three_read->campaign_run == rare.campaign_run);
    CHECK(serialize_remake_save(*three_read, "c.omsave").value() == *three);
    // A strange run of this line alone is still a file that can be read.
    again.campaign_run = {"again 3"};
    const auto alone = serialize_remake_save(again, "c.omsave");
    REQUIRE(alone.has_value());
    const auto alone_read = parse_remake_save(*alone, "c.omsave");
    REQUIRE(alone_read.has_value());
    CHECK(alone_read->campaign_run == again.campaign_run);

    RemakeSave bad = save;
    bad.campaign_map = {std::string("a\x01", 2)};
    CHECK_FALSE(serialize_remake_save(bad, "c.omsave").has_value());
    bad = save;
    bad.campaign_files.assign(kRemakeMaxCampaign + 1, 0);
    CHECK_FALSE(serialize_remake_save(bad, "c.omsave").has_value());
}

TEST_CASE("remake save: without a campaign nothing of it is in the file", "[save][campaign]") {
    const auto bytes = serialize_remake_save(game(false), "n.omsave");
    REQUIRE(bytes.has_value());
    for (const std::string_view tag : {"CAMP", "AGIN", "MISN", "CDEF"}) {
        CHECK_FALSE(has_tag(*bytes, tag));
    }
    const auto read = parse_remake_save(*bytes, "n.omsave");
    REQUIRE(read.has_value());
    CHECK(read->campaign_run.empty());
    CHECK(to_original_save(*read, "n.omsave").has_value());
}
