// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Music and sounds of mods and of the player in place of the game's (#1883): which files count, how they are played,
// and that a missing, damaged or vanished one leaves the game's own. Made-up tones; nothing is heard, no game data.
#include "openmoo2/app/own_sounds.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../src/app/src/game_sound.hpp"
#include "../formats/flac_builder.hpp"
#include "../formats/lbx_builder.hpp"
#include "../formats/wav_builder.hpp"
#include "../held_file.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/own_files_list.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/content/data_files.hpp"

using namespace openmoo2;
using namespace std::chrono_literals;
using Catch::Approx;
using test::Tone;
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr std::uint8_t kClick = 41, kBeam = 12;
constexpr double kGameLoud = 0.25;  // the strength of the made-up game's sounds

void write(const fs::path& path, const Bytes& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
std::string text_of(const Bytes& bytes) {
    return {bytes.begin(), bytes.end()};
}

// A device that writes down what comes to it; `play` takes some of it away.
struct Sink final : audio::AudioSink {
    [[nodiscard]] bool open(const audio::PcmFormat& f) override {
        place.reset();
        format = f;
        opened = true;
        samples.clear();
        played = 0;
        return true;
    }
    // As with the library for sounds with a place (#1878), when the player has it.
    [[nodiscard]] bool open_at(const audio::PcmFormat& f, const audio::EffectPlace& at) override {
        if (library == nullptr || !*library || !open(f)) {
            return false;
        }
        place = at;
        return true;
    }
    void queue(std::span<const std::uint8_t> s) override { samples.insert(samples.end(), s.begin(), s.end()); }
    [[nodiscard]] std::size_t queued_bytes() const override { return samples.size() - played; }
    [[nodiscard]] bool is_clock() const noexcept override { return opened; }
    void close() override {
        opened = false;
        samples.clear();
        played = 0;
    }
    bool set_gain(int) noexcept override { return true; }
    [[nodiscard]] std::vector<float> floats() const {
        std::vector<float> out(samples.size() / sizeof(float));
        if (!out.empty()) {
            std::memcpy(out.data(), samples.data(), out.size() * sizeof(float));
        }
        return out;
    }
    audio::PcmFormat format{};
    std::optional<audio::EffectPlace> place{};
    const bool* library = nullptr;
    bool opened = false;
    Bytes samples{};
    std::size_t played = 0;
};

// A player with a folder, made-up game data and a silent device.
struct Player {
    fs::path root = test::unique_root("openmoo2-own-sounds");
    app::Options options{};
    app::Session session{};
    std::optional<content::DataFiles> files{};
    std::vector<Sink*> sinks{};
    bool library = false;  // the library for sounds with a place is there
    std::optional<app::GameSound> out{};

    Player() {
        const Tone old{.bits = 8, .seconds = 3.0, .strength = kGameLoud};
        write(root / "data" / "STREAM.LBX", test::make_lbx(std::vector<Bytes>(11, test::wav(old))));
        write(root / "data" / "STREAMHD.LBX", test::make_lbx(std::vector<Bytes>(21, test::wav(old))));
        Tone click = old;
        click.seconds = 0.1;
        write(root / "data" / "SOUND.LBX", test::make_lbx(std::vector<Bytes>(42, test::wav(click))));
        files.emplace(root / "data");
        REQUIRE(files->error().empty());
        session.save_dir = root / "saves";
        session.comforts = ComfortFeatures{};
        options.mods_dir = (root / "mods").string();
        session.rules = std::make_shared<const content::GameRules>(test::shipped_rules());
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        out.emplace(&*files,
                    app::SoundSystem{.stream =
                                         [this] {
                                             auto sink = std::make_unique<Sink>();
                                             sink->library = &library;
                                             sinks.push_back(sink.get());
                                             return sink;
                                         },
                                     .voices = app::kRemakeVoices},
                    100, 100);
        static_cast<void>(app::take_refused_sound());
    }
    ~Player() {
        out.reset();
        files.reset();
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    void look() { out->set_own_sounds(app::find_own_sounds(options, session).sounds); }
    // The sink that has got the effect that was just played.
    [[nodiscard]] const Sink& effect(std::uint8_t entry, int pitch = 0) {
        out->stop_effects();
        for (std::size_t i = 1; i < sinks.size(); ++i) {
            sinks[i]->close();
        }
        REQUIRE(out->play_effect(entry, pitch));
        const auto at = std::ranges::find_if(sinks.begin() + 1, sinks.end(), [](const Sink* s) { return s->opened; });
        REQUIRE(at != sinks.end());
        return **at;
    }
    // The same with the player's own file. On a slow machine (the sanitizers' one) it is not measured in the moment of
    // the first click, which then has the game's sound: each pass does a piece of the work, until it is there (#2732).
    [[nodiscard]] const Sink& own_effect(std::uint8_t entry, int pitch = 0) {
        for (int n = 0; n < 5000 && effect(entry, pitch).format.kind != audio::SampleKind::f32; ++n) {
            out->pass(0us);
        }
        return effect(entry, pitch);
    }
    [[nodiscard]] Sink& music() { return *sinks[0]; }
    // Passes until so many samples of the music have come to the device.
    void hear(std::size_t samples) {
        for (int n = 0; n < 5000 && music().samples.size() < samples * sizeof(float); ++n) {
            out->pass(16ms);
        }
        REQUIRE(music().samples.size() >= samples * sizeof(float));
    }
    // Starts a piece of a file and waits until it has been measured: no time passes for its way up.
    void start_own(audio::TrackId track, bool loop) {
        REQUIRE(out->start_music(track, loop));
        for (int n = 0; n < 5000 && music().samples.empty(); ++n) {
            out->pass(0us);
        }
        REQUIRE_FALSE(music().samples.empty());
    }
    void add_mod(const std::string& id, const std::string& file, const Tone& tone) {
        auto content = test::mod_files(id, "");
        content.emplace_back(file, text_of(test::wav(tone)));
        test::write_mod(root / "mods" / (id + ".ommod"), content);
        for (const app::ModFile& f : app::look_at_mods(options, session).files) {
            if (f.id() == id) {
                session.mods.push_back(id + ":" + f.digits());
            }
        }
    }
};
constexpr auto kOwn = audio::SampleKind::f32;

double loud(const std::vector<float>& samples, std::uint32_t channels, std::uint32_t rate) {
    audio::LoudnessMeter meter(rate, channels);
    meter.add(samples);
    return meter.value();
}

}  // namespace

TEST_CASE("own sounds: a file of the player is played with its own speed, as loud as the sound it replaces",
          "[app][audio][own]") {
    Player p;
    CHECK(p.effect(kClick).format == audio::PcmFormat{22050, 1});  // nothing there: the game's own
    // Some of these files have the same size: each gets a time of its own, or it counts as the one before.
    const fs::path file = p.root / "own-sounds" / "sounds" / "Click.WAV";
    fs::file_time_type written = fs::file_time_type::clock::now() - std::chrono::hours{1};
    for (const std::uint32_t rate : {22050U, 44100U, 48000U}) {
        for (const std::uint16_t channels : {std::uint16_t{1}, std::uint16_t{2}}) {
            for (const std::uint16_t bits : {std::uint16_t{8}, std::uint16_t{16}}) {
                CAPTURE(rate, channels, bits);
                write(file, test::wav({.rate = rate, .channels = channels, .bits = bits, .strength = 0.9}));
                written += std::chrono::seconds{1};
                fs::last_write_time(file, written);
                p.look();
                const Sink& sink = p.own_effect(kClick);
                CHECK(sink.format == audio::PcmFormat{rate, channels, kOwn});
                const std::vector<float> samples = sink.floats();
                CHECK(samples.size() == std::size_t{rate} / 2 * channels);
                CHECK(loud(samples, channels, rate) == Approx(kGameLoud / std::sqrt(2.0)).epsilon(0.05));
                CHECK(p.effect(kBeam).format.kind == audio::SampleKind::u8);  // the others stay
            }
        }
    }
    CHECK_FALSE(app::take_refused_sound());
}

TEST_CASE("own sounds: an effect that is played lower gets lower by the same share", "[app][audio][own]") {
    Player p;
    CHECK(p.effect(kClick, -2205).format.rate == 19845);
    write(p.root / "own-sounds" / "sounds" / "click.wav", test::wav({.rate = 44100}));
    p.look();
    CHECK(p.own_effect(kClick, -2205).format.rate == 39690);
}

TEST_CASE("own sounds: in a battle a file comes from its place like the sound it replaces (#1979)",
          "[app][audio][own]") {
    Player p;
    const audio::EffectPlace left = audio::place_in_picture(0, 240, 640, 480);
    // How strong each side is.
    const auto sides = [&p, &left](std::uint8_t entry) {
        p.out->stop_effects();
        for (std::size_t i = 1; i < p.sinks.size(); ++i) {
            p.sinks[i]->close();
        }
        REQUIRE(p.out->play_effect_at(entry, 0, left));
        const auto at =
            std::ranges::find_if(p.sinks.begin() + 1, p.sinks.end(), [](const Sink* s) { return s->opened; });
        REQUIRE(at != p.sinks.end());
        CHECK((*at)->format.channels == 2);
        CHECK((*at)->format.kind == kOwn);
        const std::vector<float> both = (*at)->floats();
        std::array<std::vector<float>, 2> each;
        for (std::size_t i = 0; i < both.size(); ++i) {
            each[i % 2].push_back(both[i]);
        }
        const std::uint32_t rate = (*at)->format.rate;
        return std::pair{std::array{loud(each[0], 1, rate), loud(each[1], 1, rate)}, rate};
    };
    const auto game = sides(kBeam).first;
    REQUIRE(game[0] > game[1]);
    for (const std::uint16_t channels : {std::uint16_t{1}, std::uint16_t{2}}) {
        CAPTURE(channels);
        write(p.root / "own-sounds" / "sounds" / "beam-1.wav",
              test::wav({.rate = 44100, .channels = channels, .strength = 0.9}));
        p.look();
        static_cast<void>(p.own_effect(kBeam));
        const auto [own, rate] = sides(kBeam);
        CHECK(rate == 44100);
        CHECK(own[0] == Approx(game[0]).epsilon(0.05));
        CHECK(own[1] == Approx(game[1]).epsilon(0.05));
        // Without a place it is as its author made it.
        CHECK(p.effect(kBeam).format == audio::PcmFormat{44100, channels, kOwn});
    }
}

TEST_CASE("own sounds: the library gets a file as one point and its place, also while it fades (#1878, #1883)",
          "[app][audio][own]") {
    Player p;
    const audio::EffectPlace left = audio::place_in_picture(0, 240, 640, 480);
    for (const std::uint16_t channels : {std::uint16_t{1}, std::uint16_t{2}}) {
        write(p.root / "own-sounds" / "sounds" / "beam-1.wav",
              test::wav({.rate = 44100, .channels = channels, .strength = 0.9}));
        p.look();
        for (const bool library : {true, false, true}) {
            CAPTURE(channels, library);
            p.library = library;
            p.out->stop_effects();
            for (std::size_t i = 1; i < p.sinks.size(); ++i) {
                p.sinks[i]->close();
            }
            REQUIRE(p.out->play_effect_at(kBeam, 0, left));
            const auto at =
                std::ranges::find_if(p.sinks.begin() + 1, p.sinks.end(), [](const Sink* s) { return s->opened; });
            REQUIRE(at != p.sinks.end());
            const Sink& sink = **at;
            CHECK(sink.place == (library ? std::optional{left} : std::nullopt));
            CHECK(sink.format == audio::PcmFormat{44100, library ? 1U : 2U, kOwn});
            const std::vector<float> whole = sink.floats();
            CHECK(whole.size() == std::size_t{44100} / 2 * (library ? 1 : 2));
            if (library) {  // as loud as the game's own, the library makes the sides
                CHECK(loud(whole, 1, 44100) == Approx(kGameLoud / std::sqrt(2.0)).epsilon(0.05));
            }
            p.out->fade_effect(kBeam);
            CHECK(sink.place == (library ? std::optional{left} : std::nullopt));
            const std::vector<float> falling = sink.floats();
            REQUIRE_FALSE(falling.empty());
            CHECK(loud(falling, library ? 1 : 2, 44100) < 0.8 * loud(whole, library ? 1 : 2, 44100));
        }
    }
}

TEST_CASE("own sounds: Classic and a switch that is off look into no folder and at no mod", "[app][audio][own]") {
    Player p;
    write(p.root / "own-sounds" / "sounds" / "click.wav", test::wav({}));
    p.add_mod("test.sounds", "music/map-1.wav", {.seconds = 2.0});
    REQUIRE(app::find_own_sounds(p.options, p.session).sounds);
    p.session.comforts.own_sounds = false;
    CHECK_FALSE(app::find_own_sounds(p.options, p.session).sounds);
    p.session.comforts.own_sounds = true;
    p.session.program_mode = save::SidecarMode::classic;
    const int looks = app::mod_folder_looks();
    CHECK_FALSE(app::find_own_sounds(p.options, p.session).sounds);
    CHECK(app::mod_folder_looks() == looks);
    CHECK_FALSE(ComfortFeatures::none().own_sounds);
    p.look();
    CHECK(p.effect(kClick).format == audio::PcmFormat{22050, 1});
}

TEST_CASE("own sounds: the lower mod wins, and the player's own file over every mod", "[app][audio][own][mods]") {
    Player p;
    p.add_mod("test.one", "sounds/click.wav", {.rate = 32000});
    p.add_mod("test.two", "sounds/click.wav", {.rate = 44100});
    p.look();
    CHECK(p.effect(kClick).format.rate == 44100);
    const app::ModShelf shelf = app::look_at_mods(p.options, p.session);
    REQUIRE(shelf.contests.size() == 1);
    CHECK(shelf.files[shelf.contests[0].winner].id() == "test.two");
    std::swap(p.session.mods[0], p.session.mods[1]);
    p.look();
    CHECK(p.effect(kClick).format.rate == 32000);
    p.session.mods = {"-" + p.session.mods[0], "-" + p.session.mods[1]};
    p.look();
    CHECK(p.effect(kClick).format.rate == 22050);
    for (std::string& m : p.session.mods) {
        m.erase(0, 1);
    }
    write(p.root / "own-sounds" / "sounds" / "click.wav", test::wav({.rate = 48000}));
    p.look();
    CHECK(p.effect(kClick).format.rate == 48000);
}

TEST_CASE("own sounds: a mod may be a folder, an archive that is packed, or one that is only stored",
          "[app][audio][own][mods]") {
    const Tone tone{.rate = 44100, .channels = 2, .seconds = 1.5};
    const Bytes file = test::wav(tone);
    auto content = test::mod_files("test.kinds", "");
    content.emplace_back("music/map-1.wav", text_of(file));
    for (const std::string kind : {"folder", "packed", "stored"}) {
        CAPTURE(kind);
        Player p;
        const fs::path path = p.root / (kind == "folder" ? "mod" : "mod.ommod");
        if (kind == "folder") {
            for (const auto& [name, text] : content) {
                write(path / name, {text.begin(), text.end()});
            }
        } else if (kind == "packed") {
            test::write_mod(path, content, true);
        } else {
            std::vector<formats::ZipFile> all;
            for (const auto& [name, text] : content) {
                all.push_back(
                    {.name = name, .bytes = {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}});
            }
            write(path, formats::write_stored_zip(all));
        }
        p.options.mods = {path.string()};
        p.look();
        p.start_own(1, true);
        CHECK(p.music().format == audio::PcmFormat{44100, 2, kOwn});
        for (int n = 0; n < 500 && p.music().samples.empty(); ++n) {  // the packed one comes a moment later
            p.out->pass(16ms);
        }
        const std::vector<float> got = p.music().floats();
        const auto whole = audio::OwnSound::open(std::make_shared<formats::MemorySource>("test", file), true);
        std::vector<float> wanted;
        REQUIRE((*whole)->read(0, 44100, 1.0F, wanted));
        REQUIRE(got.size() >= wanted.size());
        const float gain = got[51] / wanted[51];
        bool same = true;
        for (std::size_t i = 0; i < wanted.size(); ++i) {
            same = same && std::abs(got[i] - wanted[i] * gain) < 0.0001F;
        }
        CHECK(same);
    }
}

TEST_CASE("own sounds: a piece loops without a seam and is read bit by bit", "[app][audio][own]") {
    Player p;
    // 441 periods in every second, so the end goes over into the beginning.
    write(p.root / "own-sounds" / "music" / "map-1.wav", test::wav({.rate = 44100, .seconds = 3.0}));
    p.look();
    p.start_own(1, true);
    const std::size_t second = std::size_t{44100} * sizeof(float);
    CHECK(p.music().samples.size() <= 3 * second);  // not the whole lead at once
    for (int n = 0; n < 100; ++n) {
        p.out->pass(16ms);
    }
    CHECK(p.music().samples.size() >= 60 * second);
    CHECK(p.music().samples.size() <= 61 * second);
    const std::vector<float> samples = p.music().floats();
    float jump = 0.0F;
    for (std::size_t i = 1; i < samples.size(); ++i) {
        jump = std::max(jump, std::abs(samples[i] - samples[i - 1]));
    }
    CHECK(jump < 0.02F);
    CHECK(p.out->music_playing());
    // One that does not loop ends.
    REQUIRE(p.out->start_music(1, false));
    for (int n = 0; n < 100; ++n) {
        p.out->pass(55ms);
    }
    CHECK(p.music().samples.size() == 3 * second);
    CHECK(p.out->music_playing());
    p.music().played = p.music().samples.size();
    p.out->pass(16ms);
    CHECK_FALSE(p.out->music_playing());
}

TEST_CASE("own sounds: music changes live when a file comes, goes or changes", "[app][audio][own]") {
    Player p;
    const auto settle = [&p] {
        for (int n = 0; n < 60; ++n) {
            p.out->pass(55ms);
        }
    };
    REQUIRE(p.out->start_music(1, true));
    settle();
    CHECK(p.music().format.kind == audio::SampleKind::u8);
    write(p.root / "own-sounds" / "music" / "map-1.wav", test::wav({.rate = 44100, .seconds = 2.0}));
    p.look();
    settle();
    CHECK(p.music().format == audio::PcmFormat{44100, 1, kOwn});
    CHECK(p.out->music_level() == 100);
    // The same file: what plays goes on.
    const std::size_t before = p.music().samples.size();
    p.look();
    settle();
    CHECK(p.music().samples.size() == before);
    // Less hiss is for the game's own sounds alone.
    p.out->set_features({.clean = true});
    CHECK(p.music().samples.size() == before);
    p.out->set_features({});
    p.session.comforts.own_sounds = false;
    p.look();
    settle();
    CHECK(p.music().format == audio::PcmFormat{22050, 1});
}

TEST_CASE("own sounds: a file that cannot be read any more leaves the game's own music", "[app][audio][own]") {
    Player p;
    // It says it is long and is cut behind our back, as when a drive is pulled out.
    struct Failing final : formats::ByteSource {
        [[nodiscard]] std::uint64_t size() const noexcept override { return bytes.size(); }
        [[nodiscard]] const std::string& name() const noexcept override { return label; }
        [[nodiscard]] formats::DiscStatus read(std::uint64_t at, std::span<std::uint8_t> out) const override {
            if (at + out.size() > bytes.size() || (*broken && at >= 44)) {
                return formats::DiscError{.message = "gone"};
            }
            std::ranges::copy(std::span{bytes}.subspan(static_cast<std::size_t>(at), out.size()), out.begin());
            return std::nullopt;
        }
        Bytes bytes = test::wav({.rate = 44100, .seconds = 90.0});
        std::string label = "failing";
        std::shared_ptr<bool> broken{};
    };
    const auto broken = std::make_shared<bool>(false);
    auto list = std::make_shared<audio::OwnSounds>();
    const auto open = [broken](bool music) -> std::shared_ptr<const audio::OwnSound> {
        auto file = std::make_shared<Failing>();
        if (!music) {
            file->bytes = test::wav({});
        }
        file->broken = broken;
        auto sound = audio::OwnSound::open(file, music);
        return sound ? *sound : nullptr;
    };
    list->music[1] = {.mark = "a", .open = [open] { return audio::OwnSounds::Opened{.sound = open(true)}; }};
    list->effects[kClick] = {.mark = "b", .open = [open] { return audio::OwnSounds::Opened{.sound = open(false)}; }};
    p.out->set_own_sounds(list);
    p.start_own(1, true);
    p.out->pass(16ms);
    CHECK(p.music().format.kind == kOwn);
    *broken = true;
    for (int n = 0; n < 60; ++n) {
        p.out->pass(55ms);
    }
    CHECK(p.music().format == audio::PcmFormat{22050, 1});
    CHECK(p.out->music_playing());
    CHECK(p.out->music_level() == 100);
    CHECK(p.effect(kClick).format == audio::PcmFormat{22050, 1});
}

TEST_CASE("own sounds: what cannot be used is told once, and the game's own is heard", "[app][audio][own]") {
    using Fault = formats::SoundFault;
    Player p;
    const auto good = test::wav({});
    write(p.root / "own-sounds" / "sounds" / "click.wav", {good.begin(), good.begin() + 500});
    write(p.root / "own-sounds" / "sounds" / "clik.wav", good);
    write(p.root / "own-sounds" / "sounds" / "button.mp3", good);
    write(p.root / "own-sounds" / "sounds" / "notes.txt", good);
    write(p.root / "own-sounds" / "music" / "map-1.wav", test::wav({.bits = 24, .seconds = 2.0}));
    CHECK_FALSE(app::find_own_sounds(p.options, p.session).sounds);
    p.look();
    CHECK(p.effect(kClick).format == audio::PcmFormat{22050, 1});
    REQUIRE(p.out->start_music(1, true));
    CHECK(p.music().format == audio::PcmFormat{22050, 1});
    // Whole sentences for each reason, in both languages.
    for (const Fault fault : {Fault::unreadable, Fault::unknown_name, Fault::other_kind, Fault::not_a_sound,
                              Fault::unsupported, Fault::cut_off, Fault::too_short, Fault::too_long}) {
        app::FileNotices notices;
        notices.add_sound(p.root / "own-sounds" / "sounds" / "click.wav", fault);
        notices.add_sound(p.root / "own-sounds" / "sounds" / "other.wav", fault);
        const auto notice = notices.take();
        REQUIRE(notice);
        CHECK(notices.empty());
        const std::string en = app::file_notice_text(*notice, Language::english);
        const std::string de = app::file_notice_text(*notice, Language::german);
        INFO(en << " / " << de);
        CHECK(en.starts_with("Your file click.wav cannot be played. "));
        CHECK(en.ends_with(" Until then you hear the sound of the game."));
        CHECK(de.starts_with("Deine Datei click.wav lässt sich nicht abspielen. "));
        CHECK(de.ends_with(" Bis dahin hörst du den Ton des Spiels."));
    }
}

// Every run-through begins as in a fresh program (tests/look_reset.cpp).
TEST_CASE("own sounds: a refused file that nobody was told of does not reach the next test (#2735)",
          "[app][audio][own]") {
    if (GENERATE(false, true)) {  // the second run-through is the next test
        CHECK_FALSE(app::take_refused_sound());
        CHECK_FALSE(app::take_refused_picture());
        CHECK_FALSE(app::picture_shown());
        return;
    }
    Player p;
    const auto leave = [&p](const std::string& name) {
        // Of a kind the game cannot play: a damaged one that was just written counts as not finished yet.
        write(p.root / "own-sounds" / "sounds" / "click.mp3", Bytes{1, 2, 3});
        static_cast<void>(app::find_own_sounds(p.options, p.session));
        write(app::own_pictures_folder(p.session.save_dir, app::OwnPicture::council) / name, Bytes{1, 2, 3});
        static_cast<void>(app::own_pictures(p.session, app::OwnPicture::council));
    };
    leave("a.jpg");
    CHECK(app::take_refused_sound());
    CHECK(app::take_refused_picture());
    leave("b.jpg");  // and nobody takes these
    app::note_picture_shown(true);
}

TEST_CASE("own sounds: a piece without one in the player's data is played and mixed in", "[app][audio][own]") {
    Player p;
    CHECK_FALSE(p.out->has_track(121));
    CHECK(p.out->has_track(1));
    auto list = std::make_shared<audio::OwnSounds>();
    list->music[121] = {
        .mark = "a", .open = [] {
            return audio::OwnSounds::Opened{
                .sound = *audio::OwnSound::open(
                    std::make_shared<formats::MemorySource>("test", test::wav({.seconds = 2.0})), true)};
        }};
    p.out->set_own_sounds(list);
    CHECK(p.out->has_track(121));
    CHECK(p.out->start_music(121, true));
}

TEST_CASE("own sounds: the player's music beside the folder of his saves is not ours", "[app][audio][own]") {
    Player p;
    for (const char* folder : {"music", "Music", "sounds"}) {
        write(p.root / folder / "Song.mp3", {1, 2, 3});
        write(p.root / folder / "holiday.wav", test::wav({}));
        write(p.root / folder / "click.wav", test::wav({}));
        write(p.root / folder / "map-1.wav", test::wav({.seconds = 2.0}));
    }
    CHECK_FALSE(app::find_own_sounds(p.options, p.session).sounds);
    CHECK(app::own_sounds_folder(p.root / "saves", true) == p.root / "own-sounds" / "music");
    CHECK(app::own_sounds_folder(p.root / "saves" / "", false) == p.root / "own-sounds" / "sounds");
    CHECK(app::own_sounds_folder({}, true).empty());
}

namespace {

// A mod whose files are packed, as an ordinary zip program does it, and old enough to be kept.
fs::path packed_mod(const Player& p, const std::string& id, const std::vector<std::pair<std::string, Tone>>& sounds) {
    auto content = test::mod_files(id, "");
    for (const auto& [name, tone] : sounds) {
        content.emplace_back(name, text_of(test::wav(tone)));
    }
    const fs::path file = p.root / "mods" / (id + ".ommod");
    test::write_mod(file, content, true);
    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours{1});
    return file;
}

}  // namespace

