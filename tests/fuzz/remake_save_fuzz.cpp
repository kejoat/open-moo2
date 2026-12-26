// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the Remake save format (#157): arbitrary bytes must never crash or hit undefined behaviour.
// Every input is parsed twice: with the checksum check (what the program does) and without it, so the fuzzer reaches
// the sections behind the SHA-256. An accepted file must serialise to a file that parses to the same content, and the
// export to the original's layout must either work or fail with a value. A game that comes out goes through the steps
// of loading (save_steps.hpp).
// Input forms: the file itself; or the text "patch" and a byte that chooses a made-up whole game (0 the original's
// tables, 1 records for 13 empires, 2 a larger galaxy), then a patch list on its file (save_steps.hpp). A whole game is
// longer than the inputs of the fuzzer, so only this form reaches the tables behind to_game_save().
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_remake_save <corpus dir>
// Seeds: py -3 -I tests/fuzz/make_remake_save_seeds.py
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "save_steps.hpp"

namespace {

using namespace openmoo2::save;
using openmoo2::fuzz::require;

// The file of a made-up game: 0 the original's tables, 1 records for 13 empires, 2 more star and planet slots, 3 more
// colony and ship slots (#1382).
Bytes whole_game(int kind) {
    auto game = parse_save(openmoo2::fuzz::playable_game(), "base");
    require(game.has_value());
    if (kind == 1) {
        game = widen_save(*game, "base");
        require(game.has_value());
    }
    auto remake = from_original_save(*game, std::nullopt, kOriginNewGame, "", "base");
    require(remake.has_value());
    remake->meta.remake_version = "0.1.0";
    if (kind == 2) {
        for (RemakeTable& t : remake->tables) {
            constexpr std::size_t kStars = 100;
            if (t.name == "star" || t.name == "planet") {
                t.records.resize(t.record_size * (t.name == "star" ? kStars : 5 * kStars), 0);
            }
        }
    }
    if (kind == 3) {
        remake->room = {.colonies = 360, .ships = 600};
        for (RemakeTable& t : remake->tables) {
            if (t.name == "colony" || t.name == "ship") {
                t.records.resize(t.record_size * (t.name == "colony" ? remake->room->colonies : remake->room->ships),
                                 0);
            }
        }
    }
    auto file = serialize_remake_save(*remake, "base");
    require(file.has_value());
    require(to_game_save(*remake, "base").has_value());
    return std::move(*file);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    std::span<const std::uint8_t> bytes(data, size);
    Bytes buffer;
    constexpr std::string_view kPatch = "patch";
    if (size > kPatch.size() && std::equal(kPatch.begin(), kPatch.end(), data)) {
        static const std::array<Bytes, 4> games{whole_game(0), whole_game(1), whole_game(2), whole_game(3)};
        buffer = games.at(data[kPatch.size()] % games.size());
        openmoo2::fuzz::patch(buffer, bytes.subspan(kPatch.size() + 1));
        bytes = buffer;
    }
    (void)parse_remake_save(bytes, "fuzz.omsave");
    auto save = parse_remake_save(bytes, "fuzz.omsave", RemakeReadOptions{.check_integrity = false});
    if (!save.has_value()) {
        return 0;  // rejected: fine
    }
    const auto out = serialize_remake_save(*save, "fuzz.omsave");
    if (!out.has_value()) {
        // Everything the parser accepts must be writable; only the canonical text (a final line break added) may grow
        // past a size limit the input just met.
        if (out.error().code != RemakeErrorCode::too_large) {
            __builtin_trap();
        }
        return 0;
    }
    auto again = parse_remake_save(*out, "fuzz.omsave");
    if (!again.has_value()) {
        __builtin_trap();
    }
    // The writer always writes the newest version; everything else must survive.
    again->format_minor = save->format_minor;
    again->from_newer = save->from_newer;
    if (!(*again == *save)) {
        __builtin_trap();
    }
    if (const auto original = to_original_save(*save, "fuzz.omsave")) {
        openmoo2::fuzz::after_parsing(*original);
    }
    if (const auto game = to_game_save(*save, "fuzz.omsave")) {
        openmoo2::fuzz::after_parsing(*game);
    }
    return 0;
}
