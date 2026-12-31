// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// An import over an earlier one (#584, #2544): the program is killed before every step and a file is held from every
// step on. Whatever happens, one of the games is complete, the data folder never passes for whole when it is not, and
// the next start or import brings it in order. The states are in docs/design/first-start.md, each has its test here.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "../held_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/message_text.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"

namespace fs = std::filesystem;
namespace c = openmoo2::content;

namespace {

using Game = std::map<std::string, std::string>;  // name -> content

// Three made-up games. From `a` to `b`: two files change, one stays, one goes, one is new.
// `c` has a file with the content of `a`.
Game made_up(Game game) {
    for (auto& [name, text] : game) {  // the head of a sound archive without entries (#292)
        text = std::string("\0\0\xAD\xFE\0\0\0\0\x0C\0\0\0", 12) + text;
    }
    return game;
}
const Game kA =
    made_up({{"ALIKE.LBX", "alike"}, {"FIRST.LBX", "first a"}, {"GONE.LBX", "gone"}, {"SECOND.LBX", "second a"}});
const Game kB =
    made_up({{"ADDED.LBX", "added"}, {"ALIKE.LBX", "alike"}, {"FIRST.LBX", "first b"}, {"SECOND.LBX", "second b"}});
const Game kC =
    made_up({{"ADDED.LBX", "added c"}, {"ALIKE.LBX", "alike c"}, {"FIRST.LBX", "first c"}, {"SECOND.LBX", "second a"}});

void write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// What the program meets when it is killed: no std::exception, so nothing in it tidies up behind it.
struct Killed {};

// A folder with the three games as sources and the data folder.
struct World {
    explicit World(const std::string& name) : root(openmoo2::test::unique_root(name)) {
        fs::remove_all(root);
        for (const auto& [folder, game] : {std::pair{"a", &kA}, std::pair{"b", &kB}, std::pair{"c", &kC}}) {
            for (const auto& [file, text] : *game) {
                write(root / folder / file, text);
            }
        }
        table.profiles = {{"fake-a", "Fake A", "en"}, {"fake-b", "Fake B", "en"}, {"fake-c", "Fake C", "en"}};
        unsigned mask = 1;
        for (const Game* game : {&kA, &kB, &kC}) {
            for (const auto& [file, text] : *game) {
                table.files.push_back({file, text.size(), openmoo2::sha256_hex(text), mask});
            }
            mask *= 2;
        }
        begin();
    }
    // The first game is there, nothing else.
    void begin() const {
        fs::remove_all(data());
        import("a");
    }
    void import(const std::string& game, bool stop_at_last = false) const {
        c::ImportOptions opt;
        opt.source = root / game;
        opt.data_dir = data();
        opt.allow_unknown = true;
        opt.progress = [stop_at_last](std::string_view stage, std::size_t done, std::size_t total) {
            if (stop_at_last && stage == "copy" && done == total) {
                throw c::ImportError("cancelled", "stopped");
            }
        };
        (void)c::import_data(opt, table);
    }
    [[nodiscard]] fs::path data() const { return root / "data"; }
    [[nodiscard]] fs::path stage() const { return data() / c::kStagedFolder; }
    [[nodiscard]] fs::path old() const { return data() / c::kReplacedFolder; }

    // All files of the game are in the data folder or in `beside`.
    [[nodiscard]] bool complete(const Game& game, const fs::path& beside) const {
        return std::ranges::all_of(game, [&](const auto& f) {
            return read(data() / f.first) == f.second || read(beside / f.first) == f.second;
        });
    }
    // The archives in the data folder are exactly those of the game, and nothing of an exchange is left.
    [[nodiscard]] bool settled(const Game& game) const {
        std::size_t archives = 0;
        for (const auto& entry : fs::directory_iterator(data())) {
            archives += entry.path().extension() == ".LBX" ? 1U : 0U;
        }
        return archives == game.size() && complete(game, data()) && c::verify_data(data()).passed() &&
               !fs::exists(old()) && !fs::exists(stage() / c::kManifestName) &&
               !fs::exists(stage() / c::kWayBackName) && !fs::exists(data() / c::kUnfinishedName) &&
               c::data_state(data()) == c::DataState::usable;
    }

