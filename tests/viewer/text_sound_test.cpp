// Text and sound views of the viewer (issue #69): synthetic archives, no window, the silent audio device.
#include <catch2/catch_test_macros.hpp>

#include "../formats/text_builder.hpp"
#include "openmoo2/audio/audio.hpp"
#include "openmoo2/viewer/model.hpp"
#include "openmoo2/viewer/run.hpp"
#include "openmoo2/viewer/text_tokens.hpp"
#include "viewer_fixture.hpp"

using namespace openmoo2;
using namespace openmoo2::viewer;

namespace {

KeyPress key(Key k, char c = 0) {
    return {k, c};
}

struct Screen {
    render::Framebuffer8 canvas;
    formats::Palette palette;
};

std::size_t lit_pixels(const render::Framebuffer8& fb) {
    std::size_t n = 0;
    for (std::int32_t y = 0; y < fb.size().h; ++y) {
        for (std::int32_t x = 0; x < fb.size().w; ++x) {
            n += fb.at({x, y}) != 0 ? 1 : 0;
        }
    }
    return n;
}

std::string record(std::string_view text, std::size_t size) {
    std::string r{text};
    r.resize(size, '\0');
    return r;
}

std::filesystem::path make_text_sound_data(const std::string& name) {
    using formats::Bytes;
    const auto dir = test::unique_root(name);
    std::filesystem::create_directories(dir);
    std::string strings;
    for (const std::string_view s : {"first string", "with {\x80} and\x0A break", "third"}) {
        strings += s;
        strings += '\0';
    }
    test::write_file(dir / "ESTRINGS.LBX", test::make_lbx({test::make_table(1, 64, strings)}));
    test::write_file(dir / "DIPLOMSE.LBX",
                     test::make_lbx({test::make_diplomacy(1, {"one wording", "another wording \x81 here"})}));
    test::write_file(dir / "JIMTEXT.LBX", test::make_lbx({test::make_table(1, 40, "a short message")}));
    test::write_file(
        dir / "RACENAME.LBX",
        test::make_lbx({test::make_table(3, 12, record("alpha", 12) + record("", 12) + record("gamma", 12))}));
    std::string long_text;  // many lines, to scroll
    for (int i = 0; i < 80; ++i) {
        long_text += "string number " + std::to_string(i) + '\0';
    }
    test::write_file(dir / "ESTRGERM.LBX", test::make_lbx({test::make_table(1, 2000, long_text)}));

    const Bytes wav_a = test::make_wav(1, 1000, 8, 2000);   // 2.00 s
    const Bytes wav_b = test::make_wav(1, 1000, 16, 1000);  // 0.50 s
    test::write_file(dir / "SOUND.LBX",
                     test::make_lbx({test::make_name_list({"alpha.wav", "beta.wav"}, 4), wav_a, wav_b}));
    test::write_file(dir / "STREAM.LBX", test::make_lbx({test::bytes_of("placeholder line"), wav_a}));
    test::write_file(dir / "STREAMHD.LBX", test::make_lbx({test::bytes_of("placeholder line"), wav_b}));
    return dir;
}

audio::NullAudioDevice& silent(ViewerModel& m) {
    auto* d = dynamic_cast<audio::NullAudioDevice*>(&m.audio());
    REQUIRE(d != nullptr);
    return *d;
}

}  // namespace

TEST_CASE("tokens: placeholders, control bytes and high bytes are shown as tokens", "[viewer][text]") {
    CHECK(render_tokens("plain text") == "plain text");
    CHECK(render_tokens(std::string("a\x80") + "b\x0A" + "c\x95" + "d\xA0") == "a{80}b<0A>c{95}d[A0]");
    CHECK(render_tokens("").empty());
}

TEST_CASE("string tables are listed by number with their tokens", "[viewer][text]") {
    const auto dir = make_text_sound_data("viewer-text-strings");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("ESTRINGS.LBX", 0));
    Screen s;
    model.draw(s.canvas, s.palette);
    const std::string status = model.status_line();
    CHECK(status.find("packed") != std::string::npos);
    CHECK(status.find("3 strings by number") != std::string::npos);
    CHECK(lit_pixels(s.canvas) > 200);  // text was drawn
    model.on_key(key(Key::f1));
    CHECK(model.help_lines().size() > 8);
    bool has_tokens_help = false;
    for (const std::string& l : model.help_lines()) {
        has_tokens_help = has_tokens_help || l.find("{80}") != std::string::npos;
    }
    CHECK(has_tokens_help);
}

TEST_CASE("long text scrolls with the keys and stops at both ends", "[viewer][text]") {
    const auto dir = make_text_sound_data("viewer-text-scroll");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("ESTRGERM.LBX", 0));
    Screen s;
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("line 1-") != std::string::npos);
    CHECK(model.status_line().find("of 80") != std::string::npos);
    model.on_key(key(Key::down));
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("line 2-") != std::string::npos);
    model.on_key(key(Key::end));
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("-80 of 80") != std::string::npos);
    model.on_key(key(Key::down));  // at the end: no change
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("-80 of 80") != std::string::npos);
    model.on_key(key(Key::home));
    model.on_key(key(Key::up));
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("line 1-") != std::string::npos);
    model.on_key(key(Key::page_down));
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("line 1-") == std::string::npos);
}

