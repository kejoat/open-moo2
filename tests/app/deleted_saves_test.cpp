// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Deleting saves (#2973, #2976, docs/design/load-page.md "Deleting"): all files or none, nothing of another game, and
// everything can be loaded again. Made-up files in temporary folders only.
#include "openmoo2/app/deleted_saves.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../held_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/safe_file.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using Result = app::Deletion::Result;

namespace {

void put(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string text_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// Every file below a folder with its content.
std::map<std::string, std::string> files_below(const fs::path& dir) {
    std::map<std::string, std::string> out;
    for (const auto& e : fs::recursive_directory_iterator(dir)) {
        if (e.is_regular_file()) {
            out[content::to_utf8(fs::relative(e.path(), dir))] = text_of(e.path());
        }
    }
    return out;
}

// Four saves, two of them with a companion file, and things that are none of them.
fs::path folder_of_saves(const std::string& name) {
    fs::path dir = test::unique_root(name);
    fs::remove_all(dir);
    put(dir / "SAVE1.GAM", "one");
    put(dir / "SAVE1.GAM.openmoo2", "beside one");
    put(dir / "SAVE1.GAM.backup", "another game");
    put(dir / "SAVE1.omsave", "the other format");
    put(dir / "SAVE2.GAM", "two");
    put(dir / "SAVE2.GAM.openmoo2", "beside two");
    put(dir / "SAVE3.omsave", "three");
    return dir;
}

app::SaveToDelete seen(const fs::path& file) {
    return {file, app::stamp_of_save(file)};
}

}  // namespace

TEST_CASE("delete: a save goes with its companion file and nothing else, and both lie in one folder",
          "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-one");
    auto expected = files_below(dir);
    const app::Deletion done = app::delete_saves(dir, std::vector{seen(dir / "SAVE1.GAM")});
    REQUIRE(done.result == Result::done);
    CHECK(done.folder.parent_path() == dir / app::kDeletedFolder);
    CHECK(files_below(done.folder) ==
          std::map<std::string, std::string>{{"SAVE1.GAM", "one"}, {"SAVE1.GAM.openmoo2", "beside one"}});
    fs::remove_all(dir / app::kDeletedFolder);
    expected.erase("SAVE1.GAM");
    expected.erase("SAVE1.GAM.openmoo2");
    CHECK(files_below(dir) == expected);
}

TEST_CASE("delete: the same slot twice in a second loses neither", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-twice");
    const auto first = app::delete_saves(dir, std::vector{seen(dir / "SAVE2.GAM")});
    put(dir / "SAVE2.GAM", "two again");
    const auto second = app::delete_saves(dir, std::vector{seen(dir / "SAVE2.GAM")});
    REQUIRE(first.result == Result::done);
    REQUIRE(second.result == Result::done);
    CHECK(text_of(first.folder / "SAVE2.GAM") == "two");
    CHECK(text_of(second.folder / "SAVE2.GAM") == "two again");
}

TEST_CASE("delete: one file that another program has open, and every save stays", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-held");
    const auto before = files_below(dir);
    const std::vector all{seen(dir / "SAVE1.GAM"), seen(dir / "SAVE2.GAM"), seen(dir / "SAVE3.omsave")};
    for (const char* name : {"SAVE3.omsave", "SAVE2.GAM.openmoo2"}) {
        INFO(name);
        {
            const test::HeldFile held(dir / name);
            if (!held.holds()) {
                SKIP("this login reads every file");
            }
            const InsteadOfWaiting never([] { return false; });
            const app::Deletion refused = app::delete_saves(dir, all);
            CHECK(refused.result == Result::held);
            CHECK(refused.file == dir / name);
        }
        CHECK(files_below(dir) == before);
    }
}

TEST_CASE("delete: a file that is held only for a moment is waited for", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-patient");
    const auto save = seen(dir / "SAVE2.GAM");
    test::HeldFile held(dir / "SAVE2.GAM");
    if (!held.holds()) {
        SKIP("this login reads every file");
    }
    const test::LetGoAtFirstWait lets_go(held);
    CHECK(app::delete_saves(dir, std::vector{save}).result == Result::done);
    CHECK(lets_go.waits() > 0);
}

TEST_CASE("delete: a move that fails in the middle brings back what has moved", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-middle");
    const std::vector all{seen(dir / "SAVE1.GAM"), seen(dir / "SAVE2.GAM"), seen(dir / "SAVE3.omsave")};
    const auto before = files_below(dir);
    fs::path last;
    {
        // Somebody takes the last save away while the first ones move.
        const app::AfterEachMove steal([&](const fs::path& from) {
            if (from == dir / "SAVE2.GAM") {
                fs::rename(dir / "SAVE3.omsave", dir / "elsewhere");
            }
            last = from;
            return true;
        });
        CHECK(app::delete_saves(dir, all).result == Result::changed);
    }
    CHECK(last == dir / "SAVE2.GAM.openmoo2");
    fs::rename(dir / "elsewhere", dir / "SAVE3.omsave");
    CHECK(files_below(dir) == before);
    CHECK_FALSE(fs::exists(dir / app::kDeletedFolder));
}

