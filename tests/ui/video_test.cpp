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
#include "openmoo2/app/options.hpp"
#include "openmoo2/ui/event_clip_screen.hpp"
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
    int opens = 0;
    int closes = 0;
    audio::PcmFormat format{};
    std::uint64_t queued_total = 0;
    std::uint64_t played = 0;

    [[nodiscard]] bool open(const audio::PcmFormat& f) override {
        ++opens;
        format = f;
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
    return [clips = std::move(clips), &sink,
            opened](std::string_view name) -> Expected<std::unique_ptr<ui::VideoPlayer>, std::string> {
        if (opened != nullptr) {
            opened->emplace_back(name);
        }
        for (const auto& [n, bytes] : clips) {
            if (n == name) {
                return ui::VideoPlayer::open(bytes, n, sink);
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

TEST_CASE("video: start-up and ending clip lists follow the original's rules", "[ui][video]") {
    const auto names = [](const std::vector<ui::VideoStep>& s) {
        std::vector<std::string> n;
        for (const auto& step : s) {
            n.push_back(step.clip);
        }
        return n;
    };
    using E = ui::EndingCase;
    const auto startup = ui::startup_steps();
    CHECK(names(startup) == std::vector<std::string>{"SIMTEX", "INTRO"});
    CHECK(startup[0].optional);
    CHECK_FALSE(startup[1].optional);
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