TEST_CASE("own sounds: a mod is read once, and those that are off not at all", "[app][audio][own][mods]") {
    Player p;
    for (const char* id : {"test.a", "test.b", "test.c"}) {
        packed_mod(p, id, {{"music/map-1.wav", {.seconds = 2.0}}});
    }
    int before = app::mods_read();
    const app::ModShelf shelf = app::look_at_mods(p.options, p.session);
    CHECK(app::mods_read() == before + 3);
    static_cast<void>(app::look_at_mods(p.options, p.session));
    CHECK(app::mods_read() == before + 3);
    // Another file with the name of a known one is read.
    packed_mod(p, "test.a", {{"music/map-1.wav", {.seconds = 2.5}}});
    static_cast<void>(app::look_at_mods(p.options, p.session));
    CHECK(app::mods_read() == before + 4);
    // For the sounds only the one that is on, also in a new place.
    fs::rename(p.root / "mods", p.root / "moved");
    p.options.mods_dir = (p.root / "moved").string();
    p.session.mods = {"test.b:" + shelf.files[1].digits(), "-test.c:" + shelf.files[2].digits()};
    before = app::mods_read();
    CHECK(app::find_own_sounds(p.options, p.session).sounds);
    CHECK(app::mods_read() == before + 1);
}

TEST_CASE("own sounds: a packed piece is unpacked bit by bit, once, and comes up when it is there",
          "[app][audio][own][mods]") {
    Player p;
    packed_mod(p, "test.packed",
               {{"music/map-1.wav", {.rate = 48000, .channels = 2, .seconds = 60.0}}, {"sounds/click.wav", {}}});
    p.session.mods = {"test.packed:" + app::look_at_mods(p.options, p.session).files[0].digits()};
    const auto list = app::find_own_sounds(p.options, p.session).sounds;
    REQUIRE(list);
    const auto* const entry = list->find(true, 1);
    REQUIRE(entry != nullptr);
    CHECK(entry->packed);
    const auto sound = entry->open().sound;
    REQUIRE(sound);
    CHECK(sound->state() == audio::OwnSound::State::more);  // its head is known, and no more than that is done
    int steps = 0;
    while (sound->prepare(0us) == audio::OwnSound::State::more) {
        ++steps;
    }
    CHECK(sound->state() == audio::OwnSound::State::ready);
    CHECK(steps > 100);  // 11 MB in pieces of 64 KB
    REQUIRE(entry->is_ready);
    entry->is_ready(sound);
    CHECK(entry->open().sound == sound);  // not once more
    CHECK(app::find_own_sounds(p.options, p.session).sounds->find(true, 1)->open().sound == sound);
    // The click is made ready before anybody clicks. Each pass works for a few milliseconds and does one piece at
    // least, so a slow machine (the sanitizers' one) needs several.
    p.out->set_own_sounds(list);
    for (int n = 0; n < 200; ++n) {
        p.out->pass(16ms);
    }
    CHECK(p.effect(kClick).format.kind == kOwn);
    CHECK_FALSE(app::take_refused_sound());
}

