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
// more (a device that does not consume, or a paused one); #97.
constexpr std::uint64_t kStallMicros = 1'000'000;
// A clip is cut off this long after its nominal length in screen time, whatever the sound clock does.
constexpr std::uint64_t kOverrunMicros = 2 * kMicrosPerSecond;

// The fades: a step lasts two frames of the original's 70 Hz screen, 12 / 7 ticks of the screen clock, as between two
// screens. The logos change their frame with the original's 18.2 Hz timer (0x24ed3, docs/re/videos.md).
constexpr int kQuickStep = 10;  // percent
constexpr std::int64_t kTimerPerTick = 18207;
constexpr std::int64_t kTimerPerFrame = 60000;

}  // namespace

// Whether a step comes up out of black.
static bool comes_up(VideoFade fade) noexcept {
    return fade == VideoFade::quick || fade == VideoFade::slow;
}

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
                                                                      audio::AudioSink& sink, bool waits) {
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
    if (waits) {
        p->decode_ahead(0);
        p->show_due(0);
    } else {
        p->begin();
    }
    return p;
}

// Opens the sound; what was decoded while the film waited is queued first.
void VideoPlayer::begin() {
    begun_ = true;
    const formats::SmkTrack& track = decoder_->info().tracks[0];
    if (track.present && track.rate != 0) {
        format_ = {track.rate, track.channels()};
        sound_ = sink_.open(format_);
        OPENMOO2_LOG_DEBUG("ui", "video '{}': sound {} Hz, {} channels, {}", name_, track.rate, track.channels(),
                           sound_ ? "open" : "unavailable");
    }
    queue_kept_sound();
    decode_ahead(0);
}

// All that is decoded and not over yet. Its first byte stands at sound_from_ of the whole film.
void VideoPlayer::queue_kept_sound() {
    if (sound_ && !kept_sound_.empty()) {
        sink_.queue(kept_sound_);
    }
    queued_total_ = sound_from_ + kept_sound_.size();
}

// The bytes of sound that belong to the time before the clock, in whole samples.
std::uint64_t VideoPlayer::sound_before_now() const noexcept {
    const std::uint64_t bytes = clock_ * format_.bytes_per_second() / kMicrosPerSecond;
    return bytes - bytes % std::max(format_.channels, 1U);
}

void VideoPlayer::drop_old_sound(std::uint64_t at_least) {
    const std::uint64_t now = sound_before_now();
    if (now >= sound_from_ + at_least && now > sound_from_) {
        const auto old = static_cast<std::size_t>(std::min<std::uint64_t>(now - sound_from_, kept_sound_.size()));
        kept_sound_.erase(kept_sound_.begin(), kept_sound_.begin() + static_cast<std::ptrdiff_t>(old));
        sound_from_ += old;
    }
}

void VideoPlayer::sound_device_came() {
    if (!begun_ || finished_ || format_.rate == 0 || (sound_ && sink_.is_clock())) {
        return;
    }
    sound_ = sink_.open(format_);
    OPENMOO2_LOG_INFO("ui", "video '{}': a sound device came, its sound {}", name_, sound_ ? "goes on" : "stays off");
    if (sound_) {
        drop_old_sound(0);
        queue_kept_sound();
        clock_lost_ = false;
        stalled_micros_ = 0;
    }
}

