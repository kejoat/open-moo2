// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated test (owner's PC only): runs when MOO2_LBX_DIR points to a folder with the player's own clips. Plays the
// first frames of every clip found through VideoPlayer on the screen clock and compares each shown picture and palette
// with the decoder's direct output; checks the sound the player queued against the decoder's audio. No game data is
// part of the repository.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "openmoo2/formats/smk.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/video.hpp"

using namespace openmoo2;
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

// An audio sink that only collects what is written.
class CountingSink final : public audio::AudioSink {
public:
    std::vector<std::uint8_t> data;
    [[nodiscard]] bool open(const audio::PcmFormat&) override { return true; }
    void queue(std::span<const std::uint8_t> s) override { data.insert(data.end(), s.begin(), s.end()); }
    [[nodiscard]] std::size_t queued_bytes() const override { return 0; }
    [[nodiscard]] bool is_clock() const noexcept override { return false; }
    void close() override {}
};

}  // namespace

TEST_CASE("video data: the player shows what the decoder decodes", "[ui][video][data]") {
    const std::string dir = env_value("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set (data-gated test)");
    }
    int clips = 0;
    for (const char* name : {"INTRO", "SIMTEX", "AMEBAFIN", "ANWINFIN", "GENWINFN", "LOSERFIN", "WININFIN"}) {
        const fs::path path = fs::path{dir} / (std::string{name} + ".LBX");
        std::error_code ec;
        if (!fs::is_regular_file(path, ec)) {
            continue;
        }
        ++clips;
        std::ifstream in(path, std::ios::binary);
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto ref = formats::SmkDecoder::open(bytes, name);
        REQUIRE(ref.has_value());
        CountingSink sink;
        auto player = ui::VideoPlayer::open(bytes, name, sink);
        REQUIRE(player.has_value());
        ui::VideoPlayer& p = **player;
        const std::uint32_t frame_micros = ref->info().frame_micros;
        const std::uint32_t count = std::min<std::uint32_t>(ref->info().frames, 60);
        std::vector<std::uint8_t> audio;
        for (std::uint32_t i = 0; i < count; ++i) {
            auto f = ref->decode_next();
            REQUIRE(f.has_value());
            audio.insert(audio.end(), f->audio[0].begin(), f->audio[0].end());
            // Time of frame i exactly: the player must show frame i now.
            const std::uint64_t target = std::uint64_t{i} * frame_micros;
            p.advance(target - p.clock_micros());
            REQUIRE(p.frame_index() == i);
            REQUIRE(p.picture().size() == f->pixels.size());
            CHECK(std::equal(p.picture().begin(), p.picture().end(), f->pixels.begin()));
            CHECK(p.palette() == f->palette);
        }
        // The player decodes ahead: its sound starts with everything of the frames shown.
        REQUIRE(sink.data.size() >= audio.size());
        CHECK(std::equal(audio.begin(), audio.end(), sink.data.begin()));
        // Draw into the screen in both placements: no crash, picture inside the destination.
        for (const ui::VideoFit fit : {ui::VideoFit::native, ui::VideoFit::letterbox}) {
            const render::Rect r = ui::video_destination(p.size(), fit);
            CHECK(r.x >= 0);
            CHECK(r.y >= 0);
            CHECK(r.x + r.w <= 640);
            CHECK(r.y + r.h <= 480);
        }
        std::cerr << "video data: " << name << " " << p.size().w << "x" << p.size().h << ", " << count
                  << " frames compared\n";
    }
    if (clips == 0) {
        SKIP("no clip found in MOO2_LBX_DIR");
    }
}
