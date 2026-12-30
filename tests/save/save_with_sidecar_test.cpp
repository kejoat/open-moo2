// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Save + sidecar together (#124) and `openmoo2-tool save sidecar`. Synthetic saves only.
#include "openmoo2/save/save_with_sidecar.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../held_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"
#include "openmoo2/core/read_file.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;
namespace fs = std::filesystem;

namespace {

// A synthetic original save.
SaveFile original_save() {
    Bytes b = test::synthetic_save_bytes(5);
    auto parsed = parse_save(b, "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = kFormatVersion;
    parsed->header.colony_slot_high_water = 10;
    return std::move(*parsed);
}

// A sidecar with made-up Modern settings.
Sidecar modern_settings() {
    Sidecar sc;
    sc.remake_version = "0.1.0";
    sc.mode = SidecarMode::modern;
    sc.overlays = {"opt-one"};
    sc.options = {"fix.economy.one"};
    sc.rules_hash = std::string(64, 'c');
    return sc;
}

// Writes a text file.
void write_text(const fs::path& path, std::string_view text) {
    std::ofstream(path, std::ios::binary) << text;
}

// Exit code and output of one call of openmoo2-tool, run in this process.
struct Run {
    int code;
    std::string out;
};
Run run(std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> v(args);
    std::ostringstream out;
    std::ostringstream err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str() + err.str()};
}

}  // namespace

TEST_CASE("save+sidecar: written together, loaded back as Modern", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-wiring");
    fs::create_directories(dir);
    const SaveFile s = original_save();
    REQUIRE(write_save_with_sidecar(dir / "SAVE1.GAM", s, modern_settings()).empty());
    CHECK(fs::exists(dir / "SAVE1.GAM.openmoo2"));
    const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    CHECK(loaded->match == SidecarMatch::ok);
    CHECK(loaded->warnings.empty());
    CHECK(loaded->mode() == SidecarMode::modern);
    REQUIRE(loaded->sidecar.has_value());
    CHECK(loaded->sidecar->options == std::vector<std::string>{"fix.economy.one"});
    CHECK(loaded->sidecar->overlays == std::vector<std::string>{"opt-one"});
}

TEST_CASE("save+sidecar: a Classic game keeps its fixes as they are, a Remake game says what it has off (#1030)",
          "[save][sidecar][rules]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-options");
    fs::create_directories(dir);
    const std::vector<std::string> one{"fix.ui.queue_moves"};
    for (const SidecarMode mode : {SidecarMode::classic, SidecarMode::modern}) {
        const bool classic = mode == SidecarMode::classic;
        INFO("classic " << classic);
        Sidecar sc = modern_settings();
        sc.mode = mode;
        sc.overlays.clear();
        sc.options = one;
        REQUIRE(write_save_with_sidecar(dir / "SAVE1.GAM", original_save(), sc).empty());
        const auto file = read_sidecar_file(dir / "SAVE1.GAM.openmoo2");
        REQUIRE(file.has_value());
        REQUIRE(file->has_value());
        CHECK(((*file)->options == one) == classic);
        const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
        REQUIRE(loaded.has_value());
        REQUIRE(loaded->sidecar.has_value());
        CHECK(loaded->sidecar->options == one);
        // The file of an older program has the enabled ids only.
        sc.save_sha256 = (*file)->save_sha256;
        REQUIRE_FALSE(write_sidecar_file(dir / "SAVE1.GAM.openmoo2", sc).has_value());
        const auto old = load_save_with_sidecar(dir / "SAVE1.GAM");
        REQUIRE(old.has_value());
        REQUIRE(old->sidecar.has_value());
        CHECK((old->sidecar->options == one) == classic);
        CHECK(std::ranges::count(old->sidecar->options, std::string{"fix.ui.fleet_scroll_bar"}) == (classic ? 0 : 1));
    }
}

TEST_CASE("save+sidecar: no sidecar means Classic, without a warning", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-none");
    fs::create_directories(dir);
    REQUIRE(write_original_save_file(dir / "SAVE1.GAM", original_save()).has_value());
    const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    CHECK(loaded->match == SidecarMatch::none);
    CHECK(loaded->mode() == SidecarMode::classic);
    CHECK(loaded->warnings.empty());
}