    fs::path root;
    c::EditionTable table{};
};

// What must hold at every moment. Returns what does not.
std::string fault(const World& w) {
    const bool one_whole = std::ranges::any_of(std::array{&kA, &kB, &kC}, [&w](const Game* game) {
        return w.complete(*game, w.old()) || w.complete(*game, w.stage());
    });
    if (!one_whole) {
        return "no game is complete";
    }
    if (c::data_state(w.data()) == c::DataState::usable && !c::verify_data(w.data()).passed()) {
        return "a mixture passes for a whole game";
    }
    return {};
}

// "" when the data folder holds one of the games and nothing else.
std::string unsettled(const World& w) {
    if (w.settled(kA) || w.settled(kB) || w.settled(kC)) {
        return {};
    }
    std::string out = "not settled:";
    for (const auto& entry : fs::recursive_directory_iterator(w.data())) {
        out += " " + c::to_utf8(entry.path().lexically_relative(w.data()));
    }
    return out;
}

// Runs `work` and kills it before its step number `at`; false = it had not so many.
template <class Work>
bool killed(int at, const Work& work) {
    const c::ExchangeSteps steps([&at](const fs::path&, const fs::path&) -> bool {
        if (at-- == 0) {
            throw Killed{};
        }
        return true;
    });
    try {
        work();
    } catch (const Killed&) {
        return true;
    }
    return false;
}

// Another program holds the files of these names, wherever they lie, from the step number `from` on.
class Held {
public:
    Held(std::set<std::string> names, int from)
        : steps_([this, held = std::move(names), from](const fs::path& a, const fs::path& b) {
              const auto is = [&held](const fs::path& p) {
                  return held.contains(c::to_utf8(p.filename())) || held.contains(c::to_utf8(p.stem()));
              };
              const bool refused = step_++ >= from && (is(a) || is(b));
              refused_ = refused_ || refused;
              return !refused;
          }) {}
    [[nodiscard]] int steps() const { return step_; }
    [[nodiscard]] bool refused() const { return refused_; }

private:
    int step_ = 0;
    bool refused_ = false;
    c::ExchangeSteps steps_;
};

// The disk as a power failure finds it: what no flush has asked for is lost, though the program could read it.
class Disk {
public:
    Disk()
        : flush_([this](const fs::path& p) {
              if (fs::is_directory(p)) {
                  names_open_.erase(p);
              } else {
                  safe_.insert(read(p));
              }
              return true;
          }) {}
    // Before a move: the disk does not know the new names yet.
    void moves(const fs::path& from, const fs::path& to) {
        names_open_.insert(from.parent_path());
        names_open_.insert(to.parent_path());
    }
    // Every file whose content the disk never got is empty now.
    void power_fails(const fs::path& folder) const {
        for (const auto& entry : fs::recursive_directory_iterator(folder)) {
            if (entry.is_regular_file() && !safe_.contains(read(entry.path()))) {
                fs::resize_file(entry.path(), 0);
            }
        }
    }
    // The disk has the whole game and its list, and knows where they are.
    [[nodiscard]] bool has(const World& w, const Game& game) const {
        const auto is_safe = [&](const auto& f) {
            return safe_.contains(f.second) && read(w.data() / f.first) == f.second;
        };
        return names_open_.empty() && safe_.contains(read(w.data() / c::kManifestName)) &&
               std::ranges::all_of(game, is_safe);
    }
    // Nothing was flushed: an older version has written the files.
    void forget() { safe_.clear(); }

private:
    std::set<std::string> safe_{};
    std::set<fs::path> names_open_{};
    openmoo2::InsteadOfFlush flush_;
};

template <class Work>
bool fails(const Work& work) {
    try {
        work();
        return false;
    } catch (const c::ImportError&) {
        return true;
    }
}

}  // namespace

