// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The volume setting for streaming sound (#161).
#include "openmoo2/audio/volume_sink.hpp"

#include <catch2/catch_test_macros.hpp>
#include <vector>

using namespace openmoo2;

namespace {
// A sink that records what it gets.
class Recorder final : public audio::AudioSink {
public:
    std::vector<std::uint8_t>* out;
    explicit Recorder(std::vector<std::uint8_t>& o) : out(&o) {}
    bool open(const audio::PcmFormat&) override { return true; }
    void queue(std::span<const std::uint8_t> s) override { out->insert(out->end(), s.begin(), s.end()); }
    std::size_t queued_bytes() const override { return 0; }
    bool is_clock() const noexcept override { return false; }
    void close() override {}
};
}  // namespace

TEST_CASE("volume: samples scale around the silence value", "[audio][settings]") {
    CHECK(audio::scale_sample_u8(200, 100) == 200);
    CHECK(audio::scale_sample_u8(200, 50) == 164);
    CHECK(audio::scale_sample_u8(56, 50) == 92);
    CHECK(audio::scale_sample_u8(0, 0) == 128);
    CHECK(audio::scale_sample_u8(255, 0) == 128);
    CHECK(audio::scale_sample_u8(255, 150) == 255);  // clamped to 100 %
}

TEST_CASE("volume sink: scales what is queued from now on", "[audio][settings]") {
    std::vector<std::uint8_t> out;
    audio::VolumeSink sink(std::make_unique<Recorder>(out));
    const std::vector<std::uint8_t> in{0, 128, 255};
    sink.queue(in);
    CHECK(out == in);
    sink.set_volume(0);
    out.clear();
    sink.queue(in);
    CHECK(out == std::vector<std::uint8_t>{128, 128, 128});
    sink.set_volume(-5);
    CHECK(sink.volume() == 0);
    sink.set_volume(500);
    CHECK(sink.volume() == 100);
}
