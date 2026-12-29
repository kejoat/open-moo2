// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The documentation of openmoo2-tool (issue #31): docs/tools names every command of the program and no command that
// does not exist; and the behaviour the pages promise to scripts (schema version, exit codes, the player's folders).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>

#include "../formats/lbx_builder.hpp"
#include "../formats/smk_builder.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn_calculation.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {
// Exit code and output of one call of the tool, run in this process.
struct Run {
    int code;
    std::string out;
    std::string err;
};
Run run(std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> v(args);
    std::ostringstream out;
    std::ostringstream err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str(), err.str()};
}

// File helpers and the folder of the tools' docs.
bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

std::string read_text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void write_bytes(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

fs::path tools_docs() {
    return fs::path(OPENMOO2_SOURCE_DIR) / "docs" / "tools";
}

// The first two words after "openmoo2-tool" (and an optional --json) on lines that are command lines.
std::vector<std::pair<std::string, std::string>> command_lines(const std::string& page) {
    std::vector<std::pair<std::string, std::string>> found;
    std::istringstream lines(page);
    for (std::string line; std::getline(lines, line);) {
        for (std::size_t at = 0; (at = line.find("openmoo2-tool ", at)) != std::string::npos; at += 14) {
            // code only: at the start of a line (a code block), after "usage: " or after a backtick
            const std::string before = line.substr(0, at);
            if (!before.empty() && before != "usage: " && before.back() != '`') {
                continue;
            }
            std::istringstream words(line.substr(at + 14));
            std::string area;
            std::string action;
            words >> area;
            while (area == "--json" || area == "[--json]") {
                words >> area;
            }
            words >> action;
            if (!area.empty() && area.front() != '-' && area.front() != '<') {
                found.emplace_back(area, action.substr(0, action.find('`')));
            }
        }
    }
    return found;
}
}  // namespace

TEST_CASE("tool docs: every command is documented", "[cli][docs]") {
    const std::string agents = read_text(tools_docs() / "for-ai-agents.md");
    CHECK(has(read_text(tools_docs() / "README.md"), "for-ai-agents.md"));
    std::string pages;
    for (const auto& entry : fs::directory_iterator(tools_docs())) {
        if (entry.path().extension() == ".md" && entry.path().filename() != "for-ai-agents.md") {
            pages += read_text(entry.path());
        }
    }
    const cli::Tool tool;
    for (const cli::Command& c : tool.commands()) {
        const std::string name = c.area + " " + c.action;
        INFO(name);
        CHECK(has(agents, "\n### " + name));
        CHECK(has(pages, name));
    }
}

TEST_CASE("tool docs: every command named in the pages exists", "[cli][docs]") {
    std::set<std::string> areas;
    std::set<std::string> names;
    const cli::Tool tool;
    for (const cli::Command& c : tool.commands()) {
        areas.insert(c.area);
        names.insert(c.area + " " + c.action);
    }
    std::size_t checked = 0;
    for (const auto& entry : fs::directory_iterator(tools_docs())) {
        if (entry.path().extension() != ".md") {
            continue;
        }
        const std::string page = read_text(entry.path());
        for (const auto& [area, action] : command_lines(page)) {
            INFO(entry.path().filename().string() << ": openmoo2-tool " << area << " " << action);
            CHECK(areas.contains(area));
            if (!action.empty() && action.front() != '-' && action.front() != '#') {
                CHECK(names.contains(area + " " + action));
            }
            ++checked;
        }
        // the headings of the page for AI agents
        std::istringstream lines(page);
        for (std::string line; std::getline(lines, line);) {
            if (entry.path().filename() == "for-ai-agents.md" && line.starts_with("### ")) {
                std::istringstream words(line.substr(4));
                std::string area;
                std::string action;
                words >> area >> action;
                INFO(line);
                CHECK(names.contains(area + " " + action));
            }
        }
    }
    CHECK(checked > 40);
}

TEST_CASE("tool: every JSON answer carries the schema version", "[cli]") {
    CHECK(has(run({"--json", "version", "show"}).out, "}, \"schema_version\": 1}\n"));
    CHECK(has(run({"--json", "nonsense"}).out, "}, \"schema_version\": 1}\n"));
    const Run version = run({"--json", "--version"});
    CHECK(version.code == 0);
    CHECK(version.out == run({"--json", "version", "show"}).out);
}

