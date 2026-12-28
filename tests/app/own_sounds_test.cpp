// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Music and sounds of mods and of the player in place of the game's (#1883): which files count, how they are played,
// and that a missing, damaged or vanished one leaves the game's own. Made-up tones; nothing is heard, no game data.
#include "openmoo2/app/own_sounds.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../src/app/src/game_sound.hpp"
#include "../formats/lbx_builder.hpp"
#include "../formats/wav_builder.hpp"
#include "../held_file.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/mod_choice.hpp"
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
        format = f;
        opened = true;
        samples.clear();
        played = 0;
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
        std::memcpy(out.data(), samples.data(), out.size() * sizeof(float));
        return out;
    }
    audio::PcmFormat format{};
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
    [[nodiscard]] Sink& music() { return *sinks[0]; }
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
    return audio::loudness(samples.size() / channels, rate, [&](std::uint64_t first, std::size_t count) {
        const auto at = samples.begin() + static_cast<std::ptrdiff_t>(first * channels);
        return std::vector<float>(at, at + static_cast<std::ptrdiff_t>(count * channels));
    });
}

}  // namespace

TEST_CASE("own sounds: a file of the player is played with its own speed, as loud as the sound it replaces",
          "[app][audio][own]") {
    Player p;
    CHECK(p.effect(kClick).format == audio::PcmFormat{22050, 1});  // nothing there: the game's own
    for (const std::uint32_t rate : {22050U, 44100U, 48000U}) {
        for (const std::uint16_t channels : {std::uint16_t{1}, std::uint16_t{2}}) {
            for (const std::uint16_t bits : {std::uint16_t{8}, std::uint16_t{16}}) {
                CAPTURE(rate, channels, bits);
                write(p.root / "own-sounds" / "sounds" / "Click.WAV",
                      test::wav({.rate = rate, .channels = channels, .bits = bits, .strength = 0.9}));
                p.look();
                const Sink& sink = p.effect(kClick);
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
    CHECK(p.effect(kClick, -2205).format.rate == 39690);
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
        const auto [own, rate] = sides(kBeam);
        CHECK(rate == 44100);
        CHECK(own[0] == Approx(game[0]).epsilon(0.05));
        CHECK(own[1] == Approx(game[1]).epsilon(0.05));
        // Without a place it is as its author made it.
        CHECK(p.effect(kBeam).format == audio::PcmFormat{44100, channels, kOwn});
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
        REQUIRE(p.out->start_music(1, true));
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
    REQUIRE(p.out->start_music(1, true));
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
    REQUIRE(p.out->start_music(1, true));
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
    write(p.root / "own-sounds" / "sounds" / "button.ogg", good);
    write(p.root / "own-sounds" / "sounds" / "notes.txt", good);
    write(p.root / "own-sounds" / "music" / "map-1.wav", test::wav({.bits = 24, .seconds = 2.0}));
    CHECK_FALSE(app::find_own_sounds(p.options, p.session).sounds);
    p.look();
    CHECK(p.effect(kClick).format == audio::PcmFormat{22050, 1});
    REQUIRE(p.out->start_music(1, true));
    CHECK(p.music().format == audio::PcmFormat{22050, 1});
    // Whole sentences for each reason, in both languages.
    for (const Fault fault : {Fault::unreadable, Fault::unknown_name, Fault::other_kind, Fault::not_a_wav,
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
    CHECK(steps > 100);                   // 11 MB in pieces of 64 KB
    CHECK(entry->open().sound == sound);  // not once more
    CHECK(app::find_own_sounds(p.options, p.session).sounds->find(true, 1)->open().sound == sound);
    // The click is made ready before anybody clicks.
    p.out->set_own_sounds(list);
    p.out->pass(16ms);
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
                          .is_damaged = [&told] { ++told; }};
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

TEST_CASE("own sounds: silence at the places that are looked at does not make the rest loud", "[audio][own]") {
    // Ten minutes at full scale, silent for 50 ms wherever a look at fixed places would go.
    for (const std::uint64_t windows : {100U, 300U}) {
        CAPTURE(windows);
        Tone t{.rate = 8000, .bits = 8, .seconds = 600.0, .strength = 1.0};
        Bytes file = test::wav(t);
        const std::uint64_t length = t.rate / 20, all = 600 * 20;
        for (std::uint64_t n = 0; n < windows; ++n) {
            const auto at = static_cast<std::ptrdiff_t>(44 + n * all / windows * length);
            std::fill_n(file.begin() + at, length, std::uint8_t{128});
        }
        const auto sound = audio::OwnSound::open(std::make_shared<formats::MemorySource>("test", file), true);
        REQUIRE(sound);
        for (int again = 0; again < 5; ++again) {
            CHECK(audio::gain_for((*sound)->loudness(), 0.1) == Approx(0.1 * std::sqrt(2.0)).epsilon(0.05));
        }
    }
    // An effect is looked at whole: one loud moment in the middle counts.
    Bytes effect = test::wav({.rate = 8000, .bits = 8, .seconds = 15.0, .strength = 0.0});
    const Bytes loud_part = test::tone_samples({.rate = 8000, .bits = 8, .seconds = 0.05, .strength = 1.0});
    std::ranges::copy(loud_part, effect.begin() + 44 + 400 * 157);
    const auto sound = audio::OwnSound::open(std::make_shared<formats::MemorySource>("test", effect), false);
    REQUIRE(sound);
    CHECK((*sound)->loudness() > 0.6);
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
        REQUIRE(p.out->start_music(1, true));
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
        std::thread other([&held] {
            std::this_thread::sleep_for(200ms);
            held.release();
        });
        const app::FoundSounds found = app::find_own_sounds(p.options, p.session);
        other.join();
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
    auto start = std::chrono::steady_clock::now();
    app::FoundSounds found = app::find_own_sounds(p.options, p.session);
    CHECK(std::chrono::steady_clock::now() - start < 2500ms);
    CHECK_FALSE(found.sounds);
    CHECK(found.held);
    start = std::chrono::steady_clock::now();
    found = app::find_own_sounds(p.options, p.session, 0ms);  // while the game runs
    CHECK(std::chrono::steady_clock::now() - start < 500ms);
    CHECK(found.held);
    CHECK_FALSE(app::take_refused_sound());  // nothing is wrong with them
    all.clear();
    found = app::find_own_sounds(p.options, p.session, 0ms);
    REQUIRE(found.sounds);
    CHECK(found.sounds->effects.size() == 6);
    CHECK_FALSE(found.held);
}