TEST_CASE("own sounds: while a piece is unpacked nothing is heard of it, and it does not end", "[app][audio][own]") {
    // An archive whose bytes come only when the test lets them.
    struct Slow final : formats::ByteSource {
        explicit Slow(Bytes b) : bytes(std::move(b)) {}
        [[nodiscard]] std::uint64_t size() const noexcept override { return bytes.size(); }
        [[nodiscard]] const std::string& name() const noexcept override { return label; }
        [[nodiscard]] formats::DiscStatus read(std::uint64_t at, std::span<std::uint8_t> out) const override {
            std::this_thread::sleep_for(wait);
            std::ranges::copy(std::span{bytes}.subspan(static_cast<std::size_t>(at), out.size()), out.begin());
            return std::nullopt;
        }
        Bytes bytes;
        std::string label = "slow";
        std::chrono::milliseconds wait{0};
    };
    for (const bool damaged : {false, true}) {
        CAPTURE(damaged);
        Player p;
        // Noise, which hardly packs: many pieces of input.
        Bytes file = test::wav({.rate = 48000, .channels = 2, .seconds = 8.0});
        std::uint32_t noise = 1;
        for (std::size_t i = 44; i < file.size(); i += 2) {
            noise = noise * 1664525U + 1013904223U;
            file[i] = static_cast<std::uint8_t>(noise >> 24);
        }
        Bytes zip = test::build_zip({{.name = "a.wav", .data = file, .deflated = test::packed_plainly(file)}});
        const auto archive = std::make_shared<Slow>(zip);
        const auto opened = formats::ZipArchive::open(archive);
        REQUIRE(opened);
        REQUIRE(opened->entries()[0].method == 8);
        formats::ZipEntry entry = opened->entries()[0];
        entry.crc32 += damaged ? 1U : 0U;
        const auto bytes = opened->look_into(entry);
        REQUIRE(bytes);
        const auto sound = audio::OwnSound::open(*bytes, true);
        REQUIRE(sound);
        archive->wait = 7ms;  // more than one pass has time for
        int told = 0;
        auto list = std::make_shared<audio::OwnSounds>();
        list->music[1] = {.mark = "a",
                          .open = [sound] { return audio::OwnSounds::Opened{.sound = *sound}; },
                          .packed = true,
                          .is_damaged = [&told](const formats::SoundProblem&) { ++told; }};
        p.out->set_own_sounds(list);
        REQUIRE(p.out->start_music(1, false));
        CHECK(p.music().samples.empty());
        CHECK(p.out->music_playing());
        int passes = 0;
        while (p.music().samples.empty() && passes < 1000) {
            CHECK(p.out->music_level() == 0);  // its way up waits, too
            p.out->pass(16ms);
            ++passes;
        }
        CHECK(passes > 5);
        CHECK(p.out->music_playing());
        CHECK(p.music().format.kind == (damaged ? audio::SampleKind::u8 : kOwn));
        CHECK(told == (damaged ? 1 : 0));
    }
}

