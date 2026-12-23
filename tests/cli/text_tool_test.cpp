// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of `openmoo2-tool text|sound` on synthetic archives (no game data).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../formats/text_builder.hpp"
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
std::string write_file(const fs::path& path, const formats::Bytes& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path.generic_string();
}

formats::Bytes read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

// Made-up archives with text tables and sounds.
struct Files {
    fs::path dir;
    std::string estrings;  // one packed table with 3 strings (one with a placeholder byte)
    std::string sound;     // SOUND.LBX: name list + two WAVs
    std::string stream;    // STREAM.LBX: placeholder + one WAV
    std::string pic;       // not a text archive
};

Files make_files(const std::string& name) {
    Files f;
    f.dir = test::unique_root(name);
    f.estrings =
        write_file(f.dir / "game" / "ESTRINGS.LBX", test::make_lbx({test::make_table(1, 64,
                                                                                     std::string("first\0se\x80"
                                                                                                 "cond\0third\0",
                                                                                                 19))},
                                                                   0, 64));
    f.sound = write_file(f.dir / "game" / "SOUND.LBX",
                         test::make_lbx({test::make_name_list({"CLICK", "BOOM"}, 4), test::make_wav(1, 22050, 8, 100),
                                         test::make_wav(2, 11025, 8, 50)},
                                        0, 64));
    f.stream = write_file(f.dir / "game" / "STREAM.LBX",
                          test::make_lbx({test::bytes_of("placeholder"), test::make_wav(1, 22050, 8, 22050)}, 0, 64));
    f.pic = write_file(f.dir / "game" / "PIC.LBX", test::make_lbx({test::make_table(1, 4, "x")}, 0, 64));
    return f;
}
}  // namespace

TEST_CASE("tool text and sound: help with examples and the game data note", "[cli][text]") {
    for (const auto* a : {"list", "dump"}) {
        const Run r = run({"text", a, "--help"});
        CHECK(r.code == 0);
        CHECK(has(r.out, "Examples:"));
    }
    for (const auto* a : {"list", "export", "track"}) {
        CHECK(has(run({"sound", a, "--help"}).out, "Examples:"));
    }
    CHECK(has(run({"text", "dump", "--help"}).out, "game data"));
    CHECK(has(run({"sound", "export", "--help"}).out, "game data"));
}

TEST_CASE("tool text list and dump to stdout", "[cli][text]") {
    const Files f = make_files("text-tool-list");
    const Run list = run({"text", "list", f.estrings});
    CHECK(list.code == 0);
    CHECK(has(list.out, "packed count=1 size=64 strings=3"));
    CHECK(has(list.out, "strings: 3"));
    const Run json = run({"--json", "text", "list", f.estrings});
    CHECK(has(json.out, "\"kind\": \"packed\""));
    CHECK(has(json.out, "\"record_size\": 64"));
    CHECK(has(run({"text", "list", f.pic}).out, "text_entries: 0"));

    const Run dump = run({"text", "dump", f.estrings, "0"});
    CHECK(dump.code == 0);
    CHECK(has(dump.out, "0\tfirst\n"));
    CHECK(has(dump.out, "1\tse\\x80cond\n"));
    const Run one = run({"--json", "text", "dump", f.estrings, "0", "--string", "2"});
    CHECK(has(one.out, "\"number\": 2, \"text\": \"third\", \"codes\": 0"));
    CHECK_FALSE(has(one.out, "first"));
    CHECK(has(run({"--json", "text", "dump", f.estrings, "0", "--string", "9"}).out, "\"code\": \"bad-index\""));
    CHECK(has(run({"--json", "text", "dump", f.estrings, "5"}).out, "\"code\": \"bad-index\""));
    CHECK(run({"text", "dump", f.estrings}).code == 2);  // neither ENTRY nor --out
    CHECK(run({"text", "dump", f.estrings, "x"}).code == 2);
    CHECK(run({"text", "list", (f.dir / "nope.lbx").generic_string()}).code == 1);
}

