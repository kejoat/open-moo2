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

#include "openmoo2/app/app.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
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
    int opens = 0;
    [[nodiscard]] bool open(const audio::PcmFormat&) override {
        ++opens;
        return true;
    }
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

TEST_CASE("video data: every film of the start and of the endings plays its whole sound (#1676)", "[ui][video][data]") {
    const std::string dir = env_value("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set (data-gated test)");
    }
    content::DataFiles files(content::from_utf8(dir));
    REQUIRE(files.error().empty());
    // The sound of a clip as the decoder has it; empty = the clip is not in the data.
    const auto sound_of = [&dir](const std::string& clip) {
        std::vector<std::uint8_t> out;
        std::ifstream in(content::from_utf8(dir) / (clip + ".LBX"), std::ios::binary);
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto decoder = formats::SmkDecoder::open(bytes, clip);
        while (decoder && !decoder->done()) {
            const auto frame = decoder->decode_next();
            REQUIRE(frame.has_value());
            out.insert(out.end(), frame->audio[0].begin(), frame->audio[0].end());
        }
        return out;
    };
    using E = ui::EndingCase;
    for (const auto& steps :
         {ui::startup_steps(false), ui::startup_steps(true), ui::ending_steps(E::council_won_by_self),
          ui::ending_steps(E::antaran_homeworld), ui::ending_steps(E::no_human_left)}) {
        std::vector<std::uint8_t> wanted;
        int films = 0;
        for (const ui::VideoStep& step : steps) {
            const std::vector<std::uint8_t> sound = step.picture ? std::vector<std::uint8_t>{} : sound_of(step.clip);
            films += sound.empty() ? 0 : 1;
            wanted.insert(wanted.end(), sound.begin(), sound.end());
        }
        for (const ui::VideoPace pace :
             {ui::VideoPace{}, ui::VideoPace{.quick = true}, ui::VideoPace{.fade_speed = 0}}) {
            CAPTURE(steps.front().clip, steps.size(), pace.quick, pace.fade_speed);
            CountingSink sink;
            ui::VideoSequenceScreen screen(steps, app::make_video_loader(files, sink), ui::VideoFit::native, pace,
                                           app::make_logo_loader(files));
            int logos = 0;
            int sound_in_logo = 0;
            std::size_t last = 99;
            for (int t = 0; t < 60 * 300 && screen.tick().kind == ui::Transition::Kind::stay; ++t) {
                if (screen.logo_frame()) {
                    logos += last == screen.finished_clips() ? 0 : 1;
                    last = screen.finished_clips();
                    sound_in_logo += steps.front().picture ? static_cast<int>(sink.data.size()) : 0;
                }
            }
            CHECK(screen.finished_clips() >= static_cast<std::size_t>(films));
            CHECK(sink.opens == films);
            CHECK(sink.data.size() == wanted.size());
            CHECK(std::ranges::equal(sink.data, wanted));
            CHECK(sound_in_logo == 0);
            CHECK(logos == std::ranges::count_if(steps, [](const ui::VideoStep& s) { return s.picture.has_value(); }));
        }
    }
}
