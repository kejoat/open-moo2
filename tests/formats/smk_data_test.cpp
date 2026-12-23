// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated test: runs only when MOO2_LBX_DIR points to a folder with the player's own LBX files (no game data is part
// of the repository). Decodes every frame and all audio of every Smacker clip in the folder and compares the clip
// facts with the survey in docs/design/videos.md. MOO2_SMK_EXTRA_DIR adds a second folder (e.g. an install that has
// SIMTEX). When MOO2_SMK_REF_DIR holds `<NAME>.rgb` (rgb24 frames) and `<NAME>.u8` (u8 PCM) written once by FFmpeg
// for the same clip, the decoded frames and audio are compared byte for byte (a local, throw-away reference check).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <string>

#include "openmoo2/formats/smk.hpp"

using namespace openmoo2;
using namespace openmoo2::formats;
namespace fs = std::filesystem;

namespace {
// The value of an environment variable, empty when it is not set.
std::string env_value(const char* name) {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, name) == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

// The whole file and the upper case name without extension.
std::vector<std::uint8_t> read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string upper_stem(const fs::path& p) {
    std::string s = p.stem().string();
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

// What the reference says about one clip.
struct Expect {
    std::uint32_t width, height, frames, rate;
    bool stereo;
};
// docs/design/videos.md, section 1
const std::map<std::string, Expect> kClips = {
    {"INTRO", {480, 160, 1407, 11025, true}},    {"SIMTEX", {640, 480, 220, 11025, true}},
    {"AMEBAFIN", {288, 208, 176, 22050, false}}, {"ANATKFIN", {288, 208, 133, 11025, true}},
    {"ANWINFIN", {480, 160, 323, 11025, true}},  {"DIMTVFIN", {288, 208, 350, 11025, true}},
    {"GENWINFN", {480, 160, 483, 22050, false}}, {"LOSERFIN", {480, 160, 387, 11025, true}},
    {"ORIONFIN", {288, 208, 173, 11025, true}},  {"PLNTDFIN", {288, 208, 214, 11025, true}},
    {"WININFIN", {480, 160, 503, 22050, false}},
};
}  // namespace

TEST_CASE("smk: every frame and the audio of the player's clips decode (needs MOO2_LBX_DIR)", "[formats][smk][data]") {
    std::vector<fs::path> dirs;
    for (const char* name : {"MOO2_LBX_DIR", "MOO2_SMK_EXTRA_DIR"}) {
        if (const std::string v = env_value(name); !v.empty()) {
            dirs.emplace_back(v);
        }
    }
    if (dirs.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::string ref_dir = env_value("MOO2_SMK_REF_DIR");
    std::size_t clips = 0;
    std::uint64_t total_frames = 0;
    for (const fs::path& dir : dirs) {
        for (const auto& entry : fs::directory_iterator(dir)) {
            if (!entry.is_regular_file()) {
                continue;
            }
            const std::string name = upper_stem(entry.path());
            const auto it = kClips.find(name);
            if (it == kClips.end() || (entry.path().extension() != ".LBX" && entry.path().extension() != ".lbx")) {
                continue;
            }
            INFO(entry.path().string());
            const auto bytes = read_file(entry.path());
            auto d = SmkDecoder::open(bytes, name);
            REQUIRE(d.has_value());
            const Expect& want = it->second;
            const SmkInfo& info = d->info();
            CHECK(info.width == want.width);
            CHECK(info.height == want.height);
            CHECK(info.frames == want.frames);
            CHECK(info.frame_micros == 76920);
            REQUIRE(info.tracks[0].present);
            CHECK(info.tracks[0].compressed);
            CHECK(info.tracks[0].rate == want.rate);
            CHECK(info.tracks[0].stereo == want.stereo);
            for (std::size_t t = 1; t < kSmkTracks; ++t) {
                CHECK_FALSE(info.tracks[t].present);
            }

            std::vector<std::uint8_t> ref_rgb;
            std::vector<std::uint8_t> ref_pcm;
            if (!ref_dir.empty() && fs::exists(fs::path(ref_dir) / (name + ".rgb"))) {
                ref_rgb = read_file(fs::path(ref_dir) / (name + ".rgb"));
                ref_pcm = read_file(fs::path(ref_dir) / (name + ".u8"));
            }
            std::uint64_t audio_bytes = 0;
            std::uint64_t bad_pixels = 0;
            std::uint64_t bad_audio = 0;
            std::vector<std::uint8_t> rgb;
            while (!d->done()) {
                auto f = d->decode_next();
                if (!f.has_value()) {
                    FAIL(f.error().message);
                }
                audio_bytes += f->audio[0].size();
                if (!ref_rgb.empty()) {
                    const std::size_t frame_bytes = std::size_t{info.width} * info.height * 3;
                    const std::size_t base = frame_bytes * f->index;
                    REQUIRE(base + frame_bytes <= ref_rgb.size());
                    for (std::size_t i = 0; i < f->pixels.size(); ++i) {
                        const Rgb c = f->palette.colors[f->pixels[i]];
                        if (ref_rgb[base + 3 * i] != c.r || ref_rgb[base + 3 * i + 1] != c.g ||
                            ref_rgb[base + 3 * i + 2] != c.b) {
                            if (bad_pixels++ == 0) {
                                std::cout << "first bad: frame " << f->index << " px " << i << " idx "
                                          << int(f->pixels[i]) << " mine " << int(c.r) << "," << int(c.g) << ","
                                          << int(c.b) << " ref " << int(ref_rgb[base + 3 * i]) << ","
                                          << int(ref_rgb[base + 3 * i + 1]) << "," << int(ref_rgb[base + 3 * i + 2])
                                          << std::endl;
                            }
                        }
                    }
                    const std::uint64_t at = audio_bytes - f->audio[0].size();
                    for (std::size_t i = 0; i < f->audio[0].size(); ++i) {
                        if (at + i >= ref_pcm.size() || ref_pcm[at + i] != f->audio[0][i]) {
                            ++bad_audio;
                        }
                    }
                }
                ++total_frames;
            }
            // about one frame of samples per picture frame
            const double expected_audio =
                static_cast<double>(info.duration_micros()) / 1e6 * want.rate * (want.stereo ? 2 : 1);
            CHECK(static_cast<double>(audio_bytes) > expected_audio * 0.97);
            CHECK(static_cast<double>(audio_bytes) < expected_audio * 1.03);
            if (!ref_rgb.empty()) {
                CHECK(ref_rgb.size() == std::size_t{info.width} * info.height * 3 * info.frames);
                CHECK(bad_pixels == 0);
                CHECK(bad_audio == 0);
                CHECK(audio_bytes == ref_pcm.size());
            }
            std::cout << std::format("{}: {}x{}, {} frames, {} audio bytes, {} palette records{}\n", name, info.width,
                                     info.height, info.frames, audio_bytes, info.palette_records,
                                     ref_rgb.empty() ? "" : ", matches the reference")
                      << std::endl;
            ++clips;
        }
    }
    CHECK(clips >= 1);
    std::cout << std::format("smk data test: {} clips, {} frames\n", clips, total_frames) << std::endl;
}
