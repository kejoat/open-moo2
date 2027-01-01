// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Video playback tests with synthetic clips (tests/formats/smk_builder.hpp); no game data, no device, no window.
#include "openmoo2/ui/video.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../formats/smk_builder.hpp"
#include "click_parts.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/ui/event_clip_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_chain.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
namespace sk = openmoo2::tests::smk;

namespace {

using Bytes = std::vector<std::uint8_t>;
constexpr std::uint64_t kFrame = 76920;  // microseconds, 13 frames per second

// Records what the player does with the sink; acts as a device clock when `clock` is set (the test "plays" bytes).
class FakeSink final : public audio::AudioSink {
public:
    bool open_ok = true;
    bool clock = false;
    bool clock_when_open = false;  // from the next open on
    int opens = 0;
    int closes = 0;
    audio::PcmFormat format{};
    std::uint64_t queued_total = 0;
    std::uint64_t played = 0;

    [[nodiscard]] bool open(const audio::PcmFormat& f) override {
        ++opens;
        format = f;
        clock = clock || clock_when_open;
        return open_ok;
    }
    void queue(std::span<const std::uint8_t> s) override { queued_total += s.size(); }
    [[nodiscard]] std::size_t queued_bytes() const override {
        return static_cast<std::size_t>(queued_total - std::min(played, queued_total));
    }
    [[nodiscard]] bool is_clock() const noexcept override { return clock; }
    void close() override { ++closes; }
};

// 8x8 clip of `frames` frames; frame k is filled with colour k % 3 (palette: black, red, green). With `audio`, track 0
// is 11025 Hz mono and every frame carries `audio_bytes` samples.
Bytes make_clip(std::uint32_t frames, bool audio = false, std::size_t audio_bytes = 848) {
    sk::FileSpec f;
    const std::uint32_t c0 = sk::descriptor(3, 3, 0);
    const std::uint32_t c1 = sk::descriptor(3, 3, 1);
    const std::uint32_t c2 = sk::descriptor(3, 3, 2);
    f.trees.type.leaves = {c0, c1, c2};
    f.frames.resize(frames);
    for (std::uint32_t k = 0; k < frames; ++k) {
        sk::BitWriter v;
        f.trees.type.code(v, k % 3 == 0 ? c0 : k % 3 == 1 ? c1 : c2);
        f.frames[k].video = v.bytes();
        if (audio) {
            Bytes samples(audio_bytes);
            for (std::size_t i = 0; i < samples.size(); ++i) {
                samples[i] = static_cast<std::uint8_t>(100 + (i + k) % 20);
            }
            f.frames[k].audio = {sk::audio_chunk(false, samples)};
        }
    }
    f.frames[0].palette = {0, 0, 0, 63, 0, 0, 0, 63, 0, 0xFF, 0xFC};
    if (audio) {
        f.audio_rate[0] = sk::kAudioHeader8Mono;
    }
    return sk::build(f);
}

// Opens a player on a made-up clip.
std::unique_ptr<ui::VideoPlayer> open_clip(const Bytes& b, audio::AudioSink& sink, const char* name = "clip") {
    auto p = ui::VideoPlayer::open(b, name, sink);
    if (!p) {
        UNSCOPED_INFO(p.error());
    }
    REQUIRE(p.has_value());
    return std::move(*p);
}

// Input events for the screen under test.
ui::InputEvent key() {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::space;
    return e;
}

}  // namespace

TEST_CASE("video: placement on the 640x480 screen", "[ui][video]") {
    using ui::VideoFit;
    CHECK(ui::video_destination({480, 160}, VideoFit::native) == render::Rect{80, 160, 480, 160});
    CHECK(ui::video_destination({288, 208}, VideoFit::native) == render::Rect{176, 136, 288, 208});
    CHECK(ui::video_destination({640, 480}, VideoFit::native) == render::Rect{0, 0, 640, 480});
    CHECK(ui::video_destination({480, 160}, VideoFit::letterbox) == render::Rect{0, 133, 640, 213});
    CHECK(ui::video_destination({288, 208}, VideoFit::letterbox) == render::Rect{0, 9, 640, 462});
    CHECK(ui::video_destination({640, 480}, VideoFit::letterbox) == render::Rect{0, 0, 640, 480});
    // A clip larger than the screen is scaled down in both modes; a tall one is height-limited.
    CHECK(ui::video_destination({1280, 960}, VideoFit::native) == render::Rect{0, 0, 640, 480});
    CHECK(ui::video_destination({100, 480}, VideoFit::letterbox) == render::Rect{270, 0, 100, 480});
    CHECK(ui::video_destination({0, 0}, VideoFit::native) == render::Rect{0, 0, 0, 0});
}

TEST_CASE("video: silent playback follows the given time and ends after the last frame", "[ui][video]") {
    audio::NullSink sink;
    const Bytes clip = make_clip(10);
    auto p = open_clip(clip, sink);
    CHECK(p->size() == render::Size{8, 8});
    CHECK_FALSE(p->has_picture());
    CHECK_FALSE(p->has_sound());

    p->advance(1000);  // the first frame is due at time 0
    REQUIRE(p->has_picture());
    CHECK(p->frame_index() == 0);
    CHECK(p->picture().size() == 64);
    CHECK(p->picture()[0] == 0);
    CHECK(p->palette().colors[1] == formats::Rgb{255, 0, 0});  // 6-bit 63 widened by the decoder

    p->advance(kFrame);  // 77.9 ms: frame 1
    CHECK(p->frame_index() == 1);
    CHECK(p->picture()[0] == 1);
    p->advance(kFrame);
    CHECK(p->frame_index() == 2);
    CHECK(p->picture()[63] == 2);
    p->advance(2 * kFrame - 1000);  // 4 frames after the start
    CHECK(p->frame_index() == 4);
    CHECK_FALSE(p->finished());
    p->advance(5 * kFrame);  // 9 frames in: the last frame (9) is shown
    CHECK(p->frame_index() == 9);
    CHECK_FALSE(p->finished());
    p->advance(kFrame);  // the last frame has been shown for its full time
    CHECK(p->finished());
    CHECK(p->error().empty());
    CHECK(p->frame_index() == 9);
}

