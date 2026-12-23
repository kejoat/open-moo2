// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of `openmoo2-tool video` on a synthetic Smacker clip (no game data).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../formats/smk_builder.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
namespace sk = openmoo2::tests::smk;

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

bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

// Writes a tiny made-up video clip.
std::string write_clip(const fs::path& path) {
    sk::FileSpec f;
    f.audio_rate[0] = sk::kAudioHeader8Mono;
    const std::uint32_t solid = sk::descriptor(3, 3, 5);  // four blocks of colour 5
    f.trees.type.leaves = {solid};
    sk::BitWriter v;
    f.trees.type.code(v, solid);
    const std::vector<std::uint8_t> pcm = {128, 130, 127, 127, 0};
    f.frames = {
        {.palette = {0, 0, 0, 63, 0, 0, 0xFF, 0xFD}, .audio = {sk::audio_chunk(false, pcm)}, .video = v.bytes()},
        {.video = v.bytes()}};
    const auto bytes = sk::build(f);
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path.generic_string();
}
}  // namespace

TEST_CASE("video tool: info, frame and export on a synthetic clip", "[cli][video]") {
    const fs::path dir = test::unique_root("video_tool");
    const std::string clip = write_clip(dir / "game" / "TESTCLIP.LBX");
    const std::string out = (dir / "out").generic_string();

    const Run info = run({"video", "info", clip});
    CHECK(info.code == 0);
    CHECK(has(info.out, "size: 8x8"));
    CHECK(has(info.out, "frames: 2"));
    const Run json = run({"--json", "video", "info", clip});
    CHECK(json.code == 0);
    CHECK(has(json.out, "\"palette_records\": 1"));

    const Run frame = run({"video", "frame", clip, "1", "--out", out});
    CHECK(frame.code == 0);
    CHECK(fs::exists(dir / "out" / "TESTCLIP_00001.png"));
    CHECK(run({"video", "frame", clip, "1", "--out", out}).code == 1);  // exists
    CHECK(run({"video", "frame", clip, "1", "--out", out, "--force"}).code == 0);
    const Run past = run({"video", "frame", clip, "9", "--out", out});
    CHECK(past.code == 1);
    CHECK(has(past.err, "frame 9 requested"));

    const Run exported = run({"video", "export", clip, "--out", out, "--audio", "--force"});
    CHECK(exported.code == 0);
    CHECK(fs::exists(dir / "out" / "TESTCLIP_00000.png"));
    CHECK(fs::exists(dir / "out" / "TESTCLIP_track0.wav"));
    CHECK(fs::file_size(dir / "out" / "TESTCLIP_track0.wav") == 44 + 5 + 1);  // odd data size: RIFF pad byte

    CHECK(run({"video", "info", (dir / "nothing.LBX").generic_string()}).code == 1);
    CHECK(run({"video", "export", clip, "--out", out, "--no-frames"}).code == 2);
}
