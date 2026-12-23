// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/video.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
namespace {

// Decoding lead, fallback frame rate and limits for a clock that stands.
constexpr std::uint64_t kMicrosPerSecond = 1'000'000;
constexpr std::uint32_t kLeadFrames = 6;  // frames (and their sound) decoded ahead of the picture that is due
constexpr std::uint64_t kFallbackFrameMicros = 76'923;  // 13 frames per second, the rate of all clips
// Screen time without any progress of the device's sound position after which the device is not trusted as a clock any
// more (a device that does not consume, e.g. the dummy driver, or a paused one); #97.
constexpr std::uint64_t kStallMicros = 1'000'000;
// A clip is cut off this long after its nominal length in screen time, whatever the sound clock does.
constexpr std::uint64_t kOverrunMicros = 2 * kMicrosPerSecond;

}  // namespace

// Where a clip stands on the screen.
render::Rect video_destination(render::Size clip, VideoFit fit) noexcept {
    const render::Size screen = kScreenSize;
    if (clip.w <= 0 || clip.h <= 0) {
        return {0, 0, 0, 0};
    }
    const bool fits = clip.w <= screen.w && clip.h <= screen.h;
    if (fit == VideoFit::native && fits) {
        return {(screen.w - clip.w) / 2, (screen.h - clip.h) / 2, clip.w, clip.h};
    }
    // Largest size of the clip's aspect ratio inside the screen (integer maths: width- or height-limited).
    const std::int64_t w = clip.w;
    const std::int64_t h = clip.h;
    std::int64_t dw = screen.w;
    std::int64_t dh = h * screen.w / w;
    if (dh > screen.h) {
        dh = screen.h;
        dw = w * screen.h / h;
    }
    dw = std::max<std::int64_t>(dw, 1);
    dh = std::max<std::int64_t>(dh, 1);
    return {static_cast<std::int32_t>((screen.w - dw) / 2), static_cast<std::int32_t>((screen.h - dh) / 2),
            static_cast<std::int32_t>(dw), static_cast<std::int32_t>(dh)};
}

VideoPlayer::VideoPlayer(std::vector<std::uint8_t> file, std::string name, audio::AudioSink& sink)
    : file_(std::move(file)), name_(std::move(name)), sink_(sink) {}

VideoPlayer::~VideoPlayer() {
    if (sound_) {
        sink_.close();
    }
}

// Opens a clip and its sound.
Expected<std::unique_ptr<VideoPlayer>, std::string> VideoPlayer::open(std::vector<std::uint8_t> file, std::string name,
                                                                      audio::AudioSink& sink) {
    std::unique_ptr<VideoPlayer> p(new VideoPlayer(std::move(file), std::move(name), sink));
    auto decoder = formats::SmkDecoder::open(p->file_, p->name_);
    if (!decoder) {
        return Unexpected<std::string>{std::format("{}: {} (offset {}): {}", p->name_,
                                                   formats::to_string(decoder.error().code), decoder.error().offset,
                                                   decoder.error().message)};
    }
    p->decoder_.emplace(std::move(*decoder));
    const formats::SmkInfo& info = p->decoder_->info();
    p->frame_micros_ = info.frame_micros != 0 ? info.frame_micros : kFallbackFrameMicros;
    const formats::SmkTrack& track = info.tracks[0];
    if (track.present && track.rate != 0) {
        p->format_ = {track.rate, track.channels()};
        p->sound_ = sink.open(p->format_);
        OPENMOO2_LOG_DEBUG("ui", "video '{}': sound {} Hz, {} channels, {}", p->name_, track.rate, track.channels(),
                           p->sound_ ? "open" : "unavailable");
    }
    p->decode_ahead(0);
    return p;
}

render::Size VideoPlayer::size() const noexcept {
    return {static_cast<std::int32_t>(decoder_->info().width), static_cast<std::int32_t>(decoder_->info().height)};
}

// Decodes up to a few frames ahead of the one that is due and queues their sound.
void VideoPlayer::decode_ahead(std::uint32_t due) {
    while (!decoder_->done() && decoder_->next_index() <= due + kLeadFrames) {
        auto frame = decoder_->decode_next();
        if (!frame) {
            error_ = std::format("{}: frame {}: {} (offset {}): {}", name_, decoder_->next_index(),
                                 formats::to_string(frame.error().code), frame.error().offset, frame.error().message);
            OPENMOO2_LOG_WARN("ui", "video stopped: {}", error_);
            finished_ = true;
            return;
        }
        if (sound_ && !frame->audio[0].empty()) {
            sink_.queue(frame->audio[0]);
            queued_total_ += frame->audio[0].size();
        }
        pending_.push_back(
            {frame->index, std::vector<std::uint8_t>(frame->pixels.begin(), frame->pixels.end()), frame->palette});
    }
}