TEST_CASE("own sounds: a piece with a short loud place is as loud at every start", "[app][audio][own]") {
    // Three minutes of quiet, and somewhere half a second that is not.
    const Tone quiet{.rate = 8000, .bits = 16, .seconds = 180.0, .strength = 0.03};
    const Tone gong{.rate = 8000, .bits = 16, .seconds = 0.5, .strength = 0.5};
    for (const double where : {0.0, 33.33, 95.1, 179.4}) {
        CAPTURE(where);
        Player p;
        Bytes file = test::wav(quiet);
        std::ranges::copy(test::tone_samples(gong),
                          file.begin() + 44 + 2 * static_cast<std::ptrdiff_t>(where * 8000.0));
        write(p.root / "own-sounds" / "music" / "map-1.wav", file);
        std::vector<float> first;
        for (int again = 0; again < 3; ++again) {
            p.look();
            p.start_own(1, true);
            const std::vector<float> now = p.music().floats();
            first = first.empty() ? now : first;
            const std::size_t both = std::min(first.size(), now.size());
            CHECK(std::equal(first.begin(), first.begin() + static_cast<std::ptrdiff_t>(both), now.begin()));
            p.out->stop_music();
            for (int n = 0; n < 60; ++n) {
                p.out->pass(55ms);
            }
        }
        // The loud place is as loud as the game's own music, not the quiet one.
        const float most = std::ranges::max(first);
        CHECK(most < (where == 0.0 ? 1.1F : 0.1F) * static_cast<float>(kGameLoud));
    }
}

