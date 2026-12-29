// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Saving in the campaign editor (#1498): whole or not at all, whatever stops it; copies of older states; and what
// another program has written is not lost.
#include "openmoo2/editor/storage.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "../campaign/campaign_support.hpp"
#include "../held_file.hpp"
#include "../junction.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/editor/plain_words.hpp"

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

constexpr const char *kMainFile = "campaign.json", *kText = "text/en.json";

constexpr const char* kScript = "script/main.lua";
// Gives the campaign on the disk a script (#159).
void add_script(const Place& place, std::string_view script) {
    const PackageFiles files = place.files();
    const std::string* main = files.find(kMainFile);
    REQUIRE(main != nullptr);
    write(place.folder / kMainFile,
          test::with(*main, "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": ["));
    write(place.folder / kScript, script);
}
// Everything a folder holds, with the folders in it.
std::size_t entries(const fs::path& folder) {
    return fs::exists(folder) ? static_cast<std::size_t>(std::distance(fs::recursive_directory_iterator(folder),
                                                                       fs::recursive_directory_iterator()))
                              : 0;
}

// The two files of the campaign as they lie there; one that is missing is not in it.
using OnDisk = std::map<std::string, std::string>;
OnDisk on_disk(const fs::path& folder) {
    OnDisk out;
    for (const char* name : {kMainFile, kText}) {
        if (std::ifstream in(folder / name, std::ios::binary); in) {
            out[name] = {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        }
    }
    return out;
}
OnDisk as_disk(const PackageFiles& files) {
    return {files.files.begin(), files.files.end()};
}
// Whether one of the copies holds these bytes under this name.
bool in_a_copy(const fs::path& copies, const std::string& name, const std::string& text) {
    const auto list = Copies{copies}.list();
    return std::ranges::any_of(list, [&](const Copy& c) {
        const auto files = Copies::read(c);
        return files && files->find(name) != nullptr && *files->find(name) == text;
    });
}

// Saves, and leaves the note of the writing as if it could not be taken away (another program held it).
void save_with_a_note_left(Storage::Opened& opened, const Place& place) {
    const fs::path note = place.copies / "unfinished", kept = place.copies.parent_path() / "note";
    fs::remove_all(kept);
    {
        const BeforeEachStep watch{[&] {
            if (!fs::exists(kept) && opened.storage.copies()->unfinished()) {
                fs::copy(note, kept, fs::copy_options::recursive);
            }
        }};
        REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
    }
    fs::remove_all(note);
    fs::copy(kept, note, fs::copy_options::recursive);
    REQUIRE(opened.storage.copies()->unfinished());
}

// What another program does to a file.
enum class Outside { nothing, changed, gone };
constexpr std::array kOutside{Outside::nothing, Outside::changed, Outside::gone};
void do_outside(const fs::path& file, Outside what, std::string_view text) {
    if (what == Outside::changed) {
        write(file, text);
    } else if (what == Outside::gone) {
        fs::remove(file);
    }
}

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

TEST_CASE("editor storage: KEEP MINE for each file there, changed or gone, with and without a note", "[editor]") {
    const std::string other_main = test::with(test::small_campaign(), "CC0", "CC1");
    const std::string other_text = test::with(test::small_texts(), "Small", "Theirs");
    for (const Outside main : kOutside) {
        for (const Outside text : kOutside) {
            for (const bool note : {false, true}) {
                INFO("campaign.json " << static_cast<int>(main) << ", text " << static_cast<int>(text) << ", note "
                                      << note);
                const Place place{"table"};
                Storage::Opened opened = place.open();
                change_both(opened.document, 4);
                if (note) {
                    save_with_a_note_left(opened, place);
                } else {
                    REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
                }
                change_both(opened.document, 5);
                const OnDisk mine = as_disk(opened.document.files());
                do_outside(place.folder / kMainFile, main, other_main);
                do_outside(place.folder / kText, text, other_text);
                const OnDisk theirs = on_disk(place.folder);
                if (main != Outside::nothing || text != Outside::nothing) {
                    CHECK(opened.storage.save(opened.document, kMorning).state == State::changed);
                    CHECK(on_disk(place.folder) == theirs);
                    CHECK(opened.storage.keep_mine(kMorning));
                }
                CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
                CHECK(on_disk(place.folder) == mine);
                CHECK((main != Outside::changed || in_a_copy(place.copies, kMainFile, other_main)));
                CHECK((text != Outside::changed || in_a_copy(place.copies, kText, other_text)));
                // The next start changes nothing and has no note left.
                CHECK(Storage::open(place.folder, place.copies));
                CHECK(on_disk(place.folder) == mine);
                CHECK_FALSE(Copies{place.copies}.unfinished());
            }
        }
    }
}

TEST_CASE("editor storage: the start for each file as before, new, changed or gone, with and without a note",
          "[editor]") {
    enum class Is { before, after, changed, gone };
    constexpr std::array kAll{Is::before, Is::after, Is::changed, Is::gone};
    for (const Is main : kAll) {
        for (const Is text : kAll) {
            for (const bool note : {false, true}) {
                INFO("campaign.json " << static_cast<int>(main) << ", text " << static_cast<int>(text) << ", note "
                                      << note);
                const Place place{"start"};
                const OnDisk before = on_disk(place.folder);
                OnDisk after;
                {
                    Storage::Opened opened = place.open();
                    change_both(opened.document, 4);
                    after = as_disk(opened.document.files());
                    // Stopped when the note is there and nothing else.
                    const BeforeEachStep watch{[&] {
                        if (opened.storage.copies()->unfinished()) {
                            throw Stopped{};
                        }
                    }};
                    CHECK_THROWS_AS(opened.storage.save(opened.document, kMorning), Stopped);
                }
                if (!note) {
                    fs::remove_all(place.copies);
                }
                const auto put = [&](const char* name, Is is, const std::string& other) {
                    if (is == Is::gone) {
                        fs::remove(place.folder / name);
                    } else {
                        write(place.folder / name, is == Is::before  ? before.at(name)
                                                   : is == Is::after ? after.at(name)
                                                                     : other);
                    }
                };
                put(kMainFile, main, test::with(test::small_campaign(), "CC0", "CC1"));
                put(kText, text, test::with(test::small_texts(), "Small", "Theirs"));
                const OnDisk found = on_disk(place.folder);
                const auto of_the_writing = [](Is is) { return is == Is::before || is == Is::after; };
                const bool finishes = note && of_the_writing(main) && of_the_writing(text);
                const bool opens = static_cast<bool>(Storage::open(place.folder, place.copies));
                CHECK(opens == (main != Is::gone));
                CHECK(on_disk(place.folder) == (finishes ? after : found));
                CHECK_FALSE(Copies{place.copies}.unfinished());
                if (note && !finishes) {  // nothing of the writing is lost either
                    CHECK(in_a_copy(place.copies, kMainFile, after.at(kMainFile)));
                    CHECK(in_a_copy(place.copies, kText, after.at(kText)));
                }
            }
        }
    }
}

TEST_CASE("editor storage: KEEP MINE after files are gone, stopped at any moment of the writing", "[editor]") {
    for (const bool all : {false, true}) {  // the whole folder, or campaign.json alone
        bool through = false;
        std::size_t finished = 0;
        for (int stop = 0; !through; ++stop) {
            REQUIRE(stop < 200);
            INFO("all " << all << ", stopped at step " << stop);
            const Place place{"gone"};
            OnDisk mine;
            bool noted = false;
            {
                Storage::Opened opened = place.open();
                change_both(opened.document, 4);
                mine = as_disk(opened.document.files());
                all ? fs::remove_all(place.folder) : std::uintmax_t{fs::remove(place.folder / kMainFile)};
                REQUIRE(opened.storage.keep_mine(kMorning));
                int step = 0;
                const BeforeEachStep watch{[&] {
                    noted = opened.storage.copies()->unfinished().has_value();
                    if (step++ == stop) {
                        throw Stopped{};
                    }
                }};
                try {
                    through = opened.storage.save(opened.document, kMorning).state == State::saved;
                    CHECK(through);
                } catch (const Stopped&) {
                    through = false;
                }
            }
            if (noted || through) {  // from here on the next start has to bring it back
                CHECK(Storage::open(place.folder, place.copies));
                CHECK(on_disk(place.folder) == mine);
                ++finished;
            }
        }
        CHECK(finished > 3);
    }
}

TEST_CASE("editor storage: an old note does not undo a later writing of one file", "[editor]") {
    const Place place{"oldnote"};
    const std::string old_title = *place.files().find(kText);
    Storage::Opened opened = place.open();
    change_both(opened.document, 4);
    save_with_a_note_left(opened, place);
    REQUIRE(opened.document.change("back", {set_value(title(), text_value("Small"))}));
    const auto saved = opened.storage.save(opened.document, kMorning);
    CHECK(saved.files == std::vector<std::string>{kText});
    CHECK(*place.files().find(kText) == old_title);
    CHECK(Storage::open(place.folder, place.copies));
    CHECK(*place.files().find(kText) == old_title);
}

#if defined(_WIN32)
TEST_CASE("editor storage: a note that another program holds is no note any more", "[editor]") {
    const Place place{"heldnote"};
    Storage::Opened opened = place.open();
    change_both(opened.document, 4);
    std::optional<test::HeldFile> held;
    {
        const BeforeEachStep watch{[&] {
            if (!held && opened.storage.copies()->unfinished()) {
                held.emplace(place.copies / "unfinished" / kMainFile);
            }
        }};
        CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
    }
    REQUIRE(held);
    CHECK_FALSE(opened.storage.copies()->unfinished());
    // As long as it is held no new note can be written: refused, never two states in one.
    change_both(opened.document, 5);
    const OnDisk before = on_disk(place.folder);
    CHECK(opened.storage.save(opened.document, kMorning).state == State::failed);
    CHECK(on_disk(place.folder) == before);
    held->release();
    CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
    CHECK_FALSE(opened.storage.copies()->unfinished());
}
#endif

TEST_CASE("editor storage: a refusal says the true reason in both languages", "[editor]") {
    const Place place{"reasons"};
    std::vector<campaign::Problem> refused;
    for (const auto& opened : {Storage::open(place.folder / "nothing", place.copies),
                               Storage::open(place.folder, place.folder / "copies")}) {
        REQUIRE_FALSE(opened);
        refused.push_back(opened.error().at(0));
    }
    const auto empty = Document::open(PackageFiles{});
    REQUIRE_FALSE(empty);
    refused.push_back(empty.error().at(0));
    for (const campaign::Problem& p : refused) {
        INFO(p.text);
        CHECK_FALSE(p.text_de.empty());
        CHECK(plain_words(p, true) == p.text_de);
        CHECK(plain_words(p, false) == p.text);
    }
    // A file that is changed in the very moment of the writing can be read, and nobody holds it.
    Storage::Opened opened = place.open();
    change_both(opened.document, 4);
    const BeforeEachStep watch{[&] {
        if (*place.files().find(kText) != test::small_texts()) {
            write(place.folder / kMainFile, test::with(test::small_campaign(), "CC0", "CC1"));
        }
    }};
    const auto result = opened.storage.save(opened.document, kMorning);
    CHECK(result.state == State::failed);
    CHECK(result.why.en.find("changed by another program") != std::string::npos);
    CHECK(result.why.de.find("von einem anderen Programm ge") != std::string::npos);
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

TEST_CASE("editor storage: a campaign with a script is saved, and a copy holds the script (#159)", "[editor][script]") {
    const Place place{"script"};
    add_script(place, "-- one\n");
    const PackageFiles before = place.files();
    REQUIRE(before.find(kScript) != nullptr);
    auto [storage, document] = place.open();
    // One file, then two.
    REQUIRE(document.change("one", {set_value(title(), text_value("One"))}));
    const SaveResult one = storage.save(document, kMorning);
    INFO(one.why.en);
    CHECK(one.state == State::saved);
    change_both(document, 4);
    const SaveResult two = storage.save(document, kMorning);
    INFO(two.why.en);
    CHECK(two.state == State::saved);
    CHECK(two.files.size() == 2);
    CHECK(place.files().files == document.files().files);
    CHECK_FALSE(fs::exists(place.copies / "unfinished"));  // with its script and the folder of it
    // Back to the copy: the script is there, too.
    const auto list = storage.copies()->list();
    REQUIRE(list.size() == 1);
    const auto old = Copies::read(list[0]);
    REQUIRE(old);
    CHECK(old->files == before.files);
    write(place.folder / kScript, "-- two\n");
    CHECK(difference(place.files(), document.files()).other);  // only the script differs
    CHECK_FALSE(difference(document.files(), document.files()).other);
    auto again = place.open();
    REQUIRE(again.document.take("back to the morning", *old));
    CHECK(again.storage.save(again.document, kMorning).state == State::saved);
    CHECK(place.files().files == before.files);
}

TEST_CASE("editor copies: the oldest copy goes with its script and its folders (#159)", "[editor][script]") {
    const Place place{"script-copies"};
    add_script(place, "-- one\n");
    Copies copies{place.copies};
    Moment when = kMorning;
    fs::path oldest;
    for (std::size_t i = 0; i <= kMostCopies; ++i) {
        when.minute = 10 + static_cast<int>(i);
        const auto kept = copies.keep(place.files(), CopyKind::pack, when);
        REQUIRE(kept);
        oldest = i == 0 ? *kept : oldest;
        CHECK(entries(*kept) == 6);  // three files of the campaign, the note about it, two folders
    }
    CHECK(copies.list().size() == kMostCopies);
    CHECK_FALSE(fs::exists(oldest));
}

TEST_CASE("editor storage: with a script, stopped at any moment the campaign is the old or the new one (#159)",
          "[editor][script]") {
    std::size_t old_ones = 0, new_ones = 0;
    bool through = false;
    for (int stop = 0; !through; ++stop) {
        REQUIRE(stop < 200);
        INFO("stopped at step " << stop);
        const Place place{"script-stop"};
        add_script(place, "-- one\n");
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
        auto opened = place.open();
        const PackageFiles now = place.files();
        CHECK((now.files == before.files || now.files == after.files));
        (now.files == before.files ? old_ones : new_ones) += 1;
        CHECK_FALSE(opened.storage.copies()->unfinished());
    }
    CHECK(old_ones > 3);
    CHECK(new_ones > 3);
}

TEST_CASE("editor storage: the note of a writing never holds the script of an older one (#159)", "[editor][script]") {
    const Place place{"script-note"};
    add_script(place, "-- one\n");
    auto opened = place.open();
    change_both(opened.document, 4);
    save_with_a_note_left(opened, place);
    REQUIRE(fs::exists(place.copies / "unfinished" / kScript));
    // The campaign has no script any more when the next note is written.
    fs::remove_all(place.folder / "script");
    write(place.folder / kMainFile,
          test::with(*place.files().find(kMainFile), "\"script\": \"script/main.lua\",\n", ""));
    PackageFiles without = place.files();
    REQUIRE(without.find(kScript) == nullptr);
    Copies copies{place.copies};
    REQUIRE(copies.begin({.after = without}, kMorning).empty());
    const auto note = copies.unfinished();
    REQUIRE(note);
    CHECK(note->after.files == without.files);
    CHECK_FALSE(fs::exists(place.copies / "unfinished" / "script"));
}

// A campaign folder of somebody else must not lead the program into another folder (#2357).
namespace {
// An opened campaign with a change that is not saved, and another campaign beside it to which the links lead.
struct Linked {
    explicit Linked(const std::string& name)
        : place(name), other(place.folder.parent_path() / "other"), opened(place.open()) {
        write(other / kMainFile, test::small_campaign());
        write(other / kText, test::small_texts());
        change_both(opened.document, 4);
    }
    // Whoever reads or writes the folder is refused, with a reason in the language of the player.
    void refused(std::string_view name) {
        INFO(name);
        const auto says = [&](const std::string& en, const std::string& de) {
            INFO(en << "\n" << de);
            CHECK(en.find(std::string{name} + " is a link") != std::string::npos);
            CHECK(de.find(std::string{name} + " ist eine Verknüpfung") != std::string::npos);
            CHECK(de.find("is a link") == std::string::npos);
        };
        const auto en = campaign::read_folder(place.folder), de = campaign::read_folder(place.folder, true);
        REQUIRE_FALSE(en);
        REQUIRE_FALSE(de);
        says(en.error(), de.error());
        const auto open = Storage::open(place.folder, place.copies);
        REQUIRE_FALSE(open);
        says(campaign::sentences_of(open.error()), campaign::sentences_of(open.error(), true));
        const SaveResult saved = opened.storage.save(opened.document, kMorning);
        CHECK(saved.state == State::failed);
        says(saved.why.en, saved.why.de);
        const auto take_en = opened.storage.take_outside(opened.document, kMorning);
        const auto take_de = opened.storage.take_outside(opened.document, kMorning, true);
        REQUIRE_FALSE(take_en);
        REQUIRE_FALSE(take_de);
        says(take_en.error(), take_de.error());
        const auto keep_en = opened.storage.keep_mine(kMorning), keep_de = opened.storage.keep_mine(kMorning, true);
        REQUIRE_FALSE(keep_en);
        REQUIRE_FALSE(keep_de);
        says(keep_en.error(), keep_de.error());
        CHECK(on_disk(other) == as_disk(test::small_files()));  // nothing was written behind the link
    }
    Place place;
    fs::path other;
    Storage::Opened opened;
};
}  // namespace

TEST_CASE("editor storage: links in the folder of a campaign are not followed", "[editor][campaign][files]") {
    Linked linked("links");
    const fs::path& folder = linked.place.folder;
    CHECK_FALSE(campaign::is_link(folder / kMainFile));
    CHECK_FALSE(campaign::is_link(folder / "text"));
    CHECK_FALSE(campaign::is_link(folder / "gone"));
    std::error_code ec;
    fs::remove_all(folder / "text");
    fs::create_directory_symlink(linked.other / "text", folder / "text", ec);
    if (ec) {
        SKIP("this system lets the test make no link: " << ec.message());
    }
    linked.refused("text");
    fs::remove(folder / "text");
    write(folder / kText, test::small_texts());
    fs::remove(folder / kMainFile);
    fs::create_symlink(linked.other / kMainFile, folder / kMainFile);
    linked.refused(kMainFile);
}

#if defined(_WIN32)
// Everybody may make the second kind of link of Windows, a junction.
TEST_CASE("editor storage: a junction in the folder of a campaign is not followed", "[editor][campaign][files]") {
    Linked linked("junction");
    const fs::path text = linked.place.folder / "text";
    fs::remove_all(text);
    REQUIRE(test::make_junction(text, linked.other / "text"));
    CHECK(fs::exists(text / "en.json"));  // it leads there
    CHECK(campaign::is_link(text));
    linked.refused("text");
    // Also when a writing was interrupted before.
    fs::remove(text);
    write(linked.place.folder / kText, test::small_texts());
    save_with_a_note_left(linked.opened, linked.place);
    fs::remove_all(text);
    REQUIRE(test::make_junction(text, linked.other / "text"));
    change_both(linked.opened.document, 5);
    linked.refused("text");
    CHECK(linked.opened.storage.copies()->unfinished());  // the note waits for the folder
    fs::remove(text);
    CHECK(fs::exists(linked.other / kText));
}
#endif
