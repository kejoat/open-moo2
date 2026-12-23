// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Sound views of the viewer (issue #69): the name list of SOUND.LBX (entry 0) with play of every sound, and one view
// for every WAV entry (sound effects, music tracks): format, length, chunk list, waveform and play/stop through the
// audio device. The model's device is silent unless a program sets a real one (--mute, tests and headless runs never
// do).
#include <algorithm>
#include <cmath>
#include <format>

#include "openmoo2/audio/audio.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/sound.hpp"
#include "openmoo2/viewer/mini_font.hpp"
#include "views.hpp"

namespace openmoo2::viewer {
namespace {

// Size of the drawn waveform.
constexpr std::int32_t kWaveW = 608;
constexpr std::int32_t kWaveH = 100;

// The three archives with sounds, and a duration as text.
bool is_sound_archive(const std::string& name) {
    const std::string n = upper_ascii(name);
    return n == "SOUND.LBX" || n == "STREAM.LBX" || n == "STREAMHD.LBX";
}

std::string seconds_text(double s) {
    return std::format("{:.2f} s", s);
}

// Starts and stops one clip on the device and follows its state in time; stops the sound when the view goes away.
class ClipPlayer {
public:
    explicit ClipPlayer(audio::AudioDevice* device) : device_(device) {}
    ~ClipPlayer() { stop(); }
    ClipPlayer(const ClipPlayer&) = delete;
    ClipPlayer& operator=(const ClipPlayer&) = delete;