TEST_CASE("tool: an argument nobody asked for is a usage error", "[cli]") {
    for (const auto* area : {"version", "about"}) {
        const Run r = run({area, "show", "--bogus"});
        CHECK(r.code == 2);
        CHECK(has(r.err, "--bogus"));
        CHECK(has(r.err, "usage: openmoo2-tool"));
    }
    const Run import = run({"import", "verify", "--bogus"});
    CHECK(import.code == 2);
    CHECK(has(import.err, "usage: openmoo2-tool import verify"));
}

TEST_CASE("tool lbx: extract never writes into the folder of the source", "[cli][lbx]") {
    const fs::path dir = test::unique_root("lbx-tool-in-source");
    write_bytes(dir / "T.LBX", test::make_lbx({test::bytes_of("0123456789")}, 0, 64));
    const Run r = run({"--json", "lbx", "extract", (dir / "T.LBX").generic_string(), "--out", dir.generic_string()});
    CHECK(r.code == 1);
    CHECK(has(r.out, "\"code\": \"output-in-source-folder\""));
    CHECK_FALSE(fs::exists(dir / "T_0000.bin"));
}

TEST_CASE("video tool: --from behind the clip is a frame that does not exist", "[cli][video]") {
    namespace sk = openmoo2::tests::smk;
    sk::FileSpec f;
    const std::uint32_t solid = sk::descriptor(3, 3, 5);
    f.trees.type.leaves = {solid};
    sk::BitWriter v;
    f.trees.type.code(v, solid);
    f.frames = {{.palette = {0, 0, 0, 63, 0, 0, 0xFF, 0xFD}, .video = v.bytes()}, {.video = v.bytes()}};
    const fs::path dir = test::unique_root("video-from");
    write_bytes(dir / "game" / "TESTCLIP.LBX", sk::build(f));
    const Run r = run({"--json", "video", "export", (dir / "game" / "TESTCLIP.LBX").generic_string(), "--out",
                       (dir / "out").generic_string(), "--from", "9"});
    CHECK(r.code == 1);
    CHECK(has(r.out, "\"code\": \"bad-index\""));
    CHECK(has(r.out, "frame 9 requested"));
}

namespace {
// A save the importer accepts: free colony slots, as remake_save_test builds one.
save::Bytes importable_save() {
    auto parsed = save::parse_save(test::synthetic_galaxy_save_bytes(7), "s.gam");
    REQUIRE(parsed);
    parsed->header.header_u32_0 = save::kFormatVersion;
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->tail[0x32698 - save::kTailOffset] = 0;
    parsed->header.raw[save::kDifficultyOffset] = 2;
    parsed->header.description = "Synthetic, test";
    auto bytes = save::serialize_save(*parsed, "s.gam");
    REQUIRE(bytes);
    return std::move(*bytes);
}
}  // namespace

