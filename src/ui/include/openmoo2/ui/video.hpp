// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Video playback (#79, docs/design/videos.md section 5, docs/re/videos.md): the player that turns a Smacker clip into
// timed pictures and sound, the screen that shows a list of clips one after the other (start-up sequence, endings), and
// the films of the Remake that fill the window (#520). No SDL: the sound goes through audio::AudioSink, the picture
// through ui::Surface.
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/audio/stream.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/formats/smk.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// How a clip is shown. native = the original's way: unscaled in the middle of the 640x480 screen. letterbox (Remake
// only, the default there) = as large as the window allows with its own proportions: the app shows Screen::film().
// What draw() puts on the 640x480 screen then, for snapshots, is the largest size that fits there, nearest neighbour.
enum class VideoFit : std::uint8_t { native, letterbox };

// Where a clip of this size is drawn on the 640x480 screen (all of it, never clipped; a clip larger than the screen is
// shown scaled down in both modes).
[[nodiscard]] render::Rect video_destination(render::Size clip, VideoFit fit) noexcept;

// Plays one clip: owns the file bytes and the decoder, queues the clip's sound into the sink and keeps the picture that
// is due. Timing follows the sound: frame i is due at i * frame time of the audio position when the sink is a real
// device (audio::AudioSink::is_clock), else of the time given to advance() (screen clock, --mute, headless).
class VideoPlayer {
public:
    // Takes the bytes of the clip file. Errors name the clip and the problem (not Smacker, unsupported feature ...).
    // `waits`: the first picture stands there at once, the sound waits for the first advance() (a film that fades in).
    [[nodiscard]] static Expected<std::unique_ptr<VideoPlayer>, std::string> open(std::vector<std::uint8_t> file,
                                                                                  std::string name,
                                                                                  audio::AudioSink& sink,
                                                                                  bool waits = false);
    ~VideoPlayer();
    VideoPlayer(const VideoPlayer&) = delete;
    VideoPlayer& operator=(const VideoPlayer&) = delete;
    VideoPlayer(VideoPlayer&&) = delete;
    VideoPlayer& operator=(VideoPlayer&&) = delete;

    // Real or screen-clock time passed since the last call, in microseconds.
    void advance(std::uint64_t micros);

    // A sound device was plugged in, or there is a new connection to the sound server: a film that plays without sound
    // gets it from where it is.
    void sound_device_came();

    // True after the last frame has been shown for its full duration, or after a decode error (see error()).
    [[nodiscard]] bool finished() const noexcept { return finished_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] const formats::SmkInfo& info() const noexcept { return decoder_->info(); }
    [[nodiscard]] render::Size size() const noexcept;
    // The picture due now (width * height indices) and its palette; empty before the first frame is due.
    [[nodiscard]] std::span<const std::uint8_t> picture() const noexcept { return picture_; }
    [[nodiscard]] const formats::Palette& palette() const noexcept { return palette_; }
    // Index of the frame shown last (0 while has_picture() is false).
    [[nodiscard]] bool has_picture() const noexcept { return !picture_.empty(); }
    [[nodiscard]] std::uint32_t frame_index() const noexcept { return shown_; }
    [[nodiscard]] std::uint64_t clock_micros() const noexcept { return clock_; }
    [[nodiscard]] bool has_sound() const noexcept { return sound_; }

private:
    VideoPlayer(std::vector<std::uint8_t> file, std::string name, audio::AudioSink& sink);
    void decode_ahead(std::uint32_t due);
    void begin();  // opens the sound and queues what is decoded already
    void queue_kept_sound();
    [[nodiscard]] std::uint64_t sound_before_now() const noexcept;
    void drop_old_sound(std::uint64_t at_least);  // only when it is so many bytes
    void show_due(std::uint32_t due);             // the newest decoded frame that is due becomes the picture

    // A decoded frame waiting for its time.
    struct Pending {
        std::uint32_t index = 0;
        std::vector<std::uint8_t> pixels;
        formats::Palette palette;
    };