TEST_CASE("save+sidecar: a stale sidecar is ignored with a warning", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-stale");
    fs::create_directories(dir);
    SaveFile s = original_save();
    REQUIRE(write_save_with_sidecar(dir / "SAVE1.GAM", s, modern_settings()).empty());
    s.header.description = "changed";  // the original saved over it
    REQUIRE(write_original_save_file(dir / "SAVE1.GAM", s).has_value());
    const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    CHECK(loaded->match == SidecarMatch::stale);
    CHECK(loaded->mode() == SidecarMode::classic);
    CHECK_FALSE(loaded->sidecar.has_value());
    REQUIRE(loaded->warnings.size() == 1);
    CHECK(loaded->warnings[0].find("SAVE1.GAM.openmoo2") != std::string::npos);
    CHECK(loaded->warnings[0].find("Classic") != std::string::npos);
}

TEST_CASE("save+sidecar: it is told that the numbers of mods are gone with the file (#2535)", "[save][sidecar]") {
    for (const bool damaged : {false, true}) {
        for (const bool numbers : {false, true}) {
            CAPTURE(damaged, numbers);
            const fs::path dir = test::unique_root("openmoo2-sidecar-numbers"), file = dir / "SAVE1.GAM";
            fs::create_directories(dir);
            SaveFile s = original_save();
            Sidecar settings = modern_settings();
            if (numbers) {
                settings.rule_changes = RuleChangeLines{{"council.interval 0 0 20"}};
            }
            REQUIRE(write_save_with_sidecar(file, s, settings).empty());
            CHECK_FALSE(load_save_with_sidecar(file)->mod_numbers_lost);
            if (damaged) {
                std::ifstream in(sidecar_path(file), std::ios::binary);
                std::string text{std::istreambuf_iterator<char>(in), {}};
                in.close();
                REQUIRE((text.find("\nrule ") != std::string::npos) == numbers);
                write_text(sidecar_path(file), text + "rubbish without an end");
            } else {
                s.header.description = "changed";  // the original saved over it
                REQUIRE(write_original_save_file(file, s).has_value());
            }
            const auto loaded = load_save_with_sidecar(file);
            REQUIRE(loaded.has_value());
            CHECK(loaded->settings_lost);
            CHECK(loaded->mod_numbers_lost == numbers);
        }
    }
}

TEST_CASE("save+sidecar: a broken sidecar never loses the save", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-broken");
    fs::create_directories(dir);
    REQUIRE(write_original_save_file(dir / "SAVE1.GAM", original_save()).has_value());
    write_text(dir / "SAVE1.GAM.openmoo2", "not a sidecar\n");
    const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    CHECK(loaded->mode() == SidecarMode::classic);
    REQUIRE(loaded->warnings.size() == 1);
    CHECK(loaded->warnings[0].find("SAVE1.GAM.openmoo2") != std::string::npos);
}

// ---- save and sidecar are replaced together (#992) ----

namespace {

// `dir`/A.GAM with its sidecar: the game "Before", one bug fix chosen.
fs::path game_of_before(const fs::path& dir, SaveFile& game, Sidecar& settings) {
    fs::create_directories(dir);
    game.header.description = "Before";
    settings = modern_settings();
    settings.mode = SidecarMode::classic;
    settings.overlays.clear();
    const fs::path file = dir / "A.GAM";
    REQUIRE(write_save_with_sidecar(file, game, settings).empty());
    return file;
}

// The names in a folder.
std::vector<std::string> names_in(const fs::path& dir) {
    std::vector<std::string> out;
    for (const auto& entry : fs::directory_iterator(dir)) {
        out.push_back(entry.path().filename().string());
    }
    std::ranges::sort(out);
    return out;
}

}  // namespace