TEST_CASE("own sounds: a file that fails while its piece fades out does not bring it back", "[app][audio][own]") {
    struct Failing final : formats::ByteSource {
        [[nodiscard]] std::uint64_t size() const noexcept override { return bytes.size(); }
        [[nodiscard]] const std::string& name() const noexcept override { return label; }
        [[nodiscard]] formats::DiscStatus read(std::uint64_t at, std::span<std::uint8_t> out) const override {
            if (broken) {
                return formats::DiscError{.message = "gone"};
            }
            std::ranges::copy(std::span{bytes}.subspan(static_cast<std::size_t>(at), out.size()), out.begin());
            return std::nullopt;
        }
        Bytes bytes = test::wav({.rate = 44100, .seconds = 90.0});
        std::string label = "failing";
        bool broken = false;
    };
    for (const bool next : {true, false}) {
        CAPTURE(next);
        Player p;
        const auto file = std::make_shared<Failing>();
        const auto sound = audio::OwnSound::open(file, true);
        REQUIRE(sound);
        auto list = std::make_shared<audio::OwnSounds>();
        list->music[1] = {.mark = "a", .open = [sound] { return audio::OwnSounds::Opened{.sound = *sound}; }};
        p.out->set_own_sounds(list);
        p.start_own(1, true);
        for (int n = 0; n < 8; ++n) {  // it is loud, and there is still something to read
            p.out->pass(55ms);
        }
        REQUIRE(p.out->music_level() == 100);
        if (next) {
            REQUIRE(p.out->start_music(8, true));
        } else {
            p.out->stop_music();  // a film comes
        }
        file->broken = true;
        for (int n = 0; n < 40; ++n) {
            p.out->pass(55ms);
        }
        CHECK(p.out->music_playing() == next);
        CHECK(p.music().opened == next);
        CHECK(p.out->music_level() == (next ? 100 : 0));
    }
}

TEST_CASE("own sounds: a file that is held for a moment is waited for, all together once", "[app][audio][own][files]") {
    Player p;
    const fs::path click = p.root / "own-sounds" / "sounds" / "click.wav";
    write(click, test::wav({}));
    {
        test::HeldFile held(click);
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        const test::LetGoAtFirstWait lets_go(held);
        const app::FoundSounds found = app::find_own_sounds(p.options, p.session);
        CHECK(lets_go.waits() >= 1);
        CHECK(found.sounds);
        CHECK_FALSE(found.held);
    }
    // Many of them that stay held cost one wait, not one each; and the game knows that it has to look again.
    std::vector<std::unique_ptr<test::HeldFile>> all;
    for (const char* name : {"click", "button", "beam-1", "beam-2", "beam-3", "beam-4"}) {
        const fs::path file = p.root / "own-sounds" / "sounds" / (std::string{name} + ".wav");
        write(file, test::wav({}));
        all.push_back(std::make_unique<test::HeldFile>(file));
    }
    app::FoundSounds found;
    std::set<InsteadOfWaiting::Until> ends;  // of the waits the program begins: one for all files (#2435)
    {
        const InsteadOfWaiting at_once([&ends](InsteadOfWaiting::Until until) {
            ends.insert(until);
            return false;
        });
        found = app::find_own_sounds(p.options, p.session);
        CHECK(ends.size() == 1);
        CHECK_FALSE(found.sounds);
        CHECK(found.held);
        ends.clear();
        found = app::find_own_sounds(p.options, p.session, 0ms);  // while the game runs
        CHECK(ends.empty());
        CHECK(found.held);
    }
    CHECK_FALSE(app::take_refused_sound());  // nothing is wrong with them
    all.clear();
    found = app::find_own_sounds(p.options, p.session, 0ms);
    REQUIRE(found.sounds);
    CHECK(found.sounds->effects.size() == 6);
    CHECK_FALSE(found.held);
}

TEST_CASE("own sounds: a piece that was left before it was ready does not hold its file", "[app][audio][own][mods]") {
    for (const bool damaged : {false, true}) {
        CAPTURE(damaged);
        Player p;
        const fs::path file =
            packed_mod(p, "test.left", {{"music/map-1.wav", {.rate = 48000, .channels = 2, .seconds = 60.0}}});
        if (damaged) {  // in the middle of its data: seen while it is unpacked
            std::fstream f(file, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(6'000'000);
            const std::string wrong(2000, '\xFF');
            f << wrong;
            f.close();
            fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours{1});
        }
        p.session.mods = {"test.left:" + app::look_at_mods(p.options, p.session).files[0].digits()};
        p.look();
        REQUIRE(p.out->start_music(1, true));
        for (int n = 0; n < (damaged ? 5000 : 1) && p.music().format.kind == kOwn; ++n) {
            p.out->pass(0us);
        }
        if (!damaged) {
            p.out->stop_music();
            p.out->pass(55ms);
        }
        std::error_code ec;
        CHECK(fs::remove(file, ec));
        CHECK_FALSE(ec);
        CHECK(app::take_refused_sound().has_value() == damaged);
    }
}

TEST_CASE("own sounds: a file that was saved anew is played as it is, and nobody calls it damaged",
          "[app][audio][own][files]") {
    Player p;
    const fs::path file = p.root / "own-sounds" / "music" / "map-1.wav";
    const auto old = [](const fs::path& f) {
        fs::last_write_time(f, fs::file_time_type::clock::now() - std::chrono::hours{1});
    };
    for (const double seconds : {1.5, 4.0}) {  // shorter and longer than at the look
        CAPTURE(seconds);
        write(file, test::wav({.seconds = 3.0}));
        old(file);
        p.look();
        write(file, test::wav({.seconds = seconds}));
        p.start_own(1, false);
        for (int n = 0; n < 40; ++n) {
            p.out->pass(55ms);
        }
        CHECK(p.music().format.kind == kOwn);
        CHECK(p.music().samples.size() == static_cast<std::size_t>(seconds * 22050.0) * sizeof(float));
        p.out->set_own_sounds(nullptr);
        p.out->stop_music();
        for (int n = 0; n < 40; ++n) {
            p.out->pass(55ms);
        }
    }
    // While an editor is still writing it is only half there. That is no fault, and it is looked for again.
    const Bytes whole = test::wav({.seconds = 3.0});
    write(file, {whole.begin(), whole.begin() + 5000});
    CHECK(app::find_own_sounds(p.options, p.session, 0ms).held);
    CHECK_FALSE(app::take_refused_sound());
    old(file);
    CHECK_FALSE(app::find_own_sounds(p.options, p.session, 0ms).held);
    fs::remove(file);
    // A mod that was replaced by another file while the game runs.
    const fs::path mod = packed_mod(p, "test.new", {{"music/map-1.wav", {.seconds = 5.0}}});
    p.session.mods = {"test.new:" + app::look_at_mods(p.options, p.session).files[0].digits()};
    static_cast<void>(app::take_refused_sound());
    p.look();
    write(mod, Bytes(3000, 1));
    REQUIRE(p.out->start_music(1, true));
    CHECK(p.music().format.kind == audio::SampleKind::u8);
    CHECK_FALSE(app::take_refused_sound());
}

TEST_CASE("own sounds: a mod whose packed sound is broken at its beginning is damaged, not held",
          "[app][audio][own][mods]") {
    Player p;
    const fs::path file = packed_mod(p, "test.broken", {{"sounds/click.wav", {}}});
    std::ifstream in(file, std::ios::binary);
    Bytes bytes{std::istreambuf_iterator<char>(in), {}};
    in.close();
    const std::string name = "sounds/click.wav";
    *std::ranges::search(bytes, name).end() = 0x07;  // a block of a kind that does not exist
    write(file, bytes);
    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours{1});
    const int before = app::mods_read();
    for (int n = 0; n < 2; ++n) {
        const app::ModShelf shelf = app::look_at_mods(p.options, p.session);
        REQUIRE(shelf.files.size() == 1);
        CHECK_FALSE(shelf.files[0].read.mod);
        REQUIRE(shelf.files[0].read.problems.size() == 1);
        CHECK_FALSE(shelf.files[0].read.problems[0].held);
        CHECK(shelf.files[0].read.problems[0].sentence(Language::english).find("damaged") != std::string::npos);
    }
    CHECK(app::mods_read() == before + 1);
}

TEST_CASE("own sounds: the same list once more changes nothing that is ready or has failed", "[app][audio][own]") {
    Player p;
    int opened = 0;
    const auto list = [&opened] {
        auto out = std::make_shared<audio::OwnSounds>();
        out->effects[kClick] = {.mark = "a", .open = [&opened] {
                                    ++opened;
                                    return audio::OwnSounds::Opened{
                                        .sound = *audio::OwnSound::open(
                                            std::make_shared<formats::MemorySource>("test", test::wav({})), false)};
                                }};
        out->music[1] = {.mark = "b", .open = [&opened] {
                             ++opened;
                             return audio::OwnSounds::Opened{};
                         }};
        return out;
    };
    p.out->set_own_sounds(list());
    CHECK(p.effect(kClick).format.kind == kOwn);
    REQUIRE(p.out->start_music(1, true));  // its file cannot be used: the game's own
    for (int n = 0; n < 20; ++n) {
        p.out->pass(55ms);
    }
    CHECK(opened == 2);
    const std::size_t played = p.music().samples.size();
    p.out->set_own_sounds(list());
    p.out->pass(55ms);
    CHECK(p.effect(kClick).format.kind == kOwn);
    CHECK(opened == 2);
    CHECK(p.out->music_level() == 100);
    CHECK(p.music().samples.size() >= played);
}

