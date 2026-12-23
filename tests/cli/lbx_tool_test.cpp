// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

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
    std::string err;
};
Run run(std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> v(args);
    std::ostringstream out;
    std::ostringstream err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str(), err.str()};
}

// File helpers.
fs::path write_file(const fs::path& path, const formats::Bytes& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
}

formats::Bytes read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The entries of the made-up archive.
std::vector<formats::Bytes> entries() {
    return {test::bytes_of("0123456789"), {}, test::bytes_of(std::string_view("RIFF\0\0\0\0WAVEdata", 16))};
}
}  // namespace

TEST_CASE("tool lbx: help with examples", "[cli][lbx]") {
    for (const auto* action : {"list", "info", "extract"}) {
        const Run r = run({"lbx", action, "--help"});
        CHECK(r.code == 0);
        CHECK(r.out.find("Examples:") != std::string::npos);
    }
    CHECK(run({"lbx", "--help"}).out.find("extract") != std::string::npos);
}

TEST_CASE("tool lbx: list and info of an archive", "[cli][lbx]") {
    const fs::path dir = test::unique_root("lbx-tool-list");
    const fs::path file = write_file(dir / "T.LBX", test::make_lbx(entries(), 0, 64));
    const std::string path = file.generic_string();

    const Run list = run({"lbx", "list", path});
    CHECK(list.code == 0);
    CHECK(list.out.find("T.LBX: LBX, 3 entries") != std::string::npos);
    CHECK(list.out.find("size=       16  wav") != std::string::npos);

    const Run json = run({"--json", "lbx", "list", path});
    CHECK(json.code == 0);
    CHECK(
        json.out ==
        "{\"ok\": true, \"data\": {\"file\": \"T.LBX\", \"kind\": \"archive\", \"size_bytes\": 90, \"entry_count\": 3, "
        "\"data_start\": 64, \"entries\": [{\"index\": 0, \"offset\": 64, \"size\": 10, \"type\": \"text\"}, "
        "{\"index\": 1, \"offset\": 74, \"size\": 0, \"type\": \"empty\"}, "
        "{\"index\": 2, \"offset\": 74, \"size\": 16, \"type\": \"wav\"}]}, \"schema_version\": 1}\n");

    const Run info = run({"lbx", "info", path, "--json"});
    CHECK(info.code == 0);
    CHECK(info.out.find("\"entry_count\": 3, \"version\": 0, \"data_start\": 64, \"padding_bytes\": 40, "
                        "\"padding_all_zero\": true, \"trailing_bytes\": 0, \"empty_entries\": 1, "
                        "\"entry_types\": {\"empty\": 1, \"text\": 1, \"wav\": 1}}, \"schema_version\": 1}") !=
          std::string::npos);
    const Run info_text = run({"lbx", "info", path});
    CHECK(info_text.out.find("entry_count: 3\n") != std::string::npos);
}

TEST_CASE("tool lbx: a video is reported, not an error", "[cli][lbx]") {
    const fs::path dir = test::unique_root("lbx-tool-video");
    const std::string path = write_file(dir / "INTRO.LBX", test::make_smacker("SMK2", 480, 160, 1407)).generic_string();
    const Run list = run({"lbx", "list", path});
    CHECK(list.code == 0);
    CHECK(list.out.find("video (Smacker SMK2, 480x160, 1407 frames)") != std::string::npos);
    const Run info = run({"--json", "lbx", "info", path});
    CHECK(info.code == 0);
    CHECK(info.out.find("\"kind\": \"video\"") != std::string::npos);
    CHECK(info.out.find("\"video\": {\"signature\": \"SMK2\", \"width\": 480, \"height\": 160, \"frames\": 1407}") !=
          std::string::npos);
    const Run extract = run({"lbx", "extract", path, "--out", (dir / "o").generic_string()});
    CHECK(extract.code == 1);
    CHECK_FALSE(fs::exists(dir / "o"));
}

TEST_CASE("tool lbx: extract writes the entries, never changes the input, --dry-run writes nothing", "[cli][lbx]") {
    const fs::path dir = test::unique_root("lbx-tool-extract");
    const formats::Bytes original = test::make_lbx(entries(), 0x33, 64);
    const std::string path = write_file(dir / "T.LBX", original).generic_string();
    const std::string out = (dir / "out").generic_string();

    const Run dry = run({"lbx", "extract", path, "--out", out, "--dry-run"});
    CHECK(dry.code == 0);
    CHECK(dry.out.find("would write") != std::string::npos);
    CHECK_FALSE(fs::exists(dir / "out"));

    const Run real = run({"--json", "lbx", "extract", path, "--out", out});
    CHECK(real.code == 0);
    CHECK(real.out.find("\"dry_run\": false, \"entries\": 3, \"bytes\": 26") != std::string::npos);
    CHECK(read_file(dir / "out" / "T_0000.bin") == test::bytes_of("0123456789"));
    CHECK(read_file(dir / "out" / "T_0001.bin").empty());
    CHECK(read_file(dir / "out" / "T_0002.wav").size() == 16);
    CHECK(read_file(dir / "T.LBX") == original);

    const Run again = run({"--json", "lbx", "extract", path, "--out", out});
    CHECK(again.code == 1);
    CHECK(again.out.find("\"code\": \"output-exists\"") != std::string::npos);
    CHECK(run({"lbx", "extract", path, "--out", out, "--force"}).code == 0);
}

TEST_CASE("tool lbx: errors have codes and exit codes", "[cli][lbx]") {
    const fs::path dir = test::unique_root("lbx-tool-errors");
    const Run missing = run({"--json", "lbx", "list", (dir / "NOPE.LBX").generic_string()});
    CHECK(missing.code == 1);
    CHECK(missing.out.find("\"code\": \"file-not-found\"") != std::string::npos);

    formats::Bytes bad = test::make_lbx(entries(), 0, 64);
    bad[2] = 0;
    const std::string bad_path = write_file(dir / "BAD.LBX", bad).generic_string();
    const Run r = run({"--json", "lbx", "info", bad_path});
    CHECK(r.code == 1);
    CHECK(r.out.find("\"code\": \"bad-magic\"") != std::string::npos);
    CHECK(r.out.find("BAD.LBX") != std::string::npos);

    CHECK(run({"lbx", "list"}).code == 2);
    CHECK(run({"lbx", "list", "a", "b"}).code == 2);
    CHECK(run({"lbx", "list", "--bogus", "a"}).code == 2);
    CHECK(run({"lbx", "extract", bad_path}).code == 2);  // --out missing
    CHECK(run({"lbx", "extract", bad_path, "--out"}).code == 2);
    CHECK(run({"lbx", "nonsense"}).code == 2);
}