TEST_CASE("save+sidecar: a save that fails leaves both files of before, one that works leaves nothing beside (#992)",
          "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-together");
    SaveFile game = original_save();
    Sidecar settings;
    const fs::path file = game_of_before(dir, game, settings);
    const fs::path sidecar = sidecar_path(file);
    const std::vector<std::string> whole{"A.GAM", "A.GAM.openmoo2"};
    CHECK(names_in(dir) == whole);
    fs::path blocked;
    bool must_fail = true;
    SECTION("nothing stands in the way") {
        must_fail = false;
    }
    SECTION("no temporary file for the save") {
        blocked = dir / "A.GAM.tmp";
    }
    SECTION("no temporary file for the sidecar") {
        blocked = dir / "A.GAM.openmoo2.tmp";
    }
    SECTION("no place for the sidecar of before") {
        blocked = dir / "A.GAM.openmoo2.old";
    }
    if (!blocked.empty()) {
        fs::create_directories(blocked / "x");
    }
    // Write-protected files: Windows refuses to replace them, elsewhere the folder's rights count.
    const auto protect = [](const fs::path& p) {
        fs::permissions(p, fs::perms::owner_read, fs::perm_options::replace);
    };
    SECTION("the sidecar is write-protected") {
        protect(sidecar);
        must_fail = false;
    }
    SECTION("the save is write-protected") {
        protect(file);
        must_fail = false;
    }
    game.header.description = "After";
    settings.options = {"fix.economy.one", "fix.economy.two"};
    const std::string error = write_save_with_sidecar(file, game, settings);
    INFO(error);
    CHECK((!must_fail || !error.empty()));
    const auto back = load_save_with_sidecar(file);
    REQUIRE(back.has_value());
    CHECK(back->save.header.description == (error.empty() ? "After" : "Before"));
    REQUIRE(back->sidecar.has_value());
    CHECK(back->sidecar->options.size() == (error.empty() ? 2U : 1U));
    CHECK_FALSE(back->settings_lost);
    if (!blocked.empty()) {
        fs::remove_all(blocked);
    }
    CHECK(names_in(dir) == whole);
    fs::permissions(file, fs::perms::owner_all, fs::perm_options::replace);
    fs::permissions(sidecar, fs::perms::owner_all, fs::perm_options::replace);
}

namespace {

std::string content_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// What lies on the disk when the program ends at some moment of a saving: the save, its sidecar and `.old`, each as the
// game "Before" or the game "After" has it, or missing.
enum class Of { before, after, missing };
struct State {
    const char* name;
    Of save, sidecar, old;
    bool ended;  // the new game is the whole one
};
constexpr State kStates[]{
    {"nothing replaced yet", Of::before, Of::before, Of::missing, false},
    {"the copy is made", Of::before, Of::before, Of::before, false},
    {"the new sidecar has its place", Of::before, Of::after, Of::before, false},
    {"the new save too", Of::after, Of::after, Of::before, true},
    {"everything", Of::after, Of::after, Of::missing, true},
    {"the way back: the new sidecar is gone", Of::before, Of::missing, Of::before, false},
};

// The files of both games once, then each state in a folder of its own.
struct Games {
    fs::path root;
    SaveFile game = original_save();
    Sidecar settings;
    std::string save[2], sidecar[2], old_before;
    explicit Games(const char* name, bool before_has_sidecar = true) : root(test::unique_root(name)) {
        const fs::path file = game_of_before(root / "made", game, settings);
        save[0] = content_of(file);
        sidecar[0] = before_has_sidecar ? content_of(sidecar_path(file)) : std::string{};
        old_before = before_has_sidecar
                         ? sidecar[0]
                         : "openmoo2-no-sidecar " +
                               save_digest({reinterpret_cast<const std::uint8_t*>(save[0].data()), save[0].size()}) +
                               "\n";
        SaveFile next = game;
        next.header.description = "After";
        Sidecar other = settings;
        other.options = {"fix.economy.one", "fix.economy.two"};
        REQUIRE(write_save_with_sidecar(file, next, other).empty());
        save[1] = content_of(file);
        sidecar[1] = content_of(sidecar_path(file));
    }
    // The files of `state` as `<folder>/A.GAM` and beside it.
    [[nodiscard]] fs::path lay_out(const State& state, const std::string& folder) const {
        const fs::path dir = root / folder;
        fs::remove_all(dir);
        fs::create_directories(dir);
        const fs::path file = dir / "A.GAM";
        const auto put = [](const fs::path& to, Of of, const std::string& before, const std::string& after) {
            const std::string& text = of == Of::before ? before : after;
            if (of != Of::missing && !text.empty()) {
                write_text(to, text);
            }
        };
        put(file, state.save, save[0], save[1]);
        put(sidecar_path(file), state.sidecar, sidecar[0], sidecar[1]);
        put(dir / "A.GAM.openmoo2.old", state.old, old_before, {});
        return file;
    }
    // The save at `file` is whole: the right game with its own bug fixes, and nobody is told that some are missing.
    void check_whole(const fs::path& file, bool after) const {
        const auto back = load_save_with_sidecar(file);
        REQUIRE(back.has_value());
        CHECK(back->save.header.description == (after ? "After" : "Before"));
        CHECK_FALSE(back->settings_lost);
        const std::size_t fixes = after ? 2 : sidecar[0].empty() ? 0 : 1;
        CHECK((back->sidecar ? back->sidecar->options.size() : 0) == fixes);
    }
};

}  // namespace

