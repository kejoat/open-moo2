// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Saving in the campaign editor (#1498): whole or not at all, whatever stops it; copies of older states; and what
// another program has written is not lost.
#include "openmoo2/editor/storage.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include "../campaign/campaign_support.hpp"
#include "../held_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/core/safe_file.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
using campaign::PackageFiles;
using State = SaveResult::State;
namespace fs = std::filesystem;

namespace {

constexpr Moment kMorning{.year = 2026, .month = 12, .day = 27, .hour = 9, .minute = 5, .second = 1};
constexpr Moment kNextDay{.year = 2026, .month = 12, .day = 28, .hour = 9, .minute = 5, .second = 1};

void write(const fs::path& file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

// A folder with the small campaign, new for each name, and one for its copies.
struct Place {
    explicit Place(const std::string& name)
        : folder(test::unique_root("editor-storage") / name / "campaign"),
          copies(test::unique_root("editor-storage") / name / "copies") {
        fs::remove_all(folder.parent_path());
        for (const auto& [file, text] : test::small_files().files) {
            write(folder / file, text);
        }
    }
    [[nodiscard]] PackageFiles files() const {
        const auto files = campaign::read_folder(folder);
        REQUIRE(files);
        return *files;
    }
    [[nodiscard]] Storage::Opened open() const {
        auto opened = Storage::open(folder, copies);
        if (!opened) {
            INFO(campaign::sentences_of(opened.error()));
            REQUIRE(opened);
        }
        return std::move(*opened);
    }
    fs::path folder, copies;
};

Path title() {
    return {std::string{"text/en.json"}, std::string{"title"}};
}
Path banner() {
    return {std::string{"campaign.json"}, std::string{"player"}, std::string{"banner"}};
}
void change_both(Document& d, int n) {
    REQUIRE(
        d.change("both", {set_value(title(), text_value(std::to_string(n))), set_value(banner(), number_value(n))}));
}

struct Stopped : std::runtime_error {
    Stopped() : std::runtime_error("stopped") {}
};

}  // namespace

TEST_CASE("editor storage: only what differs is written, and undone it is the author's file again", "[editor]") {
    const Place place{"plain"};
    const PackageFiles before = place.files();
    auto [storage, document] = place.open();
    CHECK(storage.save(document, kMorning).files.empty());
    CHECK_FALSE(fs::exists(place.copies));  // nothing changed, no copy
    REQUIRE(document.change("title", {set_value(title(), text_value("New"))}));
    CHECK(storage.unsaved(document) == std::vector<std::string>{"text/en.json"});
    const auto saved = storage.save(document, kMorning);
    CHECK(saved.state == State::saved);
    CHECK(saved.files == std::vector<std::string>{"text/en.json"});
    CHECK(place.files().files == document.files().files);
    CHECK(*place.files().find("campaign.json") == *before.find("campaign.json"));
    CHECK(document.undo());
    CHECK(storage.save(document, kMorning).state == State::saved);
    CHECK(place.files().files == before.files);
}

TEST_CASE("editor storage: a language comes and goes with its file", "[editor]") {
    const Place place{"language"};
    auto [storage, document] = place.open();
    JsonValue texts;
    texts.type = JsonValue::Type::object;
    texts.members = {{"title", text_value("Klein")}};
    REQUIRE(document.change("German", {insert_value({campaign::text_file_name("de")}, texts)}));
    CHECK(storage.save(document, kMorning).state == State::saved);
    CHECK(fs::exists(place.folder / "text" / "de.json"));
    CHECK(document.undo());
    CHECK(storage.save(document, kMorning).state == State::saved);
    CHECK_FALSE(fs::exists(place.folder / "text" / "de.json"));
}

TEST_CASE("editor storage: a full disk leaves the campaign as it was", "[editor]") {
    const Place place{"full"};
    const PackageFiles before = place.files();
    auto [storage, document] = place.open();
    change_both(document, 4);
    constexpr std::size_t kAll = 20'000, kStep = 100;
    bool saved = false;
    for (std::size_t room = 0; room <= kAll && !saved; room += kStep) {
        const DiskFullAfter full{room};
        const auto result = storage.save(document, kMorning);
        saved = result.state == State::saved;
        INFO(room);
        if (!saved) {
            CHECK(result.state == State::failed);
            CHECK_FALSE(result.why.en.empty());
            CHECK_FALSE(result.why.de.empty());
            CHECK(place.files().files == before.files);
        }
    }
    CHECK(saved);
    CHECK(place.files().files == document.files().files);
}

TEST_CASE("editor storage: a fault at the second file takes the first one back", "[editor]") {
    const Place place{"second"};
    const PackageFiles before = place.files();
    Storage::Opened opened = place.open();
    change_both(opened.document, 4);
    const std::string by_hand = test::with(test::small_campaign(), "CC0", "CC1");
    {
        // Another program writes campaign.json in the very moment between the two files.
        const BeforeEachStep watch{[&] {
            if (*place.files().find("text/en.json") != *before.find("text/en.json")) {
                write(place.folder / "campaign.json", by_hand);
            }
        }};
        CHECK(opened.storage.save(opened.document, kMorning).state == State::failed);
    }
    CHECK(*place.files().find("text/en.json") == *before.find("text/en.json"));
    CHECK(*place.files().find("campaign.json") == by_hand);
    CHECK_FALSE(opened.storage.copies()->unfinished());
    CHECK(opened.storage.save(opened.document, kMorning).state == State::changed);
    for (const auto& e : fs::recursive_directory_iterator(place.folder)) {
        CHECK(e.path().extension().string() != ".tmp");
    }
}

#if defined(_WIN32)
TEST_CASE("editor storage: a file that another program holds is waited for, then nothing is written", "[editor]") {
    const Place place{"held"};
    const PackageFiles before = place.files();
    auto [storage, document] = place.open();
    change_both(document, 4);
    {
        const test::HeldFile held{place.folder / "campaign.json"};
        CHECK(storage.save(document, kMorning).state == State::failed);
    }
    CHECK(place.files().files == before.files);
    CHECK(storage.save(document, kMorning).state == State::saved);
    CHECK(place.files().files == document.files().files);
}
#endif

TEST_CASE("editor storage: stopped at any moment the campaign is the old or the new one", "[editor]") {
    std::size_t old_ones = 0, new_ones = 0;
    bool through = false;
    for (int stop = 0; !through; ++stop) {
        REQUIRE(stop < 200);
        INFO("stopped at step " << stop);
        const Place place{"stop"};
        const PackageFiles before = place.files();
        PackageFiles after;
        {
            auto [storage, document] = place.open();
            change_both(document, 4);
            after = document.files();
            int step = 0;
            const BeforeEachStep watch{[&] {
                if (step++ == stop) {
                    throw Stopped{};
                }
            }};
            try {
                through = storage.save(document, kMorning).state == State::saved;
                CHECK(through);
            } catch (const Stopped&) {
                through = false;
            }
        }
        // The next start finds one of the two, never a mixture, and its copy is good.
        auto [storage, document] = place.open();
        const PackageFiles now = place.files();
        CHECK(now.files == document.files().files);
        CHECK((now.files == before.files || now.files == after.files));
        (now.files == before.files ? old_ones : new_ones) += 1;
        for (const Copy& c : storage.copies()->list()) {
            const auto copy = Copies::read(c);
            REQUIRE(copy);
            CHECK(copy->files == before.files);
        }
        CHECK_FALSE(storage.copies()->unfinished());
        change_both(document, 5);
        CHECK(storage.save(document, kMorning).state == State::saved);
        CHECK(place.files().files == document.files().files);
    }
    CHECK(old_ones > 3);
    CHECK(new_ones > 3);
}

TEST_CASE("editor storage: an interrupted writing is not finished over somebody else's work", "[editor]") {
    const Place place{"foreign"};
    PackageFiles after;
    {
        Storage::Opened opened = place.open();  // a lambda of clang takes no parts of it
        change_both(opened.document, 4);
        after = opened.document.files();
        int left = 0;
        // Stopped when the note is there and the first file is about to be written.
        const BeforeEachStep watch{[&] {
            if (opened.storage.copies()->unfinished() && left++ == 0) {
                throw Stopped{};
            }
        }};
        CHECK_THROWS_AS(opened.storage.save(opened.document, kMorning), Stopped);
    }
    write(place.folder / "text" / "en.json", R"({ "title": "By hand" })");
    const PackageFiles by_hand = place.files();
    auto [storage, document] = place.open();
    CHECK(place.files().files == by_hand.files);
    // What was to be written is a copy now.
    const auto list = storage.copies()->list();
    CHECK(std::ranges::any_of(list, [&](const Copy& c) {
        const auto files = Copies::read(c);
        return c.kind == CopyKind::outside && files && files->files == after.files;
    }));
}

TEST_CASE("editor storage: changed by another program, both are kept", "[editor]") {
    const Place place{"outside"};
    auto [storage, document] = place.open();
    change_both(document, 4);
    const PackageFiles mine = document.files();
    CHECK_FALSE(storage.changed_outside());
    write(place.folder / "text" / "en.json", test::with(test::small_texts(), "Small", "Theirs"));
    const PackageFiles theirs = place.files();
    CHECK(storage.changed_outside());
    CHECK(storage.save(document, kMorning).state == State::changed);
    CHECK(place.files().files == theirs.files);

    SECTION("take it") {
        REQUIRE(storage.take_outside(document, kMorning));
        CHECK(document.files().files == theirs.files);
        CHECK(storage.unsaved(document).empty());
        const auto list = storage.copies()->list();
        REQUIRE(list.size() == 1);
        CHECK(Copies::read(list[0])->files == mine.files);
        CHECK(document.undo());
        CHECK(document.find(banner())->integer == 4);
    }
    SECTION("keep mine") {
        REQUIRE(storage.keep_mine(kMorning));
        const auto list = storage.copies()->list();
        REQUIRE(list.size() == 1);
        CHECK(Copies::read(list[0])->files == theirs.files);
        CHECK(storage.save(document, kMorning).state == State::saved);
        CHECK(place.files().files == mine.files);
    }
    SECTION("theirs is broken") {
        write(place.folder / "campaign.json", "{ broken");
        CHECK_FALSE(storage.take_outside(document, kMorning));
        CHECK(document.files().files == mine.files);
        REQUIRE(storage.keep_mine(kMorning));
        CHECK(storage.save(document, kMorning).state == State::saved);
        CHECK(place.files().files == mine.files);
    }
    SECTION("the folder is gone") {
        fs::remove_all(place.folder);
        CHECK(storage.save(document, kMorning).state == State::changed);
        REQUIRE(storage.keep_mine(kMorning));
        CHECK(storage.save(document, kMorning).state == State::saved);
        CHECK(place.files().files == mine.files);
    }
}

TEST_CASE("editor storage: a file that cannot be read is neither opened nor written over", "[editor]") {
    const Place place{"broken"};
    write(place.folder / "text" / "en.json", "{ \"title\": ");
    const PackageFiles before = place.files();
    const auto opened = Storage::open(place.folder, place.copies);
    REQUIRE_FALSE(opened);
    CHECK(opened.error()[0].file == "text/en.json");
    CHECK(opened.error()[0].line == 1);
    CHECK(place.files().files == before.files);
    CHECK_FALSE(Storage::open(place.folder / "nothing", place.copies));
    CHECK_FALSE(Storage::open(place.folder, place.folder / "copies"));  // inside the campaign
}

// ---- copies ----

TEST_CASE("editor copies: one a day, ten of them, and the named ones stay", "[editor]") {
    const Place place{"copies"};
    auto [storage, document] = place.open();
    Copies& copies = *storage.copies();
    const PackageFiles files = place.files();
    REQUIRE(copies.keep(files, CopyKind::named, kMorning, "The first / good one"));
    Moment later = kMorning;
    for (const Moment& when : {kMorning, kMorning, kNextDay}) {
        REQUIRE(copies.keep(files, CopyKind::day, when));
    }
    CHECK(copies.list().size() == 3);
    for (int i = 0; i < 12; ++i) {
        later.minute = 10 + i / 2;  // two in the same second
        REQUIRE(copies.keep(files, CopyKind::pack, later));
    }
    const auto list = copies.list();
    CHECK(list.size() == kMostCopies + 1);
    CHECK(std::ranges::count(list, CopyKind::named, &Copy::kind) == 1);
    const auto named = std::ranges::find(list, CopyKind::named, &Copy::kind);
    CHECK(named->name == "The first / good one");
    CHECK(named->time == "2026-12-27 09:05:01");
    CHECK(std::ranges::is_sorted(list, [](const Copy& a, const Copy& b) { return a.time > b.time; }));

    // What somebody has put into a copy stays, and what is no copy is passed over.
    write(place.copies / "mine" / "campaign.json", "{}");
    CHECK(copies.list().size() == list.size());
}

TEST_CASE("editor copies: a new day has a copy of its own while the editor stays open", "[editor]") {
    const Place place{"days"};
    auto [storage, document] = place.open();
    for (int i = 1; const Moment& when : {kMorning, kMorning, kNextDay}) {
        change_both(document, i++);
        CHECK(storage.save(document, when).state == State::saved);
    }
    CHECK(storage.copies()->list().size() == 2);
}

TEST_CASE("editor copies: going back is a step to undo, and the list says what differs", "[editor]") {
    const Place place{"back"};
    auto [storage, document] = place.open();
    const PackageFiles before = document.files();
    change_both(document, 4);
    REQUIRE(document.change("one ending less",
                            {erase_value({std::string{"campaign.json"}, std::string{"nodes"}, std::size_t{2}})}));
    CHECK(storage.save(document, kMorning).state == State::saved);
    const auto list = storage.copies()->list();
    REQUIRE(list.size() == 1);
    const auto old = Copies::read(list[0]);
    REQUIRE(old);
    const Difference d = difference(document.files(), *old);
    CHECK((d.stations == 1 && d.texts == 1 && d.other));
    REQUIRE(document.take("back to the morning", *old));
    CHECK(document.files().files == before.files);
    CHECK(document.undo());
    CHECK(document.find(banner())->integer == 4);
}
