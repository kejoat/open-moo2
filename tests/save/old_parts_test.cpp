// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Saves of today load in every later version, with everything they hold (docs/design/remake-save.md, "Compatibility").
// The pinned file of remake_save_test.cpp has only the parts of the first version; here is one with every part that
// came later, put together byte by byte and not by the writer. What stands here is never changed: a new form of a part
// gets a file of its own beside this one (#1167).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/build_lists.hpp"
#include "openmoo2/core/map_notes.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/core/scouts.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

using namespace openmoo2;
using namespace openmoo2::save;

namespace {

// A file of format 1.0 from its parts, with the right sum at the end.
class Builder {
public:
    Builder() : bytes_(kRemakeMagic.begin(), kRemakeMagic.end()) {
        for (const int b : {1, 0, 0, 0}) {  // version 1.0, two numbers of 16 bits
            bytes_.push_back(static_cast<std::uint8_t>(b));
        }
    }
    Builder& part(std::string_view tag, std::string_view content) {
        bytes_.insert(bytes_.end(), tag.begin(), tag.end());
        for (unsigned shift = 0; shift < 32; shift += 8) {
            bytes_.push_back(static_cast<std::uint8_t>(content.size() >> shift));
        }
        bytes_.insert(bytes_.end(), content.begin(), content.end());
        return *this;
    }
    [[nodiscard]] Bytes finish() {
        Sha256 sha;
        sha.update(bytes_);
        const Sha256Digest d = sha.finish();
        part("SUMS", std::string(d.begin(), d.end()));
        return bytes_;
    }

private:
    Bytes bytes_;
};

using Lines = std::vector<std::string>;

}  // namespace

TEST_CASE("remake save: a file with every later part, as it was written on 2026-12-25, still loads",
          "[save][remake][compat]") {
    const std::string files{"\x01\0\0\0\x0D\0\0\0campaign.json\x02\0\0\0{}", 27};
    const std::string recording{"any bytes: a recording is read by the program, not by the save\0\xFF", 64};
    const Bytes file =
        Builder{}
            .part("META",
                  "remake 0.1.0\nruleset classic-1.31\noption fix.ui.queue_moves\noption -fix.ui.lone_repeat\n"
                  "origin original-1.31\norigin-sha256 "
                  "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nown-rules yes\n")
            .part("GAME",
                  "stardate 35120\nsave-slot 4\ndescription Gr\xC3\xBC\xC3\x9F"
                  "e\ninvader-prices 5 6 7 8 9 0 0 0 0 1 2 3 4 5 0 0 0 0 1\n")
            .part("RAND", "generator lcg-1.31\nstate 4294967295\n")
            .part("CAMP", "campaign test.small 1.0.0 ab\nseed 7\nlevel hard\nstation first 2\n")
            .part("MISN", "goal open 1 3\nvariable -4\n")
            .part("CDEF", files)
            .part("TURN", "options 3\nbattle\nstep 12\norder move 30 34\n")
            .part("jrnl", "35110 tax 0 20\n")
            .part("mlog",
                  "@0\n12 spy colony 9 Gr\xC3\xBC\xC3\x9F"
                  "e\n@1\n12 fleet star 3 Ships\n")
            .part("note", "@0\n3 attack here\n4 own\n")
            .part("bwai", "0 3 9 4 trade\n")
            .part("xplr", "0 12 3735928559\n")
            .part("wind", "empire 0\nreport a%7Cb\nsummary\nempire 1\nsummary\n")
            .part("rply", recording)
            .finish();
    const auto r = parse_remake_save(file, "of-2026.omsave");
    INFO((r ? std::string{} : r.error().message));
    REQUIRE(r.has_value());
    CHECK(r->unknown_sections.empty());  // each of them is known by its name
    CHECK(r->meta.unknown.empty());
    CHECK(r->game_unknown.empty());
    CHECK(r->meta.own_rules);
    CHECK(r->stardate_x10 == 35120);
    CHECK(r->rng_state == 0xFFFFFFFFU);
    CHECK(r->description ==
          "Gr\xC3\xBC\xC3\x9F"
          "e");
    CHECK(r->invader_prices == "5 6 7 8 9 0 0 0 0 1 2 3 4 5 0 0 0 0 1");
    CHECK(r->campaign_run == Lines{"campaign test.small 1.0.0 ab", "seed 7", "level hard", "station first 2"});
    CHECK(r->campaign_map == Lines{"goal open 1 3", "variable -4"});
    CHECK(std::string(r->campaign_files.begin(), r->campaign_files.end()) == files);
    CHECK(r->turn == Lines{"options 3", "battle", "step 12", "order move 30 34"});
    CHECK(r->journal == Lines{"35110 tax 0 20"});
    CHECK(r->message_log.size() == 4);
    CHECK(r->map_notes == Lines{"@0", "3 attack here", "4 own"});
    CHECK(r->build_waits == Lines{"0 3 9 4 trade"});
    CHECK(r->scouts == Lines{"0 12 3735928559"});
    CHECK(r->windows == Lines{"empire 0", "report a%7Cb", "summary", "empire 1", "summary"});
    CHECK(std::string(r->replay.begin(), r->replay.end()) == recording);

    // The parts go on to the game, and its own readers understand the lines.
    const Sidecar game = remake_settings_sidecar(*r);
    CHECK(std::ranges::count(game.options, "fix.ui.queue_moves") == 1);
    CHECK(std::ranges::count(game.options, "fix.ui.lone_repeat") == 0);  // the switch with the minus is off
    CHECK(game.own_rules);
    REQUIRE(game.message_log.size() == 4);
    const MessageLog log = MessageLog::from_lines(Lines{game.message_log[1], game.message_log[3]}, 500);
    REQUIRE(log.size() == 2);
    CHECK(log.events().front().text ==
          "Gr\xC3\xBC\xC3\x9F"
          "e");
    CHECK(log.events().front().kind == EventKind::spy);
    CHECK(log.events().front().place == EventPlace::colony);
    CHECK(log.events().back().number == 3);
    MapNotes notes;
    CHECK(notes.add_line(game.map_notes[1]));
    CHECK(notes.add_line(game.map_notes[2]));
    REQUIRE(notes.at(3) != nullptr);
    CHECK(notes.at(3)->sign == NoteSign::attack);
    CHECK(notes.at(3)->text == "here");
    const auto wait = parse_build_wait(game.build_waits.front());
    REQUIRE(wait.has_value());
    CHECK(wait->colony == 3);
    CHECK(wait->items.size() == 3);
    CHECK(parse_scout(game.scouts.front()) == Scout{.empire = 0, .ship = 12, .name = 3735928559U});

    // Written again it is the same file for a reader: nothing gets lost on the way through a later version.
    const auto again = serialize_remake_save(*r, "again.omsave");
    INFO((again ? std::string{} : again.error().message));
    REQUIRE(again.has_value());
    const auto back = parse_remake_save(*again, "again.omsave");
    REQUIRE(back.has_value());
    CHECK(*back == *r);
}