TEST_CASE("save+sidecar: whenever the program ends, one whole game is there, and whatever comes next keeps it (#992)",
          "[save][sidecar]") {
    const bool had_sidecar = GENERATE(true, false);
    const Games games("openmoo2-sidecar-states", had_sidecar);
    for (const State& state : kStates) {
        INFO(state.name << ", the save of before had a sidecar: " << had_sidecar);
        if (!had_sidecar && state.old == Of::missing && state.sidecar == Of::before) {
            continue;  // an ordinary save of the original
        }
        // Loading it.
        fs::path file = games.lay_out(state, "load");
        const auto names = names_in(file.parent_path());
        games.check_whole(file, state.ended);
        CHECK(names_in(file.parent_path()) == names);  // a load changes no file
        // The next look puts everything in its place.
        const SettledSidecar settled = settle_sidecar(file);
        CHECK(settled.in_place);
        CHECK(settled.file.empty() == (!had_sidecar && !state.ended));
        CHECK_FALSE(fs::exists(file.parent_path() / "A.GAM.openmoo2.old"));
        games.check_whole(file, state.ended);

        // A save that is refused, at three places.
        for (const std::string blocked : {"A.GAM.tmp", "A.GAM.openmoo2.tmp", ""}) {
            INFO("in the way: " << blocked);
            file = games.lay_out(state, "refused");
            const fs::path sidecar = sidecar_path(file);
            if (!blocked.empty()) {
                fs::create_directories(file.parent_path() / blocked / "x");
            } else if (fs::exists(sidecar)) {
                fs::permissions(sidecar, fs::perms::owner_read, fs::perm_options::replace);  // refused by Windows only
            }
            SaveFile third = games.game;
            third.header.description = "Third";
            const std::string error = write_save_with_sidecar(file, third, games.settings);
            CHECK((blocked.empty() || !error.empty()));
            if (error.empty()) {
                const auto back = load_save_with_sidecar(file);
                REQUIRE(back.has_value());
                CHECK(back->save.header.description == "Third");
                CHECK(back->match == SidecarMatch::ok);
            } else {
                games.check_whole(file, state.ended);
            }
            if (fs::exists(sidecar)) {
                fs::permissions(sidecar, fs::perms::owner_all, fs::perm_options::replace);
            }
        }
        // One that works.
        file = games.lay_out(state, "saved");
        SaveFile third = games.game;
        third.header.description = "Third";
        REQUIRE(write_save_with_sidecar(file, third, games.settings).empty());
        const auto back = load_save_with_sidecar(file);
        REQUIRE(back.has_value());
        CHECK(back->match == SidecarMatch::ok);
        CHECK(names_in(file.parent_path()) == std::vector<std::string>{"A.GAM", "A.GAM.openmoo2"});

        // Moved over another whole game.
        file = games.lay_out(state, "moved");
        const fs::path to = file.parent_path() / "B.GAM";
        REQUIRE(write_save_with_sidecar(to, third, games.settings).empty());
        CHECK(move_save_with_sidecar(file, to).empty());
        games.check_whole(to, state.ended);
        CHECK(names_in(file.parent_path()).size() == (had_sidecar || state.ended ? 2U : 1U));
    }
}