TEST_CASE("tool save: convert keeps an existing sidecar and tells a script its warnings", "[cli][save]") {
    const fs::path dir = test::unique_root("save-tool-convert");
    write_bytes(dir / "IN.GAM", importable_save());
    const std::string in = (dir / "IN.GAM").generic_string();
    const std::string mid = (dir / "MID.omsave").generic_string();
    const Run imported = run({"save", "convert", in, mid});
    INFO(imported.err);
    REQUIRE(imported.code == 0);

    // The second value of a supernova is the original's own number, also when it looks like the Remake's mark (#1791).
    {
        auto parsed = save::parse_save(importable_save(), "nova.gam");
        REQUIRE(parsed);
        constexpr std::size_t kSlot = 0x31FDA + 9 * 24 - save::kTailOffset;
        parsed->tail[kSlot + 1] = 3;
        parsed->tail[kSlot + 5] = parsed->tail[kSlot + 7] = 0x05;
        parsed->tail[kSlot + 6] = parsed->tail[kSlot + 8] = 0x80;
        const auto nova = save::serialize_save(*parsed, "nova.gam");
        REQUIRE(nova);
        write_bytes(dir / "NOVA.GAM", *nova);
        const std::string to = (dir / "NOVA.omsave").generic_string();
        REQUIRE(run({"save", "convert", (dir / "NOVA.GAM").generic_string(), to}).code == 0);
        const auto taken = save::read_remake_save_file(to);
        REQUIRE(taken);
        CHECK_FALSE(taken->wide_numbers.has_value());
    }

    // an import the program never saved: exported without a sidecar, and the JSON says so
    const Run plain = run({"--json", "save", "convert", mid, (dir / "A.GAM").generic_string()});
    CHECK(plain.code == 0);
    CHECK(has(plain.out, "\"sidecar\": \"none\""));
    CHECK(has(plain.out, "\"warnings\": \"No rules hash"));

    auto remake = save::read_remake_save_file(mid);
    REQUIRE(remake);
    remake->meta.rules_hash = std::string(64, 'a');
    REQUIRE(save::write_remake_save_file(mid, *remake));
    write_bytes(dir / "B.GAM.openmoo2", {'x'});
    const std::string out = (dir / "B.GAM").generic_string();
    const Run kept = run({"--json", "save", "convert", mid, out});
    CHECK(kept.code == 1);
    CHECK(has(kept.out, "\"code\": \"exists\""));
    CHECK(read_text(dir / "B.GAM.openmoo2") == "x");
    CHECK_FALSE(fs::exists(dir / "B.GAM"));
    CHECK(run({"save", "convert", mid, out, "--overwrite"}).code == 0);

    // What the original's save has no place for is named, and nothing is said when there is none of it.
    CHECK_FALSE(has(run({"save", "convert", mid, out, "--overwrite"}).out, "no place"));
    remake->message_log = {"1 event none 0 Something happened"};
    remake->map_notes = {"@0", "3 attack"};
    REQUIRE(save::write_remake_save_file(mid, *remake));
    const Run left = run({"save", "convert", mid, out, "--overwrite"});
    CHECK(left.code == 0);
    CHECK(has(left.out, "the message log, the notes on the map."));
    CHECK_FALSE(has(left.out, "the recording"));
}

// As the program does it (#993): a file of another size has another layout; one that lacks only the end loads.
// The tool converts a Classic game as the program loads it: the ticked repairs and what the Remake always did (#1997).
TEST_CASE("tool save: a Classic game converted has exactly its ticks and what the Remake always did (#1997)",
          "[cli][save]") {
    const fs::path dir = test::unique_root("save-tool-classic");
    write_bytes(dir / "IN.GAM", importable_save());
    const auto game = save::parse_save(importable_save(), "IN.GAM");
    REQUIRE(game);
    save::Sidecar classic;
    classic.remake_version = "0.1.0";
    classic.mode = save::SidecarMode::classic;
    classic.ruleset = std::string{save::kClassicRulesetId};
    classic.rules_hash = std::string(64, 'd');
    classic.options = {"fix.colony.base_needs_place"};
    const std::string unwritten = save::write_save_with_sidecar(dir / "IN.GAM", *game, classic);
    INFO(unwritten);
    REQUIRE(unwritten.empty());
    const std::string out = (dir / "OUT.omsave").generic_string();
    const Run converted = run({"save", "convert", (dir / "IN.GAM").generic_string(), out});
    INFO(converted.err);
    REQUIRE(converted.code == 0);
    const auto taken = save::read_remake_save_file(out);
    REQUIRE(taken);
    // A game of the original that is taken over now owes no recount of its invaders (#1766, #2316).
    CHECK(taken->turn_calculation == sim::kTurnCalculation);
    const auto options = save::remake_settings_sidecar(*taken).options;
    for (const sim::RuleOptionDef& d : sim::rule_option_registry()) {
        CAPTURE(d.id);
        CHECK((std::ranges::find(options, d.id) != options.end()) ==
              (d.remake_always || d.id == "fix.colony.base_needs_place"));
    }
}

