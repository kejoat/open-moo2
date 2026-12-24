// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every command of openmoo2-tool as a script would call it (#31): help texts, wrong calls, --json answers and made-up
// files. No game data; every file and folder is below a scratch root of this test.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../formats/lbx_builder.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {
// Exit code and output of one call of the tool, run in this process.
struct Run {
    int code;
    std::string out;
};
Run run(const std::vector<std::string>& args) {
    const std::vector<std::string_view> v(args.begin(), args.end());
    std::ostringstream out;
    std::ostringstream err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str()};
}

// A --json call has one object with the schema number; a failure has the expected exit and error code.
void check_json(std::vector<std::string> args, int exit_code, std::string_view error_code = {}) {
    args.insert(args.begin(), "--json");
    const Run r = run(args);
    std::string call;
    for (const std::string& a : args) {
        call += a + " ";
    }
    INFO(call << "-> " << r.out);
    CHECK(r.code == exit_code);
    CHECK(r.out.starts_with(exit_code == 0 ? "{\"ok\": true" : "{\"ok\": false"));
    CHECK(r.out.ends_with("\"schema_version\": 1}\n"));
    if (!error_code.empty()) {
        CHECK(r.out.find(std::format("\"code\": \"{}\"", error_code)) != std::string::npos);
    }
}

// Writes a made-up file.
std::string write_file(const fs::path& path, const formats::Bytes& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path.generic_string();
}

// A folder that looks like a game to the search (enough archives) but is no known edition.
std::string made_up_game(const fs::path& dir) {
    for (int i = 0; i < 25; ++i) {
        write_file(dir / std::format("MADE{:02}.LBX", i),
                   test::make_lbx({test::bytes_of(std::format("made up {}", i))}));
    }
    return dir.generic_string();
}

// One command: its words, the arguments it needs at least ("F" is a file) and whether it works without any.
struct Command {
    std::string area;
    std::string action;
    std::vector<std::string> args;
};
const std::vector<Command>& commands() {
    static const std::vector<Command> all = {
        {"version", "show", {}},
        {"about", "show", {}},
        {"lbx", "list", {"F"}},
        {"lbx", "info", {"F"}},
        {"lbx", "extract", {"F", "--out", "O"}},
        {"image", "info", {"F"}},
        {"image", "export", {"F", "0", "--out", "O"}},
        {"palette", "export", {"F", "--out", "O"}},
        {"font", "info", {"F"}},
        {"font", "render", {"F", "--font", "0", "--sheet", "--out", "O"}},
        {"text", "list", {"F"}},
        {"text", "dump", {"F", "0"}},
        {"sound", "list", {"F"}},
        {"sound", "export", {"F", "--out", "O"}},
        {"sound", "track", {"1"}},
        {"video", "info", {"F"}},
        {"video", "frame", {"F", "0", "--out", "O"}},
        {"video", "export", {"F", "--out", "O"}},
        {"save", "info", {"F"}},
        {"save", "dump", {"F"}},
        {"save", "sidecar", {"F"}},
        {"save", "convert", {"F", "O"}},
        {"import", "detect", {}},
        {"import", "run", {}},
        {"import", "verify", {}},
    };
    return all;
}
}  // namespace

TEST_CASE("tool calls: every command has help and refuses wrong arguments", "[cli]") {
    for (const Command& c : commands()) {
        INFO(c.area << " " << c.action);
        const Run area = run({c.area, "--help"});
        CHECK(area.code == 0);
        CHECK(area.out.find(c.action) != std::string::npos);
        const Run help = run({c.area, c.action, "--help"});
        CHECK(help.code == 0);
        CHECK(help.out.find("usage: openmoo2-tool") != std::string::npos);
        check_json({c.area, c.action, "--no-such-option"}, 2, "usage");
        if (!c.args.empty()) {
            check_json({c.area, c.action}, 2, "usage");
        }
        check_json({c.area}, 2, "usage");
        check_json({c.area, "no-such-action"}, 2, "usage");
    }
    check_json({"no-such-area"}, 2, "usage");
}

TEST_CASE("tool calls: missing and unreadable files are errors of their own", "[cli]") {
    const fs::path dir = test::unique_root("tool-calls-files");
    const std::string junk = write_file(dir / "junk.lbx", test::bytes_of("this is not an archive"));
    const std::string empty = write_file(dir / "empty.lbx", {});
    const std::string missing = (dir / "no-such-file").generic_string();
    for (const Command& c : commands()) {
        if (c.args.empty() || c.args.front() != "F") {
            continue;
        }
        for (const std::string& file : {missing, junk, empty}) {
            std::vector<std::string> call = {c.area, c.action};
            for (const std::string& a : c.args) {
                call.push_back(a == "F" ? file : a == "O" ? (dir / "out").generic_string() : a);
            }
            // A save without a sidecar is a good answer, also for a file that is no save.
            if (c.action == "sidecar" && file != missing) {
                INFO(run(call).out);
                CHECK(run(call).code <= 1);
                continue;
            }
            check_json(call, 1);
        }
    }
    CHECK_FALSE(fs::exists(dir / "out"));
}

TEST_CASE("tool calls: import with made-up folders and broken images", "[cli]") {
    const fs::path dir = test::unique_root("tool-calls-import");
    const std::string data = (dir / "data").generic_string();
    const std::string scratch = (dir / "scratch").generic_string();
    check_json({"import", "detect", "--source", (dir / "no-such-folder").generic_string()}, 1, "source-not-found");
    fs::create_directories(dir / "nothing");
    check_json({"import", "detect", "--source", (dir / "nothing").generic_string()}, 1, "no-game-data");
    check_json({"import", "verify", "--data-dir", data}, 3, "no-manifest");

    const std::string game = made_up_game(dir / "made-game");
    const Run detect = run({"--json", "import", "detect", "--source", game});
    CHECK(detect.code == 0);
    CHECK(detect.out.find("\"source.1.edition\": \"unknown\"") != std::string::npos);
    CHECK(detect.out.find("\"source.1.importable\": \"no\"") != std::string::npos);
    check_json({"import", "run", "--source", game, "--data-dir", data}, 1, "unknown-edition");
    CHECK_FALSE(fs::exists(dir / "data"));
    check_json({"import", "run", "--source", game, "--data-dir", data, "--allow-unknown", "--dry-run"}, 0);
    CHECK_FALSE(fs::exists(dir / "data"));
    check_json({"import", "run", "--source", game, "--data-dir", data, "--allow-unknown"}, 0);
    const Run again = run({"--json", "import", "run", "--source", game, "--data-dir", data, "--allow-unknown"});
    CHECK(again.out.find("\"skipped\": \"25\"") != std::string::npos);
    check_json({"import", "verify", "--data-dir", data}, 0);
    write_file(dir / "data" / "MADE03.LBX", test::bytes_of("changed"));
    check_json({"import", "verify", "--data-dir", data}, 1, "verify-failed");

    for (const char* name : {"broken.zip", "broken.iso", "broken.cue", "broken.img", "broken.mdf"}) {
        const std::string file = write_file(dir / name, test::bytes_of("not an image, not an archive either"));
        check_json({"import", "detect", "--source", file, "--scratch-dir", scratch}, 1);
    }
    CHECK((!fs::exists(dir / "scratch") || fs::is_empty(dir / "scratch")));

    // A folder whose name ends like an image is still a folder.
    const std::string folder = made_up_game(dir / "my.iso");
    const Run named = run({"--json", "import", "detect", "--source", folder});
    CHECK(named.out.find("\"source.1.kind\": \"folder\"") != std::string::npos);
}
