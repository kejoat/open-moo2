// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#817): a leader offers to join in the turn a fleet arrives at a star. The original shows the offer first,
// so a hero found at the star can miss the last place; the bug fix shows the arrival first. Runs when MOO2_LBX_DIR
// names the data folder and OPENMOO2_ORDER_SAVE a save of a game with one human (empire 0) and no window waiting.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
namespace fs = std::filesystem;

namespace {

// Places in a save (docs/re/save.md): the tables, then the fields of the offer and of the arrival.
constexpr std::size_t kStars = 0x17AD3, kLeaders = 0x19A9B, kPlayers = 0x1AA0E;
constexpr std::size_t kLeaderRecordSize = 59, kStarRecordSize = 113, kStarSlots = 72;
constexpr std::size_t kStarArrived = 0x34, kStarColonies = 0x38;
constexpr std::size_t kOffer = 0x5A1, kLeaderStatus = 0x39, kLeaderEmployer = 0x3A, kLeaderPlace = 0x35,
                      kStarFind = 0x28;
constexpr std::size_t kResearchField = 0x321, kBreakthrough = 0x30, kReportsRead = 0x31FC8;
constexpr std::uint8_t kLeader = 10, kOffered = 4;
constexpr std::uint8_t kNoOffer = 0xFF;
constexpr std::uint8_t kHero = 11, kMarooned = 5, kHeroFound = 80;  // found by empire 0

// The bytes of a save in which a leader offers to join empire 0 and nobody has read the reports of the turn.
std::vector<char> with_offer(const std::string& from) {
    std::ifstream in(content::from_utf8(from), std::ios::binary);
    std::vector<char> bytes{std::istreambuf_iterator<char>(in), {}};
    REQUIRE(bytes.size() > kReportsRead);
    bytes[kPlayers + kOffer] = static_cast<char>(kLeader);
    bytes[kLeaders + kLeader * kLeaderRecordSize + kLeaderStatus] = static_cast<char>(kOffered);
    bytes[kLeaders + kLeader * kLeaderRecordSize + kLeaderEmployer] = 0;
    bytes[kPlayers + kResearchField] = 1;  // no question about the next research field comes before
    bytes[kPlayers + kBreakthrough] = 0;
    bytes[kReportsRead] = 0;
    return bytes;
}

}  // namespace

TEST_CASE("window order: an offer comes before an arrival in the original, after it with the bug fix (#817)",
          "[app][turn][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string from = content::environment_variable("OPENMOO2_ORDER_SAVE");
    if (data.empty() || from.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_ORDER_SAVE is not set");
    }
    const fs::path folder = unique_root("openmoo2-window-order");
    fs::create_directories(folder);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    std::vector<char> bytes = with_offer(from);
    std::size_t star = 0;  // a star with a colony of empire 0, which a fleet of its reaches
    while (star < kStarSlots && (bytes[kStars + star * kStarRecordSize + kStarColonies] & 1) == 0) {
        ++star;
    }
    REQUIRE(star < kStarSlots);
    bytes[kStars + star * kStarRecordSize + kStarArrived] = 1;
    bytes[kStars + star * kStarRecordSize + kStarFind] = 0;
    const fs::path save = folder / "both.GAM";
    // The first window over the map; `hero`: one waits at that star.
    const auto first = [&](const std::vector<std::string>& options, bool hero) {
        std::vector<char> with = bytes;
        if (hero) {
            const std::size_t record = kLeaders + kHero * kLeaderRecordSize;
            with[record + kLeaderStatus] = static_cast<char>(kMarooned);
            with[record + kLeaderPlace] = static_cast<char>(star);
            with[record + kLeaderPlace + 1] = 0;
            with[kStars + star * kStarRecordSize + kStarFind] = static_cast<char>(kHeroFound);
        }
        std::ofstream(save, std::ios::binary).write(with.data(), static_cast<std::streamsize>(with.size()));
        auto g = open(save, data, save::SidecarMode::modern, rules, folder);
        if (!g->session.sidecar) {
            g->session.sidecar.emplace();
        }
        g->session.sidecar->options = options;
        g->until = g->session.save->header.stardate_x10 + 1;
        for (int n = 0; n < 400 && g->shown() == "galaxy-map"; ++n) {
            g->run(1);
        }
        return std::string{g->shown()} + g->session.data_notice;  // a notice says which file of the data was missing
    };
    CHECK(first({}, true) == "leader-offer");
    CHECK(first({"fix.leaders.discovery_first"}, true) == "arrival-report");
    // An arrival without a hero takes nobody's place: it waits, for the choice of a planet may tell it (#1753).
    CHECK(first({"fix.leaders.discovery_first"}, false) == "leader-offer");
    fs::remove_all(folder);
}

// Seen in the original (2026-12-29, #2349): from Average on REJECT and HIRE close the box at once. The Remake shows the
// answer on every difficulty.
TEST_CASE("window order: from Average on Classic's offer of a leader is over with the answer (#2349)",
          "[app][turn][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string from = content::environment_variable("OPENMOO2_ORDER_SAVE");
    if (data.empty() || from.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_ORDER_SAVE is not set");
    }
    const fs::path folder = unique_root("openmoo2-offer-answer");
    fs::create_directories(folder);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const int difficulty : {1, 2}) {
            const bool classic = mode == save::SidecarMode::classic;
            CAPTURE(classic, difficulty);
            std::vector<char> bytes = with_offer(from);
            bytes[save::kDifficultyOffset] = static_cast<char>(difficulty);
            const fs::path file = folder / "offer.GAM";
            std::ofstream(file, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            const auto g = open(file, data, mode, rules, folder);
            g->stack.set_original_keys([classic] { return classic; });
            for (int n = 0; n < 400 && g->shown() == "galaxy-map"; ++n) {
                g->run(1);
            }
            INFO(g->session.data_notice);
            REQUIRE(g->shown() == "leader-offer");
            const auto offer = [&g] { return g->session.save->players.at(0).raw.at(kOffer); };
            g->key(ui::Key::character, 'r');
            const bool over = classic && difficulty == 2;
            CHECK((g->shown() != "leader-offer") == over);
            CHECK((offer() == kNoOffer) == over);
            if (!over) {
                g->run(60);  // time to read it
                CHECK(g->shown() == "leader-offer");
                g->key(ui::Key::escape);  // closes it in the Remake only (#2834)
                CHECK((g->shown() == "leader-offer") == classic);
                if (classic) {
                    g->click({320, 240});
                }
                CHECK(g->shown() != "leader-offer");
                CHECK(offer() == kNoOffer);
            }
        }
    }
    fs::remove_all(folder);
}