TEST_CASE("exchange: killed before every step, also the start that follows", "[content][import][exchange]") {
    const World w("exchange-killed");
    int all = 0;
    for (int first = 0;; ++first) {
        bool went_on = true;
        for (int second = 0; went_on; ++second) {
            INFO("killed before step " << first << ", the next start before step " << second);
            w.begin();
            if (!killed(first, [&w] { w.import("b"); })) {
                REQUIRE(second == 0);
                CHECK(w.settled(kB));
                CHECK(first > 12);  // four files are staged and moved, the lists come on top
                CHECK(all > first);
                return;
            }
            REQUIRE(fault(w) == "");
            went_on = killed(second, [&w] { (void)c::finish_staged_import(w.data()); });
            REQUIRE(fault(w) == "");
            (void)c::finish_staged_import(w.data());
            REQUIRE(unsettled(w) == "");
            ++all;
        }
        // Without a start in between: the next import does the same first.
        INFO("killed before step " << first << ", then an import");
        w.begin();
        REQUIRE(killed(first, [&w] { w.import("b"); }));
        w.import("c");
        REQUIRE(w.settled(kC));
        REQUIRE_FALSE(fs::exists(w.stage()));
    }
}

TEST_CASE("exchange: files held from every step on", "[content][import][exchange]") {
    const World w("exchange-held");
    const std::vector<std::set<std::string>> cases{
        {"FIRST.LBX"},
        {"SECOND.LBX"},
        {"ADDED.LBX"},
        {"GONE.LBX"},
        {std::string(c::kManifestName)},
        {std::string(c::kExchangeName), std::string(c::kWayBackName)},
        {"FIRST.LBX", "SECOND.LBX"},
        {"ADDED.LBX", "SECOND.LBX"},
        {"ADDED.LBX", "FIRST.LBX", "GONE.LBX", "SECOND.LBX"},
        {"ADDED.LBX", std::string(c::kManifestName)},
        {"FIRST.LBX", std::string(c::kManifestName)},
        {"GONE.LBX", std::string(c::kExchangeName)},
        {"FIRST.LBX", std::string(c::kExchangeName), std::string(c::kManifestName)},
    };
    int waited = 0;
    for (const std::set<std::string>& names : cases) {
        for (int from = 0;; ++from) {
            INFO("held: " << *names.begin() << " and " << names.size() - 1 << " more from step " << from);
            w.begin();
            bool refused = false;
            {
                const Held held(names, from);
                const bool failed = fails([&w] { w.import("b"); });
                refused = held.refused();
                CHECK((refused || !failed));
                REQUIRE(fault(w) == "");
            }
            if (!refused) {
                CHECK(w.settled(kB));
                break;
            }
            const bool waits = c::earlier_files_wait(w.data());
            waited += waits ? 1 : 0;
            {  // still held: a start, another import, and one that is stopped at its last file
                const Held held(names, 0);
                (void)c::finish_staged_import(w.data());
                REQUIRE(fault(w) == "");
                for (const bool stopped : {true, false}) {
                    (void)fails([&] { w.import("c", stopped); });
                    REQUIRE(fault(w) == "");
                    // Whoever has waited files of the first game does not lose it to a further try.
                    if (waits && c::earlier_files_wait(w.data())) {
                        REQUIRE((w.complete(kA, w.old()) || w.complete(kB, w.stage())));
                    }
                }
            }
            (void)c::finish_staged_import(w.data());
            REQUIRE(unsettled(w) == "");
            w.import("c");
            REQUIRE(w.settled(kC));
            REQUIRE_FALSE(fs::exists(w.stage()));
        }
    }
    CHECK(waited > 10);
}

TEST_CASE("exchange: a further try while files wait changes nothing (#2544)", "[content][import][exchange]") {
    const World w("exchange-second-try");
    // The second file cannot be exchanged, the first new one cannot leave its place again.
    const auto look = [&w] {
        std::map<std::string, std::string> all;
        for (const auto& entry : fs::recursive_directory_iterator(w.data())) {
            if (entry.is_regular_file()) {
                all[c::to_utf8(entry.path().lexically_relative(w.data()))] = read(entry.path());
            }
        }
        return all;
    };
    {
        bool in_place = false;
        const c::ExchangeSteps steps([&in_place](const fs::path& from, const fs::path& to) {
            const bool there = in_place;
            in_place = in_place || (from.filename() == "FIRST.LBX" && to.parent_path().filename() == "data");
            return !(there && from.filename() == "FIRST.LBX") && !(there && from.filename() == "SECOND.LBX");
        });
        CHECK(fails([&w] { w.import("b"); }));
        CHECK(c::earlier_files_wait(w.data()));
        CHECK(c::data_state(w.data()) == c::DataState::unfinished);
        CHECK(fs::exists(w.stage() / c::kWayBackName));
        CHECK_FALSE(fs::exists(w.data() / "ADDED.LBX"));  // the way back took the new one along
        CHECK_FALSE(c::earlier_import(w.data(), w.table).has_value());
        const auto before = look();
        for (const std::string game : {"a", "b", "c"}) {
            CHECK(fails([&] { w.import(game); }));
            CHECK(look() == before);
        }
        CHECK_FALSE(c::finish_staged_import(w.data()));
        CHECK(look() == before);
    }
    CHECK_FALSE(c::finish_staged_import(w.data()));
    CHECK(w.settled(kA));
}