TEST_CASE("tool text dump --out writes files, never into the source folder", "[cli][text]") {
    const Files f = make_files("text-tool-out");
    const std::string out = (f.dir / "out").generic_string();
    const Run dry = run({"text", "dump", f.estrings, "--out", out, "--dry-run"});
    CHECK(dry.code == 0);
    CHECK(has(dry.out, "would write"));
    CHECK_FALSE(fs::exists(f.dir / "out"));

    const Run r = run({"--json", "text", "dump", f.estrings, "--out", out});
    CHECK(r.code == 0);
    CHECK(has(r.out, "\"game_data\": true"));
    const formats::Bytes text = read_file(f.dir / "out" / "ESTRINGS_000.txt");
    CHECK(std::string(text.begin(), text.end()) == "0\tfirst\n1\tse\\x80cond\n2\tthird\n");
    // existing files are an error unless --force
    CHECK(has(run({"--json", "text", "dump", f.estrings, "--out", out}).out, "\"code\": \"output-exists\""));
    CHECK(run({"text", "dump", f.estrings, "--out", out, "--force"}).code == 0);
    // the folder of the source file is refused
    const Run same = run({"--json", "text", "dump", f.estrings, "--out", (f.dir / "game").generic_string()});
    CHECK(same.code == 1);
    CHECK(has(same.out, "\"code\": \"output-in-source-folder\""));
}

TEST_CASE("tool sound list, export and track", "[cli][sound]") {
    const Files f = make_files("sound-tool");
    const Run list = run({"sound", "list", f.sound});
    CHECK(list.code == 0);
    CHECK(has(list.out, "sounds: 2"));
    CHECK(has(list.out, "#1 "));
    CHECK(has(list.out, "CLICK"));
    const Run json = run({"--json", "sound", "list", f.stream});
    CHECK(has(json.out, "\"entry\": 1"));
    CHECK(has(json.out, "\"track\": 1"));
    CHECK(has(json.out, "\"seconds\": 1.000"));
    CHECK(has(run({"--json", "sound", "list", f.sound}).out, "\"name\": \"BOOM\""));

    const std::string out = (f.dir / "wav").generic_string();
    CHECK(run({"sound", "export", f.sound, "--out", out, "--dry-run"}).code == 0);
    CHECK_FALSE(fs::exists(f.dir / "wav"));
    const Run r = run({"sound", "export", f.sound, "--out", out});
    CHECK(r.code == 0);
    const formats::Bytes wav = read_file(f.dir / "wav" / "SOUND_002_BOOM.wav");
    CHECK(wav.size() == test::make_wav(2, 11025, 8, 50).size());
    CHECK(wav.size() > 12);
    CHECK(fs::exists(f.dir / "wav" / "SOUND_001_CLICK.wav"));
    CHECK(has(run({"--json", "sound", "export", f.sound, "--out", out}).out, "\"code\": \"output-exists\""));
    CHECK(run({"sound", "export", f.sound, "1", "--out", (f.dir / "one").generic_string()}).code == 0);
    CHECK(fs::exists(f.dir / "one" / "SOUND_001_CLICK.wav"));
    CHECK_FALSE(fs::exists(f.dir / "one" / "SOUND_002_BOOM.wav"));
    CHECK(has(run({"--json", "sound", "export", f.sound, "0", "--out", out}).out,
              "\"code\": \"bad-index\""));  // name list
    CHECK(has(run({"--json", "sound", "export", f.sound, "--out", (f.dir / "game").generic_string()}).out,
              "output-in-source-folder"));

    const Run t = run({"sound", "track", "117"});
    CHECK(t.code == 0);
    CHECK(has(t.out, "archive: STREAMHD.LBX"));
    CHECK(has(t.out, "entry: 17"));
    CHECK(has(run({"sound", "track", "2"}).out, "archive: STREAM.LBX"));
    CHECK(has(run({"--json", "sound", "track", "0"}).out, "\"code\": \"bad-index\""));
    CHECK(run({"sound", "track"}).code == 2);
}