// Moves the clip on by the elapsed time; the sound position leads when it advances.
void VideoPlayer::advance(std::uint64_t micros) {
    if (finished_) {
        return;
    }
    screen_elapsed_ += micros;
    bool from_sound = false;
    std::uint64_t played = 0;
    if (sound_ && sink_.is_clock() && !clock_lost_) {
        const std::uint64_t queued = sink_.queued_bytes();
        if (queued > 0 && queued_total_ >= queued && format_.bytes_per_second() != 0) {
            played = (queued_total_ - queued) * kMicrosPerSecond / format_.bytes_per_second();
            from_sound = true;
            if (played > last_played_) {
                last_played_ = played;
                stalled_micros_ = 0;
            } else {
                stalled_micros_ += micros;
                if (stalled_micros_ >= kStallMicros) {
                    clock_lost_ = true;
                    from_sound = false;
                    OPENMOO2_LOG_INFO("ui", "video '{}': the sound position stopped advancing, using the screen clock",
                                      name_);
                }
            }
        }
    }
    clock_ = from_sound ? std::max(clock_, played) : clock_ + micros;

    const std::uint64_t due64 = clock_ / frame_micros_;
    const std::uint32_t frames = decoder_->info().frames;
    const auto due = static_cast<std::uint32_t>(std::min<std::uint64_t>(due64, frames));
    decode_ahead(due);
    while (!pending_.empty() && pending_.front().index <= due) {
        Pending& p = pending_.front();
        picture_ = std::move(p.pixels);
        palette_ = p.palette;
        shown_ = p.index;
        pending_.pop_front();
    }
    if (!finished_ && decoder_->done() && pending_.empty() && clock_ >= std::uint64_t{frames} * frame_micros_) {
        finished_ = true;
    }
    // Last resort: the sound clock crawls (or the end of the queue is never reached): end by screen time.
    if (!finished_ && screen_elapsed_ >= std::uint64_t{frames} * frame_micros_ + kOverrunMicros) {
        OPENMOO2_LOG_INFO("ui", "video '{}': ended by screen time, the sound clock lagged", name_);
        finished_ = true;
    }
}

// --- sequence screen ---

// Plays the clips of a sequence one after the other.
VideoSequenceScreen::VideoSequenceScreen(std::vector<VideoStep> steps, VideoLoader loader, VideoFit fit)
    : steps_(std::move(steps)), loader_(std::move(loader)), fit_(fit) {
    start_next();
}

// Opens the next clip that loads; missing ones are skipped.
void VideoSequenceScreen::start_next() {
    player_.reset();
    while (next_ < steps_.size()) {
        const VideoStep& step = steps_[next_++];
        auto p = loader_(step.clip);
        if (!p) {
            if (step.optional) {
                OPENMOO2_LOG_INFO("ui", "optional clip '{}' skipped: {}", step.clip, p.error());
            } else {
                OPENMOO2_LOG_WARN("ui", "clip '{}' skipped: {}", step.clip, p.error());
            }
            continue;
        }
        OPENMOO2_LOG_INFO("ui", "playing clip '{}' ({}x{}, {} frames)", step.clip, (*p)->size().w, (*p)->size().h,
                          (*p)->info().frames);
        player_ = std::move(*p);
        skip_rest_current_ = step.skip_rest;
        return;
    }
}

// Ends the clip, and with it the rest when asked.
void VideoSequenceScreen::end_current(bool skip_rest) {
    ++finished_;
    if (skip_rest) {
        next_ = steps_.size();
    }
    start_next();
    if (!player_ && fit_ == VideoFit::letterbox) {
        black_ticks_ = kBlackTicks;
    }
}

// No clip is left: closes the screen, after the moment of black if there is one.
Transition VideoSequenceScreen::leave() {
    return black_ticks_ > 0 ? Transition::stay() : Transition::pop();
}