TEST_CASE("mods: of those that are off the window and a new game read only the heads (#1883)", "[app][mods][own]") {
    Player p;
    std::vector<std::string> digits;
    for (const char* id : {"test.a", "test.b", "test.c", "test.d"}) {
        packed_mod(p, id, {{"music/map-1.wav", {.seconds = 2.0}}});
    }
    for (const app::ModFile& f : app::look_at_mods(p.options, p.session).files) {
        digits.push_back(f.digits());
    }
    // As after a new start: nothing of this folder is known.
    fs::rename(p.root / "mods", p.root / "again");
    p.options.mods_dir = (p.root / "again").string();
    p.session.mods = {"test.b:" + digits[1], "-test.c:" + digits[2], "-test.gone:12345678", "test.lost:12345678"};
    int before = app::mods_read();
    CHECK(app::take_mods(p.options, p.session).find("test.lost") != std::string::npos);
    CHECK(app::mods_read() == before + 1);
    // Told and forgotten; what else he chose stays as it was, also what was not looked at.
    CHECK(p.session.mods ==
          std::vector<std::string>{"test.b:" + digits[1], "-test.c:" + digits[2], "-test.gone:12345678"});
    const auto shelf = std::make_shared<app::ModShelf>(app::look_at_mods(p.options, p.session, app::ModLook::heads));
    CHECK(app::mods_read() == before + 1);
    REQUIRE(shelf->files.size() == 4);
    CHECK(shelf->files[0].id() == "test.b");
    CHECK(shelf->files[1].digits() == digits[2]);  // as he had it
    auto rows = app::mod_rows(*shelf, p.session);
    CHECK_FALSE(rows[0].check.empty());
    CHECK(rows[1].check.empty());
    CHECK(rows[1].usable);
    CHECK(rows[1].text.find("Replaces 1 piece of music.") != std::string::npos);
    CHECK(rows[1].details.find("is being worked out") != std::string::npos);
    CHECK(rows[1].details.find("A folder") == std::string::npos);
    // The numbers come one after the other, without reading for the choice.
    const auto actions = app::mod_actions(p.session, shelf);
    int more = 0;
    for (int n = 0; n < 5000 && more < 3; ++n) {
        if (const auto now = actions.later()) {
            rows = *now;
            ++more;
        }
    }
    CHECK(more == 3);
    CHECK_FALSE(actions.later());
    CHECK_FALSE(rows[1].check.empty());
    CHECK(shelf->files[2].digits() == digits[0]);
    CHECK(shelf->files[3].digits() == digits[3]);
    CHECK(app::mods_read() == before + 1);
    // Whoever is switched on is read to its end first, and remembered with its own number.
    before = app::mods_read();
    rows = actions.toggle(3);
    CHECK(app::mods_read() == before + 1);
    CHECK(rows[3].on);
    CHECK(std::ranges::count(p.session.mods, "test.d:" + digits[3]) == 1);
    CHECK(std::ranges::count(p.session.mods, "-test.c:" + digits[2]) == 1);
}

TEST_CASE("own sounds: a FLAC file of the player is played like a WAV file", "[app][audio][own][flac]") {
    Player p;
    write(p.root / "own-sounds" / "sounds" / "click.flac",
          test::flac({.tone = {.rate = 44100, .channels = 2, .bits = 24, .strength = 0.9}}));
    // Of two files with one name one counts, and nobody is bothered.
    write(p.root / "own-sounds" / "sounds" / "click.wav", test::wav({.rate = 32000}));
    write(p.root / "own-sounds" / "music" / "map-1.FLAC", test::flac({.tone = {.rate = 44100, .seconds = 3.0}}));
    p.look();
    for (int n = 0; n < 500; ++n) {  // effects are decoded before anybody needs them
        p.out->pass(16ms);
    }
    const Sink& click = p.effect(kClick);
    CHECK(click.format == audio::PcmFormat{44100, 2, kOwn});
    const std::vector<float> samples = click.floats();
    CHECK(samples.size() == std::size_t{44100});
    CHECK(loud(samples, 2, 44100) == Approx(kGameLoud / std::sqrt(2.0)).epsilon(0.05));
    CHECK(p.effect(kClick, -2205).format.rate == 39690);
    // The piece loops without a seam, with the same lead as a WAV file.
    REQUIRE(p.out->start_music(1, true));
    for (int n = 0; n < 200; ++n) {
        p.out->pass(16ms);
    }
    CHECK(p.music().format == audio::PcmFormat{44100, 1, kOwn});
    const std::vector<float> music = p.music().floats();
    CHECK(music.size() >= std::size_t{60} * 44100);
    CHECK(music.size() <= std::size_t{61} * 44100);
    std::size_t wrong = 0;
    for (std::size_t i = std::size_t{3} * 44100; i < music.size(); ++i) {
        wrong += music[i] == music[i - std::size_t{3} * 44100] ? std::size_t{0} : std::size_t{1};
    }
    CHECK(wrong == 0);
    CHECK(loud(music, 1, 44100) == Approx(kGameLoud / std::sqrt(2.0)).epsilon(0.05));
    CHECK_FALSE(app::take_refused_sound());
}

TEST_CASE("own sounds: a FLAC file whose head does not say its length plays to its end", "[app][audio][own][flac]") {
    Player p;
    write(p.root / "own-sounds" / "music" / "map-1.flac",
          test::flac({.tone = {.rate = 44100, .seconds = 2.0}, .says_length = false}));
    p.look();
    REQUIRE(p.out->start_music(1, false));
    for (int n = 0; n < 50; ++n) {
        CHECK(p.out->music_playing());
        p.out->pass(16ms);
    }
    CHECK(p.music().samples.size() == std::size_t{2} * 44100 * sizeof(float));
    p.music().played = p.music().samples.size();
    p.out->pass(16ms);
    CHECK_FALSE(p.out->music_playing());
    // Without a device nobody looks how long it is: it does not last for ever.
    app::GameSound silent(&*p.files, true, 100, 100);
    silent.set_own_sounds(app::find_own_sounds(p.options, p.session).sounds);
    REQUIRE(silent.start_music(1, false));
    for (int n = 0; n < 10; ++n) {
        silent.tick();
    }
    CHECK_FALSE(silent.music_playing());
}

TEST_CASE("own sounds: a damaged FLAC file is told with its reason, and the game's own is heard",
          "[app][audio][own][flac]") {
    for (const bool music : {false, true}) {
        CAPTURE(music);
        Player p;
        Bytes bad = test::flac({.tone = {.rate = 44100, .seconds = 2.0}});
        bad[bad.size() - 1000] ^= 1;  // its head is good
        const fs::path file =
            p.root / "own-sounds" / (music ? "music" : "sounds") / (music ? "map-1.flac" : "click.flac");
        write(file, bad);
        const auto list = app::find_own_sounds(p.options, p.session).sounds;
        REQUIRE(list);  // nobody has gone through it yet
        std::optional<formats::SoundFault> told;
        auto watched = std::make_shared<audio::OwnSounds>(*list);
        for (auto* all : {&watched->music, &watched->effects}) {
            for (auto& [number, entry] : *all) {
                entry.is_damaged = [&told](const formats::SoundProblem& why) { told = why.fault; };
            }
        }
        p.out->set_own_sounds(watched);
        if (music) {
            REQUIRE(p.out->start_music(1, true));
        }
        for (int n = 0; n < 200; ++n) {
            p.out->pass(16ms);
        }
        CHECK(told == formats::SoundFault::cut_off);
        CHECK((music ? p.music() : p.effect(kClick)).format == audio::PcmFormat{22050, 1});
    }
}