TEST_CASE("exchange: what older versions and a late end have left", "[content][import][exchange]") {
    const World w("exchange-older");
    SECTION("an older version put only a part back: a list, no direction, old files that the list wants") {
        fs::create_directories(w.old());
        fs::rename(w.data() / "FIRST.LBX", w.old() / "FIRST.LBX");
        write(w.data() / "FIRST.LBX", kB.at("FIRST.LBX"));
        {
            const Held held({"FIRST.LBX"}, 0);
            (void)c::finish_staged_import(w.data());
            CHECK(c::data_state(w.data()) == c::DataState::unfinished);
            CHECK(fails([&w] { w.import("c"); }));
            CHECK(w.complete(kA, w.old()));
        }
        (void)c::finish_staged_import(w.data());
        CHECK(w.settled(kA));
    }
    SECTION("an older version was killed in the middle: the new list, no journal") {
        for (const auto& [name, text] : kB) {
            write(w.stage() / name, text);
        }
        w.import("a");  // only to be sure that waiting files alone change nothing
        fs::copy_file(w.data() / c::kManifestName, w.root / "list-a", fs::copy_options::overwrite_existing);
        fs::remove_all(w.data());
        w.import("b");
        fs::copy_file(w.data() / c::kManifestName, w.root / "list-b", fs::copy_options::overwrite_existing);
        for (const bool held : {false, true}) {
            INFO("held: " << held);
            w.begin();
            write(w.stage() / "SECOND.LBX", kB.at("SECOND.LBX"));
            fs::copy_file(w.root / "list-b", w.stage() / c::kManifestName);
            fs::create_directories(w.old());
            fs::rename(w.data() / "FIRST.LBX", w.old() / "FIRST.LBX");
            write(w.data() / "FIRST.LBX", kB.at("FIRST.LBX"));
            write(w.data() / "ADDED.LBX", kB.at("ADDED.LBX"));
            CHECK(c::data_state(w.data()) == c::DataState::unfinished);
            if (held) {
                const Held second({"SECOND.LBX"}, 0);
                CHECK_FALSE(c::finish_staged_import(w.data()));
                CHECK(w.settled(kA));
            } else {
                CHECK(c::finish_staged_import(w.data()));
                CHECK(w.settled(kB));
            }
        }
    }
    SECTION("the waiting list was cut off, or names nothing: the earlier game stays (#2714)") {
        const std::string whole = [&w] {
            w.import("b");
            return read(w.data() / c::kManifestName);
        }();
        const auto files = whole.find("\"files\": [\n");
        REQUIRE(files != std::string::npos);
        const auto first = files + std::string_view{"\"files\": [\n"}.size();
        const auto last = whole.rfind("  ]");
        REQUIRE(last != std::string::npos);
        // Cut off at three places, without a row, with a row that cannot be read, and without one row.
        std::string spoiled = whole;
        spoiled.replace(spoiled.find("\"name\"", first), 6, "\"nAme\"");
        const auto second = whole.find('\n', first) + 1;
        const std::vector<std::string> lists{whole.substr(0, first),
                                             whole.substr(0, last),
                                             whole.substr(0, last + 4),
                                             whole.substr(0, first) + whole.substr(last),
                                             spoiled,
                                             whole.substr(0, first) + whole.substr(second)};
        for (std::size_t n = 0; n < 2 * lists.size(); ++n) {
            const std::string& list = lists.at(n / 2);
            const bool old_journal =
                n % 2 == 1;  // of a version that wrote no sum: a whole row that is gone is not found
            if (old_journal && n / 2 + 1 == lists.size()) {
                continue;
            }
            INFO(list << old_journal);
            w.begin();
            // Killed right after the new list has its name: nothing has moved yet.
            const auto published = [&] {
                const c::ExchangeSteps steps([&](const fs::path&, const fs::path&) -> bool {
                    if (fs::exists(w.stage() / c::kManifestName)) {
                        throw Killed{};
                    }
                    return true;
                });
                try {
                    w.import("b");
                } catch (const Killed&) {
                    return true;
                }
                return false;
            };
            REQUIRE(published());
            write(w.stage() / c::kManifestName, list);
            if (old_journal) {
                const std::string journal = read(w.stage() / c::kExchangeName);
                REQUIRE(journal.find("list: ") != std::string::npos);
                write(w.stage() / c::kExchangeName, journal.substr(0, journal.find("list: ")));
            }
            CHECK_FALSE(c::finish_staged_import(w.data()));
            CHECK(w.settled(kA));
        }
    }
    SECTION("the ended exchange could not remove an old file") {
        write(w.old() / "FIRST.LBX", "older");
        write(w.old() / "NAMELESS.LBX", "older");
        CHECK(c::data_state(w.data()) == c::DataState::usable);
        {
            const Held held({"NAMELESS.LBX"}, 0);
            (void)c::finish_staged_import(w.data());
            CHECK(c::data_state(w.data()) == c::DataState::usable);
            CHECK(fs::exists(w.old() / "NAMELESS.LBX"));
            CHECK(fails([&w] { w.import("b"); }));  // an exchange begins with an empty folder only
            CHECK(c::verify_data(w.data()).passed());
        }
        (void)c::finish_staged_import(w.data());
        CHECK(w.settled(kA));
    }
    SECTION("the mark of an unfinished import beside a whole game goes, beside another one it stays") {
        write(w.data() / c::kUnfinishedName, "stopped");
        CHECK(c::data_state(w.data()) == c::DataState::unfinished);
        (void)c::finish_staged_import(w.data());
        CHECK(w.settled(kA));
        write(w.data() / c::kUnfinishedName, "stopped");
        write(w.data() / "FIRST.LBX", "damaged");
        (void)c::finish_staged_import(w.data());
        CHECK(c::data_state(w.data()) == c::DataState::unfinished);
        // With a list the new files are staged, whatever mark there is: a stop changes nothing.
        CHECK(fails([&w] { w.import("b", true); }));
        CHECK(read(w.data() / "SECOND.LBX") == kA.at("SECOND.LBX"));
        w.import("b");
        CHECK(w.settled(kB));
    }
}