TEST_CASE("save+sidecar: a save or a waiting sidecar that another program holds is not written over (#992)",
          "[save][sidecar]") {
    const bool had_sidecar = GENERATE(true, false);
    const Games games("openmoo2-sidecar-locked", had_sidecar);
    SaveFile third = games.game;
    third.header.description = "Third";
    for (const char* held : {"A.GAM", "A.GAM.openmoo2.old"}) {
        INFO("held: " << held << ", the save of before had a sidecar: " << had_sidecar);
        const fs::path file = games.lay_out(kStates[2], "locked");  // the sidecar is new, the right one waits
        const fs::path dir = file.parent_path();
        const std::string waiting = content_of(dir / "A.GAM.openmoo2.old");
        {
            const test::HeldFile lock(dir / held);
            if (!lock.holds()) {
                SKIP("this user may read everything");
            }
            CHECK_FALSE(settle_sidecar(file).in_place);
            CHECK_FALSE(write_save_with_sidecar(file, third, games.settings).empty());
            CHECK_FALSE(move_save_with_sidecar(file, dir / "B.GAM").empty());
            CHECK_FALSE(fs::exists(dir / "B.GAM"));
        }
        CHECK(content_of(dir / "A.GAM.openmoo2.old") == waiting);
        games.check_whole(file, false);
        // Free again: the next save works as always.
        REQUIRE(write_save_with_sidecar(file, third, games.settings).empty());
        CHECK(names_in(dir) == std::vector<std::string>{"A.GAM", "A.GAM.openmoo2"});
    }
}

TEST_CASE("save+sidecar: a sidecar that another program holds is not called damaged (#1111)", "[save][sidecar]") {
    const Games games("openmoo2-sidecar-load-held");
    // The sidecar of a whole save, and the right one beside a saving that did not end.
    for (const auto& [state, held] :
         {std::pair{&kStates[0], "A.GAM.openmoo2"}, std::pair{&kStates[2], "A.GAM.openmoo2.old"},
          std::pair{&kStates[5], "A.GAM.openmoo2.old"}, std::pair{&kStates[0], "A.GAM"}}) {
        INFO(state->name << ", held: " << held);
        const fs::path file = games.lay_out(*state, "load-held");
        const auto names = names_in(file.parent_path());
        test::HeldFile lock(file.parent_path() / held);
        if (!lock.holds()) {
            SKIP("this user may read everything");
        }
        const auto refused = load_save_with_sidecar(file);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().code == SaveErrorCode::held);
        CHECK(names_in(file.parent_path()) == names);
        // The other program lets go while the player's load waits.
        const test::LetGoAtFirstWait let_go(lock);
        const auto patient = load_save_patiently(file);
        CHECK(patient.has_value());
        CHECK(let_go.waits() >= 1);
        games.check_whole(file, false);
    }
    // One that is there and is no sidecar is damaged, as before.
    const fs::path file = games.lay_out(kStates[0], "load-damaged");
    write_text(sidecar_path(file), "rubbish");
    const auto loaded = load_save_with_sidecar(file);
    REQUIRE(loaded.has_value());
    CHECK(loaded->settings_lost);
}

TEST_CASE("save+sidecar: a file that is no save does not keep its place for ever (#1061)", "[save][sidecar]") {
    const Games games("openmoo2-sidecar-no-save");
    const fs::path file = games.lay_out(kStates[2], "large");
    fs::resize_file(file, kMaxSidecarFile + 1);  // `.old` waits beside it
    CHECK(settle_sidecar(file).in_place);
    REQUIRE(write_save_with_sidecar(file, games.game, games.settings).empty());
    CHECK(names_in(file.parent_path()) == std::vector<std::string>{"A.GAM", "A.GAM.openmoo2"});
    games.check_whole(file, false);
}

TEST_CASE("save+sidecar: a large Remake save that another program holds is not called too large (#1061)",
          "[save][remake-save]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-held-large");
    fs::create_directories(dir);
    const fs::path file = dir / "A.omsave";
    write_text(file, std::string{kRemakeMagic});
    fs::resize_file(file, 2 * kMaxOriginalFile);
    const test::HeldFile lock(file);
    if (!lock.holds()) {
        SKIP("this user may read everything");
    }
    const auto loaded = load_save_with_sidecar(file);
    REQUIRE_FALSE(loaded.has_value());
    INFO(loaded.error().message);
    CHECK(loaded.error().message.ends_with(ReadError{}.text()));
}