// The original cannot put the invaders' counts of an older Remake game right, so the export does it (#2320). A game
// that came from the original and was not played here goes back byte for byte.
TEST_CASE("tool save: an export puts the invaders' counts of an older Remake game right (#2320)", "[cli][save]") {
    const fs::path dir = test::unique_root("save-tool-invaders");
    fs::create_directories(dir);
    auto game = save::parse_save(importable_save(), "IN.GAM");
    REQUIRE(game);
    {
        auto state = save::to_turn_state(*game);
        REQUIRE(state);
        // Three of size 2 counted as sent out, one of them still on the map.
        state->invaders.built = {};
        state->invaders.deployed = {};
        state->invaders.built[2] = 3;
        state->invaders.deployed[2] = 3;
        state->num_ships = std::max(state->num_ships, 3);
        for (int i = 0; i < state->num_ships; ++i) {
            state->ships.w8(i, 0x64, 5);
        }
        state->ships.w8(2, 0x5D, 8);
        state->ships.w8(2, 0x63, 8);
        state->ships.w8(2, 0x64, 0);
        state->ships.w8(2, 0x10, 2);
        REQUIRE_FALSE(save::apply_turn_state(*game, *state).has_value());
    }
    const auto original = save::serialize_save(*game, "IN.GAM");
    REQUIRE(original);
    const std::string as_it_was(original->begin(), original->end());

    save::Sidecar settings;
    settings.remake_version = "0.1.0";
    settings.mode = save::SidecarMode::modern;
    settings.ruleset = std::string{save::kClassicRulesetId};
    settings.rules_hash = std::string(64, 'a');
    // The Remake save as given, exported to `name`.
    const auto exported = [&](const std::string& name, std::string_view origin, const std::string& sha,
                              const save::Sidecar& sidecar) {
        const auto remake = save::from_original_save(*game, sidecar, origin, sha, "IN.GAM");
        REQUIRE(remake);
        const std::string mid = (dir / (name + ".omsave")).generic_string();
        REQUIRE(save::write_remake_save_file(mid, *remake));
        const std::string out = (dir / (name + ".GAM")).generic_string();
        const Run r = run({"--json", "save", "convert", mid, out});
        INFO(r.err);
        REQUIRE(r.code == 0);
        return std::pair{out, r.out};
    };
    const auto sent_out = [](const std::string& file) {
        const auto loaded = save::load_save_with_sidecar(file);
        REQUIRE(loaded);
        const auto state = save::to_turn_state(loaded->save);
        REQUIRE(state);
        return static_cast<int>(state->invaders.deployed[2]);
    };

    const auto [played, said] = exported("PLAYED", save::kOriginNewGame, "", settings);
    CHECK(sent_out(played) == 1);
    CHECK(has(said, "put right"));
    // Export, load and export again: the same bytes.
    const std::string again = (dir / "AGAIN.omsave").generic_string();
    const std::string twice = (dir / "TWICE.GAM").generic_string();
    REQUIRE(run({"save", "convert", played, again}).code == 0);
    REQUIRE(run({"save", "convert", again, twice}).code == 0);
    CHECK(read_text(twice) == read_text(played));

    // Taken over from the original and never saved by the program, with and without a sidecar of Classic.
    const std::string sha = save::save_digest(*original);
    save::Sidecar bare = settings;
    bare.rules_hash.clear();
    for (const auto& [name, sidecar] : {std::pair{"BARE", bare}, std::pair{"CLASSIC", settings}}) {
        INFO(name);
        const auto [out, note] = exported(name, save::kOriginOriginal131, sha, sidecar);
        CHECK(read_text(out) == as_it_was);
        CHECK_FALSE(has(note, "put right"));
    }
    // The same origin, but played since: the bytes are others.
    CHECK(sent_out(exported("SINCE", save::kOriginOriginal131, std::string(64, 'c'), settings).first) == 1);
}

TEST_CASE("tool save: convert refuses an original save of another size", "[cli][save]") {
    const fs::path dir = test::unique_root("save-tool-size");
    for (const auto& [size, fits] : {std::pair{save::kStandardSize, true}, std::pair{save::kStandardSize - 500, true},
                                     std::pair{save::kStandardSize + 1500, false}}) {
        INFO(size << " bytes");
        save::Bytes bytes = importable_save();
        bytes.resize(size);
        const std::string in = (dir / std::format("{}.GAM", size)).generic_string();
        const std::string out = (dir / std::format("{}.omsave", size)).generic_string();
        write_bytes(in, bytes);
        const Run r = run({"--json", "save", "convert", in, out});
        CHECK((r.code == 0) == fits);
        CHECK(fs::exists(out) == fits);
        CHECK(has(r.out, "\"code\": \"not-original-layout\"") == !fits);
    }
}

TEST_CASE("tool save: a file that is no save says so", "[cli][save]") {
    const fs::path dir = test::unique_root("save-tool-no-save");
    write_bytes(dir / "NOTE.TXT", test::bytes_of("hello"));
    const Run r = run({"save", "info", (dir / "NOTE.TXT").generic_string()});
    CHECK(r.code == 1);
    CHECK(has(r.err, "not a 1.31 save game"));
}