TEST_CASE("exchange: the power fails before every step (#2544)", "[content][import][exchange]") {
    const World w("exchange-power");
    int removed = 0;
    // Counts the removals of an earlier file; before each the disk must have the new game.
    const auto watch = [&](Disk& disk) {
        return [&](const fs::path& from, const fs::path& to) {
            if (to.empty()) {
                if (from.parent_path() == w.old()) {
                    ++removed;
                    CHECK(disk.has(w, kB));
                }
            } else {
                disk.moves(from, to);
            }
            return true;
        };
    };
    {
        Disk disk;
        w.begin();
        const c::ExchangeSteps steps(watch(disk));
        w.import("b");
        CHECK(removed == 3);
    }
    {  // right after a first import, which has nothing to go back to
        fs::remove_all(w.data());
        const Disk disk;
        w.import("b");
        disk.power_fails(w.data());
        CHECK(w.settled(kB));
    }
    for (int step = 0;; ++step) {
        INFO("the power fails before step " << step);
        for (const bool older : {false, true}) {
            Disk disk;
            w.begin();
            if (!killed(step, [&w] { w.import("b"); })) {
                CHECK(step > 12);
                CHECK(removed > 10);
                return;
            }
            if (older) {  // not the power: only the program ended, and it had flushed nothing
                disk.forget();
            } else {
                disk.power_fails(w.data());
            }
            REQUIRE(fault(w) == "");
            const c::ExchangeSteps steps(watch(disk));
            (void)c::finish_staged_import(w.data());
            REQUIRE(unsettled(w) == "");
        }
    }
}