    std::vector<std::uint8_t> file_;  // before decoder_: the decoder points into it
    std::string name_;
    std::optional<formats::SmkDecoder> decoder_;
    audio::AudioSink& sink_;
    bool begun_ = false;
    bool sound_ = false;
    audio::PcmFormat format_{};
    std::uint64_t queued_total_ = 0;  // the place in the sound of the film up to which the sink has got it
    std::uint64_t frame_micros_ = 0;
    std::uint64_t clock_ = 0;
    std::uint64_t screen_elapsed_ = 0;  // sum of the advance() times
    std::uint64_t last_played_ = 0;     // sound position (microseconds) at the last change
    std::uint64_t stalled_micros_ = 0;  // screen time since the sound position last moved
    bool clock_lost_ = false;           // the device stopped being a usable clock: screen clock from now on
    std::deque<Pending> pending_;
    // The decoded sound that is not over yet, for a sink that opens later, and where in the film it begins.
    std::vector<std::uint8_t> kept_sound_;
    std::uint64_t sound_from_ = 0;
    std::vector<std::uint8_t> picture_;
    formats::Palette palette_{};
    std::uint32_t shown_ = 0;
    bool finished_ = false;
    std::string error_;
};

// How a picture of a sequence comes up out of black. Whatever fades also goes to black at its end, in ten steps.
enum class VideoFade : std::uint8_t {
    none,   // it is there at once and gone at once
    out,    // it is there at once: the second logo
    quick,  // ten steps, as between two screens (docs/re/new-game.md "Fades between screens")
    slow,   // a hundred steps of the same length: the first logo
};

// One clip of a sequence, or a picture with its frames from the archive of the logos.
struct VideoStep {
    std::string clip;        // file name without extension, e.g. the start-up clip's name
    bool optional = false;   // absent in some editions: a clip that cannot be opened is skipped quietly
    bool skip_rest = false;  // a key or click ends this clip and every later one (the original's logos)
    VideoFade fade = VideoFade::none;
    std::optional<std::size_t> picture{};  // the entry of the archive `clip` that is shown instead of a film
    int stays = 0;                         // of a picture: so many frame times after its last frame
};

// Opens a clip by name (reads the file from the player's data); an error skips the step. `waits`: VideoPlayer::open.
using VideoLoader =
    std::function<Expected<std::unique_ptr<VideoPlayer>, std::string>(std::string_view clip, bool waits)>;

// A picture entry with all its frames, each drawn over the one before.
struct LogoPicture {
    formats::Vga6Palette palette{};
    std::vector<std::shared_ptr<const render::Sprite>> frames{};
};
using LogoLoader = std::function<Expected<LogoPicture, std::string>(std::string_view archive, std::size_t entry)>;

// What the player's settings say about the fades of a sequence.
struct VideoPace {
    int fade_speed = 100;  // percent of the original's, 0 = no fades
    bool quick = false;    // Remake: a key or click ends what is shown at once, without going to black first
    friend bool operator==(const VideoPace&, const VideoPace&) = default;
};

// Shows clips one after the other on a black screen. A key or a mouse button ends the current clip (and, with
// skip_rest, all later ones); a clip that cannot be opened or decoded is logged and skipped. When no clip is left the
// screen pops itself, with letterbox after a short moment of black: the next screen may have another scale.
class VideoSequenceScreen final : public Screen {
public:
    VideoSequenceScreen(std::vector<VideoStep> steps, VideoLoader loader, VideoFit fit, VideoPace pace = {},
                        LogoLoader logos = {});