// A key or a click skips the clip.
Transition VideoSequenceScreen::handle(const InputEvent& event) {
    if (!player_) {
        return leave();
    }
    const bool key = event.type == InputEvent::Type::key_down;
    // Either button, as the original (docs/re/videos.md); the wheel does not.
    const bool click = event.type == InputEvent::Type::mouse_down &&
                       (event.button == MouseButton::left || event.button == MouseButton::right);
    if (key || click) {
        OPENMOO2_LOG_INFO("ui", "clip '{}' skipped by the player at frame {}", player_->name(), player_->frame_index());
        end_current(skip_rest_current_);
        if (!player_) {
            return leave();
        }
    }
    return Transition::stay();
}

Transition VideoSequenceScreen::tick() {
    if (!player_) {
        black_ticks_ = std::max(black_ticks_ - 1, 0);
        return leave();
    }
    player_->advance(kMicrosPerSecond / 60);
    if (player_->finished()) {
        end_current(false);
        if (!player_) {
            return leave();
        }
    }
    return Transition::stay();
}

// The picture for the whole window; black before the first one is due and after the last clip.
std::optional<FilmFrame> VideoSequenceScreen::film() const {
    if (fit_ != VideoFit::letterbox) {
        return std::nullopt;
    }
    if (!player_ || !player_->has_picture()) {
        return FilmFrame{};
    }
    return FilmFrame{.size = player_->size(),
                     .pixels = player_->picture(),
                     .palette = &player_->palette(),
                     .number = (std::uint64_t{finished_} << 32) + player_->frame_index() + 1};
}

// The clip's picture scaled into its place, black bars around.
void VideoSequenceScreen::draw(Surface& surface) {
    if (!player_ || !player_->has_picture()) {
        if (fit_ == VideoFit::letterbox) {
            surface.set_palette({});  // the colours of the clip before: its entry 0 need not be black
        }
        surface.fill(0);
        return;
    }
    formats::Vga6Palette vga{};
    const formats::Palette& pal = player_->palette();
    for (std::size_t i = 0; i < vga.size(); ++i) {
        vga[i] = {static_cast<std::uint8_t>(pal.colors[i].r >> 2), static_cast<std::uint8_t>(pal.colors[i].g >> 2),
                  static_cast<std::uint8_t>(pal.colors[i].b >> 2)};
    }
    // The bars are black: the first black colour of the clip's palette (index 0 can be a key colour such as magenta);
    // without one, entry 0 is made black.
    const auto black = std::ranges::find(vga, formats::Vga6{0, 0, 0});
    std::uint8_t bar = 0;
    if (black != vga.end()) {
        bar = static_cast<std::uint8_t>(black - vga.begin());
    } else {
        vga[0] = {0, 0, 0};
    }
    surface.set_palette(vga);
    surface.fill(bar);
    const render::Size src = player_->size();
    const render::Rect dst = video_destination(src, fit_);
    const std::span<const std::uint8_t> pixels = player_->picture();
    render::Framebuffer8& fb = surface.pixels();
    for (std::int32_t y = 0; y < dst.h; ++y) {
        const auto sy = static_cast<std::int64_t>(y) * src.h / dst.h;
        for (std::int32_t x = 0; x < dst.w; ++x) {
            const auto sx = static_cast<std::int64_t>(x) * src.w / dst.w;
            fb.put({dst.x + x, dst.y + y}, pixels[static_cast<std::size_t>(sy * src.w + sx)]);
        }
    }
}

// The clips at the start and after the end of a game.
std::vector<VideoStep> startup_steps() {
    return {{.clip = "SIMTEX", .optional = true, .skip_rest = false},
            {.clip = "INTRO", .optional = false, .skip_rest = false}};
}

std::vector<VideoStep> ending_steps(EndingCase ending) {
    const auto step = [](const char* clip) { return VideoStep{.clip = clip, .optional = false, .skip_rest = false}; };
    switch (ending) {
        case EndingCase::no_human_left:
        case EndingCase::council_won_by_other:
            return {step("LOSERFIN")};
        case EndingCase::last_player_standing:
            return {step("GENWINFN")};
        case EndingCase::council_won_by_self:
            return {step("WININFIN"), step("GENWINFN")};
        case EndingCase::antaran_homeworld:
            return {step("ANWINFIN"), step("GENWINFN")};
        case EndingCase::council_self_turn_end:
            return {};
    }
    return {};
}

}  // namespace openmoo2::ui