TEST_CASE("save+sidecar: a save that cannot be moved stays whole, and so does the one in its way (#992)",
          "[save][sidecar]") {
    const Games games("openmoo2-sidecar-move");
    const fs::path file = games.lay_out(kStates[2], "stays");
    const fs::path to = file.parent_path() / "B.GAM";
    fs::create_directories(to / "x");  // a folder with the name of the next one
    CHECK_FALSE(move_save_with_sidecar(file, to).empty());
    games.check_whole(file, false);
    CHECK_FALSE(fs::exists(file.parent_path() / "B.GAM.openmoo2.old"));
    // A save without a sidecar moves over one whose sidecar cannot go (here a folder): it still has none.
    const Games plain("openmoo2-sidecar-move-plain", false);
    const fs::path alone = plain.lay_out({"", Of::before, Of::missing, Of::missing, false}, "alone");
    const fs::path place = alone.parent_path() / "B.GAM";
    write_text(place, plain.save[1]);
    fs::create_directories(sidecar_path(place) / "x");
    CHECK(move_save_with_sidecar(alone, place).empty());
    plain.check_whole(place, false);
    // A sidecar kept for another save says nothing.
    const fs::path other = games.lay_out({"", Of::after, Of::missing, Of::before, false}, "other");
    CHECK(settle_sidecar(other).file.empty());
    const auto back = load_save_with_sidecar(other);
    REQUIRE(back.has_value());
    CHECK_FALSE(back->sidecar.has_value());
}

TEST_CASE("save+sidecar: a companion in another letter case is found, kept and moved (#2244)", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-case");
    fs::create_directories(dir);
    write_text(dir / "probe", "x");
    if (fs::exists(dir / "PROBE")) {
        SKIP("this disk does not tell capital from small letters");
    }
    fs::remove(dir / "probe");
    const SaveFile s = original_save();
    const auto names = [&] {
        std::vector<std::string> out;
        for (const auto& e : fs::directory_iterator(dir)) {
            out.push_back(e.path().filename().string());
        }
        std::ranges::sort(out);
        return out;
    };
    // As a stick gives it back: the short name in small letters, the long one as it was.
    REQUIRE(write_save_with_sidecar(dir / "SAVE3.GAM", s, modern_settings()).empty());
    fs::rename(dir / "SAVE3.GAM", dir / "save3.gam");
    auto loaded = load_save_with_sidecar(dir / "save3.gam");
    REQUIRE(loaded.has_value());
    CHECK(loaded->match == SidecarMatch::ok);
    CHECK(loaded->mode() == SidecarMode::modern);
    CHECK(loaded->warnings.empty());
    // Written over: the same file is taken, there are not two of them.
    Sidecar other = modern_settings();
    other.options = {"fix.economy.two"};
    REQUIRE(write_save_with_sidecar(dir / "save3.gam", s, other).empty());
    CHECK(names() == std::vector<std::string>{"SAVE3.GAM.openmoo2", "save3.gam"});
    loaded = load_save_with_sidecar(dir / "save3.gam");
    REQUIRE((loaded.has_value() && loaded->sidecar.has_value()));
    CHECK(loaded->match == SidecarMatch::ok);
    // Moved, and moved back under the first name: it goes along both times.
    REQUIRE(move_save_with_sidecar(dir / "save3.gam", dir / "B.GAM").empty());
    CHECK(names() == std::vector<std::string>{"B.GAM", "B.GAM.openmoo2"});
    REQUIRE(move_save_with_sidecar(dir / "B.GAM", dir / "b.gam").empty());
    loaded = load_save_with_sidecar(dir / "b.gam");
    REQUIRE(loaded.has_value());
    CHECK(loaded->match == SidecarMatch::ok);
    CHECK(names().size() == 2);
    // Two saves whose names differ only in the letters: each one has its own, and none takes that of the other.
    REQUIRE(write_save_with_sidecar(dir / "C.GAM", s, modern_settings()).empty());
    fs::copy_file(dir / "C.GAM", dir / "c.gam");
    loaded = load_save_with_sidecar(dir / "c.gam");
    REQUIRE(loaded.has_value());
    CHECK(loaded->match == SidecarMatch::none);
    REQUIRE(replace_save_files(dir / "c.gam", serialize_original_save(s, "c.gam").value(), nullptr).empty());
    CHECK(fs::exists(dir / "C.GAM.openmoo2"));
    // A backup, too; and of two companions the one that fits the save.
    fs::rename(dir / "C.GAM", dir / "c.gam.backup");
    fs::rename(dir / "C.GAM.openmoo2", dir / "C.GAM.openmoo2.BACKUP");
    CHECK(sidecar_path(dir / "c.gam.backup") == dir / "C.GAM.openmoo2.BACKUP");
    REQUIRE(write_save_with_sidecar(dir / "d.gam", s, modern_settings()).empty());
    fs::rename(dir / "d.gam.openmoo2", dir / "D.gam.openmoo2");
    write_text(dir / "D.GAM.openmoo2", "of another save");
    CHECK(sidecar_path(dir / "d.gam") == dir / "D.gam.openmoo2");
}

