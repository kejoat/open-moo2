// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Saving in the campaign editor (#1498, #2840): whatever stops it, every version that somebody was told is saved lies
// there whole; the copies; and what another program has written is not lost.
#include "openmoo2/editor/storage.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <fstream>
#include <functional>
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
#include "kept_copies.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/editor/plain_words.hpp"
#include "openmoo2/formats/zip.hpp"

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
// Whether these files lie somewhere whole: as the state, in the folder while no saving goes on, or among the copies.
bool lies_there(const Place& place, const PackageFiles& files) {
    const auto state = read_version(place.copies / "saved.omcampaign");
    if (state && test::same_files(state->files, files)) {
        return true;
    }
    const auto folder = campaign::read_parts(place.folder);
    if (folder && (!state || state->done) && test::same_files(*folder, files)) {
        return true;
    }
    return std::ranges::any_of(test::copies_in(place.copies),
                               [&](const test::Copy& c) { return test::same_files(c.version.files, files); });
}
// Runs `act` until step `stop` on the disk; whether it was through before.
bool through_before(int stop, const std::function<void()>& act) {
    int step = 0;
    const BeforeEachStep watch{[&] {
        if (step++ == stop) {
            throw Stopped{};
        }
    }};
    try {
        act();
    } catch (const Stopped&) {
        return false;
    }
    return true;
}
// Leaves the state of a saving that was stopped before the first file of the folder; what was to be saved.
PackageFiles cut_off(const Place& place, int n) {
    auto opened = place.open();
    change_both(opened.document, n);
    const BeforeEachStep watch{[&] {
        if (const auto state = read_version(place.copies / "saved.omcampaign"); state && !state->done) {
            throw Stopped{};
        }
    }};
    CHECK_THROWS_AS(opened.storage.save(opened.document, kMorning), Stopped);
    return opened.document.files();
}
// How many files and folders lie in one.
std::ptrdiff_t entries_of(const fs::path& folder) {
    return std::distance(fs::directory_iterator(folder), fs::directory_iterator());
}
std::string bytes_there(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// Whether the state is that of a saving that is not done.
bool result_kept(const Place& place) {
    const auto state = read_version(place.copies / "saved.omcampaign");
    return state && !state->done;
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
    auto [storage, document, found] = place.open();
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
    auto [storage, document, found] = place.open();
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

TEST_CASE("editor storage: a full disk costs no version", "[editor]") {
    std::size_t failed = 0, kept = 0;
    bool saved = false;
    constexpr std::size_t kStep = 150;
    for (std::size_t room = 0; !saved; room += kStep) {
        REQUIRE(room < 100'000);
        INFO(room);
        const Place place{"full"};
        const PackageFiles before = place.files();
        auto [storage, document, found] = place.open();
        change_both(document, 4);
        {
            const DiskFullAfter full{room};
            const auto result = storage.save(document, kMorning);
            saved = result.state == State::saved;
            if (saved) {
                CHECK(place.files().files == document.files().files);
                continue;
            }
            CHECK((result.state == State::failed || result.state == State::kept));
            (result.state == State::kept ? kept : failed) += 1;
            CHECK_FALSE(result.why.en.empty());
            CHECK_FALSE(result.why.de.empty());
            CHECK(lies_there(place, result.state == State::kept ? document.files() : before));
            CHECK((result.state == State::kept || place.files().files == before.files));
        }
        // With room again the same program goes on, and so does the next one.
        if (kept % 2 == 0) {
            auto again = place.open();
            CHECK(again.document.files().files == (result_kept(place) ? document.files().files : before.files));
        }
        CHECK(storage.save(document, kMorning).state == State::saved);
        CHECK(place.files().files == document.files().files);
    }
    CHECK(failed > 3);
    CHECK(kept > 3);
}

TEST_CASE("editor storage: another program between two files is seen before anything is called saved", "[editor]") {
    for (const char* name : {kText, kMainFile}) {  // the file that is written already, and the one that comes next
        INFO(name);
        const Place place{"second"};
        const PackageFiles before = place.files();
        Storage::Opened opened = place.open();
        change_both(opened.document, 4);
        const std::string by_hand = std::string{name} == kText ? test::with(test::small_texts(), "Small", "Theirs")
                                                               : test::with(test::small_campaign(), "CC0", "CC1");
        bool done = false;
        {
            const BeforeEachStep watch{[&] {
                if (!done && *place.files().find(kText) != *before.find(kText)) {
                    write(place.folder / name, by_hand);
                    done = true;
                }
            }};
            CHECK(opened.storage.save(opened.document, kMorning).state != State::saved);
        }
        REQUIRE(done);
        CHECK(*place.files().find(name) == by_hand);
        CHECK(opened.storage.save(opened.document, kMorning).state == State::changed);
        CHECK(lies_there(place, opened.document.files()));  // the own version, too, before anybody answers
        CHECK(place.open().state == State::changed);
        for (const auto& e : fs::recursive_directory_iterator(place.folder)) {
            CHECK(e.path().extension().string() != ".tmp");
        }
    }
}

#if defined(_WIN32)
TEST_CASE("editor storage: a file that another program holds is waited for; the state has everything", "[editor]") {
    const Place place{"held"};
    auto [storage, document, found] = place.open();
    change_both(document, 4);
    {
        const test::HeldFile held{place.folder / kMainFile};
        CHECK(storage.save(document, kMorning).state == State::failed);  // it cannot even be read
    }
    CHECK(storage.save(document, kMorning).state == State::saved);
    change_both(document, 5);
    std::ifstream reader(place.folder / kMainFile, std::ios::binary);  // it can be read, but not replaced
    const auto result = storage.save(document, kMorning);
    CHECK(result.state == State::kept);
    CHECK(result.why.en.find("Everything is saved in one file") != std::string::npos);
    CHECK(result.why.de.find("Alles ist in einer Datei gespeichert") != std::string::npos);
    CHECK(place.open().document.files().files == document.files().files);
    change_both(document, 6);  // and it goes on being kept
    CHECK(storage.save(document, kMorning).state == State::kept);
    CHECK(lies_there(place, document.files()));
    reader.close();
    CHECK(storage.save(document, kMorning).state == State::saved);
    CHECK(place.files().files == document.files().files);
}
#endif

TEST_CASE("editor storage: stopped at any moment the next start has the old or the new version", "[editor]") {
    std::size_t old_ones = 0, new_ones = 0;
    bool through = false;
    for (int stop = 0; !through; ++stop) {
        REQUIRE(stop < 200);
        INFO("stopped at step " << stop);
        const Place place{"stop"};
        const PackageFiles before = place.files();
        PackageFiles after;
        {
            auto opened = place.open();
            change_both(opened.document, 4);
            after = opened.document.files();
            State saved = State::failed;
            through = through_before(stop, [&] { saved = opened.storage.save(opened.document, kMorning).state; });
            CHECK((!through || saved == State::saved));
        }
        auto opened = place.open();
        CHECK(opened.state != State::changed);
        const auto now = opened.document.files().files;
        CHECK((now == before.files || now == after.files));
        (now == before.files ? old_ones : new_ones) += 1;
        CHECK(opened.storage.take_note().empty());
        CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
        CHECK(place.files().files == now);
        change_both(opened.document, 5);
        CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
        CHECK(place.files().files == opened.document.files().files);
    }
    CHECK(old_ones >= 3);
    CHECK(new_ones > 3);
}

TEST_CASE("editor storage: changed by another program, both are kept", "[editor]") {
    const Place place{"outside"};
    auto [storage, document, found] = place.open();
    change_both(document, 4);
    const PackageFiles mine = document.files();
    CHECK_FALSE(storage.changed_outside(document));
    CHECK_FALSE(test::asked(storage, document));
    write(place.folder / "text" / "en.json", test::with(test::small_texts(), "Small", "Theirs"));
    const PackageFiles theirs = place.files();
    CHECK(storage.changed_outside(document));
    CHECK(storage.save(document, kMorning).state == State::changed);
    CHECK(place.files().files == theirs.files);
    const auto choice = test::asked(storage, document);
    REQUIRE(choice);
    CHECK(choice->can_take);
    CHECK_FALSE(choice->gone);
    CHECK(choice->mine_time.empty());  // it was never saved
    CHECK(choice->theirs_time.size() == kMorning.text().size());
    CHECK((choice->difference.texts == 1 && choice->difference.other));

    SECTION("take it") {
        REQUIRE(test::answer(storage, document, true, kMorning));
        CHECK(document.files().files == theirs.files);
        CHECK(storage.unsaved(document).empty());
        const auto list = test::copies_in(place.copies);  // both: after an Undo the other one was not chosen
        REQUIRE(list.size() == 2);
        CHECK(std::ranges::any_of(list, [&](const test::Copy& c) { return c.version.files.files == mine.files; }));
        CHECK(storage.save(document, kMorning).state == State::saved);
        CHECK(document.undo());
        CHECK(document.find(banner())->integer == 4);
        CHECK(storage.save(document, kMorning).state == State::saved);
        CHECK(place.files().files == mine.files);
    }
    SECTION("keep mine") {
        REQUIRE(test::answer(storage, document, false, kMorning));
        CHECK(storage.save(document, kMorning).state == State::saved);
        CHECK(place.files().files == mine.files);
        const auto list = test::copies_in(place.copies);
        REQUIRE(list.size() == 1);
        CHECK(list[0].version.files.files == theirs.files);
        // The page names the very file.
        const Words told = storage.take_note();
        CHECK(told.en.find(list[0].file.filename().string()) != std::string::npos);
        CHECK(told.de.find(list[0].file.filename().string()) != std::string::npos);
    }
    SECTION("theirs is broken") {
        write(place.folder / "campaign.json", "{ broken");
        const PackageFiles broken = place.files();
        CHECK_FALSE(test::asked(storage, document)->can_take);
        CHECK_FALSE(test::answer(storage, document, true, kMorning));
        CHECK(document.files().files == mine.files);
        REQUIRE(test::answer(storage, document, false, kMorning));
        CHECK(lies_there(place, broken));
        CHECK(storage.save(document, kMorning).state == State::saved);
        CHECK(place.files().files == mine.files);
    }
    SECTION("theirs has more languages than the game reads (#2840)") {
        for (char c = 'a'; c <= 'z'; ++c) {
            write(place.folder / "text" / (std::string{"x"} + c + ".json"), "{}");
            write(place.folder / "text" / (std::string{"y"} + c + ".json"), "{}");
        }
        CHECK_FALSE(campaign::read_parts(place.folder));
        CHECK_FALSE(test::asked(storage, document)->can_take);
        REQUIRE(test::answer(storage, document, false, kMorning));
        CHECK(storage.save(document, kMorning).state == State::saved);
        const auto list = test::copies_in(place.copies);
        REQUIRE(list.size() == 1);
        CHECK(list[0].version.files.files.size() == 2 + 52);
        CHECK(place.files().files == mine.files);
    }
    SECTION("the folder is gone") {
        fs::remove_all(place.folder);
        CHECK(storage.save(document, kMorning).state == State::changed);
        CHECK(test::asked(storage, document)->gone);
        CHECK_FALSE(test::answer(storage, document, true, kMorning));
        REQUIRE(test::answer(storage, document, false, kMorning));
        CHECK(storage.save(document, kMorning).state == State::saved);
        CHECK(place.files().files == mine.files);
    }
    SECTION("it is as it was again") {
        write(place.folder / "text" / "en.json", test::small_texts());
        CHECK_FALSE(test::asked(storage, document));
        CHECK(storage.save(document, kMorning).state == State::saved);
    }
    SECTION("the program ends") {
        CHECK(storage.keep_version(document, kMorning));
        change_both(document, 5);  // and once more, after some more work
        CHECK(storage.keep_version(document, kMorning));
        CHECK(storage.keep_version(document, kMorning));
        CHECK(lies_there(place, document.files()));
        CHECK(test::copies_in(place.copies).empty());  // the newer own version takes the place of the older (#2888)
        CHECK(place.files().files == theirs.files);
        auto next = place.open();  // it is asked again, with all of the own version
        CHECK(next.state == State::changed);
        CHECK(next.document.files().files == document.files().files);
        // A state of somebody else is not touched: then the own version is a copy.
        const PackageFiles others = [&] {
            change_both(next.document, 6);
            REQUIRE(test::answer(next.storage, next.document, false, kMorning));
            REQUIRE(next.storage.save(next.document, kMorning).state == State::saved);
            return next.document.files();
        }();
        change_both(document, 7);
        CHECK(storage.keep_version(document, kMorning));
        CHECK(lies_there(place, others));
        CHECK(lies_there(place, document.files()));
        CHECK(place.open().state == State::saved);
    }
}

TEST_CASE("editor storage: KEEP MINE for each file there, changed or gone, with and without a state", "[editor]") {
    const std::string other_main = test::with(test::small_campaign(), "CC0", "CC1");
    const std::string other_text = test::with(test::small_texts(), "Small", "Theirs");
    for (const Outside main : kOutside) {
        for (const Outside text : kOutside) {
            for (const bool state : {false, true}) {
                INFO("campaign.json " << static_cast<int>(main) << ", text " << static_cast<int>(text) << ", state "
                                      << state);
                const Place place{"table"};
                Storage::Opened opened = place.open();
                change_both(opened.document, 4);
                REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
                if (!state) {
                    fs::remove(place.copies / "saved.omcampaign");
                }
                change_both(opened.document, 5);
                const OnDisk mine = as_disk(opened.document.files());
                do_outside(place.folder / kMainFile, main, other_main);
                do_outside(place.folder / kText, text, other_text);
                const OnDisk theirs = on_disk(place.folder);
                const PackageFiles others{.files = {theirs.begin(), theirs.end()}};
                if (main != Outside::nothing || text != Outside::nothing) {
                    CHECK(opened.storage.save(opened.document, kMorning).state == State::changed);
                    CHECK(on_disk(place.folder) == theirs);
                    CHECK(test::answer(opened.storage, opened.document, false, kMorning));
                    CHECK((others.files.empty() || lies_there(place, others)));
                }
                CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
                CHECK(on_disk(place.folder) == mine);
                CHECK(place.open().state == State::saved);
            }
        }
    }
}

TEST_CASE("editor storage: the start for each file as before, new, changed or gone, and for each state", "[editor]") {
    enum class Is { before, after, changed, gone };
    enum class Known { nothing, cut_off, done };
    constexpr std::array kAll{Is::before, Is::after, Is::changed, Is::gone};
    for (const Is main : kAll) {
        for (const Is text : kAll) {
            for (const Known known : {Known::nothing, Known::cut_off, Known::done}) {
                INFO("campaign.json " << static_cast<int>(main) << ", text " << static_cast<int>(text) << ", state "
                                      << static_cast<int>(known));
                const Place place{"start"};
                const OnDisk before = on_disk(place.folder);
                const PackageFiles after = cut_off(place, 4);
                if (known == Known::done) {
                    auto opened = place.open();
                    REQUIRE(opened.state == State::kept);
                    REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
                } else if (known == Known::nothing) {
                    fs::remove_all(place.copies);
                }
                const auto put = [&](const char* name, Is is, const std::string& other) {
                    if (is == Is::gone) {
                        fs::remove(place.folder / name);
                    } else {
                        write(place.folder / name, is == Is::before  ? before.at(name)
                                                   : is == Is::after ? *after.find(name)
                                                                     : other);
                    }
                };
                put(kMainFile, main, test::with(test::small_campaign(), "CC0", "CC1"));
                put(kText, text, test::with(test::small_texts(), "Small", "Theirs"));
                const OnDisk found = on_disk(place.folder);
                auto opened = Storage::open(place.folder, place.copies);
                CHECK(on_disk(place.folder) == found);  // opening never writes there
                if (known == Known::nothing) {
                    CHECK(opened.has_value() == (main != Is::gone));
                    CHECK((!opened || as_disk(opened->document.files()) == found));
                    continue;
                }
                REQUIRE(opened);
                CHECK(opened->document.files().files == after.files);
                const auto of_the_saving = [](Is is) { return is == Is::before || is == Is::after; };
                const bool goes_on = known == Known::cut_off && of_the_saving(main) && of_the_saving(text);
                const bool same = found == as_disk(after);
                CHECK(opened->state == (goes_on                        ? State::kept
                                        : same && known == Known::done ? State::saved
                                                                       : State::changed));
                // Nothing is written before the answer, and both are there after it.
                const auto saved = opened->storage.save(opened->document, kMorning);
                CHECK(saved.state == (goes_on || same ? State::saved : State::changed));
                CHECK(on_disk(place.folder) == (goes_on ? as_disk(after) : found));
                if (saved.state == State::changed) {
                    CHECK(test::asked(opened->storage, opened->document)->mine_time == kMorning.text());
                    REQUIRE(test::answer(opened->storage, opened->document, false, kMorning));
                    CHECK(opened->storage.save(opened->document, kMorning).state == State::saved);
                    CHECK((found.empty() || lies_there(place, {.files = {found.begin(), found.end()}})));
                    CHECK(on_disk(place.folder) == as_disk(after));
                }
            }
        }
    }
}

TEST_CASE("editor storage: both answers, stopped at any moment, cost none of the two versions", "[editor]") {
    for (const bool take : {false, true}) {
        for (const int gone : {0, 1, 2}) {  // changed; campaign.json is gone; the whole folder is gone
            if (take && gone > 0) {
                continue;
            }
            bool through = false;
            for (int stop = 0; !through; ++stop) {
                REQUIRE(stop < 200);
                INFO("take " << take << ", gone " << gone << ", stopped at step " << stop);
                const Place place{"answers"};
                Storage::Opened opened = place.open();
                change_both(opened.document, 4);
                REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
                const PackageFiles mine = opened.document.files();
                gone == 2   ? fs::remove_all(place.folder)
                : gone == 1 ? std::uintmax_t{fs::remove(place.folder / kMainFile)}
                            : (write(place.folder / kText, test::with(test::small_texts(), "Small", "Theirs")), 0U);
                const OnDisk found = on_disk(place.folder);
                State saved = State::failed;
                through = through_before(stop, [&] {  // no macro in there: it would catch the stop
                    const bool answered =
                        take ? test::answer(opened.storage, opened.document, true, kMorning).has_value()
                             : test::answer(opened.storage, opened.document, false, kMorning).has_value();
                    saved = answered ? opened.storage.save(opened.document, kMorning).state : State::failed;
                });
                CHECK((!through || saved == State::saved));
                CHECK(lies_there(place, mine));
                CHECK((found.empty() || lies_there(place, {.files = {found.begin(), found.end()}})));
                auto next = Storage::open(place.folder, place.copies);
                REQUIRE(next);
                if (through) {
                    CHECK(next->state == State::saved);
                    CHECK(as_disk(next->document.files()) == (take ? found : as_disk(mine)));
                }
            }
        }
    }
}

TEST_CASE("editor storage: an older version somebody has put back is asked for, not undone", "[editor]") {
    const Place place{"restored"};
    const PackageFiles before = place.files();
    {
        auto opened = place.open();
        change_both(opened.document, 4);
        REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
    }
    for (const auto& [name, text] : before.files) {
        write(place.folder / name, text);
    }
    auto opened = place.open();
    CHECK(opened.state == State::changed);
    CHECK(opened.storage.save(opened.document, kMorning).state == State::changed);
    CHECK(place.files().files == before.files);
}

TEST_CASE("editor storage: two programs, and what the first one saves is not lost to the second one", "[editor]") {
    for (const bool cut : {false, true}) {
        INFO("the first one is stopped: " << cut);
        const Place place{"two"};
        Storage::Opened second = place.open();
        change_both(second.document, 7);
        PackageFiles first;
        if (cut) {
            first = cut_off(place, 4);
        } else {
            auto opened = place.open();
            change_both(opened.document, 4);
            first = opened.document.files();
            REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
        }
        CHECK(second.storage.changed_outside(second.document));
        CHECK(second.storage.save(second.document, kMorning).state == State::changed);
        CHECK(test::asked(second.storage, second.document)->can_take);
        CHECK(lies_there(place, first));
        REQUIRE(test::answer(second.storage, second.document, false, kMorning));
        CHECK(second.storage.save(second.document, kMorning).state == State::saved);
        CHECK(lies_there(place, first));
        CHECK(place.files().files == second.document.files().files);
    }
    SECTION("cut off and then changed by a third one: all three are there") {
        const Place place{"three"};
        Storage::Opened second = place.open();
        change_both(second.document, 7);
        const PackageFiles mine = second.document.files(), first = cut_off(place, 4);
        write(place.folder / kText, test::with(test::small_texts(), "Small", "Third"));
        const PackageFiles third = place.files();
        const bool take = GENERATE(false, true);
        REQUIRE((take ? test::answer(second.storage, second.document, true, kMorning)
                      : test::answer(second.storage, second.document, false, kMorning)));
        CHECK(second.storage.save(second.document, kMorning).state == State::saved);
        CHECK(place.files().files == (take ? third.files : mine.files));
        for (const PackageFiles* version : {&mine, &first, &third}) {
            CHECK(lies_there(place, *version));
        }
    }
}

// ---- the state, when it is not what was written ----

TEST_CASE("editor storage: a state is whole or it is not used, wherever it is damaged", "[editor]") {
    const Place place{"damaged"};
    const PackageFiles after = cut_off(place, 4);
    const fs::path file = place.copies / "saved.omcampaign";
    const std::string whole = bytes_there(file);
    std::size_t refused = 0;
    constexpr std::size_t kStep = 7;
    for (std::size_t at = 0; at < whole.size(); at += kStep) {
        for (const bool shorter : {false, true}) {
            std::string bytes = shorter ? whole.substr(0, at) : whole;
            if (!shorter) {
                bytes[at] = static_cast<char>(bytes[at] ^ 0x15);
            }
            write(file, bytes);
            INFO((shorter ? "cut at " : "changed at ") << at);
            const auto read = read_version(file);
            CHECK((!read || test::same_files(read->files, after)));  // the date in a head may be another one
            refused += read ? 0U : 1U;
        }
    }
    CHECK(refused > whole.size() / kStep);

    // The folder is opened as it is, and nothing of the damaged file goes.
    const std::string half = whole.substr(0, whole.size() / 2);
    write(file, half);
    const PackageFiles found = place.files();
    auto opened = place.open();
    CHECK(opened.document.files().files == found.files);
    CHECK(bytes_there(place.copies / "saved-damaged.omcampaign") == half);
    const Words note = opened.storage.take_note();
    CHECK(note.en.find("was damaged") != std::string::npos);
    CHECK(note.de.find("war beschädigt") != std::string::npos);
    CHECK(opened.storage.take_note().empty());
    // A new state is written at once: the folder alone could be changed by anybody.
    CHECK(opened.state == State::kept);
    CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
    CHECK(test::same_files(read_version(file)->files, found));
    change_both(opened.document, 5);
    CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
    write(file, half);
    CHECK(place.open().storage.take_note().en.find("saved-damaged-2") != std::string::npos);
    CHECK(bytes_there(place.copies / "saved-damaged.omcampaign") == half);
}

TEST_CASE("editor storage: the state of a newer program, or one that is held, is waited for", "[editor]") {
    const Place place{"newer"};
    cut_off(place, 4);
    const fs::path file = place.copies / "saved.omcampaign";
    std::string readme =
        "One whole version of a campaign, kept by the campaign editor of OpenMOO2.\n"
        "Do not change it: the lines below hold the check sum of each file.\nformat: 2\nnew: yes\n";
    const auto zip =
        formats::write_stored_zip(std::vector<formats::ZipFile>{{.name = "readme.txt", .bytes = bytes_of(readme)}});
    const std::string old = bytes_there(file);
    write(file, std::string(zip.begin(), zip.end()));
    const OnDisk found = on_disk(place.folder);
    const auto opened = Storage::open(place.folder, place.copies);
    REQUIRE_FALSE(opened);
    CHECK(opened.error().at(0).text.find("newer version of the program") != std::string::npos);
    CHECK(opened.error().at(0).text_de.find("neuere Version des Programms") != std::string::npos);
    CHECK(bytes_there(file) == std::string(zip.begin(), zip.end()));
    CHECK(on_disk(place.folder) == found);
#if defined(_WIN32)
    write(file, old);
    {
        const test::HeldFile held{file};
        const auto refused = Storage::open(place.folder, place.copies);
        REQUIRE_FALSE(refused);
        CHECK(refused.error().at(0).text.find("cannot be read just now") != std::string::npos);
    }
    CHECK(place.open().state == State::kept);
#endif
}

TEST_CASE("editor storage: what a program before 0.169 has noted is kept and told, and never finished", "[editor]") {
    for (const bool same : {false, true}) {
        INFO("the folder says the same: " << same);
        const Place place{"note"};
        const fs::path note = place.copies / "unfinished";
        write(note / "copy.json", R"({ "before": { "campaign.json": "0", "text/en.json": "0" } })");
        write(note / kMainFile, test::small_campaign());
        write(note / kText, same ? test::small_texts() : test::with(test::small_texts(), "Small", "Meant"));
        write(note / "text" / "notes.json", "somebody else's");
        const OnDisk found = on_disk(place.folder);
        auto opened = place.open();
        CHECK(opened.state == State::saved);
        CHECK(on_disk(place.folder) == found);
        const Words told = opened.storage.take_note();
        CHECK(told.empty() == same);
        CHECK((same || told.en.find("An older version of the program was interrupted") != std::string::npos));
        CHECK((same || told.en.find("copies/unfinished-") != std::string::npos));
        CHECK((same || told.de.find("Eine ältere Version des Programms wurde unterbrochen") != std::string::npos));
        CHECK_FALSE(fs::exists(note));
        std::size_t kept = 0;
        for (const auto& e : fs::recursive_directory_iterator(place.copies)) {
            kept += e.is_regular_file() ? 1U : 0U;
        }
        CHECK(kept == 4);                                 // every file of it, whoever has put it there
        CHECK(place.open().storage.take_note().empty());  // once
    }
}

TEST_CASE("editor storage: files of others stay, also those that are called like temporary ones", "[editor]") {
    const Place place{"others"};
    const std::vector<fs::path> theirs{place.folder / "text" / "en.json.tmp",
                                       place.folder / "campaign.json.tmp",
                                       place.folder / "notes.txt",
                                       place.folder / "text" / "own-notes.md",
                                       place.copies / "saved.omcampaign.tmp",
                                       place.copies / "2026.omcampaign"};
    for (const fs::path& file : theirs) {
        write(file, "somebody else's");
    }
    auto [storage, document, found] = place.open();
    for (int day = 1; day <= 14; ++day) {
        change_both(document, day);
        Moment when = kMorning;
        when.day = day;
        CHECK(storage.save(document, when).state == State::saved);
    }
    CHECK(test::copies_in(place.copies).size() == kMostCopies);
    for (const fs::path& file : theirs) {
        INFO(file.string());
        CHECK(bytes_there(file) == "somebody else's");
    }
}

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
    CHECK(result.state == State::kept);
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

TEST_CASE("editor copies: one a day, ten of them, and the versions that were not chosen stay", "[editor]") {
    const Place place{"copies"};
    auto [storage, document, found] = place.open();
    Copies& copies = *storage.copies();
    const PackageFiles files = place.files();
    REQUIRE(copies.keep(files, VersionKind::outside, kMorning));
    for (const Moment& when : {kMorning, kMorning, kNextDay}) {
        REQUIRE(copies.keep(files, VersionKind::day, when));
    }
    CHECK(test::copies_in(place.copies).size() == 3);
    for (int day = 1; day <= 12; ++day) {
        Moment later = kMorning;
        later.year = 2027;
        later.day = day;
        REQUIRE(copies.keep(files, VersionKind::day, later));
    }
    for (int i = 1; i <= 12; ++i) {
        change_both(document, i);
        REQUIRE(copies.keep(document.files(), VersionKind::outside, kMorning));  // all in the same second
    }
    const auto list = test::copies_in(place.copies);
    const auto days =
        std::ranges::count_if(list, [](const test::Copy& c) { return c.version.kind == VersionKind::day; });
    CHECK(days == static_cast<std::ptrdiff_t>(kMostCopies));
    CHECK(list.size() == kMostCopies + 13);
    CHECK(std::ranges::is_sorted(
        list, [](const test::Copy& a, const test::Copy& b) { return a.version.time > b.version.time; }));
}

TEST_CASE("editor copies: a new day has a copy of its own while the editor stays open", "[editor]") {
    const Place place{"days"};
    auto [storage, document, found] = place.open();
    for (int i = 1; const Moment& when : {kMorning, kMorning, kNextDay}) {
        change_both(document, i++);
        CHECK(storage.save(document, when).state == State::saved);
    }
    CHECK(test::copies_in(place.copies).size() == 2);
}

TEST_CASE("editor copies: going back is a step to undo, and the list says what differs", "[editor]") {
    const Place place{"back"};
    auto [storage, document, found] = place.open();
    const PackageFiles before = document.files();
    change_both(document, 4);
    REQUIRE(document.change("one ending less",
                            {erase_value({std::string{"campaign.json"}, std::string{"nodes"}, std::size_t{2}})}));
    CHECK(storage.save(document, kMorning).state == State::saved);
    const auto list = test::copies_in(place.copies);
    REQUIRE(list.size() == 1);
    const PackageFiles& old = list[0].version.files;
    const Difference d = difference(document.files(), old);
    CHECK((d.stations == 1 && d.texts == 1 && d.other));
    REQUIRE(document.take("back to the morning", old));
    CHECK(document.files().files == before.files);
    CHECK(document.undo());
    CHECK(document.find(banner())->integer == 4);
}

TEST_CASE("editor storage: a campaign with a script is saved, and a copy holds the script (#159)", "[editor][script]") {
    const Place place{"script"};
    add_script(place, "-- one\n");
    const PackageFiles before = place.files();
    REQUIRE(before.find(kScript) != nullptr);
    auto [storage, document, found] = place.open();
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
    // Back to the copy: the script is there, too.
    const auto list = test::copies_in(place.copies);
    REQUIRE(list.size() == 1);
    const PackageFiles& old = list[0].version.files;
    CHECK(old.files == before.files);
    write(place.folder / kScript, "-- two\n");
    CHECK(difference(place.files(), document.files()).other);  // only the script differs
    CHECK(place.open().state == State::changed);               // and that is another version, too
    write(place.folder / kScript, "-- one\n");
    CHECK_FALSE(difference(document.files(), document.files()).other);
    auto again = place.open();
    REQUIRE(again.document.take("back to the morning", old));
    CHECK(again.storage.save(again.document, kMorning).state == State::saved);
    CHECK(place.files().files == before.files);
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
        const auto taken = test::answer(opened.storage, opened.document, true, kMorning);
        REQUIRE_FALSE(taken);
        says(taken.error().en, taken.error().de);
        const auto kept = test::answer(opened.storage, opened.document, false, kMorning);
        REQUIRE_FALSE(kept);
        says(kept.error().en, kept.error().de);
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
    // Also when a saving was interrupted before.
    fs::remove(text);
    write(linked.place.folder / kText, test::small_texts());
    const PackageFiles after = cut_off(linked.place, 5);
    fs::remove_all(text);
    REQUIRE(test::make_junction(text, linked.other / "text"));
    linked.refused("text");
    CHECK(lies_there(linked.place, after));  // the state waits for the folder
    fs::remove(text);
    CHECK(fs::exists(linked.other / kText));
}
#endif

// ---- for whoever lists and plays a campaign (#2840) ----

namespace {
// A campaign where the editor puts it, beside the folder of its versions.
struct OfEditor {
    fs::path campaigns, folder, copies;
    explicit OfEditor(const std::string& name)
        : campaigns(test::unique_root("editor-work") / name),
          folder(work_folder(campaigns) / "mine"),
          copies(copies_folder(campaigns) / "mine") {
        fs::remove_all(campaigns);
        for (const auto& [file, text] : test::small_files().files) {
            write(folder / file, text);
        }
    }
    [[nodiscard]] PackageFiles files() const { return *campaign::read_folder(folder); }
};
}  // namespace

TEST_CASE("editor storage: whoever reads a campaign gets one whole version at every step of a saving", "[editor]") {
    std::size_t old_ones = 0, new_ones = 0, halves = 0;
    const OfEditor place{"steps"};
    const PackageFiles before = place.files();
    auto opened = Storage::open(place.folder, place.copies);
    REQUIRE(opened);
    change_both(opened->document, 4);
    const PackageFiles after = opened->document.files();
    for (int stop = 0;; ++stop) {
        REQUIRE(stop < 200);
        INFO("before step " << stop);
        fs::remove_all(place.copies);
        for (const auto& [name, text] : before.files) {
            write(place.folder / name, text);
        }
        auto again = Storage::open(place.folder, place.copies);
        REQUIRE(again);
        change_both(again->document, 4);
        const bool through = through_before(stop, [&] { (void)again->storage.save(again->document, kMorning); });
        const auto now = place.files().files;
        halves += now != before.files && now != after.files ? 1U : 0U;
        for (const fs::path& path : {place.folder, place.folder / kMainFile}) {
            const auto read = read_work(path);
            REQUIRE(read);
            CHECK((read->files == before.files || read->files == after.files));
            (read->files == before.files ? old_ones : new_ones) += 1;
        }
        const auto state = read_version(place.copies / "saved.omcampaign");
        CHECK((!state || state->done || read_work(place.folder)->files == state->files.files));
        if (through) {
            break;
        }
    }
    CHECK((old_ones > 0 && new_ones > 0 && halves > 0));  // the case was there
}

TEST_CASE("editor storage: a campaign whose folder is missing after a stop stands in the list", "[editor]") {
    const OfEditor place{"list"};
    CHECK(cut_off_campaigns(place.campaigns).empty());
    auto opened = Storage::open(place.folder, place.copies);
    REQUIRE(opened);
    change_both(opened->document, 4);
    REQUIRE(opened->storage.save(opened->document, kMorning).state == State::saved);
    const PackageFiles mine = opened->document.files();
    // Its folder is deleted after a whole saving: that was somebody's wish.
    fs::remove_all(place.folder);
    CHECK(cut_off_campaigns(place.campaigns).empty());
    // KEEP MINE, and the program is stopped before the first file is there again.
    change_both(opened->document, 5);
    REQUIRE(test::answer(opened->storage, opened->document, false, kMorning));
    bool stopped = false;
    for (int stop = 0; !stopped && stop < 20; ++stop) {
        (void)through_before(stop, [&] { (void)opened->storage.save(opened->document, kMorning); });
        const auto state = read_version(place.copies / "saved.omcampaign");
        stopped = state && !state->done;
    }
    REQUIRE(stopped);
    CHECK_FALSE(fs::exists(place.folder / kMainFile));
    CHECK(cut_off_campaigns(place.campaigns) == std::vector<fs::path>{place.folder});
    const auto read = read_work(place.folder);
    REQUIRE(read);
    CHECK(read->files == opened->document.files().files);
    auto next = Storage::open(place.folder, place.copies);
    REQUIRE(next);
    CHECK(next->state == State::kept);
    CHECK(next->storage.save(next->document, kMorning).state == State::saved);
    CHECK(place.files().files == opened->document.files().files);
    CHECK(cut_off_campaigns(place.campaigns).empty());
    // Only campaign.json is taken away: the campaign does not vanish from the list either.
    fs::remove(place.folder / kMainFile);
    CHECK(cut_off_campaigns(place.campaigns) == std::vector<fs::path>{place.folder});
    CHECK_FALSE(read_work(place.folder));
    CHECK(Storage::open(place.folder, place.copies)->state == State::changed);
}

TEST_CASE("editor storage: a state that cannot be read is said, and half of a saving is not played", "[editor]") {
    const OfEditor place{"unread"};
    write(place.copies / "saved.omcampaign", "no such file");
    const auto read = read_work(place.folder);
    REQUIRE_FALSE(read);
    CHECK(read.error().en.find("damaged") != std::string::npos);
    CHECK(read.error().de.find("beschädigt") != std::string::npos);
    CHECK(cut_off_campaigns(place.campaigns).empty());  // its folder is there, so it is in the list anyway
    // A folder of anybody else is read as it always was.
    const fs::path other = place.campaigns / "other";
    fs::copy(place.folder, other, fs::copy_options::recursive);
    CHECK(read_work(other));
}

TEST_CASE("editor storage: why a folder cannot be read ends with a full stop (#3019)", "[editor]") {
    const OfEditor place{"empty"};
    fs::remove_all(place.folder);
    fs::create_directories(place.folder);
    const auto read = read_work(place.folder);
    REQUIRE_FALSE(read);
    // The list of campaigns puts its own sentence behind this one.
    CHECK(read.error().en == "campaign.json: there is no such file.");
    CHECK(read.error().de == "campaign.json: es gibt diese Datei nicht.");
}

// ---- what a third reading found ----

TEST_CASE("editor storage: a copy that is gone when the other version is written over is made anew", "[editor]") {
    const Place place{"anew"};
    auto opened = place.open();
    change_both(opened.document, 4);
    REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
    write(place.folder / kText, test::with(test::small_texts(), "Small", "Theirs"));
    const PackageFiles theirs = place.files();
    change_both(opened.document, 5);
    REQUIRE(test::answer(opened.storage, opened.document, false, kMorning));
    {
        const DiskFullAfter full{0, "saved.omcampaign"};
        CHECK(opened.storage.save(opened.document, kMorning).state == State::failed);
    }
    for (const test::Copy& c : test::copies_in(place.copies)) {
        fs::remove(c.file);  // a folder that is kept in step may lose them
    }
    CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
    CHECK(lies_there(place, theirs));
    // Permission counts once: the same version there again is a question again.
    for (const auto& [name, text] : theirs.files) {
        write(place.folder / name, text);
    }
    change_both(opened.document, 6);
    CHECK(opened.storage.save(opened.document, kMorning).state == State::changed);
}

TEST_CASE("editor storage: an answer counts only for the versions that were shown", "[editor]") {
    const Place place{"shown"};
    auto opened = place.open();
    change_both(opened.document, 4);
    REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
    write(place.folder / kText, test::with(test::small_texts(), "Small", "Second"));
    CHECK_FALSE(opened.storage.take_outside(opened.document, kMorning));  // nobody was asked
    CHECK_FALSE(opened.storage.keep_mine(opened.document));
    REQUIRE(test::asked(opened.storage, opened.document));
    write(place.folder / kText, test::with(test::small_texts(), "Small", "Third"));
    const auto files = place.files().files, mine = opened.document.files().files;
    const auto taken = opened.storage.take_outside(opened.document, kMorning);
    REQUIRE_FALSE(taken);
    CHECK(taken.error().en.find("Look at it once more") != std::string::npos);
    CHECK(taken.error().de.find("noch einmal an") != std::string::npos);
    CHECK_FALSE(opened.storage.keep_mine(opened.document));
    CHECK(opened.document.files().files == mine);
    CHECK(opened.storage.save(opened.document, kMorning).state == State::changed);
    CHECK(place.files().files == files);
#if defined(_WIN32)
    {  // it cannot be read just now: no question, and no answer
        const test::HeldFile held{place.folder / kText};
        CHECK_FALSE(opened.storage.question(opened.document));
        CHECK_FALSE(opened.storage.keep_mine(opened.document));
    }
#endif
    REQUIRE(test::answer(opened.storage, opened.document, true, kMorning));
    CHECK(opened.document.files().files == files);
}

TEST_CASE("editor storage: the folder of a saving that was cut off is a copy before it is written over", "[editor]") {
    const Place place{"mixture"};
    const PackageFiles after = cut_off(place, 4);
    write(place.folder / kMainFile, *after.find(kMainFile));  // the later file is new, the first one is not: never ours
    const PackageFiles found = place.files();
    auto opened = place.open();
    CHECK(opened.state == State::kept);
    CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
    CHECK(place.files().files == after.files);
    CHECK(lies_there(place, found));
}

TEST_CASE("editor storage: half of a saving in which one file was changed is not offered", "[editor]") {
    const Place place{"half"};
    add_script(place, "-- one\n");
    {
        auto opened = place.open();
        change_both(opened.document, 4);
        const BeforeEachStep watch{[&] {  // the text is new, campaign.json is not
            if (*place.files().find(kText) != test::small_texts()) {
                throw Stopped{};
            }
        }};
        CHECK_THROWS_AS(opened.storage.save(opened.document, kMorning), Stopped);
    }
    write(place.folder / kScript, "-- two\n");
    const PackageFiles found = place.files();
    auto opened = place.open();
    CHECK(opened.state == State::changed);
    const auto choice = test::asked(opened.storage, opened.document);
    REQUIRE(choice);
    CHECK(choice->half);
    CHECK_FALSE(choice->can_take);
    CHECK_FALSE(opened.storage.take_outside(opened.document, kMorning));
    REQUIRE(opened.storage.keep_mine(opened.document));
    CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
    CHECK(lies_there(place, found));
    CHECK(opened.document.find(banner())->integer == 4);
}

TEST_CASE("editor storage: nothing is called kept when the state is gone again", "[editor]") {
    const Place place{"gone-again"};
    auto opened = place.open();
    change_both(opened.document, 4);
    REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
    change_both(opened.document, 5);
    State saved = State::saved;
    {
        const DiskFullAfter full{0, kMainFile};
        const BeforeEachStep watch{[&] {  // somebody takes the state away as soon as the first file is written
            const auto text = campaign::read_parts(place.folder);
            if (*text->find(kText) == *opened.document.files().find(kText)) {
                fs::remove(place.copies / "saved.omcampaign");
            }
        }};
        saved = opened.storage.save(opened.document, kMorning).state;
    }
    CHECK(saved == State::failed);
    CHECK(opened.storage.save(opened.document, kMorning).state == State::saved);
    CHECK(place.files().files == opened.document.files().files);
}

TEST_CASE("editor copies: only days with a name of ours go, and no version counts as its own copy", "[editor]") {
    const Place place{"own-names"};
    auto [storage, document, found] = place.open();
    Copies& copies = *storage.copies();
    const auto first = copies.keep(place.files(), VersionKind::day, kMorning);
    REQUIRE(first);
    const fs::path mine = place.copies / "0 my archive.omcampaign";
    fs::rename(*first, mine);
    // Names that only begin like ours: the author's word behind it, and what a cloud program makes of two versions.
    const std::string own = first->stem().string();
    std::vector<fs::path> others;
    for (const char* more : {" before the rewrite", " (conflicted copy)", "-2 mine", "-"}) {
        others.push_back(place.copies / (own + more + ".omcampaign"));
        fs::copy_file(mine, others.back());
    }
    for (int day = 1; day <= 14; ++day) {
        Moment when = kMorning;
        when.year = 2027;
        when.day = day;
        REQUIRE(copies.keep(place.files(), VersionKind::day, when));
    }
    CHECK(fs::exists(mine));
    for (const fs::path& other : others) {
        INFO(other.filename().string());
        CHECK(fs::exists(other));
    }
    CHECK(test::copies_in(place.copies).size() == kMostCopies + 1 + others.size());
    // A version that somebody has moved into the place of the state is no copy of itself.
    change_both(document, 4);
    const auto other = copies.keep(document.files(), VersionKind::outside, kMorning);
    REQUIRE(other);
    fs::rename(*other, copies.state());
    const auto again = copies.keep(document.files(), VersionKind::outside, kMorning);
    REQUIRE(again);
    CHECK(*again != copies.state());
}

TEST_CASE("editor storage: a note of an older program is told of also when the first opening fails", "[editor]") {
    const OfEditor place{"older"};
    const fs::path note = place.copies / "unfinished";
    write(note / "copy.json", "{}");
    CHECK(read_work(place.folder));  // that alone is no note
    write(note / kMainFile, test::small_campaign());
    write(note / kText, test::with(test::small_texts(), "Small", "Meant"));
    const auto played = read_work(place.folder);
    REQUIRE_FALSE(played);
    CHECK(played.error().de.find("Eine ältere Version") != std::string::npos);
#if defined(_WIN32)
    {
        const test::HeldFile held{place.folder / kMainFile};
        CHECK_FALSE(Storage::open(place.folder, place.copies));
    }
#endif
    CHECK(fs::exists(note));
    auto opened = Storage::open(place.folder, place.copies);
    REQUIRE(opened);
    CHECK_FALSE(opened->storage.take_note().empty());
    CHECK(read_work(place.folder));
}

#if defined(_WIN32)
TEST_CASE("editor storage: the folder of a campaign is known however it is spelled", "[editor]") {
    const OfEditor place{"spelled"};
    auto opened = Storage::open(place.folder, place.copies);
    REQUIRE(opened);
    change_both(opened->document, 4);
    REQUIRE(opened->storage.save(opened->document, kMorning).state == State::saved);
    write(place.copies / "saved.omcampaign", "damaged");
    CHECK_FALSE(read_work(place.campaigns / "WORK" / "MINE"));
    CHECK_FALSE(Storage::open(place.campaigns / "WORK" / "MINE", std::nullopt));  // the tool writes nothing there
}
#endif

// ---- what the last look found ----

TEST_CASE("editor storage: after TAKE IT and Undo the version that was taken lies among the copies", "[editor]") {
    const Place place{"taken"};
    auto opened = place.open();
    change_both(opened.document, 4);
    REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
    const PackageFiles mine = opened.document.files();
    write(place.folder / kText, test::with(test::small_texts(), "Small", "Theirs"));
    const PackageFiles theirs = place.files();
    REQUIRE(test::answer(opened.storage, opened.document, true, kMorning));
    REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
    const bool undone = GENERATE(true, false);
    if (undone) {
        REQUIRE(opened.document.undo());
    } else {
        change_both(opened.document, 5);  // simply going on writes over it, too
    }
    REQUIRE(opened.storage.save(opened.document, kMorning).state == State::saved);
    CHECK(place.files().files == (undone ? mine.files : opened.document.files().files));
    const auto list = test::copies_in(place.copies);
    for (const PackageFiles* version : {&mine, &theirs}) {
        CHECK(std::ranges::any_of(list,
                                  [&](const test::Copy& c) { return test::same_files(c.version.files, *version); }));
    }
}

TEST_CASE("editor storage: a campaign whose folder is gone is asked for again after the editor was left", "[editor]") {
    const OfEditor place{"left"};
    auto opened = Storage::open(place.folder, place.copies);
    REQUIRE(opened);
    change_both(opened->document, 4);
    REQUIRE(opened->storage.save(opened->document, kMorning).state == State::saved);
    if (GENERATE(false, true)) {
        change_both(opened->document, 5);
    }
    const auto mine = opened->document.files().files;
    fs::remove_all(place.folder);
    const auto told = opened->storage.keep_version(opened->document, kMorning);
    REQUIRE(told);
    CHECK(told->en.find("asked again") != std::string::npos);
    CHECK(cut_off_campaigns(place.campaigns) == std::vector<fs::path>{place.folder});
    auto next = Storage::open(place.folder, place.copies);
    REQUIRE(next);
    CHECK(next->state == State::changed);
    CHECK(next->document.files().files == mine);
    const auto choice = test::asked(next->storage, next->document);
    REQUIRE(choice);
    CHECK(choice->gone);
}

TEST_CASE("editor storage: of three versions the third is named, and the page names every file", "[editor]") {
    for (const bool take : {false, true}) {
        INFO("take " << take);
        const Place place{"third"};
        Storage::Opened second = place.open();
        change_both(second.document, 7);
        {
            auto first = place.open();
            change_both(first.document, 4);
            REQUIRE(first.storage.save(first.document, kMorning).state == State::saved);
        }
        write(place.folder / kText, test::with(test::small_texts(), "Small", "Third"));
        const auto choice = test::asked(second.storage, second.document);
        REQUIRE(choice);
        REQUIRE(choice->third_time);
        CHECK(*choice->third_time == kMorning.text());
        REQUIRE((take ? second.storage.take_outside(second.document, kMorning)
                      : second.storage.keep_mine(second.document)));
        REQUIRE(second.storage.save(second.document, kMorning).state == State::saved);
        const Words told = second.storage.take_note();
        const auto state = read_version(place.copies / "saved.omcampaign");
        REQUIRE(state);
        std::size_t named = 0;
        for (const test::Copy& c : test::copies_in(place.copies)) {
            if (c.version.kind != VersionKind::outside || test::same_files(c.version.files, state->files)) {
                continue;  // what was taken is the campaign now
            }
            INFO(c.file.filename().string() << " in: " << told.en);
            CHECK(told.en.find(c.file.filename().string()) != std::string::npos);
            CHECK(told.de.find(c.file.filename().string()) != std::string::npos);
            ++named;
        }
        CHECK(named == 2);
    }
}

TEST_CASE("editor storage: half of a saving stays half after the editor was left once", "[editor]") {
    const Place place{"half-left"};
    add_script(place, "-- one\n");
    {
        auto opened = place.open();
        change_both(opened.document, 4);
        const BeforeEachStep watch{[&] {
            if (*place.files().find(kText) != test::small_texts()) {
                throw Stopped{};
            }
        }};
        CHECK_THROWS_AS(opened.storage.save(opened.document, kMorning), Stopped);
    }
    write(place.folder / kScript, "-- two\n");
    PackageFiles mine;
    {
        auto opened = place.open();
        REQUIRE(opened.state == State::changed);
        change_both(opened.document, 5);
        mine = opened.document.files();
        REQUIRE(opened.storage.keep_version(opened.document, kMorning));
    }
    auto again = place.open();
    const auto choice = test::asked(again.storage, again.document);
    REQUIRE(choice);
    CHECK(choice->half);
    CHECK_FALSE(choice->can_take);
    CHECK(lies_there(place, mine));
}

TEST_CASE("editor storage: nothing is renamed for a campaign that does not open", "[editor]") {
    const Place place{"not-opened"};
    const fs::path state = place.copies / "saved.omcampaign", note = place.copies / "unfinished";
    write(note / "copy.json", "{}");
    write(note / kMainFile, test::small_campaign());
    write(note / kText, test::with(test::small_texts(), "Small", "Meant"));
    write(state, "damaged");
    const std::string main = bytes_there(place.folder / kMainFile);
    write(place.folder / kMainFile, "{ broken");
    CHECK_FALSE(Storage::open(place.folder, place.copies));
    CHECK(fs::exists(note / kMainFile));
    CHECK(bytes_there(state) == "damaged");
    CHECK(entries_of(place.copies) == 2);
    // Once it opens both are told, with the names they have then.
    write(place.folder / kMainFile, main);
    const Words told = place.open().storage.take_note();
    CHECK(told.en.find("saved-damaged.omcampaign") != std::string::npos);
    CHECK(told.en.find("copies/unfinished-") != std::string::npos);
    CHECK(told.de.find("saved-damaged.omcampaign") != std::string::npos);
}

TEST_CASE("editor storage: the own version is kept again and again while the question waits, as one (#2888)",
          "[editor]") {
    const Place place{"beside"};
    auto opened = place.open();
    auto& [storage, document, state] = opened;
    change_both(document, 4);
    REQUIRE(storage.save(document, kMorning).state == State::saved);
    const PackageFiles saved = document.files();
    write(place.folder / kText, test::with(test::small_texts(), "Small", "Theirs"));
    SECTION("in the state") {
        for (int n = 5; n < 11; ++n) {
            change_both(document, n);
            REQUIRE(storage.keep_version(document, kMorning));
            CHECK(lies_there(place, document.files()));
        }
        CHECK(lies_there(place, saved));                   // what was saved before the question stays
        CHECK(test::copies_in(place.copies).size() == 2);  // that, and the copy of the day
    }
    SECTION("as a copy, for somebody else has written the state") {
        auto other = place.open();
        change_both(other.document, 20);
        REQUIRE(test::answer(other.storage, other.document, false, kMorning));
        REQUIRE(other.storage.save(other.document, kMorning).state == State::saved);
        const std::size_t before = test::copies_in(place.copies).size();
        for (int n = 5; n < 11; ++n) {
            change_both(document, n);
            REQUIRE(storage.keep_version(document, kMorning));
            REQUIRE(storage.keep_version(document, kMorning));  // nothing new
            CHECK(lies_there(place, document.files()));
        }
        CHECK(lies_there(place, other.document.files()));
        CHECK(test::copies_in(place.copies).size() == before + 1);
        // After the answer the next one is another question: the copy of this one stays.
        const PackageFiles mine = document.files();
        REQUIRE(test::answer(storage, document, false, kMorning));
        REQUIRE(storage.save(document, kMorning).state == State::saved);
        write(place.folder / kText, test::with(test::small_texts(), "Small", "Once more"));
        change_both(document, 12);
        REQUIRE(storage.keep_version(document, kNextDay));
        CHECK(lies_there(place, mine));
        CHECK(lies_there(place, document.files()));
    }
    (void)state;
}

TEST_CASE("editor storage: the copy that TAKE IT has named stays, also when the question comes again (#2888)",
          "[editor]") {
    const Place place{"beside-taken"};
    auto opened = place.open();
    auto& storage = opened.storage;
    auto& document = opened.document;
    const auto somebody_saves = [&](int n) {  // another editor: its state is foreign here
        auto other = place.open();
        change_both(other.document, n);
        (void)test::answer(other.storage, other.document, false, kMorning);
        REQUIRE(other.storage.save(other.document, kMorning).state == State::saved);
    };
    change_both(document, 5);
    somebody_saves(20);
    REQUIRE(storage.keep_version(document, kMorning));  // PLAY IT, or the five minutes
    const PackageFiles mine = document.files();
    REQUIRE(lies_there(place, mine));
    REQUIRE(test::answer(storage, document, true, kMorning));
    CHECK(storage.take_note().en.find("Your version is kept whole") != std::string::npos);
    somebody_saves(21);  // before the save behind the answer is through
    REQUIRE(storage.save(document, kMorning).state == State::changed);
    change_both(document, 6);
    REQUIRE(storage.keep_version(document, kMorning));
    CHECK(lies_there(place, mine));
    CHECK(lies_there(place, document.files()));
}