TEST_CASE("own sounds: FLAC music goes on where it was on another device", "[app][audio][own][flac]") {
    Player p;
    p.out.reset();
    p.sinks.clear();
    std::string device;
    p.out.emplace(&*p.files,
                  app::SoundSystem{.stream =
                                       [&p] {
                                           auto sink = std::make_unique<Sink>();
                                           p.sinks.push_back(sink.get());
                                           return sink;
                                       },
                                   .voices = app::kRemakeVoices,
                                   .choose =
                                       [&](const std::string& name, bool) {
                                           device = name;
                                           if (!p.sinks.empty()) {
                                               p.sinks[0]->close();
                                           }
                                       }},
                  100, 100);
    // One slow wave, so no two places are the same.
    write(p.root / "own-sounds" / "music" / "map-1.flac",
          test::flac({.tone = {.rate = 8000, .seconds = 90.0, .pitch = 0.01}}));
    p.look();
    REQUIRE(p.out->start_music(1, true));
    p.hear(std::size_t{60} * 8000);
    const std::vector<float> before = p.music().floats();
    p.music().played = std::size_t{20} * 8000 * sizeof(float);  // so much was heard
    CHECK(p.out->choose_device("other"));
    CHECK(device == "other");
    p.hear(std::size_t{60} * 8000);
    const std::vector<float> after = p.music().floats();
    CHECK(after[0] == before[std::size_t{20} * 8000]);
    CHECK(after[8000] == before[std::size_t{21} * 8000]);
    CHECK(p.out->music_playing());
}

TEST_CASE("own sounds: a FLAC file that proves damaged while the piece before it goes down gives way to the game's own",
          "[app][audio][own][flac]") {
    for (const bool says_length : {false, true}) {
        CAPTURE(says_length);
        Player p;
        Bytes bad = test::flac({.tone = {.rate = 44100, .seconds = 2.0}, .says_length = says_length});
        bad[2000] ^= 1;  // early, so that it comes out during the fade
        write(p.root / "own-sounds" / "music" / "map-1.flac", bad);
        p.look();
        REQUIRE(p.out->start_music(2, true));
        for (int n = 0; n < 40; ++n) {
            p.out->pass(55ms);
        }
        REQUIRE(p.out->music_level() == 100);
        REQUIRE(p.out->start_music(1, true));
        for (int n = 0; n < 60; ++n) {
            p.out->pass(55ms);
        }
        CHECK(p.music().format == audio::PcmFormat{22050, 1});
        CHECK_FALSE(p.music().samples.empty());
        CHECK(p.out->music_level() == 100);
        const auto refused = app::take_refused_sound();
        REQUIRE(refused);
        CHECK(refused->fault == formats::SoundFault::cut_off);
        // Nothing was kept of it: with the list made anew it is looked at once more, and fails once more.
        p.out->set_own_sounds(nullptr);
        p.look();
        REQUIRE(p.out->start_music(1, true));
        for (int n = 0; n < 60; ++n) {
            p.out->pass(55ms);
        }
        CHECK(p.music().format == audio::PcmFormat{22050, 1});
    }
}

TEST_CASE("own sounds: FLAC goes before WAV, whatever the letters of the names", "[app][audio][own][flac]") {
    for (const char* wav : {"click.wav", "click.WAV", "Click.wav", "CLICK.WAV"}) {
        CAPTURE(wav);
        Player p;
        write(p.root / "own-sounds" / "sounds" / wav, test::wav({.rate = 32000}));
        write(p.root / "own-sounds" / "sounds" / "click.flac", test::flac({.tone = {.rate = 44100}}));
        const auto list = app::find_own_sounds(p.options, p.session).sounds;
        REQUIRE(list);
        const auto sound = list->find(false, kClick)->open().sound;
        REQUIRE(sound);
        CHECK(sound->shape().kind == formats::SoundKind::flac);
    }
}

TEST_CASE("own sounds: an OGG file is played, loops and begins at once the second time", "[app][audio][own][ogg]") {
    const auto seed = [](const std::string& name) {
        std::ifstream in(fs::path(OPENMOO2_SOURCE_DIR) / "tests" / "fuzz" / "sound-seeds" / name, std::ios::binary);
        return Bytes{std::istreambuf_iterator<char>(in), {}};
    };
    Player p;
    write(p.root / "own-sounds" / "sounds" / "click.ogg", seed("ogg-tone-mono.seed"));
    write(p.root / "own-sounds" / "music" / "map-1.ogg", seed("ogg-tone.seed"));  // 1.5 seconds
    p.look();
    for (int n = 0; n < 500; ++n) {
        p.out->pass(16ms);
    }
    const Sink& click = p.effect(kClick);
    CHECK(click.format == audio::PcmFormat{8000, 1, kOwn});
    CHECK(click.floats().size() == 4000);
    CHECK(loud(click.floats(), 1, 8000) == Approx(kGameLoud / std::sqrt(2.0)).epsilon(0.05));
    p.start_own(1, true);
    for (int n = 0; n < 200; ++n) {
        p.out->pass(16ms);
    }
    CHECK(p.music().format == audio::PcmFormat{44100, 2, kOwn});
    const std::vector<float> music = p.music().floats();
    const std::size_t round = std::size_t{66150} * 2;
    REQUIRE(music.size() >= std::size_t{60} * 44100 * 2);
    std::size_t wrong = 0;
    for (std::size_t i = round; i < music.size(); ++i) {
        wrong += music[i] == music[i - round] ? std::size_t{0} : std::size_t{1};
    }
    CHECK(wrong == 0);
    CHECK(loud(music, 2, 44100) == Approx(kGameLoud / std::sqrt(2.0)).epsilon(0.05));
    // Only its end tells how long it is; that is known now.
    p.out->stop_music();
    for (int n = 0; n < 40; ++n) {
        p.out->pass(55ms);
    }
    REQUIRE(p.out->start_music(1, true));
    CHECK_FALSE(p.music().samples.empty());
    CHECK_FALSE(app::take_refused_sound());
}

// Its head says nothing about the length, so only reading it finds it out: the window Mods then tells it (#2605).
TEST_CASE("own sounds: the window Mods says why a sound that proved too long is not played",
          "[app][audio][own][mods]") {
    Player p;
    const Bytes longer = test::flac({.tone = {.rate = 8000, .bits = 8, .seconds = 16.0}, .says_length = false});
    auto content = test::mod_files("test.long", "");
    content.emplace_back("sounds/click.flac", text_of(longer));
    const fs::path file = p.root / "mods" / "long.ommod";
    test::write_mod(file, content);
    p.session.mods = {"test.long:" + app::look_at_mods(p.options, p.session).files.at(0).digits()};
    const auto row = [&p](Language language) {
        p.session.language = language;
        return app::mod_rows(app::look_at_mods(p.options, p.session), p.session).at(0);
    };
    CHECK(row(Language::english).text.find("Not played") == std::string::npos);  // nobody has read it yet
    p.look();
    for (int n = 0; n < 2000; ++n) {
        p.out->pass(16ms);
    }
    const auto english = row(Language::english);
    INFO(english.text);
    CHECK(english.usable);
    CHECK(english.text.find("Not played: sounds/click.flac: the sound is longer than 15 seconds") != std::string::npos);
    CHECK(english.details.find("longer than 15 seconds") != std::string::npos);
    CHECK(row(Language::german).text.find("Wird nicht gespielt: sounds/click.flac: der Ton ist") != std::string::npos);
    // Another file in its place has none of that.
    content.back().second = text_of(test::flac({.tone = {.rate = 8000, .bits = 8, .seconds = 1.0}}));
    test::write_mod(file, content);
    p.session.mods = {"test.long:" + app::look_at_mods(p.options, p.session).files.at(0).digits()};
    CHECK(row(Language::english).text.find("Not played") == std::string::npos);
}

// ---- the list in the game (#2979) ----

namespace {

// The list as the window gets it, after a look at the folders and mods.
ui::OwnFileList listed(const Player& p, Language language = Language::english) {
    return app::own_sound_list(app::find_own_sounds(p.options, p.session), p.root / "own-sounds", language);
}
// The line with this title, and the group it stands in.
struct Line {
    const ui::OwnFileRow* row = nullptr;
    std::string group{};
};
Line line_of(const ui::OwnFileList& list, std::string_view title) {
    Line out;
    std::string group;
    for (const ui::OwnFileRow& row : list.rows) {
        if (row.kind == ui::OwnFileRow::Kind::heading) {
            group = row.title;
        } else if (row.title == title && out.row == nullptr) {
            out = {.row = &row, .group = group};
        }
    }
    INFO(title);
    REQUIRE(out.row != nullptr);
    return out;
}
constexpr std::string_view kClickTitle = "A click on a line, a star, a switch";
bool says(const ui::OwnFileRow& row, std::string_view words) {
    return row.text.find(words) != std::string::npos;
}

}  // namespace