void VideoPlayer::show_due(std::uint32_t due) {
    while (!pending_.empty() && pending_.front().index <= due) {
        Pending& p = pending_.front();
        picture_ = std::move(p.pixels);
        palette_ = p.palette;
        shown_ = p.index;
        pending_.pop_front();
    }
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
        kept_sound_.insert(kept_sound_.end(), frame->audio[0].begin(), frame->audio[0].end());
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
    if (!begun_) {
        begin();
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
    show_due(due);
    drop_old_sound(format_.bytes_per_second());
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
VideoSequenceScreen::VideoSequenceScreen(std::vector<VideoStep> steps, VideoLoader loader, VideoFit fit, VideoPace pace,
                                         LogoLoader logos)
    : steps_(std::move(steps)), loader_(std::move(loader)), fit_(fit), pace_(pace), logos_(std::move(logos)) {
    start_next();
}

void VideoSequenceScreen::sound_device_came() {
    if (player_) {
        player_->sound_device_came();
    }
}

// Opens the film or the logo of a step; false = it is not there.
bool VideoSequenceScreen::open_step(const VideoStep& step) {
    std::string problem;
    if (step.picture) {
        auto logo = logos_ ? logos_(step.clip, *step.picture)
                           : Expected<LogoPicture, std::string>{Unexpected<std::string>{"no loader for pictures"}};
        if (logo && !logo->frames.empty() && logo->frames.front()) {
            OPENMOO2_LOG_INFO("ui", "showing logo {} of '{}' ({} frames)", *step.picture, step.clip,
                              logo->frames.size());
            logo_ = std::move(*logo);
            logo_pixels_.fill(0);
            render::draw_sprite(logo_pixels_, *logo_->frames.front(), {0, 0}, nullptr);
            logo_at_ = 0;
            logo_stays_ = step.stays;
            logo_clock_ = 0;
            return true;
        }
        problem = logo ? "no frames" : logo.error();
    } else {
        auto p = loader_(step.clip, comes_up(step.fade) && pace_.fade_speed != 0);
        if (p) {
            OPENMOO2_LOG_INFO("ui", "playing clip '{}' ({}x{}, {} frames)", step.clip, (*p)->size().w, (*p)->size().h,
                              (*p)->info().frames);
            player_ = std::move(*p);
            return true;
        }
        problem = p.error();
    }
    if (step.optional) {
        OPENMOO2_LOG_INFO("ui", "optional clip '{}' skipped: {}", step.clip, problem);
    } else {
        OPENMOO2_LOG_WARN("ui", "clip '{}' skipped: {}", step.clip, problem);
    }
    return false;
}

// Opens the next clip that loads; missing ones are skipped.
void VideoSequenceScreen::start_next() {
    player_.reset();
    logo_.reset();
    level_ = 100;
    phase_ = Phase::play;
    while (next_ < steps_.size()) {
        const VideoStep& step = steps_[next_++];
        if (!open_step(step)) {
            continue;
        }
        skip_rest_current_ = step.skip_rest;
        if (comes_up(step.fade) && pace_.fade_speed != 0) {
            phase_ = Phase::up;
            fade_ticks_ = 0;
            level_ = step.fade == VideoFade::slow ? 0 : kQuickStep;
        }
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
    if (!showing() && fit_ == VideoFit::letterbox) {
        black_ticks_ = kBlackTicks;
    }
}

// Whether what is shown goes to black before the next one: it fades itself, or the next one does.
bool VideoSequenceScreen::goes_to_black() const noexcept {
    return pace_.fade_speed != 0 && (steps_[next_ - 1].fade != VideoFade::none ||
                                     (next_ < steps_.size() && steps_[next_].fade != VideoFade::none));
}

void VideoSequenceScreen::finish(bool skipped) {
    const bool rest_too = skipped && skip_rest_current_;
    if (goes_to_black() && !(skipped && pace_.quick)) {
        phase_ = Phase::down;
        fade_ticks_ = 0;
        level_from_ = level_;
        level_ = std::max(level_from_ - kQuickStep, 0);
        rest_too_ = rest_too;
        return;
    }
    end_current(rest_too);
}

// Every step of a fade stands for 12 / 7 ticks at the original's speed; the last one, too.
void VideoSequenceScreen::step_fade() {
    ++fade_ticks_;
    const auto steps = static_cast<int>(std::min<std::int64_t>(fade_ticks_ * 7 * pace_.fade_speed / 1200, 1000));
    if (phase_ == Phase::down) {
        level_ = std::max(level_from_ - kQuickStep * (steps + 1), 0);
        if (kQuickStep * steps >= level_from_) {
            end_current(rest_too_);
        }
        return;
    }
    level_ = steps_[next_ - 1].fade == VideoFade::slow ? steps : kQuickStep * (steps + 1);
    if (level_ > 100) {
        level_ = 100;
        phase_ = Phase::play;
    }
}

// Draws the frames of a logo that are due; after the last one it stays for a while.
void VideoSequenceScreen::next_logo_frame() {
    logo_clock_ += kTimerPerTick;
    while (logo_ && phase_ == Phase::play && logo_clock_ >= kTimerPerFrame) {
        logo_clock_ -= kTimerPerFrame;
        if (logo_at_ + 1 < logo_->frames.size()) {
            ++logo_at_;
            if (logo_->frames[logo_at_]) {
                render::draw_sprite(logo_pixels_, *logo_->frames[logo_at_], {0, 0}, nullptr);
            }
        } else if (--logo_stays_ < 1) {
            finish(false);
        }
    }
}

// No clip is left: closes the screen, after the moment of black if there is one.
Transition VideoSequenceScreen::leave() {
    return black_ticks_ > 0 ? Transition::stay() : Transition::pop();
}

// A key or a click skips the clip.
Transition VideoSequenceScreen::handle(const InputEvent& event) {
    if (!showing()) {
        return leave();
    }
    if (rest_ > 0 && event.type == InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    const bool key = event.type == InputEvent::Type::key_down;
    // Either button, as the original (docs/re/videos.md); the wheel does not.
    const bool click = event.type == InputEvent::Type::mouse_down &&
                       (event.button == MouseButton::left || event.button == MouseButton::right);
    if (key || click) {
        if (phase_ == Phase::down) {
            // It is ending already. In a logo the key ends what follows, too: the original keeps it and finds it there.
            rest_too_ = rest_too_ || skip_rest_current_;
            if (pace_.quick) {
                end_current(rest_too_);
            }
        } else {
            OPENMOO2_LOG_INFO("ui", "clip '{}' skipped by the player at frame {}", steps_[next_ - 1].clip,
                              player_ ? player_->frame_index() : logo_at_);
            finish(true);
        }
        if (!showing()) {
            return leave();
        }
    }
    return Transition::stay();
}

Transition VideoSequenceScreen::tick() {
    rest_ = std::max(rest_ - 1, 0);
    if (!showing()) {
        black_ticks_ = std::max(black_ticks_ - 1, 0);
        return leave();
    }
    if (phase_ != Phase::play) {
        step_fade();
    } else if (logo_) {
        next_logo_frame();
    } else {
        player_->advance(kMicrosPerSecond / 60);
        if (player_->finished()) {
            finish(false);
        }
    }
    return showing() ? Transition::stay() : leave();
}

// The colours of what is shown, as dark as the fade has it.
formats::Palette VideoSequenceScreen::shown_palette() const {
    formats::Palette out = logo_ ? formats::to_palette(logo_->palette) : player_->palette();
    if (level_ < 100) {
        const auto dark = [this](std::uint8_t c) {  // six bits, rounded down, as the original's palette steps
            const int six = (c >> 2) * level_ / 100;
            return static_cast<std::uint8_t>((six << 2) | (six >> 4));
        };
        for (formats::Rgb& c : out.colors) {
            c = {dark(c.r), dark(c.g), dark(c.b)};
        }
    }
    return out;
}

// The picture for the whole window; black before the first one is due and after the last clip.
std::optional<FilmFrame> VideoSequenceScreen::film() const {
    if (fit_ != VideoFit::letterbox) {
        return std::nullopt;
    }
    if (!logo_ && (!player_ || !player_->has_picture())) {
        return FilmFrame{};
    }
    film_palette_ = shown_palette();
    const std::uint64_t frame = logo_ ? logo_at_ : player_->frame_index();
    const auto darker = static_cast<std::uint64_t>(100 - level_);
    return FilmFrame{.size = logo_ ? kScreenSize : player_->size(),
                     .pixels = logo_ ? std::span<const std::uint8_t>{logo_pixels_.pixels()} : player_->picture(),
                     .palette = &film_palette_,
                     .number = (std::uint64_t{finished_} << 32) + (darker << 24) + frame + 1};
}

// The clip's picture scaled into its place, black bars around.
void VideoSequenceScreen::draw(Surface& surface) {
    if (!logo_ && (!player_ || !player_->has_picture())) {
        if (fit_ == VideoFit::letterbox) {
            surface.set_palette({});  // the colours of the clip before: its entry 0 need not be black
        }
        surface.fill(0);
        return;
    }
    formats::Vga6Palette vga{};
    const formats::Palette pal = logo_ ? formats::to_palette(logo_->palette) : player_->palette();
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
    if (level_ < 100) {
        for (formats::Vga6& c : vga) {
            c = {static_cast<std::uint8_t>(c.r * level_ / 100), static_cast<std::uint8_t>(c.g * level_ / 100),
                 static_cast<std::uint8_t>(c.b * level_ / 100)};
        }
    }
    surface.set_palette(vga);
    if (logo_) {
        surface.pixels() = logo_pixels_;
        return;
    }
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
std::vector<VideoStep> startup_steps(bool start_clip) {
    const std::string logos{kLogoArchive};
    std::vector<VideoStep> out;
    if (start_clip) {
        out.push_back({.clip = std::string{kStartClip}, .optional = true});
    } else {
        out.push_back(
            {.clip = logos, .optional = true, .skip_rest = true, .fade = VideoFade::slow, .picture = 0, .stays = 15});
    }
    out.push_back(
        {.clip = logos, .optional = true, .skip_rest = true, .fade = VideoFade::out, .picture = 1, .stays = 5});
    out.push_back({.clip = "INTRO", .fade = VideoFade::quick});
    return out;
}

std::vector<VideoStep> ending_steps(EndingCase ending) {
    const auto step = [](const char* clip) { return VideoStep{.clip = clip}; };
    // The two films of a victory have the original's fades, the others none (0x14df7, docs/re/videos.md).
    const auto victory = [](const char* clip) { return VideoStep{.clip = clip, .fade = VideoFade::quick}; };
    switch (ending) {
        case EndingCase::no_human_left:
        case EndingCase::council_won_by_other:
            return {step("LOSERFIN")};
        case EndingCase::last_player_standing:
            return {victory("GENWINFN")};
        case EndingCase::council_won_by_self:
            return {victory("WININFIN"), victory("GENWINFN")};
        case EndingCase::antaran_homeworld:
            return {step("ANWINFIN"), victory("GENWINFN")};
        case EndingCase::council_self_turn_end:
            return {};
    }
    return {};
}

}  // namespace openmoo2::ui