TEST_CASE("exchange: a disk that takes nothing more costs no game (#2544)", "[content][import][exchange]") {
    const World w("exchange-flush");
    int ended = 0;
    for (int from = 0;; ++from) {
        INFO("the disk refuses from flush " << from);
        w.begin();
        bool refused = false;
        {
            int flush = 0;
            const openmoo2::InsteadOfFlush disk([&](const fs::path&) {
                refused = refused || flush >= from;
                return flush++ < from;
            });
            if (!fails([&w] { w.import("b"); }) && refused) {  // the new game counts, the earlier files stay
                ++ended;
                CHECK(c::verify_data(w.data()).passed());
                CHECK(c::data_state(w.data()) == c::DataState::usable);
                CHECK(fs::exists(w.old() / "FIRST.LBX"));
                (void)c::finish_staged_import(w.data());
                CHECK(fs::exists(w.old() / "FIRST.LBX"));
            }
            REQUIRE(fault(w) == "");
        }
        (void)c::finish_staged_import(w.data());
        REQUIRE(unsettled(w) == "");
        if (!refused) {
            CHECK(w.settled(kB));
            CHECK(from > 10);
            CHECK(ended > 0);
            return;
        }
    }
}

TEST_CASE("exchange: a new file that is empty or gone at the next start (#2544)", "[content][import][exchange]") {
    const World w("exchange-lost");
    const openmoo2::InsteadOfFlush quick([](const fs::path&) { return true; });
    SECTION("the import was broken off") {
        int tried = 0;
        bool more = true;  // no return in here: Catch2 would never hear of the sections below
        for (int step = 0; more; ++step) {
            for (const std::string name : {"ADDED.LBX", "FIRST.LBX", "SECOND.LBX"}) {
                for (const bool empty : {true, false}) {
                    for (const bool journal : {true, false}) {
                        INFO(name << (empty ? " is empty" : " is gone") << ", killed before step " << step
                                  << ", journal " << journal);
                        w.begin();
                        if (!killed(step, [&w] { w.import("b"); })) {
                            more = false;
                            continue;
                        }
                        const fs::path file = (fs::exists(w.stage() / name) ? w.stage() : w.data()) / name;
                        if (!fs::exists(w.stage() / c::kManifestName) || read(file) != kB.at(name)) {
                            continue;  // the exchange has not begun, or it has ended
                        }
                        ++tried;
                        if (empty) {
                            fs::resize_file(file, 0);
                        } else {
                            fs::remove(file);
                        }
                        if (!journal) {
                            fs::remove(w.stage() / c::kExchangeName);
                        }
                        REQUIRE(fault(w) == "");
                        CHECK_FALSE(c::finish_staged_import(w.data()));
                        REQUIRE(w.settled(kA));
                    }
                }
            }
        }
        CHECK(tried > 50);
    }
    SECTION("nobody may read it: the earlier game is the one that is proven") {
        const openmoo2::InsteadOfWaiting never([] { return false; });
        // The first file has its place, the second one waits.
        const auto between = [&w] {
            return fs::exists(w.stage() / c::kManifestName) && fs::exists(w.old() / "FIRST.LBX") &&
                   !fs::exists(w.stage() / "FIRST.LBX") && fs::exists(w.stage() / "SECOND.LBX");
        };
        for (int step = 0; !between(); ++step) {
            w.begin();
            REQUIRE(killed(step, [&w] { w.import("b"); }));
        }
        const openmoo2::test::HeldFile held(w.stage() / "SECOND.LBX");
        const bool holds = held.holds();
        CHECK(c::finish_staged_import(w.data()) == !holds);
        CHECK(w.settled(holds ? kA : kB));
    }
    SECTION("a checked copy changes before the list takes its place") {
        for (const bool installed : {false, true}) {
            for (const bool empty : {false, true}) {
                CAPTURE(installed, empty);
                w.begin();
                const c::ExchangeSteps steps([&](const fs::path& from, const fs::path& to) {
                    if (installed ? from == w.stage() / "SECOND.LBX" : to == w.stage() / c::kManifestName) {
                        const auto file = (installed ? w.data() : w.stage()) / "FIRST.LBX";
                        if (empty) {
                            fs::resize_file(file, 0);
                        } else {
                            write(file, std::string(kB.at("FIRST.LBX").size(), 'x'));
                        }
                    }
                    return true;
                });
                try {
                    w.import("b");
                    FAIL("damaged archive accepted");
                } catch (const c::ImportError& e) {
                    CHECK(e.code() == "verify-failed");
                    CHECK(e.key() == "imported-file-damaged");
                    CHECK(c::localized_text(e.message(), c::UiLanguage::de) ==
                          "Die importierte Datei " + c::to_utf8(w.data() / "FIRST.LBX") + " ist beschädigt.");
                }
                CHECK(w.settled(kA));
            }
        }
    }
    SECTION("a virus scanner takes it away while the import is still running") {
        const openmoo2::InsteadOfWaiting never([] { return false; });
        {
            const c::ExchangeSteps steps([&w](const fs::path&, const fs::path& to) {
                if (to == w.stage() / c::kManifestName) {
                    fs::remove(w.stage() / "FIRST.LBX");
                }
                return true;
            });
            CHECK(fails([&w] { w.import("b"); }));
        }
        CHECK(w.settled(kA));
    }
}