TEST_CASE("diplomacy entries show every wording, messages and record tables their strings", "[viewer][text]") {
    const auto dir = make_text_sound_data("viewer-text-kinds");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    Screen s;
    REQUIRE(model.open("DIPLOMSE.LBX", 0));
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("2 wordings") != std::string::npos);
    CHECK(model.status_line().find("diplomacy") != std::string::npos);
    REQUIRE(model.open("JIMTEXT.LBX", 0));
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("message") != std::string::npos);
    REQUIRE(model.open("RACENAME.LBX", 0));
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("3 records of 12 bytes") != std::string::npos);
    CHECK(lit_pixels(s.canvas) > 100);
}

TEST_CASE("the name list of SOUND.LBX plays a selected sound through the (silent) device", "[viewer][sound]") {
    const auto dir = make_text_sound_data("viewer-sound-list");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("SOUND.LBX", 0));
    Screen s;
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("sound names, 1 of 2: alpha.wav") != std::string::npos);
    CHECK(silent(model).clips_started() == 0);
    model.on_key(key(Key::down));
    model.on_key(key(Key::space));  // plays beta.wav (0.5 s)
    model.draw(s.canvas, s.palette);
    CHECK(silent(model).clips_started() == 1);
    CHECK(silent(model).playing());
    CHECK(model.status_line().find("beta.wav") != std::string::npos);
    CHECK(model.status_line().find("playing") != std::string::npos);
    CHECK(model.status_line().find("(muted)") != std::string::npos);
    model.tick(300);
    CHECK(silent(model).playing());
    model.tick(300);  // past the end
    model.draw(s.canvas, s.palette);
    CHECK_FALSE(silent(model).playing());
    CHECK(model.status_line().find("stopped") != std::string::npos);
    model.on_key(key(Key::space));
    model.on_key(key(Key::space));  // stop again
    CHECK_FALSE(silent(model).playing());
    model.on_key(key(Key::f1));
    CHECK(model.help_lines().size() > 8);
}

TEST_CASE("a WAV entry shows its format and plays and stops with Space; leaving stops the sound", "[viewer][sound]") {
    const auto dir = make_text_sound_data("viewer-sound-entry");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("SOUND.LBX", 1));
    Screen s;
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("sound effect 1: alpha.wav") != std::string::npos);
    CHECK(model.status_line().find("1000 Hz 8 bit mono, 2.00 s") != std::string::npos);
    CHECK(lit_pixels(s.canvas) > 300);  // text and waveform
    model.on_key(key(Key::space));
    model.tick(500);
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("playing 0.50 s / 2.00 s (muted)") != std::string::npos);
    model.on_key(key(Key::space));
    CHECK_FALSE(silent(model).playing());
    model.on_key(key(Key::enter));
    CHECK(silent(model).playing());
    model.on_key(key(Key::backspace));  // back to the entry list: the view is gone and so is the sound
    CHECK(model.level() == ViewerModel::Level::entries);
    CHECK_FALSE(silent(model).playing());
}

TEST_CASE("music tracks are named by track number and the placeholder entries stay a hex dump", "[viewer][sound]") {
    const auto dir = make_text_sound_data("viewer-sound-music");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("STREAM.LBX", 1));
    CHECK(model.status_line().find("music track 1 (STREAM entry 1)") != std::string::npos);
    REQUIRE(model.open("STREAMHD.LBX", 1));
    CHECK(model.status_line().find("music track 101 (STREAMHD entry 1)") != std::string::npos);
    CHECK(model.status_line().find("16 bit") != std::string::npos);
    REQUIRE(model.open("STREAM.LBX", 0));
    CHECK(model.status_line().find("hex dump") != std::string::npos);
}

TEST_CASE("a model never makes sound unless a program gives it a real device", "[viewer][sound]") {
    const auto dir = make_text_sound_data("viewer-sound-silent");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    CHECK(model.audio().muted());
    audio::NullAudioDevice other;
    model.set_audio(&other);
    REQUIRE(model.open("SOUND.LBX", 2));
    model.on_key(key(Key::space));
    CHECK(other.clips_started() == 1);
    model.set_audio(nullptr);
    CHECK(model.audio().muted());
}

TEST_CASE("the headless window loop plays a sound silently and --mute is accepted", "[viewer][run]") {
    const auto dir = make_text_sound_data("viewer-sound-run");
    const std::string data = dir.string();
    const std::string_view args[] = {"--data", data,     "--open", "SOUND.LBX:1", "--headless",
                                     "--mute", "--keys", "space",  "--frames",    "5"};
    const auto parsed = parse_viewer_options(args);
    REQUIRE(parsed.error.empty());
    CHECK(parsed.options.mute);
    CHECK(run_window(parsed.options) == 0);
}