TEST_CASE("delete: the end of the program after any file leaves all of them or none", "[app][delete-saves]") {
    for (std::size_t end_after = 1; end_after <= 5; ++end_after) {
        INFO("files moved: " << end_after);
        const fs::path dir = folder_of_saves("openmoo2-delete-crash");
        const std::vector all{seen(dir / "SAVE1.GAM"), seen(dir / "SAVE2.GAM"), seen(dir / "SAVE3.omsave")};
        const auto before = files_below(dir);
        {
            std::size_t moved = 0;
            const app::AfterEachMove ends([&](const fs::path& /*from*/) { return ++moved < end_after; });
            (void)app::delete_saves(dir, all);
            REQUIRE(moved == end_after);
        }
        REQUIRE(files_below(dir) != before);
        CHECK(app::undo_half_deletions(dir) == static_cast<int>(end_after));
        CHECK(files_below(dir) == before);
        CHECK(app::undo_half_deletions(dir) == 0);
    }
}

TEST_CASE("delete: what comes back after a stop never takes the place of a newer save", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-newer");
    {
        std::size_t moved = 0;
        const app::AfterEachMove ends([&](const fs::path& /*from*/) { return ++moved < 4; });
        (void)app::delete_saves(dir, std::vector{seen(dir / "SAVE1.GAM"), seen(dir / "SAVE2.GAM")});
    }
    put(dir / "SAVE1.GAM", "a newer game");  // without a companion: the old one must not stand beside it
    CHECK(app::undo_half_deletions(dir) == 2);
    CHECK(text_of(dir / "SAVE1.GAM") == "a newer game");
    CHECK_FALSE(fs::exists(dir / "SAVE1.GAM.openmoo2"));
    CHECK(text_of(dir / "SAVE2.GAM") == "two");
    CHECK(text_of(dir / "SAVE2.GAM.openmoo2") == "beside two");
    // The old one is not lost.
    const auto all = files_below(dir / app::kDeletedFolder);
    CHECK(std::ranges::count(all, std::string{"one"}, &std::pair<const std::string, std::string>::second) == 1);
    CHECK(all.size() == 2);
}

TEST_CASE("delete: a save that has changed since it was shown stays, with all others", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-changed");
    std::vector all{seen(dir / "SAVE2.GAM"), seen(dir / "SAVE3.omsave")};
    SECTION("written by another program") {
        put(dir / "SAVE3.omsave", "three, a turn later");
    }
    SECTION("its companion file") {
        put(dir / "SAVE2.GAM.openmoo2", "other rules");
    }
    SECTION("written in the same size") {
        fs::last_write_time(dir / "SAVE3.omsave", fs::last_write_time(dir / "SAVE3.omsave") + std::chrono::seconds(2));
    }
    SECTION("gone") {
        fs::remove(dir / "SAVE3.omsave");
    }
    const auto before = files_below(dir);
    CHECK(app::delete_saves(dir, all).result == Result::changed);
    CHECK(files_below(dir) == before);
}

TEST_CASE("delete: nothing goes while another program works in the folder", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-busy");
    const auto save = seen(dir / "SAVE2.GAM");
    const auto before = files_below(dir);
    app::Deletion answer;
    {
        const FolderLock other(dir);
        if (!other.held()) {
            SKIP("no locks for folders here");
        }
        std::thread([&] { answer = app::delete_saves(dir, std::vector{save}); }).join();
    }
    CHECK(answer.result == Result::busy);
    CHECK(files_below(dir) == before);
}

TEST_CASE("delete: without a folder for them nothing goes", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-no-folder");
    put(dir / app::kDeletedFolder, "a file of that name");
    const auto before = files_below(dir);
    CHECK(app::delete_saves(dir, std::vector{seen(dir / "SAVE2.GAM")}).result == Result::no_folder);
    CHECK(files_below(dir) == before);
}

TEST_CASE("delete: a note that somebody has changed moves nothing from elsewhere", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-note");
    put(dir.parent_path() / (dir.filename().string() + "-other") / "SECRET.GAM", "not ours");
    const std::string other = dir.filename().string() + "-other";
    put(dir / app::kDeletedFolder / "day" / "SAVE9.GAM", "nine");
    put(dir / app::kDeletedFolder / app::kHalfDeletion,
        "OpenMOO2: this deletion has not ended\nday\n../../../" + other + "/SECRET.GAM\nSAVE9.GAM\n");
    CHECK(app::undo_half_deletions(dir) == 1);
    CHECK(text_of(dir / "SAVE9.GAM") == "nine");
    CHECK(text_of(dir.parent_path() / other / "SECRET.GAM") == "not ours");
    fs::remove_all(dir.parent_path() / other);
}

