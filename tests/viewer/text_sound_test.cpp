// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Text and sound views of the viewer (issue #69): synthetic archives, no window, the silent audio device.
#include <catch2/catch_test_macros.hpp>

#include "../formats/text_builder.hpp"
#include "openmoo2/audio/audio.hpp"
#include "openmoo2/viewer/game_text.hpp"
#include "openmoo2/viewer/model.hpp"
#include "openmoo2/viewer/run.hpp"
#include "openmoo2/viewer/text_tokens.hpp"
#include "viewer_fixture.hpp"

using namespace openmoo2;
using namespace openmoo2::viewer;

namespace {

// Key presses, and a canvas with palette to draw the model into.
KeyPress key(Key k, char c = 0) {
    return {k, c};
}

struct Screen {
    render::Framebuffer8 canvas;
    formats::Palette palette;
};

// Set pixels, a fixed size text record and the data folder with texts and sounds.
std::size_t lit_pixels(const render::Framebuffer8& fb) {
    std::size_t n = 0;
    for (std::int32_t y = 0; y < fb.size().h; ++y) {
        for (std::int32_t x = 0; x < fb.size().w; ++x) {
            if (fb.at({x, y}) != 0) {
                ++n;
            }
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

// The silent audio device of the model.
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
    CHECK(model.status_line().find("sound names, selected 1 of 2: alpha.wav") != std::string::npos);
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

TEST_CASE("an entry that is open stays open when the program gives the model its device", "[viewer][sound]") {
    const auto dir = make_text_sound_data("viewer-sound-late-device");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("SOUND.LBX", 1));  // as --open SOUND.LBX:1 does, before the sound card is opened
    audio::NullAudioDevice other;
    model.set_audio(&other);
    CHECK(model.level() == ViewerModel::Level::entry);
    CHECK(model.entry_cursor() == 1);
    model.on_key(key(Key::space));
    CHECK(other.clips_started() == 1);
    model.set_audio(nullptr);
}

TEST_CASE("a borrowed device is stopped and given back before it goes", "[viewer][sound]") {
    // Counts the stops outside of itself: the counter outlives the device.
    struct Counting final : audio::AudioDevice {
        explicit Counting(int& n) : stops(n) {}
        bool play(const audio::PcmClip&, std::string&) override { return true; }
        void stop() override { ++stops; }
        [[nodiscard]] bool playing() const override { return true; }
        [[nodiscard]] bool muted() const override { return false; }
        int& stops;
    };
    const auto dir = make_text_sound_data("viewer-sound-loan");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("SOUND.LBX", 1));
    int stops = 0;
    {
        Counting device(stops);
        const DeviceLoan loan(model, &device);
        model.on_key(key(Key::space));
        CHECK(stops == 0);
    }
    CHECK(stops == 1);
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

// ---- issue #72: game font, status line of the sound list, counts ----------------------------------------------------

namespace {

// A font file whose font 1 draws code '[' (0x5B, the code a German letter uses) with the 'A' glyph of the fixture and
// has a blank space: height 2, spacing 1; advance of '[' = 3 + 1, of ' ' = 2 + 1.
formats::Bytes german_font_entry() {
    formats::Bytes e = test::make_font_entry();
    const std::size_t base = 64;
    const auto set16 = [&](std::size_t at, std::uint16_t v) {
        e[at] = static_cast<std::uint8_t>(v & 0xFF);
        e[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    set16(base + 1324 + 2, 2);
    set16(base + 1340 + 2, 1);
    set16(base + 1356 + 2, 1);
    e[base + 1372 + 256 + 0x5B] = 3;
    e[base + 1372 + 256 + 0x20] = 2;
    e[base + 1372 + 256 + 'x'] = 2;
    e[base + 2908 + 1024 + 4 * 0x5B] = 0;   // the 'A' glyph
    e[base + 2908 + 1024 + 4 * 0x20] = 12;  // blank rows
    e[base + 2908 + 1024 + 4 * 'x'] = 12;
    e.push_back(0x80);
    e.push_back(0x80);
    return e;
}

// The data folder with fonts, with or without the German one.
std::filesystem::path make_font_data(const std::string& name, bool with_german_font) {
    const auto dir = make_text_sound_data(name);
    test::write_file(dir / "FONTS.LBX", test::make_lbx({german_font_entry()}));
    if (with_german_font) {
        test::write_file(dir / "FONTSG.LBX", test::make_lbx({german_font_entry()}));
    }
    return dir;
}

}  // namespace

TEST_CASE("text archives pick the font archive of their language", "[viewer][text]") {
    CHECK(text_language("ESTRGERM") == 'G');
    CHECK(text_language("ESTRFREN") == 'F');
    CHECK(text_language("ESTRITAL") == 'I');
    CHECK(text_language("ESTRSPAN") == 'S');
    CHECK(text_language("HGSTRNGS") == 'G');
    CHECK(text_language("HESTRNGS") == 0);
    CHECK(text_language("DIPLOMSG") == 'G');
    CHECK(text_language("DIPLOMSE") == 0);
    CHECK(text_language("EVENTMSI") == 'I');
    CHECK(text_language("GER_HELP") == 'G');
    CHECK(text_language("SPATECD") == 'S');
    CHECK(text_language("RSTRING1") == 'G');
    CHECK(text_language("RSTRING0") == 0);
    CHECK(text_language("ESTRINGS") == 0);
}

TEST_CASE("code bytes become marked tokens, other bytes stay for the font", "[viewer][text]") {
    const std::string marked = mark_codes(std::string("a[b\x80") + "c\x0A");
    CHECK(marked == std::string("a[b") + kCodeOpen + "{80}" + kCodeClose + "c" + kCodeOpen + "<0A>" + kCodeClose);
    CHECK(mark_codes("plain").size() == 5);
}

TEST_CASE("the text style draws every byte with the glyph of the game font", "[viewer][text]") {
    const auto dir = make_font_data("viewer-text-font", true);
    Catalog catalog(dir);
    const TextStyle g = TextStyle::open(catalog, "ESTRGERM");
    REQUIRE(g.game_font());
    CHECK(g.source() == "FONTSG.LBX font 1");
    CHECK(TextStyle::open(catalog, "ESTRINGS").source() == "FONTS.LBX font 1");
    CHECK(g.width("[") == 4);
    CHECK(g.width("[ [") == 4 + 3 + 4);
    CHECK(g.width(mark_codes("\x80")) == 32);  // "{80}" in the viewer font, 8 pixels a character
    render::Framebuffer8 fb({40, 10});
    g.draw(fb, 0, 0, "[ [", 7, 5);
    CHECK(fb.at({0, 0}) == 7);  // the glyph of the fixture: slot 0 at x 0 and 2 of row 0, x 2 of row 1
    CHECK(fb.at({2, 0}) == 7);
    CHECK(fb.at({2, 1}) == 7);
    CHECK(fb.at({1, 0}) == 0);
    CHECK(fb.at({7, 0}) == 7);  // the second '[' starts after 4 + 3 pixels
    // Without a language font file the English one is used; without any font file the viewer font.
    std::filesystem::remove(dir / "FONTSG.LBX");
    Catalog again(dir);
    CHECK(TextStyle::open(again, "ESTRGERM").source() == "FONTS.LBX font 1");
    CHECK_FALSE(TextStyle::mini().game_font());
}

TEST_CASE("the text view names its font and counts wrapped lines apart from strings", "[viewer][text]") {
    const auto dir = make_font_data("viewer-text-wrap", true);
    std::string words;
    for (int i = 0; i < 400; ++i) {
        words += "x ";
    }
    test::write_file(
        dir / "ESTRGERM.LBX",
        test::make_lbx({test::make_table(1, 2000, std::string("short\0", 6) + words + std::string(1, 0))}));
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("ESTRGERM.LBX", 0));
    Screen s;
    model.draw(s.canvas, s.palette);
    const std::string status = model.status_line();
    CHECK(status.find("2 strings by number") != std::string::npos);
    CHECK(status.find("display lines") != std::string::npos);  // more lines than strings
    CHECK(status.find("long ones wrap") != std::string::npos);
    CHECK(lit_pixels(s.canvas) > 50);
    model.on_key(key(Key::f1));
    bool names_font = false;
    for (const std::string& l : model.help_lines()) {
        names_font = names_font || l.find("FONTSG.LBX font 1") != std::string::npos;
    }
    CHECK(names_font);
}

TEST_CASE("counts use the singular for one", "[viewer][text]") {
    CHECK(counted(1, "entry", "entries") == "1 entry");
    CHECK(counted(0, "entry", "entries") == "0 entries");
    CHECK(counted(2, "entry", "entries") == "2 entries");
    const auto dir = make_text_sound_data("viewer-text-plural");
    Catalog catalog(dir);
    CHECK(catalog.summary(*catalog.find("JIMTEXT.LBX")) == "1 entry");
    ViewerModel model(catalog);
    Screen s;
    model.open("JIMTEXT.LBX");
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("1 entries") == std::string::npos);
    model.open("DIPLOMSE.LBX", 0);
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("2 wordings") != std::string::npos);
}

TEST_CASE("the sound list tells the selected row from the clip that plays", "[viewer][sound]") {
    const auto dir = test::unique_root("viewer-sound-selected");
    std::filesystem::create_directories(dir);
    const formats::Bytes wav = test::make_wav(1, 1000, 8, 2000);
    test::write_file(dir / "SOUND.LBX",
                     test::make_lbx({test::make_name_list({"alpha.wav", "beta.wav", "gamma.wav"}, 4), wav, wav}));
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("SOUND.LBX", 0));
    Screen s;
    model.on_key(key(Key::space));  // plays alpha.wav
    model.on_key(key(Key::down));
    model.on_key(key(Key::down));  // gamma.wav has no entry
    model.draw(s.canvas, s.palette);
    const std::string status = model.status_line();
    CHECK(status.find("selected 3 of 3: gamma.wav (no entry") != std::string::npos);
    CHECK(status.find("now playing alpha.wav") != std::string::npos);
    CHECK(silent(model).clips_started() == 1);
    model.on_key(key(Key::space));  // nothing to play and nothing to stop
    model.on_key(key(Key::enter));
    CHECK(silent(model).clips_started() == 1);
    CHECK(silent(model).playing());
    model.on_key(key(Key::up));  // beta.wav: has an entry, the first clip still plays
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("selected 2 of 3: beta.wav;") != std::string::npos);
    CHECK(model.status_line().find("now playing alpha.wav") != std::string::npos);
}