    [[nodiscard]] std::string_view name() const noexcept override { return "video"; }
    [[nodiscard]] ClickSound click_sound(render::Point /*at*/) const override { return ClickSound::none; }
    // The next clip begins by itself.
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(finished_); }
    [[nodiscard]] bool reads_on() const noexcept override { return true; }
    Transition handle(const InputEvent& event) override;
    // Classic: a film looks at the buttons itself (docs/re/videos.md).
    [[nodiscard]] PressUse press_use(render::Point /*at*/, MouseButton /*button*/) const override {
        return PressUse::own;
    }
    Transition tick() override;
    // In the story of a campaign: the second click of a double click on the box before does not skip the film.
    void rest_clicks(std::int32_t ticks) noexcept { rest_ = ticks; }
    [[nodiscard]] bool scales_with_animation_speed() const noexcept override { return false; }
    [[nodiscard]] bool black_surround() const noexcept override { return true; }
    void draw(Surface& surface) override;
    [[nodiscard]] std::optional<FilmFrame> film() const override;
    void sound_device_came() override;

    // Clock ticks of black after the last clip that filled the window.
    static constexpr int kBlackTicks = 8;

    [[nodiscard]] const VideoPlayer* current() const noexcept { return player_.get(); }
    [[nodiscard]] std::size_t finished_clips() const noexcept { return finished_; }
    // The frame of the logo that is shown; none while a film plays.
    [[nodiscard]] std::optional<std::size_t> logo_frame() const noexcept {
        return logo_ ? std::optional{logo_at_} : std::nullopt;
    }
    [[nodiscard]] int brightness() const noexcept { return level_; }  // percent of the picture's own

private:
    enum class Phase : std::uint8_t { up, play, down };
    void start_next();
    void end_current(bool skip_rest);
    [[nodiscard]] Transition leave();
    [[nodiscard]] bool showing() const noexcept { return player_ != nullptr || logo_.has_value(); }
    [[nodiscard]] bool open_step(const VideoStep& step);
    void step_fade();           // the running fade, one tick further
    void finish(bool skipped);  // the picture is over: to black first where it fades
    void next_logo_frame();
    [[nodiscard]] bool goes_to_black() const noexcept;
    [[nodiscard]] formats::Palette shown_palette() const;

    std::vector<VideoStep> steps_;
    VideoLoader loader_;
    VideoFit fit_;
    std::int32_t rest_ = 0;  // ticks in which no click counts
    std::size_t next_ = 0;
    std::size_t finished_ = 0;
    std::unique_ptr<VideoPlayer> player_;
    VideoPace pace_{};
    LogoLoader logos_;
    std::optional<LogoPicture> logo_{};
    render::Framebuffer8 logo_pixels_{kScreenSize};
    std::size_t logo_at_ = 0;
    int logo_stays_ = 0;           // frame times still to go after the last frame
    std::int64_t logo_clock_ = 0;  // towards the next frame
    Phase phase_ = Phase::play;
    int level_ = 100;       // brightness in percent
    int level_from_ = 100;  // where the way to black began
    std::int64_t fade_ticks_ = 0;
    bool rest_too_ = false;  // the way to black ends every later step as well
    mutable formats::Palette film_palette_{};
    bool skip_rest_current_ = false;
    int black_ticks_ = 0;  // still to show before the screen closes
};

// The start-up sequence (docs/re/videos.md): the Simtex clip where the data has it, else the first logo; the second
// logo; the intro.
inline constexpr std::string_view kStartClip = "SIMTEX";
inline constexpr std::string_view kLogoArchive = "LOGO";
[[nodiscard]] std::vector<VideoStep> startup_steps(bool start_clip);

// Why the game ends for a player (docs/re/videos.md "Endings"); the clips follow from the case alone.
enum class EndingCase : std::uint8_t {
    no_human_left,          // every human player is eliminated
    last_player_standing,   // at most one player is alive: the winner
    council_won_by_other,   // the council elected somebody else (seen at the next turn end)
    council_won_by_self,    // the council elected this human: the clips play when the vote is announced
    council_self_turn_end,  // the same player at a later turn end: score screen only, no clip
    antaran_homeworld,      // this player defeated the Antaran homeworld
};
[[nodiscard]] std::vector<VideoStep> ending_steps(EndingCase ending);

}  // namespace openmoo2::ui