// A whole line of the waiting list is gone, and only the sum in the journal tells.
TEST_CASE("exchange: a journal that nobody may read proves no list, so everything waits (#2775)",
          "[content][import][exchange]") {
    const World w("exchange-held-journal");
    const openmoo2::InsteadOfWaiting never([] { return false; });
    {
        const c::ExchangeSteps steps([&w](const fs::path&, const fs::path&) -> bool {
            if (fs::exists(w.stage() / c::kManifestName)) {
                throw Killed{};
            }
            return true;
        });
        bool was_killed = false;
        try {
            w.import("b");
        } catch (const Killed&) {
            was_killed = true;
        }
        REQUIRE(was_killed);
    }
    std::string list = read(w.stage() / c::kManifestName);
    const std::string_view files = "\"files\": [\n";
    const std::size_t first = list.find(files) + files.size();
    REQUIRE(first > files.size());
    list.erase(first, list.find('\n', first) + 1 - first);
    write(w.stage() / c::kManifestName, list);
    {
        const openmoo2::test::HeldFile held(w.stage() / c::kExchangeName);
        const bool holds = held.holds();
        CHECK_FALSE(c::finish_staged_import(w.data()));
        CHECK(w.complete(kA, w.old()));
        if (holds) {
            CHECK(fs::exists(w.stage() / c::kManifestName));  // nothing has gone either way
            CHECK(w.complete(kB, w.stage()));
            CHECK(c::data_state(w.data()) == c::DataState::unfinished);  // nobody can tell, so nothing is played
            try {
                w.import("c");
                FAIL("an import went over an exchange that nobody can judge");
            } catch (const c::ImportError& e) {
                CHECK(e.key() == "manifest-held");
            }
            CHECK(w.complete(kA, w.old()));
        }
    }
    CHECK_FALSE(c::finish_staged_import(w.data()));
    CHECK(w.settled(kA));
}

TEST_CASE("exchange: an older version left a file waiting and began another exchange (#2544)",
          "[content][import][exchange]") {
    const World w("exchange-older-two");
    const openmoo2::InsteadOfFlush quick([](const fs::path&) { return true; });
    w.import("c");
    fs::copy_file(w.data() / c::kManifestName, w.root / "list-c");
    // The first file of `a` waits, that of `b` has its place, and all of `c` is staged.
    const auto two_begun = [&w] {
        w.begin();
        fs::create_directories(w.old());
        fs::rename(w.data() / "FIRST.LBX", w.old() / "FIRST.LBX");
        write(w.data() / "FIRST.LBX", kB.at("FIRST.LBX"));
        for (const std::string name : {"ADDED.LBX", "ALIKE.LBX", "FIRST.LBX"}) {
            write(w.stage() / name, kC.at(name));
        }
        fs::copy_file(w.root / "list-c", w.stage() / c::kManifestName);
    };
    two_begun();
    CHECK(c::data_state(w.data()) == c::DataState::unfinished);
    CHECK(c::finish_staged_import(w.data()));
    CHECK(w.settled(kC));
    for (const std::string held : {"ADDED.LBX", "ALIKE.LBX", "FIRST.LBX", "GONE.LBX", "import-manifest.json"}) {
        for (int from = 0; from < 20; ++from) {
            INFO(held << " is held from step " << from);
            two_begun();
            {
                const Held other({held}, from);
                (void)c::finish_staged_import(w.data());
                REQUIRE(fault(w) == "");
                // All of `a` is still there, or `c` is in its place.
                REQUIRE((w.complete(kA, w.old()) || w.complete(kC, w.data())));
            }
            (void)c::finish_staged_import(w.data());
            REQUIRE((w.settled(kA) || w.settled(kC)));
        }
    }
    int step = 0;
    for (bool more = true; more; ++step) {
        INFO("killed before step " << step);
        two_begun();
        more = killed(step, [&w] { (void)c::finish_staged_import(w.data()); });
        REQUIRE(fault(w) == "");
        (void)c::finish_staged_import(w.data());
        REQUIRE(w.settled(kC));
    }
    CHECK(step > 8);
    // A file of `c` was lost with the power: the way back finds the first file of `a`.
    two_begun();
    fs::resize_file(w.stage() / "ADDED.LBX", 0);
    CHECK_FALSE(c::finish_staged_import(w.data()));
    CHECK(w.settled(kA));
}

