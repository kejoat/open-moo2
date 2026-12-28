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
#include <utility>
#include <vector>

#include "../../src/app/src/game_sound.hpp"
#include "../formats/lbx_builder.hpp"
#include "../formats/wav_builder.hpp"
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

    void look() { out->set_own_sounds(app::find_own_sounds(options, session)); }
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
                write(p.root / "sounds" / "Click.WAV",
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
    write(p.root / "sounds" / "click.wav", test::wav({.rate = 44100}));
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
        write(p.root / "sounds" / "beam-1.wav", test::wav({.rate = 44100, .channels = channels, .strength = 0.9}));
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
    write(p.root / "sounds" / "click.wav", test::wav({}));
    p.add_mod("test.sounds", "music/map-1.wav", {.seconds = 2.0});
    REQUIRE(app::find_own_sounds(p.options, p.session));
    p.session.comforts.own_sounds = false;
    CHECK_FALSE(app::find_own_sounds(p.options, p.session));
    p.session.comforts.own_sounds = true;
    p.session.program_mode = save::SidecarMode::classic;
    const int looks = app::mod_folder_looks();
    CHECK_FALSE(app::find_own_sounds(p.options, p.session));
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
    write(p.root / "sounds" / "click.wav", test::wav({.rate = 48000}));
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
            test::write_mod(path, content);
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
    write(p.root / "music" / "map-1.wav", test::wav({.rate = 44100, .seconds = 3.0}));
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
    write(p.root / "music" / "map-1.wav", test::wav({.rate = 44100, .seconds = 2.0}));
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
    list->music[1] = {.mark = "a", .open = [open] { return open(true); }};
    list->effects[kClick] = {.mark = "b", .open = [open] { return open(false); }};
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
    write(p.root / "sounds" / "click.wav", {good.begin(), good.begin() + 500});
    write(p.root / "sounds" / "clik.wav", good);
    write(p.root / "sounds" / "button.ogg", good);
    write(p.root / "sounds" / "notes.txt", good);
    write(p.root / "music" / "map-1.wav", test::wav({.bits = 24, .seconds = 2.0}));
    CHECK_FALSE(app::find_own_sounds(p.options, p.session));
    p.look();
    CHECK(p.effect(kClick).format == audio::PcmFormat{22050, 1});
    REQUIRE(p.out->start_music(1, true));
    CHECK(p.music().format == audio::PcmFormat{22050, 1});
    // Whole sentences for each reason, in both languages.
    for (const Fault fault : {Fault::unreadable, Fault::unknown_name, Fault::other_kind, Fault::not_a_wav,
                              Fault::unsupported, Fault::cut_off, Fault::too_short, Fault::too_long}) {
        app::FileNotices notices;
        notices.add_sound(p.root / "sounds" / "click.wav", fault);
        notices.add_sound(p.root / "sounds" / "other.wav", fault);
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
    list->music[121] = {.mark = "a", .open = [] {
                            return *audio::OwnSound::open(
                                std::make_shared<formats::MemorySource>("test", test::wav({.seconds = 2.0})), true);
                        }};
    p.out->set_own_sounds(list);
    CHECK(p.out->has_track(121));
    CHECK(p.out->start_music(121, true));
}