TEST_CASE("save+sidecar: a new save leaves the companion of one in other letters alone (#2244)", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-twin");
    fs::create_directories(dir);
    write_text(dir / "probe", "x");
    if (fs::exists(dir / "PROBE")) {
        SKIP("this disk does not tell capital from small letters");
    }
    const SaveFile s = original_save();
    Sidecar other = modern_settings();
    other.options = {"fix.economy.two"};
    for (const bool moved : {false, true}) {
        CAPTURE(moved);
        const fs::path folder = dir / (moved ? "moved" : "written");
        fs::create_directories(folder);
        REQUIRE(write_save_with_sidecar(folder / "SAVE10.GAM", s, modern_settings()).empty());
        fs::rename(folder / "SAVE10.GAM", folder / "save10.gam");
        if (moved) {
            REQUIRE(write_save_with_sidecar(folder / "NEW.GAM", s, other).empty());
            REQUIRE(move_save_with_sidecar(folder / "NEW.GAM", folder / "SAVE10.GAM").empty());
        } else {
            REQUIRE(write_save_with_sidecar(folder / "SAVE10.GAM", s, other).empty());
        }
        for (const auto& [name, options] :
             {std::pair{"save10.gam", modern_settings().options}, std::pair{"SAVE10.GAM", other.options}}) {
            CAPTURE(name);
            const auto loaded = load_save_with_sidecar(folder / name);
            REQUIRE((loaded.has_value() && loaded->sidecar.has_value()));
            CHECK(loaded->match == SidecarMatch::ok);
            CHECK(loaded->sidecar->options == options);
        }
        CHECK(std::distance(fs::directory_iterator(folder), {}) == 4);
    }
}

TEST_CASE("save+sidecar: a save that is moved to its own name in other letters keeps its companion (#2244)",
          "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-own-name");
    fs::create_directories(dir);
    REQUIRE(write_save_with_sidecar(dir / "SAVE3.GAM", original_save(), modern_settings()).empty());
    for (const auto& [from, to] : {std::pair{"SAVE3.GAM", "save3.gam"}, std::pair{"save3.gam", "Save3.Gam"}}) {
        CAPTURE(to);
        REQUIRE(move_save_with_sidecar(dir / from, dir / to).empty());
        const auto loaded = load_save_with_sidecar(dir / to);
        REQUIRE(loaded.has_value());
        CHECK(loaded->match == SidecarMatch::ok);
        CHECK(std::distance(fs::directory_iterator(dir), {}) == 2);
    }
    // The companion has the name the save is moved to already.
    fs::rename(dir / "Save3.Gam.openmoo2", dir / "SAVE3.GAM.openmoo2");
    REQUIRE(move_save_with_sidecar(dir / "Save3.Gam", dir / "SAVE3.GAM").empty());
    const auto loaded = load_save_with_sidecar(dir / "SAVE3.GAM");
    REQUIRE(loaded.has_value());
    CHECK(loaded->match == SidecarMatch::ok);
}

TEST_CASE("save+sidecar: a newer sidecar is trusted but warns", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-newer");
    fs::create_directories(dir);
    const SaveFile s = original_save();
    REQUIRE(write_save_with_sidecar(dir / "SAVE1.GAM", s, modern_settings()).empty());
    auto sc = read_sidecar_file(dir / "SAVE1.GAM.openmoo2");
    REQUIRE(sc.has_value());
    REQUIRE(sc->has_value());
    std::string text = serialize_sidecar(**sc).value();
    text.replace(text.find("openmoo2-sidecar 4"), 18, "openmoo2-sidecar 9");
    text += "future-key 7\n";
    write_text(dir / "SAVE1.GAM.openmoo2", text);
    const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    CHECK(loaded->mode() == SidecarMode::modern);
    REQUIRE(loaded->warnings.size() == 1);
    CHECK(loaded->warnings[0].find("newer") != std::string::npos);
}