TEST_CASE("own sounds: the list names every piece and sound, and which file of whom counts (#2979)",
          "[app][audio][own][ownlist]") {
    Player p;
    const std::size_t places = formats::sound_places().size();
    {  // nothing of the player's: every line is the game's own and says which name a file would need
        const ui::OwnFileList list = listed(p);
        CHECK(list.rows.size() == places + 1);
        const Line click = line_of(list, kClickTitle);
        CHECK(click.row->kind == ui::OwnFileRow::Kind::game);
        CHECK(click.row->side == "click");
        CHECK(says(*click.row, "click.wav"));
        CHECK(list.sum == "Replaced: 0 of 28 pieces of music, 0 of 51 sounds. Not used: 0.");
        CHECK(list.folder.ends_with("(not there yet)"));
    }
    write(p.root / "own-sounds" / "sounds" / "click.wav", test::wav({}));
    p.add_mod("test.sounds", "music/map-1.wav", {.seconds = 2.0});
    const ui::OwnFileList list = listed(p);
    CHECK(list.rows.size() == places + 2);  // each place once, and two headings
    CHECK(list.sum == "Replaced: 1 of 28 pieces of music, 1 of 51 sounds. Not used: 0.");
    CHECK_FALSE(list.folder.ends_with("(not there yet)"));
    const Line click = line_of(list, kClickTitle);
    CHECK(click.group == "In use");
    CHECK(click.row->side == "click.wav");
    const auto mod =
        std::ranges::find_if(list.rows, [](const ui::OwnFileRow& r) { return r.side.starts_with("Mod "); });
    REQUIRE(mod != list.rows.end());
    CHECK(mod->kind == ui::OwnFileRow::Kind::used);
    CHECK(says(*mod, "music/map-1.wav of the mod "));
    // The list and the game say the same.
    const auto found = app::find_own_sounds(p.options, p.session);
    REQUIRE(found.sounds);
    CHECK(static_cast<std::size_t>(std::ranges::count(list.rows, ui::OwnFileRow::Kind::used, &ui::OwnFileRow::kind)) ==
          found.sounds->music.size() + found.sounds->effects.size());
}

TEST_CASE("own sounds: the list says why a file is not used (#2979)", "[app][audio][own][ownlist]") {
    Player p;
    const fs::path sounds = p.root / "own-sounds" / "sounds";
    const auto old = fs::file_time_type::clock::now() - std::chrono::hours{1};  // nobody writes them any more
    const auto put = [&](const std::string& name, const Bytes& bytes) {
        write(sounds / name, bytes);
        fs::last_write_time(sounds / name, old);
    };
    put("click.wav", test::wav({}));
    put("klick.wav", test::wav({}));
    put("button.mp3", {1, 2, 3});
    put("volume.wav", Bytes{'n', 'o', ' ', 's', 'o', 'u', 'n', 'd'});
    put("beam-1.wav", test::wav({.seconds = 20.0}));
    put("notes.txt", {1});  // no sound at all: his own business
    p.add_mod("test.sounds", "sounds/click.wav", {});
    for (const Language language : {Language::english, Language::german}) {
        const bool de = language == Language::german;
        const ui::OwnFileList list = listed(p, language);
        const std::string_view group = de ? "Nicht verwendet" : "Not used";
        const auto check = [&](std::string_view title, std::string_view side, std::string_view words) {
            const Line line = line_of(list, title);
            CHECK(line.group == group);
            CHECK(line.row->kind == ui::OwnFileRow::Kind::unused);
            CHECK(line.row->side == side);
            INFO(line.row->text);
            CHECK(says(*line.row, words));
        };
        check("klick.wav", de ? "unbekannter Name" : "unknown name",
              de ? "keinen Ton mit diesem Namen" : "no sound of this name");
        check("button.mp3", de ? "andere Dateiart" : "another kind of file", "WAV, FLAC");
        check("volume.wav", de ? "andere Dateiart" : "another kind of file", "WAV");
        check("beam-1.wav", de ? "zu lang" : "too long", "20");
        const auto covered = std::ranges::find_if(
            list.rows, [](const ui::OwnFileRow& r) { return r.title.starts_with("sounds/click.wav "); });
        REQUIRE(covered != list.rows.end());
        CHECK(covered->kind == ui::OwnFileRow::Kind::unused);
        CHECK(says(*covered, de ? "gehen denen der Mods vor" : "go before those of mods"));
        for (const ui::OwnFileRow& row : list.rows) {
            CHECK(row.title != "notes.txt");
            CHECK((row.kind == ui::OwnFileRow::Kind::heading || !row.text.empty()));
        }
        CHECK(list.sum.ends_with(": 5."));
    }
    // Two files of one name in the folder: FLAC goes first, the other one is named with the reason.
    put("click.flac", test::flac({.tone = {.seconds = 0.2}}));
    const ui::OwnFileList list = listed(p);
    CHECK(line_of(list, kClickTitle).row->side == "click.flac");
    const Line wav = line_of(list, "click.wav");
    CHECK(wav.group == "Not used");
    CHECK(says(*wav.row, "Instead counts: click.flac"));
}

TEST_CASE("own sounds: of three files for one sound the list names the one that counts (#2979)",
          "[app][audio][own][ownlist]") {
    Player p;
    p.add_mod("test.one", "sounds/click.wav", {});
    p.add_mod("test.two", "sounds/click.wav", {});
    const fs::path own = p.root / "own-sounds" / "sounds" / "click.wav";
    write(own, test::wav({}));
    fs::last_write_time(own, fs::file_time_type::clock::now() - std::chrono::hours{1});
    const ui::OwnFileList list = listed(p);
    int of_mods = 0;
    for (const ui::OwnFileRow& row : list.rows) {
        if (row.title.starts_with("sounds/click.wav ")) {
            ++of_mods;
            INFO(row.title << ": " << row.text);
            CHECK(row.kind == ui::OwnFileRow::Kind::unused);
            CHECK(says(row, "Instead counts: click.wav. Files in your own folder go before those of mods."));
        }
    }
    CHECK(of_mods == 2);
}

TEST_CASE("own sounds: one that proves damaged only when it is played stands in the list afterwards (#2979)",
          "[app][audio][own][ownlist]") {
    Player p;
    const fs::path file = p.root / "own-sounds" / "sounds" / "click.flac";
    Bytes bytes = test::flac({.tone = {.seconds = 0.4}});
    for (std::size_t i = bytes.size() / 2; i < bytes.size(); ++i) {  // its head stays good
        bytes[i] = 0;
    }
    write(file, bytes);
    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours{1});
    CHECK(line_of(listed(p), kClickTitle).group == "In use");
    p.look();
    for (int n = 0; n < 5000 && !app::found_wrong(file, {}); ++n) {
        p.out->pass(0us);
    }
    REQUIRE(app::found_wrong(file, {}));
    const ui::OwnFileList list = listed(p);
    CHECK(line_of(list, kClickTitle).group == "The game's own");
    const Line line = line_of(list, "click.flac");
    CHECK(line.group == "Not used");
    CHECK(says(*line.row, "turned out to be unusable"));
}

TEST_CASE("own sounds: the list plays nothing, and with the switch off or in Classic it looks nowhere (#2979)",
          "[app][audio][own][ownlist]") {
    Player p;
    write(p.root / "own-sounds" / "sounds" / "click.wav", test::wav({}));
    p.look();
    const auto silent = [&p] {
        return std::ranges::all_of(p.sinks, [](const Sink* s) { return !s->opened && s->samples.empty(); });
    };
    REQUIRE(silent());
    p.look();  // what the window does when it opens
    CHECK(listed(p).rows.size() > 1);
    for (int n = 0; n < 200; ++n) {
        p.out->pass(16ms);
    }
    CHECK(silent());
    p.session.comforts.own_sounds = false;
    const ui::OwnFileList off = listed(p);
    CHECK(off.sum.find("is off") != std::string::npos);
    CHECK(std::ranges::none_of(off.rows, [](const ui::OwnFileRow& r) { return r.kind == ui::OwnFileRow::Kind::used; }));
    CHECK(line_of(off, kClickTitle).group == "The game's own");
    // Classic: no window, and nobody is asked to look.
    p.session.comforts.own_sounds = true;
    p.session.program_mode = save::SidecarMode::classic;
    int looks = 0;
    app::SettingsHost host;
    host.look_at_sounds = [&looks] { return ++looks, app::FoundSounds{}; };
    host.look_at_pointers = [&looks] { return ++looks, app::OwnPointers{}; };
    CHECK_FALSE(app::open_own_files(p.session, host, ui::OwnFilesPage::sounds));
    CHECK_FALSE(app::open_own_files(p.session, host, ui::OwnFilesPage::pictures));
    CHECK(looks == 0);
    CHECK_FALSE(app::find_own_sounds(p.options, p.session).looked);
}