TEST_CASE("exchange: the first import of another program ends in between (#2544)", "[content][import][exchange]") {
    const World w("exchange-two-first");
    fs::remove_all(w.data());
    const bool stopped = GENERATE(true, false);
    const bool killed_too = GENERATE(false, true);  // it began a second import, and that one was killed
    CAPTURE(stopped, killed_too);
    bool other = false;
    c::ImportOptions opt;
    opt.source = w.root / "c";
    opt.data_dir = w.data();
    opt.allow_unknown = true;
    opt.text_sources = {w.root / "b"};
    // The further source is looked at after the data folder and before the folder is held: it was not there yet.
    opt.on_file = [&](std::string_view name) {
        if (!other && name == c::to_utf8(w.root / "b")) {
            other = true;
            CHECK_FALSE(fs::exists(w.data()));
            w.import("a");
            for (int step = 0; killed_too && !fs::exists(w.old() / "SECOND.LBX"); ++step) {
                w.begin();
                REQUIRE(killed(step, [&w] { w.import("b"); }));
            }
        }
    };
    opt.progress = [stopped](std::string_view stage, std::size_t done, std::size_t total) {
        if (stopped && stage == "copy" && done == total) {
            throw c::ImportError("cancelled", "stopped");
        }
    };
    CHECK(fails([&] { (void)c::import_data(opt, w.table); }) == stopped);
    REQUIRE(other);
    CHECK(w.settled(stopped ? (killed_too ? kB : kA) : kC));
}

TEST_CASE("exchange: one program at a time changes the data folder (#2544)", "[content][import][exchange]") {
    const World w("exchange-two");
    // Whether another program, here a thread, gets the folder now.
    const auto free_for_others = [&w] {
        bool free = false;
        std::thread([&] { free = !openmoo2::FolderLock(w.data(), std::chrono::milliseconds(0)).busy(); }).join();
        return free;
    };
    int steps = 0;
    int free = 0;
    {
        const c::ExchangeSteps watch([&](const fs::path&, const fs::path&) {
            ++steps;
            free += free_for_others() ? 1 : 0;
            return true;
        });
        w.import("b");  // over another one
        fs::remove_all(w.data());
        w.import("a");  // the first one: the folder was not there
    }
    CHECK(steps > 20);
    CHECK(free == 0);
    CHECK(free_for_others());
    // A start does not wait for an import that only copies: nothing is to be done.
    write(w.stage() / "FIRST.LBX", "waits");
    const openmoo2::FolderLock other(w.data(), std::chrono::milliseconds(0));
    REQUIRE(other.held());
    std::string why;
    bool finished = true;
    std::chrono::steady_clock::duration start{};
    std::thread([&] {
        const auto from = std::chrono::steady_clock::now();
        finished = c::finish_staged_import(w.data());
        start = std::chrono::steady_clock::now() - from;
        try {
            w.import("b");
        } catch (const c::ImportError& e) {
            why = e.key();
        }
    }).join();
    CHECK_FALSE(finished);
    CHECK(start < std::chrono::seconds(2));
    CHECK(why == "data-folder-busy");
    CHECK(c::verify_data(w.data()).passed());
}