TEST_CASE("save+sidecar: errors name the file; a save the original cannot load writes nothing", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-errors");
    fs::create_directories(dir);
    const auto missing = load_save_with_sidecar(dir / "none.GAM");
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().message.find("none.GAM") != std::string::npos);
    SaveFile s = original_save();
    s.header.header_u32_0 = 1;
    const std::string err = write_save_with_sidecar(dir / "SAVE2.GAM", s, modern_settings());
    CHECK(err.find("0xE0") != std::string::npos);
    CHECK_FALSE(fs::exists(dir / "SAVE2.GAM"));
    CHECK_FALSE(fs::exists(dir / "SAVE2.GAM.openmoo2"));
}

TEST_CASE("save+sidecar: kind and size of both files are looked at first, and they are read once (#1061)",
          "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-size");
    fs::create_directories(dir);
    REQUIRE(write_save_with_sidecar(dir / "SAVE1.GAM", original_save(), modern_settings()).empty());
    std::optional<SaveContent> read;
    REQUIRE(load_save_with_sidecar(dir / "SAVE1.GAM", &read).has_value());
    REQUIRE(read.has_value());
    CHECK(read->save == read_save_bytes(dir / "SAVE1.GAM").value());
    REQUIRE(read->sidecar.has_value());
    CHECK(read->sidecar->starts_with("openmoo2-sidecar"));

    // No save of either format: a large file and a folder.
    write_text(dir / "LARGE.GAM", std::string(static_cast<std::size_t>(kMaxOriginalFile) + 1, 'x'));
    const auto large = load_save_with_sidecar(dir / "LARGE.GAM");
    REQUIRE_FALSE(large.has_value());
    CHECK(large.error().message.find("at most 1048576") != std::string::npos);
    fs::create_directories(dir / "FOLDER.GAM");
    CHECK_FALSE(load_save_with_sidecar(dir / "FOLDER.GAM").has_value());

    // A folder in the place of the sidecar: the save counts, with a warning.
    fs::remove(dir / "SAVE1.GAM.openmoo2");
    fs::create_directories(dir / "SAVE1.GAM.openmoo2");
    read.reset();
    const auto alone = load_save_with_sidecar(dir / "SAVE1.GAM", &read);
    REQUIRE(alone.has_value());
    CHECK(alone->warnings.size() == 1);
    CHECK_FALSE(read.has_value());
}

TEST_CASE("tool save sidecar: none, ok, stale, broken", "[cli][save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-tool");
    fs::create_directories(dir);
    const std::string path = (dir / "SAVE1.GAM").generic_string();
    SaveFile s = original_save();
    REQUIRE(write_original_save_file(dir / "SAVE1.GAM", s).has_value());

    const Run none = run({"--json", "save", "sidecar", path});
    CHECK(none.code == 0);
    CHECK(none.out.find("\"present\": false") != std::string::npos);
    CHECK(none.out.find("\"mode\": \"classic\"") != std::string::npos);

    REQUIRE(write_save_with_sidecar(dir / "SAVE1.GAM", s, modern_settings()).empty());
    const Run ok = run({"--json", "save", "sidecar", path});
    CHECK(ok.code == 0);
    CHECK(ok.out.find("\"status\": \"ok\"") != std::string::npos);
    CHECK(ok.out.find("\"mode\": \"modern\"") != std::string::npos);
    // Behind it the switches that are off although the Remake always did so (#1030).
    CHECK(ok.out.find("\"options\": [\"fix.economy.one\", \"-fix.") != std::string::npos);
    CHECK(ok.out.find("\"overlays\": [\"opt-one\"]") != std::string::npos);
    CHECK(run({"save", "sidecar", path}).out.find("status: ok") != std::string::npos);

    s.header.description = "changed";
    REQUIRE(write_original_save_file(dir / "SAVE1.GAM", s).has_value());
    const Run stale = run({"save", "sidecar", path});
    CHECK(stale.code == 0);
    CHECK(stale.out.find("status: stale") != std::string::npos);
    CHECK(stale.out.find("loads it as Classic") != std::string::npos);

    write_text(dir / "SAVE1.GAM.openmoo2", "junk\n");
    const Run broken = run({"--json", "save", "sidecar", path});
    CHECK(broken.code == 1);
    CHECK(broken.out.find("sidecar-bad-header") != std::string::npos);

    CHECK(run({"save", "sidecar"}).code == 2);
    CHECK(run({"save", "sidecar", path, "--bogus"}).code == 2);
    CHECK(run({"save", "sidecar", (dir / "missing.GAM").generic_string()}).code == 1);
    CHECK(run({"save", "sidecar", "--help"}).out.find("Examples:") != std::string::npos);
}
