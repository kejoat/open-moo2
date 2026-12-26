// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// `openmoo2-tool import run` without --source: which of the found installations is imported (#1336). Synthetic games.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "../app/first_start_fixture.hpp"
#include "openmoo2/cli/import_commands.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/importer.hpp"

namespace fs = std::filesystem;
namespace c = openmoo2::content;
namespace fx = openmoo2::test::first_start;
using openmoo2::cli::import_first_usable;

namespace {

// Two found installations, both good.
std::vector<c::Candidate> two_games(const fs::path& root) {
    fx::make_game(root / "first");
    fx::make_game(root / "second");
    return {{c::SourceKind::gog, root / "first", "test"}, {c::SourceKind::steam, root / "second", "test"}};
}

// The options of an import into the folder `data`.
c::ImportOptions into(const fs::path& root) {
    c::ImportOptions io;
    io.data_dir = root / "data";
    return io;
}

// The key of the error the import ends with, "" without one.
std::string error_key(const std::vector<c::Candidate>& found, const c::ImportOptions& io) {
    try {
        (void)import_first_usable(found, io, fx::fake_table());
    } catch (const c::ImportError& e) {
        return e.key();
    }
    return {};
}

}  // namespace

TEST_CASE("import run: a found installation that cannot be read makes room for the next one (#1336)", "[cli][import]") {
    const fs::path root = fx::scratch("found");
    const auto found = two_games(root);
    c::ImportOptions io = into(root);
    CHECK(import_first_usable(found, io, fx::fake_table()).from.kind == c::SourceKind::gog);
    fs::remove_all(root / "data");

    for (const char* key : {"open-read", "read-error", "size-unknown"}) {
        INFO(key);
        bool failed = false;
        io.on_file = [&](std::string_view) {  // as if the first file were held by another program
            if (!failed) {
                failed = true;
                throw c::ImportError("io-error", "a file cannot be read", key);
            }
        };
        const auto done = import_first_usable(found, io, fx::fake_table());
        CHECK(failed);
        CHECK(done.from.kind == c::SourceKind::steam);
        CHECK(done.result.source == root / "second");
        CHECK(c::verify_data(root / "data").passed());
        fs::remove_all(root / "data");
    }

    // Neither can be read: the error is told, nothing is written.
    io.on_file = [](std::string_view) { throw c::ImportError("io-error", "a file cannot be read", "open-read"); };
    CHECK(error_key(found, io) == "open-read");
    CHECK_FALSE(fs::exists(root / "data"));

    // The first one is gone for good, also when the import of the second one looks there for more texts and a patch.
    bool gone = false;
    io.on_file = [&](std::string_view) {
        if (!gone) {
            gone = true;
            fs::remove_all(root / "first");
            throw c::ImportError("io-error", "a file cannot be read", "open-read");
        }
    };
    CHECK(import_first_usable(found, io, fx::fake_table()).from.kind == c::SourceKind::steam);
    CHECK(c::verify_data(root / "data").passed());
}

TEST_CASE("import run: a failure while files are written ends it, the next installation is not tried (#1336)",
          "[cli][import]") {
    const fs::path root = fx::scratch("found-full");
    const auto found = two_games(root);
    std::uint64_t room = 3;  // a full disk
    c::ImportOptions io = into(root);
    io.simulated_free_bytes = &room;
    CHECK(error_key(found, io) == "not-enough-space");

    // The same key as above, but from the copying.
    io.simulated_free_bytes = nullptr;
    int copying = 0;
    io.progress = [&](std::string_view stage, std::size_t, std::size_t) {
        if (stage == "copy") {
            ++copying;
            throw c::ImportError("io-error", "a file cannot be read", "read-error");
        }
    };
    CHECK(error_key(found, io) == "read-error");
    CHECK(copying == 1);
    // A stop by the player is no reason to go on either.
    io.progress = [](std::string_view, std::size_t, std::size_t) { throw c::ImportError("cancelled", "stopped"); };
    CHECK_THROWS_AS(import_first_usable(found, io, fx::fake_table()), c::ImportError);
}