TEST_CASE("video: a late advance skips frames but shows the one that is due", "[ui][video]") {
    audio::NullSink sink;
    auto p = open_clip(make_clip(30), sink);
    p->advance(0);
    p->advance(12 * kFrame + 5);
    CHECK(p->frame_index() == 12);
    CHECK(p->picture()[0] == 0);  // 12 % 3
}

TEST_CASE("video: sound goes to the sink ahead of the picture and closes with the player", "[ui][video]") {
    FakeSink sink;
    {
        auto p = open_clip(make_clip(20, true), sink);
        CHECK(sink.opens == 1);
        CHECK(sink.format == audio::PcmFormat{11025, 1});
        CHECK(p->has_sound());
        CHECK(sink.queued_total == 7 * 848);  // frame 0 and a lead of six frames
        p->advance(kFrame);                   // screen clock (the sink is no clock): frame 1 due, lead moves on
        CHECK(sink.queued_total == 8 * 848);
        CHECK(sink.closes == 0);
    }
    CHECK(sink.closes == 1);
}

TEST_CASE("video: a sink that is a device clock drives the timing", "[ui][video]") {
    FakeSink sink;
    sink.clock = true;
    auto p = open_clip(make_clip(20, true), sink);
    sink.played = 11025 / 2;              // half a second of sound has been played
    p->advance(900'000);                  // the screen time is ignored while the sound runs
    CHECK(p->clock_micros() == 499'954);  // 5512 bytes at 11025 bytes per second
    CHECK(p->frame_index() == 6);         // 500000 / 76920
    sink.played = 11025 * 3 / 4;
    p->advance(0);
    CHECK(p->frame_index() == 9);
    // The sound never runs backwards.
    sink.played = 1000;
    p->advance(0);
    CHECK(p->frame_index() == 9);
}

TEST_CASE("video: a clip plays on when the sound is unavailable or has run out", "[ui][video]") {
    FakeSink sink;
    sink.open_ok = false;
    auto p = open_clip(make_clip(8, true), sink);
    CHECK_FALSE(p->has_sound());
    CHECK(sink.queued_total == 0);
    p->advance(2 * kFrame + 10);
    CHECK(p->frame_index() == 2);
    p.reset();
    CHECK(sink.closes == 0);  // never opened, nothing to close

    FakeSink dead;
    dead.clock = true;  // is a clock, but everything queued has been played
    auto q = open_clip(make_clip(8, true), dead);
    dead.played = dead.queued_total;
    q->advance(3 * kFrame + 10);  // no unplayed sound: the time given is used
    CHECK(q->frame_index() == 3);
}

TEST_CASE("video: a device that comes during a film brings its sound from there on (#1913)", "[ui][video]") {
    constexpr std::size_t kBytes = 848;      // of a frame
    for (const bool lost : {false, true}) {  // none at the start, or one that went with its server
        CAPTURE(lost);
        FakeSink sink;
        sink.open_ok = lost;
        sink.clock = lost;
        const Bytes clip = make_clip(60, true, kBytes);
        auto p = open_clip(clip, sink);
        for (int n = 0; n < 10; ++n) {
            sink.played += lost ? kBytes : 0;
            p->advance(kFrame);
        }
        sink.clock = false;
        sink.queued_total = sink.played = 0;
        const std::uint32_t shown = p->frame_index();
        const std::uint64_t time = p->clock_micros();
        CHECK(shown >= 9);
        sink.open_ok = sink.clock_when_open = true;
        p->sound_device_came();
        CHECK(p->has_sound());
        CHECK(p->frame_index() == shown);
        // What is queued begins at the time of the picture and goes as far as is decoded: six frames ahead.
        CHECK(sink.queued_total > 5 * kBytes);
        CHECK(sink.queued_total < 8 * kBytes);
        const int opened = sink.opens;
        p->sound_device_came();  // another one: nothing to do
        CHECK(sink.opens == opened);
        // The picture follows the sound from there, without a jump.
        p->advance(1000);
        CHECK(p->clock_micros() >= time);
        CHECK(p->clock_micros() < time + kFrame);
        sink.played += 5 * kBytes;
        p->advance(1000);
        CHECK(p->frame_index() >= shown + 4);
        CHECK(p->frame_index() <= shown + 6);
    }
}

TEST_CASE("video: a device clock that stops advancing does not hold the clip forever", "[ui][video]") {
    FakeSink sink;
    sink.clock = true;  // never consumes: played stays 0 while bytes stay queued (dummy driver, paused device)
    auto p = open_clip(make_clip(20, true), sink);
    std::uint64_t t = 0;
    while (!p->finished() && t < 10'000'000) {
        p->advance(16'666);
        t += 16'666;
    }
    CHECK(p->finished());
    CHECK(t < 20 * kFrame + 2'000'000 + 100'000);  // by frame count after the stall, never later than the overrun cap
    CHECK(p->frame_index() == 19);
}

TEST_CASE("video: errors name the clip", "[ui][video]") {
    audio::NullSink sink;
    auto bad = ui::VideoPlayer::open(Bytes{1, 2, 3}, "BROKEN", sink);
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().find("BROKEN") != std::string::npos);
    Bytes cut = make_clip(4);
    cut.resize(cut.size() - 3);
    auto truncated = ui::VideoPlayer::open(cut, "CUT", sink);
    if (truncated) {  // the cut can fall into the last frame: then playback must stop with an error, not crash
        auto& p = *truncated;
        for (int i = 0; i < 20 && !p->finished(); ++i) {
            p->advance(kFrame);
        }
        CHECK(p->finished());
    } else {
        CHECK(truncated.error().find("CUT") != std::string::npos);
    }
}

namespace {
// A loader that serves the given clips and notes what was opened.
ui::VideoLoader loader_for(std::vector<std::pair<std::string, Bytes>> clips, audio::AudioSink& sink,
                           std::vector<std::string>* opened = nullptr) {
    return [clips = std::move(clips), &sink, opened](
               std::string_view name, bool waits) -> Expected<std::unique_ptr<ui::VideoPlayer>, std::string> {
        if (opened != nullptr) {
            opened->emplace_back(name);
        }
        for (const auto& [n, bytes] : clips) {
            if (n == name) {
                return ui::VideoPlayer::open(bytes, n, sink, waits);
            }
        }
        return Unexpected<std::string>{"not found: " + std::string{name}};
    };
}
}  // namespace

TEST_CASE("video sequence: plays every clip, skips missing ones, pops at the end", "[ui][video]") {
    audio::NullSink sink;
    std::vector<std::string> opened;
    ui::VideoSequenceScreen screen({{.clip = "A", .optional = true}, {.clip = "B"}, {.clip = "GONE"}, {.clip = "C"}},
                                   loader_for({{"B", make_clip(3)}, {"C", make_clip(2)}}, sink, &opened),
                                   ui::VideoFit::native);
    REQUIRE(screen.current() != nullptr);
    CHECK(screen.current()->name() == "B");
    CHECK(screen.click_sound({320, 240}) ==
          ui::ClickSound::none);  // neither a click nor Enter sounds over a film (#1827)
    int ticks = 0;
    bool popped = false;
    for (; ticks < 1000 && !popped; ++ticks) {
        popped = screen.tick().kind == ui::Transition::Kind::pop;
    }
    CHECK(popped);
    CHECK(screen.finished_clips() == 2);
    CHECK(opened == std::vector<std::string>{"A", "B", "GONE", "C"});
    // 3 frames + 2 frames at 13 per second on the 60 Hz screen clock: about 23 ticks
    CHECK(ticks > 20);
    CHECK(ticks < 30);
    CHECK(screen.handle(key()).kind == ui::Transition::Kind::pop);  // nothing left: any input closes it
}

TEST_CASE("video sequence: a key or click ends only the current clip", "[ui][video]") {
    audio::NullSink sink;
    ui::VideoSequenceScreen screen({{.clip = "B"}, {.clip = "C"}},
                                   loader_for({{"B", make_clip(30)}, {"C", make_clip(30)}}, sink),
                                   ui::VideoFit::native);
    REQUIRE(screen.current() != nullptr);
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    CHECK(screen.handle(move).kind == ui::Transition::Kind::stay);  // moving the mouse does not skip
    CHECK(screen.current()->name() == "B");
    CHECK(screen.handle(key()).kind == ui::Transition::Kind::stay);
    REQUIRE(screen.current() != nullptr);
    CHECK(screen.current()->name() == "C");
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::middle;
    CHECK(screen.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(screen.current()->name() == "C");
    click.button = ui::MouseButton::right;  // either button skips, as the original (#235)
    CHECK(screen.handle(click).kind == ui::Transition::Kind::pop);
    CHECK(screen.finished_clips() == 2);
}

TEST_CASE("films of a campaign: the second click of a double click does not skip them (#2864)", "[ui][video]") {
    audio::NullSink sink;
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    ui::VideoSequenceScreen large({{.clip = "B"}}, loader_for({{"B", make_clip(300)}}, sink), ui::VideoFit::native);
    ui::EventClipScreen small(nullptr, open_clip(make_clip(300), sink));
    large.rest_clicks(20);
    small.rest_clicks(20);
    for (int n = 0; n < 20; ++n) {
        CHECK(large.handle(click).kind == ui::Transition::Kind::stay);
        CHECK(small.handle(click).kind == ui::Transition::Kind::stay);
        REQUIRE(large.current() != nullptr);
        (void)large.tick();
        (void)small.tick();
    }
    CHECK(large.handle(click).kind == ui::Transition::Kind::pop);
    CHECK(small.handle(click).kind == ui::Transition::Kind::pop);
    small.rest_clicks(20);
    CHECK(small.handle(key()).kind == ui::Transition::Kind::pop);  // a key counts at once
}

TEST_CASE("the film of an event: a key or either button ends it, without the sound of a click", "[ui][video]") {
    audio::NullSink sink;
    ui::EventClipScreen screen(nullptr, open_clip(make_clip(30), sink));
    ui::InputEvent click;
    for (const auto type : {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_up}) {
        click.type = type;
        CHECK(screen.handle(click).kind == ui::Transition::Kind::stay);
    }
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::middle;
    CHECK(screen.handle(click).kind == ui::Transition::Kind::stay);
    for (const auto button : {ui::MouseButton::left, ui::MouseButton::right}) {
        click.button = button;
        CHECK(screen.handle(click).kind == ui::Transition::Kind::pop);
    }
    CHECK(screen.handle(key()).kind == ui::Transition::Kind::pop);
    CHECK(screen.click_sound({320, 240}) == ui::ClickSound::none);
}

TEST_CASE("video sequence: skip_rest ends everything", "[ui][video]") {
    audio::NullSink sink;
    ui::VideoSequenceScreen screen({{.clip = "B", .skip_rest = true}, {.clip = "C"}},
                                   loader_for({{"B", make_clip(30)}, {"C", make_clip(30)}}, sink),
                                   ui::VideoFit::native);
    CHECK(screen.handle(key()).kind == ui::Transition::Kind::pop);
    CHECK(screen.current() == nullptr);
}

TEST_CASE("video sequence: nothing playable pops at once", "[ui][video]") {
    audio::NullSink sink;
    ui::VideoSequenceScreen screen({{.clip = "X", .optional = true}}, loader_for({}, sink), ui::VideoFit::native);
    CHECK(screen.current() == nullptr);
    CHECK(screen.tick().kind == ui::Transition::Kind::pop);
}

TEST_CASE("video sequence: drawing centres the picture and sets the palette", "[ui][video]") {
    audio::NullSink sink;
    ui::VideoSequenceScreen screen({{.clip = "B"}}, loader_for({{"B", make_clip(30)}}, sink), ui::VideoFit::native);
    ui::Surface surface;
    surface.fill(77);
    (void)screen.tick();  // frame 0: colour 0 (black)
    screen.draw(surface);
    CHECK(surface.pixels().at({0, 0}) == 0);  // cleared to black
    CHECK(surface.pixels().at({320, 240}) == 0);
    for (int i = 0; i < 5; ++i) {
        (void)screen.tick();  // 5 ticks of 1/60 s: 83 ms, frame 1 (red) is due
    }
    screen.draw(surface);
    CHECK(surface.pixels().at({316, 236}) == 1);
    CHECK(surface.pixels().at({323, 243}) == 1);
    CHECK(surface.pixels().at({315, 240}) == 0);  // outside the 8x8 picture
    CHECK(surface.pixels().at({324, 240}) == 0);
    CHECK(surface.palette()[1] == formats::Vga6{63, 0, 0});
}

TEST_CASE("video sequence: the bars are black even when palette entry 0 is a key colour", "[ui][video]") {
    sk::FileSpec f;
    const std::uint32_t c1 = sk::descriptor(3, 3, 1);
    f.trees.type.leaves = {c1};
    f.frames.resize(3);
    for (auto& fr : f.frames) {
        sk::BitWriter v;
        f.trees.type.code(v, c1);
        fr.video = v.bytes();
    }
    // entry 0 magenta, entry 1 red, entry 2 black
    f.frames[0].palette = {63, 0, 63, 63, 0, 0, 0, 0, 0, 0xFF, 0xFC};
    audio::NullSink sink;
    ui::VideoSequenceScreen screen({{.clip = "K"}}, loader_for({{"K", sk::build(f)}}, sink), ui::VideoFit::native);
    ui::Surface surface;
    (void)screen.tick();
    screen.draw(surface);
    const std::uint8_t bar = surface.pixels().at({0, 0});
    CHECK(surface.palette()[bar] == formats::Vga6{0, 0, 0});
    CHECK(surface.pixels().at({320, 240}) == 1);
}

TEST_CASE("video sequence: letterbox scales the picture up with nearest neighbour", "[ui][video]") {
    audio::NullSink sink;
    ui::VideoSequenceScreen screen({{.clip = "B"}}, loader_for({{"B", make_clip(30)}}, sink), ui::VideoFit::letterbox);
    ui::Surface surface;
    for (int i = 0; i < 5; ++i) {
        (void)screen.tick();
    }
    screen.draw(surface);  // an 8x8 clip fills the 480x480 centre, x 80..559
    CHECK(surface.pixels().at({80, 0}) == 1);
    CHECK(surface.pixels().at({559, 479}) == 1);
    CHECK(surface.pixels().at({79, 100}) == 0);
    CHECK(surface.pixels().at({560, 100}) == 0);
}

TEST_CASE("video sequence: a film for the whole window, black before the first picture and after the last",
          "[ui][video]") {
    audio::NullSink sink;
    const auto clips = loader_for({{"B", make_clip(30)}, {"C", make_clip(30)}}, sink);
    ui::VideoSequenceScreen original({{.clip = "B"}}, clips, ui::VideoFit::native);
    (void)original.tick();
    CHECK_FALSE(original.film().has_value());

    ui::VideoSequenceScreen screen({{.clip = "B"}, {.clip = "C"}}, clips, ui::VideoFit::letterbox);
    REQUIRE(screen.film().has_value());
    CHECK(screen.film()->pixels.empty());
    for (int i = 0; i < 5; ++i) {
        (void)screen.tick();
    }
    const auto red = screen.film();
    REQUIRE(red.has_value());
    CHECK(red->size == render::Size{8, 8});
    REQUIRE(red->pixels.size() == 64);
    CHECK(red->pixels[0] == 1);
    REQUIRE(red->palette != nullptr);
    CHECK(red->palette->colors[1] == formats::Rgb{255, 0, 0});

    // The next clip: black until its first picture, which has another number although it is the same frame.
    const std::uint64_t number = red->number;
    CHECK(screen.handle(key()).kind == ui::Transition::Kind::stay);
    CHECK(screen.film()->pixels.empty());
    for (int i = 0; i < 5; ++i) {
        (void)screen.tick();
    }
    CHECK(screen.film()->pixels.size() == 64);
    CHECK(screen.film()->number != number);

    // Skipped: some ticks of black, in which a second key does not reach the next screen, then the screen closes.
    CHECK(screen.handle(key()).kind == ui::Transition::Kind::stay);
    for (int i = 1; i < ui::VideoSequenceScreen::kBlackTicks; ++i) {
        CAPTURE(i);
        CHECK(screen.tick().kind == ui::Transition::Kind::stay);
        REQUIRE(screen.film().has_value());
        CHECK(screen.film()->pixels.empty());
        CHECK(screen.handle(key()).kind == ui::Transition::Kind::stay);
    }
    CHECK(screen.tick().kind == ui::Transition::Kind::pop);

    // Played to its end: the same. Nothing to play: no black.
    ui::VideoSequenceScreen whole({{.clip = "B"}}, loader_for({{"B", make_clip(2)}}, sink), ui::VideoFit::letterbox);
    int black = 0;
    int ticks = 0;
    while (whole.tick().kind == ui::Transition::Kind::stay && ++ticks < 100) {
        black += whole.film()->pixels.empty() ? 1 : 0;
    }
    CHECK(black == ui::VideoSequenceScreen::kBlackTicks);
    ui::VideoSequenceScreen none({{.clip = "X"}}, loader_for({}, sink), ui::VideoFit::letterbox);
    CHECK(none.tick().kind == ui::Transition::Kind::pop);
}

TEST_CASE("video sequence: the screen stack and a chain hand the film on", "[ui][video]") {
    audio::NullSink sink;
    std::vector<ui::ScreenChain::Stage> stages;
    stages.emplace_back([&sink]() -> std::unique_ptr<ui::Screen> {
        return std::make_unique<ui::VideoSequenceScreen>(std::vector<ui::VideoStep>{{.clip = "B"}},
                                                         loader_for({{"B", make_clip(30)}}, sink),
                                                         ui::VideoFit::letterbox);
    });
    ui::ScreenStack stack;
    CHECK_FALSE(stack.film().has_value());
    stack.push(std::make_unique<ui::ScreenChain>(std::move(stages)));
    stack.tick();
    REQUIRE(stack.film().has_value());
    CHECK(stack.film()->pixels.size() == 64);
}

TEST_CASE("video sequence: a film with fades comes up out of black, stands meanwhile and goes to black (#1676)",
          "[ui][video]") {
    audio::NullSink sink;
    const std::vector<ui::VideoStep> steps{{.clip = "A"}, {.clip = "B", .fade = ui::VideoFade::quick}};
    const auto loader = loader_for({{"A", make_clip(2)}, {"B", make_clip(30)}}, sink);
    // The brightness and the shown frame of every tick until the screen closes; `skip_at`: a key then.
    struct Seen {
        std::vector<int> levels;
        std::vector<std::uint32_t> frames;
    };
    const auto run = [&](ui::VideoPace pace, int skip_at) {
        ui::VideoSequenceScreen screen(steps, loader, ui::VideoFit::native, pace);
        Seen out;
        for (int t = 0; t < 2000; ++t) {
            const bool over = t == skip_at ? screen.handle(key()).kind == ui::Transition::Kind::pop
                                           : screen.tick().kind == ui::Transition::Kind::pop;
            if (over) {
                break;
            }
            out.levels.push_back(screen.brightness());
            out.frames.push_back(screen.current() != nullptr ? screen.current()->frame_index() : 0U);
        }
        return out;
    };
    const Seen whole = run({}, -1);
    // Film A has no fade of its own, but goes to black for the next one; then B up and down again.
    std::vector<int> turns;
    for (const int level : whole.levels) {
        if (turns.empty() || turns.back() != level) {
            turns.push_back(level);
        }
    }
    std::vector<int> wanted{100};
    const auto down = [&wanted] {
        for (int l = 90; l >= 0; l -= 10) {
            wanted.push_back(l);
        }
    };
    down();
    for (int l = 10; l <= 100; l += 10) {
        wanted.push_back(l);
    }
    down();
    CHECK(turns == wanted);
    // While it comes up B stands at its first picture.
    auto at = static_cast<std::size_t>(std::ranges::find(whole.levels, 10) - whole.levels.begin());  // A's way down
    at = static_cast<std::size_t>(
        std::find(whole.levels.begin() + static_cast<std::ptrdiff_t>(at), whole.levels.end(), 0) -
        whole.levels.begin());
    int stands = 0;
    for (; at < whole.levels.size() && whole.levels[at] < 100; ++at) {
        stands += whole.levels[at] > 0 ? 1 : 0;
        CHECK((whole.levels[at] == 0 || whole.frames[at] == 0));
    }
    CHECK(stands >= 15);  // nine steps
    // Without fades nothing is ever darker, and the sequence is shorter.
    const Seen plain = run({.fade_speed = 0}, -1);
    CHECK(std::ranges::all_of(plain.levels, [](int l) { return l == 100; }));
    CHECK(plain.levels.size() < whole.levels.size());
    // A key in the middle of B: the original goes to black first, the Remake ends at once.
    const int in_b = static_cast<int>(whole.levels.size()) / 2;
    const Seen classic = run({}, in_b);
    CHECK(classic.levels.back() == 0);
    CHECK(classic.levels.size() > static_cast<std::size_t>(in_b) + 10);
    CHECK(run({.quick = true}, in_b).levels.size() == static_cast<std::size_t>(in_b));
}

TEST_CASE("video sequence: a film with fades has its whole sound, from its first picture on (#1676)", "[ui][video]") {
    constexpr std::uint32_t kFrames = 30;
    constexpr std::size_t kBytes = 848;
    const Bytes clip = make_clip(kFrames, true, kBytes);
    for (const auto fade : {ui::VideoFade::none, ui::VideoFade::quick, ui::VideoFade::slow, ui::VideoFade::out}) {
        for (const ui::VideoPace pace :
             {ui::VideoPace{}, ui::VideoPace{.quick = true}, ui::VideoPace{.fade_speed = 0}}) {
            for (const bool clock : {false, true}) {
                CAPTURE(static_cast<int>(fade), pace.quick, pace.fade_speed, clock);
                FakeSink sink;
                sink.clock = clock;
                ui::VideoSequenceScreen screen({{.clip = "B", .fade = fade}}, loader_for({{"B", clip}}, sink),
                                               ui::VideoFit::native, pace);
                const bool rises =
                    pace.fade_speed != 0 && (fade == ui::VideoFade::quick || fade == ui::VideoFade::slow);
                CHECK(sink.opens == (rises ? 0 : 1));
                int before = 0;  // ticks until the film moves
                while (rises && screen.brightness() < 100) {
                    REQUIRE(screen.tick().kind == ui::Transition::Kind::stay);
                    CHECK(sink.queued_total == 0);
                    ++before;
                }
                CHECK((before > 10) == rises);
                int ticks = 0;
                while (screen.tick().kind == ui::Transition::Kind::stay && ++ticks < 2000) {
                    if (clock) {  // the device plays what it has, 11025 samples a second
                        sink.played = std::min(sink.queued_total, sink.played + 184);
                    }
                }
                CHECK(ticks < 2000);
                CHECK(sink.opens == 1);  // once, and nothing is lost: also the frame that stood there meanwhile
                CHECK(sink.queued_total == std::uint64_t{kFrames} * kBytes);
                CHECK(sink.closes == 1);
            }
        }
    }
    // Ended while it comes up it was never heard; without a device the picture goes on all the same.
    FakeSink sink;
    {
        ui::VideoSequenceScreen screen({{.clip = "B", .fade = ui::VideoFade::quick}}, loader_for({{"B", clip}}, sink),
                                       ui::VideoFit::native, {.quick = true});
        CHECK(screen.handle(key()).kind == ui::Transition::Kind::pop);
    }
    CHECK(sink.opens == 0);
    sink.open_ok = false;
    ui::VideoSequenceScreen mute({{.clip = "B", .fade = ui::VideoFade::quick}}, loader_for({{"B", clip}}, sink),
                                 ui::VideoFit::native);
    int ticks = 0;
    while (mute.tick().kind == ui::Transition::Kind::stay && ++ticks < 2000) {
    }
    CHECK(ticks > 130);
    CHECK(ticks < 2000);
    CHECK(sink.queued_total == 0);
}

TEST_CASE("video sequence: the logos before the intro (#1675)", "[ui][video]") {
    audio::NullSink sink;
    const auto dot = [](std::uint8_t colour) {
        auto s = std::make_shared<render::Sprite>();
        s->size = ui::kScreenSize;
        s->coding = render::Sprite::Coding::raw;
        s->bytes.assign(std::size_t{640} * 480, colour);
        return std::shared_ptr<const render::Sprite>{std::move(s)};
    };
    const ui::LogoLoader logos = [&](std::string_view, std::size_t entry) -> Expected<ui::LogoPicture, std::string> {
        ui::LogoPicture out;
        out.palette[7] = {63, 63, 63};
        out.frames.assign(entry == 0 ? 1 : 64, dot(7));
        return out;
    };
    const auto loader = loader_for({{"INTRO", make_clip(30)}}, sink);
    const auto play = [&](ui::VideoPace pace, std::size_t skip_in_logo) {
        ui::VideoSequenceScreen screen(ui::startup_steps(false), loader, ui::VideoFit::native, pace, logos);
        std::array<int, 3> ticks{};
        std::size_t last_frame = 0;
        for (int t = 0; t < 3000; ++t) {
            const std::size_t part = std::min<std::size_t>(screen.finished_clips(), 2);
            const bool skip = part == skip_in_logo && ticks[part] == 60;
            const bool over = (skip ? screen.handle(key()) : screen.tick()).kind == ui::Transition::Kind::pop;
            ++ticks[part];
            last_frame = std::max(last_frame, screen.logo_frame().value_or(0));
            if (over) {
                break;
            }
        }
        return std::pair{ticks, last_frame};
    };
    const auto [ticks, last] = play({}, 9);
    CHECK(last == 63);  // every frame of the second one
    // 100 steps up, 15 frame times, 10 steps down; at once, 63 + 5 frame times, 10 steps down. In the running original
    // (18.2 ticks a second): 51 of them for 98 steps up, 16, 5, then 68 until the next way down.
    CHECK(std::abs(ticks[0] - (171 + 49 + 17)) <= 6);
    CHECK(std::abs(ticks[1] - (224 + 17)) <= 6);
    CHECK(ticks[2] > 100);  // the film
    // A key in either logo ends everything, the intro too: in the Remake at once, in Classic by way of black.
    for (const std::size_t logo : {0U, 1U}) {
        CAPTURE(logo);
        const auto remake = play({.quick = true}, logo).first;
        CHECK(remake[logo] == 61);
        CHECK(remake[2] == 0);
        const auto classic = play({}, logo).first;
        CHECK(classic[logo] > 61);
        CHECK(classic[logo] <= 61 + 20);
        CHECK(classic[2] == 0);
    }
    // Also when the logo is on its way to black already: nothing of the rest comes, in either mode.
    for (const bool quick : {true, false}) {
        for (const std::size_t logo : {0U, 1U}) {
            CAPTURE(quick, logo);
            std::vector<std::string> opened;
            ui::VideoSequenceScreen screen(ui::startup_steps(false),
                                           loader_for({{"INTRO", make_clip(30)}}, sink, &opened), ui::VideoFit::native,
                                           {.quick = quick}, logos);
            bool lit = false;
            for (int t = 0; t < 1000; ++t) {
                if (screen.finished_clips() == logo) {
                    lit = lit || screen.brightness() == 100;
                    if (lit && screen.brightness() < 60) {
                        break;
                    }
                }
                REQUIRE(screen.tick().kind == ui::Transition::Kind::stay);
            }
            REQUIRE(screen.finished_clips() == logo);
            bool over = screen.handle(key()).kind == ui::Transition::Kind::pop;
            CHECK(over == quick);
            for (int t = 0; t < 20 && !over; ++t) {
                over = screen.tick().kind == ui::Transition::Kind::pop;
            }
            CHECK(over);
            CHECK(opened.empty());
        }
    }
    // They fill the window like a film; the picture has the brightness of the fade.
    ui::VideoSequenceScreen wide(ui::startup_steps(false), loader, ui::VideoFit::letterbox, {}, logos);
    REQUIRE(wide.film());
    CHECK(wide.film()->size == ui::kScreenSize);
    CHECK(wide.film()->palette->colors[7].r == 0);
    const auto number = wide.film()->number;
    for (int t = 0; t < 86; ++t) {
        (void)wide.tick();
    }
    CHECK(wide.brightness() == 50);
    CHECK(wide.film()->number != number);
    CHECK(wide.film()->palette->colors[7].r == 125);  // 31 of 63
    ui::Surface surface;
    wide.draw(surface);
    CHECK(surface.palette()[surface.pixels().at({5, 5})].r == 31);
    // Without the archive the intro comes alone.
    ui::VideoSequenceScreen none(ui::startup_steps(false), loader, ui::VideoFit::native);
    REQUIRE(none.current() != nullptr);
    CHECK(none.current()->name() == "INTRO");
}

TEST_CASE("video: start-up and ending clip lists follow the original's rules", "[ui][video]") {
    const auto names = [](const std::vector<ui::VideoStep>& s) {
        std::vector<std::string> n;
        for (const auto& step : s) {
            n.push_back(step.clip);
        }
        return n;
    };
    using E = ui::EndingCase;
    // Before the intro two logos; a copy with the start-up clip shows that instead of the first one (#1675).
    const auto startup = ui::startup_steps(false);
    CHECK(names(startup) == std::vector<std::string>{"LOGO", "LOGO", "INTRO"});
    CHECK(startup[0].picture == 0);
    CHECK(startup[1].picture == 1);
    CHECK((startup[0].optional && startup[1].optional));
    CHECK((startup[0].skip_rest && startup[1].skip_rest));
    CHECK_FALSE(startup[2].optional);
    CHECK(names(ui::startup_steps(true)) == std::vector<std::string>{"SIMTEX", "LOGO", "INTRO"});
    CHECK(ui::startup_steps(true)[1].picture == 1);
    // Three films fade, no other one (#1676).
    const auto fading = [](const std::vector<ui::VideoStep>& s) {
        std::vector<std::string> n;
        for (const auto& step : s) {
            if (step.fade != ui::VideoFade::none && !step.picture) {
                n.push_back(step.clip);
            }
        }
        return n;
    };
    CHECK(fading(ui::startup_steps(true)) == std::vector<std::string>{"INTRO"});
    CHECK(fading(ui::ending_steps(E::council_won_by_self)) == std::vector<std::string>{"WININFIN", "GENWINFN"});
    CHECK(fading(ui::ending_steps(E::antaran_homeworld)) == std::vector<std::string>{"GENWINFN"});
    CHECK(fading(ui::ending_steps(E::no_human_left)).empty());
    CHECK(names(ui::ending_steps(E::no_human_left)) == std::vector<std::string>{"LOSERFIN"});
    CHECK(names(ui::ending_steps(E::council_won_by_other)) == std::vector<std::string>{"LOSERFIN"});
    CHECK(names(ui::ending_steps(E::last_player_standing)) == std::vector<std::string>{"GENWINFN"});
    CHECK(names(ui::ending_steps(E::antaran_homeworld)) == std::vector<std::string>{"ANWINFIN", "GENWINFN"});
    CHECK(names(ui::ending_steps(E::council_won_by_self)) == std::vector<std::string>{"WININFIN", "GENWINFN"});
    CHECK(ui::ending_steps(E::council_self_turn_end).empty());
}

TEST_CASE("video options: skip-intro, mute and the letterbox of the Remake", "[app][options][video]") {
    const auto parse = [](std::initializer_list<std::string_view> a) {
        const std::vector<std::string_view> v(a);
        return app::parse_options(v);
    };
    CHECK_FALSE(parse({}).options.skip_intro);
    CHECK(parse({"--skip-intro"}).options.skip_intro);
    CHECK(parse({"--mute"}).options.mute);
    CHECK(parse({"--video-letterbox"}).options.video_letterbox);
    CHECK(parse({"--modern", "--video-letterbox"}).error.empty());
    const auto bad = parse({"--classic", "--video-letterbox"});
    CHECK(bad.error.find("Remake") != std::string::npos);
    CHECK(parse({"--video-letterbox", "--classic"}).error.find("Remake") != std::string::npos);
}

// Seen in the original on 2026-12-29 (#2437): a film ends at the press, whichever button it is.
TEST_CASE("films: a press ends them in Classic, too, not the release", "[ui][video][classic][clicks]") {
    using openmoo2::test::mouse_part;
    using Type = ui::InputEvent::Type;
    for (const auto button : {ui::MouseButton::left, ui::MouseButton::right}) {
        CAPTURE(static_cast<int>(button));
        audio::NullSink sink;
        ui::ScreenStack stack;
        stack.set_original_keys([] { return true; });
        stack.push(std::make_unique<openmoo2::test::Ground>());
        auto made = std::make_unique<ui::VideoSequenceScreen>(
            std::vector<ui::VideoStep>{{.clip = "B"}, {.clip = "C"}},
            loader_for({{"B", make_clip(30)}, {"C", make_clip(30)}}, sink), ui::VideoFit::native);
        const ui::VideoSequenceScreen& films = *made;
        stack.push(std::move(made));
        REQUIRE(films.current()->name() == "B");
        mouse_part(stack, Type::mouse_down, {300, 200}, button);
        CHECK(films.current()->name() == "C");
        mouse_part(stack, Type::mouse_up, {300, 200}, button);
        CHECK(films.current()->name() == "C");
        stack.push(std::make_unique<ui::EventClipScreen>(nullptr, open_clip(make_clip(30), sink)));
        REQUIRE(stack.size() == 3);
        mouse_part(stack, Type::mouse_down, {300, 200}, button);
        CHECK(stack.size() == 2);
        mouse_part(stack, Type::mouse_up, {300, 200}, button);
        CHECK(films.current()->name() == "C");
    }
}

// Seen in the original on 2026-12-29 and 30 (#2437, #2486): a click over the film is none of the box, also when it is
// held for 0.35 s (every trial); a button held for longer clicks the box when it is let go.
TEST_CASE("film and box: the click that ends the film leaves the box open", "[ui][video][chain][classic][clicks]") {
    using openmoo2::test::mouse_part;
    using Type = ui::InputEvent::Type;
    const auto left_open = [](bool classic, bool chain, int held) {
        audio::NullSink sink;
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        stack.push(std::make_unique<openmoo2::test::Ground>());
        const auto film = [&sink]() -> std::unique_ptr<ui::Screen> {
            return std::make_unique<ui::EventClipScreen>(nullptr, open_clip(make_clip(300), sink));
        };
        const auto box = []() -> std::unique_ptr<ui::Screen> {
            return std::make_unique<ui::NoticeBoxScreen>(std::make_shared<ui::NoticeBoxArt>(), nullptr, "text");
        };
        if (chain) {
            stack.push(std::make_unique<ui::ScreenChain>(std::vector<ui::ScreenChain::Stage>{film, box}));
        } else {
            stack.push(box());
            stack.push(film());
        }
        mouse_part(stack, Type::mouse_down, {300, 200});
        for (int t = 0; t < held; ++t) {
            stack.tick();
        }
        mouse_part(stack, Type::mouse_up, {300, 200});
        const bool open = stack.size() == 2;
        if (open) {  // the next click is the box's own, once that stands
            for (int t = 0; t < 20; ++t) {
                stack.tick();
            }
            mouse_part(stack, Type::mouse_down, {300, 200});
            CHECK((stack.size() == 2) == (classic || !chain));  // the Remake's chain hears the press
            mouse_part(stack, Type::mouse_up, {300, 200});
            CHECK(stack.size() == 1);
        }
        return open;
    };
    for (const bool chain : {true, false}) {
        CAPTURE(chain);
        CHECK(left_open(true, chain, 0));
        CHECK(left_open(true, chain, 6));
        CHECK(left_open(true, chain, 21));  // 0.35 s
        CHECK_FALSE(left_open(true, chain, 22));
        CHECK_FALSE(left_open(true, chain, 40));
        CHECK(left_open(false, chain, 6));
        CHECK(left_open(false, chain, 40));
    }
}

// Measured in the original on 2026-12-30 with a film of invaders and the offer of a leader after it (80 trials, #2486):
// the offer stands after 0.27 s (median). A second press of either button counts from 0.07 s before that on, also when
// it is over at once; an earlier one is lost, also when it is held for 0.07 s over the opening of the offer.
TEST_CASE("film and box: a quick second click does not reach the box in Classic",
          "[ui][video][chain][classic][clicks]") {
    using openmoo2::test::mouse_part;
    using Type = ui::InputEvent::Type;
    using ui::MouseButton;
    const auto left_open = [](bool chain, int gap, int held, MouseButton first = MouseButton::left,
                              MouseButton second = MouseButton::left) {
        audio::NullSink sink;
        ui::ScreenStack stack;
        stack.set_original_keys([] { return true; });
        stack.push(std::make_unique<openmoo2::test::Ground>());
        const auto film = [&sink]() -> std::unique_ptr<ui::Screen> {
            return std::make_unique<ui::EventClipScreen>(nullptr, open_clip(make_clip(300), sink));
        };
        const auto box = []() -> std::unique_ptr<ui::Screen> {
            return std::make_unique<ui::NoticeBoxScreen>(std::make_shared<ui::NoticeBoxArt>(), nullptr, "text");
        };
        if (chain) {
            stack.push(std::make_unique<ui::ScreenChain>(std::vector<ui::ScreenChain::Stage>{film, box}));
        } else {
            stack.push(box());
            stack.push(film());
        }
        const auto wait = [&stack](int ticks) {
            for (int t = 0; t < ticks; ++t) {
                stack.tick();
            }
        };
        mouse_part(stack, Type::mouse_down, {300, 200}, first);
        wait(4);
        mouse_part(stack, Type::mouse_up, {300, 200}, first);
        wait(gap - 4);
        mouse_part(stack, Type::mouse_down, {300, 200}, second);
        CHECK(stack.size() == 2);
        wait(held);
        mouse_part(stack, Type::mouse_up, {300, 200}, second);
        return stack.size() == 2;
    };
    for (const bool chain : {true, false}) {
        CAPTURE(chain);
        CHECK(left_open(chain, 7, 4));
        CHECK(left_open(chain, 11, 4));
        CHECK_FALSE(left_open(chain, 12, 4));  // 0.20
        CHECK_FALSE(left_open(chain, 15, 4));  // 0.25
        CHECK_FALSE(left_open(chain, 15, 12));
        CHECK(left_open(chain, 7, 12));  // 0.12, held for 0.20: nothing
        CHECK(left_open(chain, 11, 10));
        CHECK_FALSE(left_open(chain, 11, 11));
        CHECK_FALSE(left_open(chain, 19, 4));
        CHECK_FALSE(left_open(chain, 24, 4));
        // The right button is let go over the same box; the seconds from press to press are those of the original.
        CHECK(left_open(chain, 11, 4, MouseButton::left, MouseButton::right));         // 0.18: nothing
        CHECK(left_open(chain, 7, 12, MouseButton::left, MouseButton::right));         // 0.12, held for 0.20: nothing
        CHECK_FALSE(left_open(chain, 11, 12, MouseButton::left, MouseButton::right));  // 0.18, held for 0.20
        CHECK_FALSE(left_open(chain, 12, 4, MouseButton::left, MouseButton::right));   // 0.20
        CHECK_FALSE(left_open(chain, 15, 4, MouseButton::left, MouseButton::right));   // 0.25
        CHECK_FALSE(left_open(chain, 30, 4, MouseButton::left, MouseButton::right));   // 0.50
        // It stands sooner after a film that the right button has ended.
        CHECK(left_open(chain, 7, 4, MouseButton::right, MouseButton::right));         // 0.12: nothing
        CHECK_FALSE(left_open(chain, 11, 4, MouseButton::right, MouseButton::right));  // 0.18
        CHECK_FALSE(left_open(chain, 11, 4, MouseButton::right, MouseButton::left));   // 0.18
    }
}

// The Remake's right button never closed it; Classic's does, when it is let go (#2437).
TEST_CASE("film and box: the right button closes the box in Classic only", "[ui][video][chain][classic][clicks]") {
    using openmoo2::test::mouse_part;
    using Type = ui::InputEvent::Type;
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        audio::NullSink sink;
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        stack.push(std::make_unique<openmoo2::test::Ground>());
        stack.push(std::make_unique<ui::ScreenChain>(std::vector<ui::ScreenChain::Stage>{
            [&sink]() -> std::unique_ptr<ui::Screen> {
                return std::make_unique<ui::EventClipScreen>(nullptr, open_clip(make_clip(30), sink));
            },
            []() -> std::unique_ptr<ui::Screen> {
                return std::make_unique<ui::NoticeBoxScreen>(std::make_shared<ui::NoticeBoxArt>(), nullptr, "text");
            }}));
        mouse_part(stack, Type::mouse_down, {300, 200});
        mouse_part(stack, Type::mouse_up, {300, 200});
        REQUIRE(stack.size() == 2);
        for (int t = 0; t < 20; ++t) {  // until the box stands
            stack.tick();
        }
        mouse_part(stack, Type::mouse_down, {300, 200}, ui::MouseButton::right);
        CHECK(stack.size() == 2);
        mouse_part(stack, Type::mouse_up, {300, 200}, ui::MouseButton::right);
        CHECK(stack.size() == (classic ? 1U : 2U));
    }
}

// The right click that ends the film: short it leaves the box, held until that stands it counts there (seen in the
// original on 2026-12-30: 0.06 s nothing, 0.8 s the help of the button under the pointer).
TEST_CASE("film and box: the right button that ends the film in Classic", "[ui][video][chain][classic][clicks]") {
    using openmoo2::test::mouse_part;
    using Type = ui::InputEvent::Type;
    for (const int held : {4, 11, 12, 48}) {
        CAPTURE(held);
        audio::NullSink sink;
        ui::ScreenStack stack;
        stack.set_original_keys([] { return true; });
        stack.push(std::make_unique<openmoo2::test::Ground>());
        stack.push(std::make_unique<ui::NoticeBoxScreen>(std::make_shared<ui::NoticeBoxArt>(), nullptr, "text"));
        stack.push(std::make_unique<ui::EventClipScreen>(nullptr, open_clip(make_clip(300), sink)));
        mouse_part(stack, Type::mouse_down, {300, 200}, ui::MouseButton::right);
        for (int t = 0; t < held; ++t) {
            stack.tick();
        }
        CHECK(stack.size() == 2);
        mouse_part(stack, Type::mouse_up, {300, 200}, ui::MouseButton::right);
        CHECK(stack.size() == (held < 12 ? 2U : 1U));
    }
}