    void play(const audio::PcmClip& clip) {
        error_.clear();
        elapsed_ms_ = 0;
        length_ms_ = static_cast<std::uint32_t>(clip.seconds() * 1000.0);
        active_ = device_->play(clip, error_);
        OPENMOO2_LOG_DEBUG("viewer", "play clip of {} ms: {}{}", length_ms_, active_ ? "started" : "refused: ", error_);
    }
    void fail(std::string message) {
        stop();
        error_ = std::move(message);
    }
    void stop() {
        if (active_) {
            device_->stop();
        }
        active_ = false;
        elapsed_ms_ = 0;
    }
    void tick(std::uint32_t ms) {
        if (!active_) {
            return;
        }
        elapsed_ms_ += ms;
        if (!device_->playing()) {
            // The device ran out of data (or the clip is gone): back to the stopped state.
            active_ = false;
            elapsed_ms_ = 0;
        }
    }
    [[nodiscard]] bool active() const noexcept { return active_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] std::uint32_t elapsed_ms() const noexcept { return std::min(elapsed_ms_, length_ms_); }
    [[nodiscard]] std::uint32_t length_ms() const noexcept { return length_ms_; }
    [[nodiscard]] bool muted() const noexcept { return device_->muted(); }
    [[nodiscard]] std::string state() const {
        if (!error_.empty()) {
            return "cannot play: " + error_;
        }
        if (active_) {
            return std::format("playing {} / {}{}", seconds_text(elapsed_ms() / 1000.0),
                               seconds_text(length_ms_ / 1000.0), muted() ? " (muted)" : "");
        }
        return muted() ? "stopped (muted: no sound)" : "stopped";
    }

private:
    audio::AudioDevice* device_;
    bool active_ = false;
    std::uint32_t elapsed_ms_ = 0;
    std::uint32_t length_ms_ = 0;
    std::string error_;
};

// Peak (min, max) per pixel column of the samples, 0..255 with 128 = silence.
std::vector<std::pair<std::uint8_t, std::uint8_t>> waveform(const audio::PcmClip& clip, std::size_t columns) {
    std::vector<std::pair<std::uint8_t, std::uint8_t>> out;
    const std::size_t fb = clip.frame_bytes();
    const std::size_t frames = fb == 0 ? 0 : clip.data.size() / fb;
    if (frames == 0 || columns == 0) {
        return out;
    }
    const auto sample = [&](std::size_t frame) -> int {
        const std::size_t o = frame * fb;
        if (clip.bits == 8) {
            return clip.data[o];
        }
        const int v = static_cast<std::int16_t>(clip.data[o] | (clip.data[o + 1] << 8));
        return (v >> 8) + 128;
    };
    for (std::size_t c = 0; c < columns; ++c) {
        const std::size_t from = c * frames / columns;
        const std::size_t to = std::max(from + 1, (c + 1) * frames / columns);
        int lo = 255;
        int hi = 0;
        for (std::size_t f = from; f < std::min(to, frames); ++f) {
            const int v = sample(f);
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        out.emplace_back(static_cast<std::uint8_t>(std::min(lo, hi)), static_cast<std::uint8_t>(hi));
    }
    return out;
}

// The name list of SOUND.LBX (entry 0) read from the archive itself; empty when the archive has no entry 0.
std::vector<std::string> names_of(const OpenArchive& archive) {
    if (upper_ascii(archive.name) != "SOUND.LBX" || archive.file.archive.count() == 0) {
        return {};
    }
    return formats::sound_names(archive.file.archive.entries[0]);
}

// One sound: format, waveform and play position.
class SoundView final : public EntryView {
public:
    SoundView(const EntryContext& c, formats::WavInfo info, audio::PcmClip clip, std::string title)
        : archive_(c.archive),
          info_(std::move(info)),
          clip_(clip),
          title_(std::move(title)),
          wave_(waveform(clip, kWaveW)),
          player_(c.audio) {}

    void draw(ViewCanvas& t) override {
        t.palette = ui_palette();
        t.canvas.fill(0);
        std::int32_t y = 4;
        const auto line = [&](const std::string& s, std::uint8_t colour = 1) {
            draw_text(t.canvas, 16, y, s, colour);
            y += 14;
        };
        line(title_, 4);
        line(std::format("{} Hz, {} channel{}, {} bit, {} data bytes, {}", info_.rate, info_.channels,
                         info_.channels == 1 ? "" : "s", info_.bits, info_.data_bytes, seconds_text(info_.seconds())));
        line(std::format("chunks: {}", chunk_text()), 2);
        line(std::format("RIFF length {} the entry size", info_.riff_size_ok ? "matches" : "does not match"), 2);
        y += 6;
        // Waveform frame and the play position.
        const std::int32_t x0 = 16;
        t.canvas.fill_rect({x0 - 1, y - 1, kWaveW + 2, kWaveH + 2}, 3);
        t.canvas.fill_rect({x0, y, kWaveW, kWaveH}, 0);
        t.canvas.fill_rect({x0, y + kWaveH / 2, kWaveW, 1}, 3);
        for (std::size_t c = 0; c < wave_.size(); ++c) {
            const std::int32_t top = y + (255 - wave_[c].second) * (kWaveH - 1) / 255;
            const std::int32_t bottom = y + (255 - wave_[c].first) * (kWaveH - 1) / 255;
            t.canvas.fill_rect({x0 + static_cast<std::int32_t>(c), top, 1, std::max(1, bottom - top + 1)}, 1);
        }
        if (player_.active() && player_.length_ms() > 0) {
            const std::int32_t px = x0 + static_cast<std::int32_t>(static_cast<std::int64_t>(player_.elapsed_ms()) *
                                                                   (kWaveW - 1) / player_.length_ms());
            t.canvas.fill_rect({px, y, 1, kWaveH}, 4);
        }
        y += kWaveH + 10;
        line(player_.state(), player_.error().empty() ? 4 : 1);
        line("Space play / stop    Enter play again from the start    F1 help", 2);
    }

    bool on_key(KeyPress k) override {
        if (k.key == Key::space) {
            if (player_.active()) {
                player_.stop();
            } else {
                player_.play(clip_);
            }
            return true;
        }
        if (k.key == Key::enter) {
            player_.play(clip_);
            return true;
        }
        return false;
    }

    void tick(std::uint32_t ms) override { player_.tick(ms); }

    [[nodiscard]] std::string status() const override {
        return std::format("{}, {} Hz {} bit {}, {}, {}", title_, info_.rate, info_.bits,
                           info_.channels == 1 ? "mono" : "stereo", seconds_text(info_.seconds()), player_.state());
    }

    [[nodiscard]] std::vector<std::string> help() const override {
        return {"SOUND", "Space  play / stop    Enter  play again from the start",
                "Waveform = sample peaks; the yellow line is the play position.",
                "With --mute, in tests and headless runs the clip is only simulated."};
    }

private:
    [[nodiscard]] std::string chunk_text() const {
        std::string s;
        for (const formats::WavChunk& ch : info_.chunks) {
            s += std::format("{}({}) ", ch.tag, ch.size);
        }
        return s;
    }

    ArchiveHandle archive_;
    formats::WavInfo info_;
    audio::PcmClip clip_;
    std::string title_;
    std::vector<std::pair<std::uint8_t, std::uint8_t>> wave_;
    ClipPlayer player_;
};

// The name list of the sound effects, each playable.
class SoundListView final : public EntryView {
public:
    SoundListView(const EntryContext& c, std::vector<std::string> names)
        : archive_(c.archive), names_(std::move(names)), player_(c.audio) {
        for (std::size_t i = 0; i < names_.size(); ++i) {
            const std::size_t entry = i + 1;
            Row r;
            if (entry < archive_->file.archive.count()) {
                if (auto info = formats::parse_wav(archive_->file.archive.entries[entry])) {
                    r.info = std::format("{} Hz {} bit {}", info->rate, info->bits, seconds_text(info->seconds()));
                } else {
                    r.info = "not a WAV";
                }
            } else {
                r.info = "no entry";
            }
            rows_.push_back(std::move(r));
        }
    }

    void draw(ViewCanvas& t) override {
        t.palette = ui_palette();
        t.canvas.fill(0);
        visible_ = std::max(1, t.height / kRowHeight - 3);
        const std::size_t vis = static_cast<std::size_t>(visible_);
        if (cursor_ < first_) {
            first_ = cursor_;
        } else if (cursor_ >= first_ + vis) {
            first_ = cursor_ + 1 - vis;
        }
        draw_text(
            t.canvas, 8, 2,
            std::format("{}, entry n + 1 is the WAV of name n", counted(names_.size(), "sound name", "sound names")),
            4);
        for (std::size_t r = 0; r < vis && first_ + r < names_.size(); ++r) {
            const std::size_t i = first_ + r;
            const std::int32_t y = 16 + static_cast<std::int32_t>(r) * kRowHeight;
            if (i == cursor_) {
                t.canvas.fill_rect({4, y - 1, 632, kRowHeight}, 3);
            }
            const bool playing = player_.active() && i == playing_;
            draw_text(t.canvas, 8, y, playing ? ">" : " ", 4);
            draw_text(t.canvas, 20, y, std::format("{:3}", i + 1), 2);
            draw_text(t.canvas, 56, y, names_[i], i == cursor_ ? 4 : 1);
            draw_text(t.canvas, 280, y, rows_[i].info, 2);
        }
    }

    bool on_key(KeyPress k) override {
        const std::size_t n = names_.size();
        const std::size_t page = static_cast<std::size_t>(std::max(1, visible_ - 1));
        switch (k.key) {
            case Key::up:
                cursor_ = cursor_ > 0 ? cursor_ - 1 : (n > 0 ? n - 1 : 0);
                return true;
            case Key::down:
                cursor_ = cursor_ + 1 < n ? cursor_ + 1 : 0;
                return true;
            case Key::page_up:
                cursor_ = cursor_ > page ? cursor_ - page : 0;
                return true;
            case Key::page_down:
                cursor_ = n > 0 ? std::min(n - 1, cursor_ + page) : 0;
                return true;
            case Key::home:
                cursor_ = 0;
                return true;
            case Key::end:
                cursor_ = n > 0 ? n - 1 : 0;
                return true;
            case Key::space:
                if (cursor_ + 1 >= archive_->file.archive.count()) {
                    return true;  // a row without an entry: nothing to play or stop
                }
                if (player_.active() && playing_ == cursor_) {
                    player_.stop();
                } else {
                    play_cursor();
                }
                return true;
            case Key::enter:
                play_cursor();
                return true;
            default:
                return false;
        }
    }

    void tick(std::uint32_t ms) override { player_.tick(ms); }

    [[nodiscard]] std::string status() const override {
        if (names_.empty()) {
            return "sound names, empty list";
        }
        // The selected row and the clip that plays are told apart: the selection can move while a clip runs.
        const bool has_entry = cursor_ + 1 < archive_->file.archive.count();
        return std::format("sound names, selected {} of {}: {}{}; {}", cursor_ + 1, names_.size(), names_[cursor_],
                           has_entry ? "" : " (no entry, nothing to play)", playing_text());
    }

    [[nodiscard]] std::vector<std::string> help() const override {
        return {"SOUND LIST", "Up Down PgUp PgDn Home End  select a sound",
                "Space  play / stop the selected sound    Enter  play it from the start",
                "[ ]  previous / next entry (entry n + 1 shows the waveform of name n)",
                "With --mute, in tests and headless runs the clip is only simulated."};
    }

private:
    struct Row {
        std::string info{};
    };

    // What the device does now, naming the clip that plays (not the selected row).
    [[nodiscard]] std::string playing_text() const {
        if (!player_.error().empty() || !player_.active()) {
            return player_.state();
        }
        return std::format("now playing {} ({} / {}){}", names_[playing_], seconds_text(player_.elapsed_ms() / 1000.0),
                           seconds_text(player_.length_ms() / 1000.0), player_.muted() ? " (muted)" : "");
    }

    void play_cursor() {
        if (cursor_ >= names_.size()) {
            return;
        }
        const std::size_t entry = cursor_ + 1;
        if (entry >= archive_->file.archive.count()) {
            return;
        }
        const auto clip =
            audio::pcm_from_wav(archive_->file.archive.entries[entry], std::format("{}:{}", archive_->name, entry));
        if (!clip) {
            OPENMOO2_LOG_DEBUG("viewer", "cannot play {}:{}: {}", archive_->name, entry, log::untrusted(clip.error()));
            player_.fail(clip.error());
            return;
        }
        playing_ = cursor_;
        player_.play(*clip);
    }

    ArchiveHandle archive_;
    std::vector<std::string> names_;
    std::vector<Row> rows_;
    std::size_t cursor_ = 0;
    std::size_t first_ = 0;
    std::size_t playing_ = 0;
    int visible_ = 20;
    ClipPlayer player_;
};

// "SOUND 5 (name)", "music track 12", "WAV entry".
std::string sound_title(const EntryContext& c) {
    const std::string n = upper_ascii(c.archive->name);
    if (n == "SOUND.LBX") {
        const auto names = names_of(*c.archive);
        if (c.index >= 1 && c.index - 1 < names.size()) {
            return std::format("sound effect {}: {}", c.index, names[c.index - 1]);
        }
        return std::format("sound effect {}", c.index);
    }
    if (n == "STREAM.LBX") {
        return std::format("music track {} (STREAM entry {})", c.index, c.index);
    }
    if (n == "STREAMHD.LBX") {
        return std::format("music track {} (STREAMHD entry {})", c.index + formats::kFirstHighTrack - 1, c.index);
    }
    return std::format("WAV entry {}", c.index);
}

}  // namespace

// The list view for the name entry, the sound view for every entry that decodes as a WAV.
EntryViewProvider sound_list_provider() {
    return {.name = "sound-list",
            .accepts =
                [](const EntryContext& c) {
                    return c.index == 0 && upper_ascii(c.archive->name) == "SOUND.LBX" &&
                           !formats::sound_names(c.bytes).empty();
                },
            .create = [](const EntryContext& c) -> std::unique_ptr<EntryView> {
                return std::make_unique<SoundListView>(c, names_of(*c.archive));
            }};
}

EntryViewProvider sound_provider() {
    return {.name = "sound",
            .accepts =
                [](const EntryContext& c) {
                    if (!(c.type == formats::EntryType::wav || is_sound_archive(c.archive->name))) {
                        return false;
                    }
                    return audio::pcm_from_wav(c.bytes).has_value();
                },
            .create = [](const EntryContext& c) -> std::unique_ptr<EntryView> {
                const std::string name = std::format("{}:{}", c.archive->name, c.index);
                auto info = formats::parse_wav(c.bytes, name);
                auto clip = audio::pcm_from_wav(c.bytes, name);
                return std::make_unique<SoundView>(c, std::move(*info), *clip, sound_title(c));
            }};
}

}  // namespace openmoo2::viewer