TEST_CASE("delete: a save of another folder is refused, and nothing moves (#2973)", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-two-folders");
    const fs::path other = folder_of_saves("openmoo2-delete-other-folder");
    const auto before = files_below(dir), before_there = files_below(other);
    const std::vector both{seen(dir / "SAVE1.GAM"), seen(other / "SAVE2.GAM")};
    const app::Deletion answer = app::delete_saves(dir, both);
    CHECK(answer.result == Result::changed);
    CHECK(answer.file == other / "SAVE2.GAM");
    CHECK(files_below(dir) == before);
    CHECK(files_below(other) == before_there);
}

TEST_CASE("delete: a folder whose path ends with a stroke is the same folder", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-stroke");
    const fs::path stroke = dir / "";
    CHECK(app::stands_in(stroke, stroke / "SAVE1.GAM"));
    CHECK(app::stands_in(dir, dir / "SAVE1.GAM"));
    CHECK_FALSE(app::stands_in(dir, dir / "below" / "SAVE1.GAM"));
    CHECK_FALSE(app::stands_in({}, "SAVE1.GAM"));
    CHECK(app::delete_saves(stroke, std::vector{seen(stroke / "SAVE2.GAM")}).result == Result::done);
}

TEST_CASE("delete: another computer puts a file back meanwhile: then all of them come back (#2973)",
          "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-computer");
    const auto before = files_below(dir);
    const std::vector all{seen(dir / "SAVE1.GAM"), seen(dir / "SAVE2.GAM"), seen(dir / "SAVE3.omsave")};
    {
        // It has the same folder, sees the note and takes it for a deletion that was broken off.
        const app::AfterEachMove other([&](const fs::path& from) {
            if (from == dir / "SAVE3.omsave") {
                for (const auto& e : fs::directory_iterator(dir / app::kDeletedFolder)) {
                    if (e.is_directory()) {
                        fs::rename(e.path() / "SAVE1.GAM", dir / "SAVE1.GAM");
                    }
                }
            }
            return true;
        });
        CHECK(app::delete_saves(dir, all).result == Result::changed);
    }
    CHECK(files_below(dir) == before);
}

TEST_CASE("delete: what comes back after a failure writes over nothing (#2973)", "[app][delete-saves]") {
    const fs::path dir = folder_of_saves("openmoo2-delete-over");
    const std::vector all{seen(dir / "SAVE1.GAM"), seen(dir / "SAVE2.GAM"), seen(dir / "SAVE3.omsave")};
    {
        const app::AfterEachMove meanwhile([&](const fs::path& from) {
            if (from == dir / "SAVE2.GAM") {
                put(dir / "SAVE1.GAM", "somebody has saved here");
                fs::rename(dir / "SAVE3.omsave", dir / "elsewhere");  // so the deletion fails
            }
            return true;
        });
        CHECK(app::delete_saves(dir, all).result == Result::torn);
    }
    CHECK(text_of(dir / "SAVE1.GAM") == "somebody has saved here");
    CHECK(app::undo_half_deletions(dir) >= 0);
    CHECK(text_of(dir / "SAVE1.GAM") == "somebody has saved here");
    CHECK(text_of(dir / "SAVE2.GAM") == "two");
    const auto kept = files_below(dir / app::kDeletedFolder);
    CHECK(std::ranges::count(kept, std::string{"one"}, &std::pair<const std::string, std::string>::second) == 1);
}

// A disk that takes two letter cases for two files, as on Linux (#2237, #2244).
TEST_CASE("delete: two saves that share one companion, and a companion that is the twin's (#2973)",
          "[app][delete-saves]") {
    const fs::path dir = test::unique_root("openmoo2-delete-twins");
    fs::remove_all(dir);
    put(dir / "SAVE1.GAM", "one");
    if (fs::exists(dir / "save1.gam")) {
        SKIP("this disk takes both names for one");
    }
    put(dir / "save1.gam", "its twin");
    put(dir / "Save1.gam.openmoo2", "whose?");  // fits neither
    SECTION("both go at once") {
        const std::vector both{seen(dir / "SAVE1.GAM"), seen(dir / "save1.gam")};
        CHECK(app::delete_saves(dir, both).result == Result::done);
        CHECK_FALSE(fs::exists(dir / "SAVE1.GAM"));
        CHECK_FALSE(fs::exists(dir / "save1.gam"));
    }
    SECTION("one goes: the companion is not taken from the other") {
        CHECK(app::delete_saves(dir, std::vector{seen(dir / "SAVE1.GAM")}).result == Result::done);
        CHECK(text_of(dir / "save1.gam") == "its twin");
        CHECK(text_of(dir / "Save1.gam.openmoo2") == "whose?");
    }
    SECTION("after a stop no old companion comes beside a newer save") {
        fs::remove(dir / "save1.gam");
        {
            int moved = 0;
            const app::AfterEachMove ends([&](const fs::path& /*from*/) { return ++moved < 2; });
            (void)app::delete_saves(dir, std::vector{seen(dir / "SAVE1.GAM")});
            REQUIRE(moved == 2);
        }
        put(dir / "SAVE1.GAM", "newer");
        CHECK(app::undo_half_deletions(dir) == 0);
        CHECK_FALSE(fs::exists(dir / "Save1.gam.openmoo2"));
    }
}
