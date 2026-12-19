// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/science_screen.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "openmoo2/render/paragraph.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kScience = "SCIENCE.LBX";
constexpr std::size_t kEntryPalette = 0, kEntryMonitor = 1, kEntryRoom = 2;
constexpr std::size_t kCaptionMessage = 1;  // BILLTEXT.LBX, code 0x89 = the field's name
constexpr char kFieldCode = '\x89';
constexpr int kLastAppNumber = 0x1FF;

// The text panel of the monitor: its place, the paragraph's width and the colours per slot.
constexpr render::Size kPanel{175, 195};
constexpr render::Point kPanelAt{221, 44};
constexpr std::int32_t kPanelTextX = 2, kPanelTextY = 1, kPanelTextWidth = 171;
constexpr std::size_t kTitleFont = 3, kTextFont = 2, kCaptionFont = 4;
constexpr std::array<std::uint8_t, formats::kFontColourSlots> kPanelColours{0xF0, 0xF6, 0xF3, 0xF4,
                                                                            0xF4, 0xF5, 0xF6, 0xF7};
constexpr std::array<std::uint8_t, formats::kFontColourSlots> kCaptionColours{0xF2, 0xF5, 0xF4, 0xF4,
                                                                              0xF4, 0xF4, 0xF5, 0xF6};
constexpr std::int32_t kCaptionX = 145, kCaptionY = 420, kCaptionWidth = 380;
constexpr unsigned kCaptionOutline = 4;

// The closing monitor: its text shrinks with the frames 4 .. 0 (percent and place by frame).
constexpr std::array<std::int32_t, 5> kCloseWidth{6, 21, 37, 60, 85}, kCloseHeight{6, 20, 37, 58, 85};
constexpr std::array<render::Point, 5> kCloseAt{{{373, 203}, {349, 179}, {320, 149}, {283, 113}, {239, 69}}};

constexpr std::int32_t kFadePasses = 5;
constexpr std::int32_t kDissolveStep = 20, kFirstScatter = 6;
constexpr std::size_t kStillFrame = 0, kStillMonitorFrame = 5;

Expected<SpriteFrames, std::string> load_frames(Assets& assets, std::string_view archive, std::size_t entry) {
    auto picture = assets.picture(archive, entry);
    if (!picture) {
        return Unexpected<std::string>{picture.error()};
    }
    SpriteFrames out;
    for (std::size_t f = 0; f < (*picture)->frame_count; ++f) {
        auto frame = assets.sprite(archive, entry, f);
        if (!frame) {
            return Unexpected<std::string>{frame.error()};
        }
        out.push_back(*frame);
    }
    if (out.empty()) {
        return Unexpected<std::string>{std::format("{} entry {} has no frames", archive, entry)};
    }
    return out;
}

// A paragraph with every line centred in `width`; returns the height of its lines.
std::int32_t draw_centred(render::Framebuffer8& fb, const render::FontSet& fonts, const render::TextStyle& style,
                          render::Point at, std::int32_t width, std::string_view text,
                          std::optional<std::int32_t> pitch = std::nullopt) {
    render::ParagraphStyle paragraph;
    paragraph.font = style.font;
    paragraph.colours.fill(style.colours);
    paragraph.outline_style = 0;
    const render::ParagraphLayout layout = render::layout_paragraph(fonts, paragraph, text, width);
    std::int32_t y = at.y;
    for (const render::ParagraphLine& line : layout.lines) {
        for (const render::ParagraphRun& run : line.runs) {
            render::draw_text(fb, fonts, style, {at.x + (width - render::text_width(fonts, style, run.text)) / 2, y},
                              run.text, nullptr);
        }
        y += pitch.value_or(layout.pitch);
    }
    return y - at.y;
}

}  // namespace

Expected<std::shared_ptr<const ScienceArt>, std::string> load_science_art(Assets& assets, int race, int field,
                                                                          const std::vector<std::uint16_t>& apps) {
    auto art = std::make_shared<ScienceArt>();
    const auto fail = [](const std::string& what) {
        return Unexpected<std::string>{"scene of a finished research field: " + what};
    };
    const std::string scientist = std::format("SR_R{:X}_SC.LBX", race & 0xFF);
    auto scientist_frames = load_frames(assets, scientist, 0);
    auto room = load_frames(assets, kScience, kEntryRoom);
    auto monitor = load_frames(assets, kScience, kEntryMonitor);
    auto base = assets.picture(kScience, kEntryPalette);
    if (!scientist_frames || !room || !monitor || !base) {
        return fail(!scientist_frames ? scientist_frames.error()
                    : !room           ? room.error()
                    : !monitor        ? monitor.error()
                                      : base.error());
    }
    art->scientist = std::move(*scientist_frames);
    art->room = std::move(*room);
    art->monitor = std::move(*monitor);
    art->palette = (*base)->palette;
    art->scientist_palette = (*assets.picture(scientist, 0))->palette;
    art->monitor_loop = (*assets.picture(kScience, kEntryMonitor))->loop_frame;
    for (const std::uint16_t number : apps) {
        const int record = number & kLastAppNumber;
        const std::string archive = std::format("TANM_{:03}.LBX", record);
        auto frames = load_frames(assets, archive, 0);
        auto help = assets.help_record(static_cast<std::size_t>(record));
        if (!frames || !help) {
            return fail(!frames ? frames.error() : help.error());
        }
        art->apps.push_back({.palette = (*assets.picture(archive, 0))->palette,
                             .frames = std::move(*frames),
                             .title = std::move(help->title),
                             .text = std::move(help->text)});
    }
    auto names = assets.tech_names();
    auto caption = assets.language_message("BILLTEXT.LBX", kCaptionMessage);
    auto fonts = assets.fonts();
    auto blends = assets.blend_colours();
    if (!names || !caption || !fonts || !blends) {
        return fail(!names ? names.error() : !caption ? caption.error() : !fonts ? fonts.error() : blends.error());
    }
    for (const char c : *caption) {
        if (c != kFieldCode) {
            art->caption += c;
        } else if (field >= 0 && static_cast<std::size_t>(field) < (*names)->size()) {
            art->caption += (**names)[static_cast<std::size_t>(field)];
        }
    }
    art->fonts = *fonts;
    art->blends = *blends;
    return std::shared_ptr<const ScienceArt>{std::move(art)};
}

ScienceScreen::ScienceScreen(std::shared_ptr<const ScienceArt> art, bool animations, std::function<Transition()> done)
    : art_(std::move(art)), animations_(animations), done_(std::move(done)), panel_(kPanel), fade_(kFadePasses) {
    next_scientist_frame();
    pass();
}

void ScienceScreen::next_scientist_frame() {
    if (!art_ || art_->scientist.empty() || (!animations_ && scientist_frame_ != kStillFrame)) {
        return;
    }
    render::draw_sprite(scientist_, *art_->scientist[scientist_frame_], {0, 0}, nullptr);
    scientist_frame_ = (scientist_frame_ + 1) % art_->scientist.size();
}

void ScienceScreen::make_panel() {
    panel_.fill(0);
    const ScienceApp& app = art_->apps[app_];
    if (!art_->fonts) {
        return;
    }
    render::TextStyle title{.font = kTitleFont, .colours = kPanelColours};
    const std::int32_t height =
        draw_centred(panel_, *art_->fonts, title, {kPanelTextX, kPanelTextY}, kPanelTextWidth, app.title);
    render::TextStyle text{.font = kTextFont, .colours = kPanelColours};
    draw_centred(panel_, *art_->fonts, text, {kPanelTextX, kPanelTextY + height}, kPanelTextWidth, app.text,
                 art_->fonts->faces[kTextFont].height + 1);
}

void ScienceScreen::show_app(std::size_t app) {
    app_ = app;
    app_frame_ = 0;
    make_panel();
    dissolve_ = animations_ ? 100 : 0;
    scatter_ = kFirstScatter;
}

// One pass of the original's loop: every picture that moves shows its next frame.
void ScienceScreen::pass() {
    ++passes_;
    if (!art_ || art_->room.empty() || art_->monitor.empty()) {
        return;
    }
    const auto step = [](std::size_t& next, std::size_t& drawn, std::size_t count, std::size_t loop) {
        drawn = next;
        next = next + 1 < count ? next + 1 : loop;
    };
    if (stage_ == Stage::room) {
        step(room_frame_, drawn_room_, art_->room.size(), 0);
        if (--fade_ > 0) {
            return;
        }
        if (art_->apps.empty()) {
            stage_ = Stage::done;
            return;
        }
        stage_ = Stage::show;
        if (!animations_) {
            monitor_frame_ = kStillMonitorFrame;
        }
        show_app(0);
        return;
    }
    if (stage_ == Stage::show && next_) {
        next_ = false;
        if (app_ + 1 < art_->apps.size()) {
            show_app(app_ + 1);
        } else {
            stage_ = animations_ ? Stage::close : Stage::done;
            monitor_frame_ = drawn_monitor_ + 1;
        }
    }
    next_scientist_frame();
    step(room_frame_, drawn_room_, art_->room.size(), 0);
    if (stage_ == Stage::show) {
        const ScienceApp& app = art_->apps[app_];
        step(app_frame_, drawn_app_, app.frames.size(), 0);
        step(monitor_frame_, drawn_monitor_, art_->monitor.size(), art_->monitor_loop);
        app_visible_ = true;
        monitor_visible_ = true;
        if (text_visible_ && dissolve_ > 0) {
            dissolve_ -= kDissolveStep;
            scatter_ = std::max(scatter_ - 1, 1);
        }
        text_visible_ = text_visible_ || monitor_frame_ >= kStillMonitorFrame;
    } else if (stage_ == Stage::close) {
        app_visible_ = false;
        dissolve_ = 0;
        if (monitor_frame_ == 0) {
            stage_ = Stage::done;
            return;
        }
        drawn_monitor_ = --monitor_frame_;
    }
}

Transition ScienceScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down ||
        (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left)) {
        next_ = stage_ == Stage::show;
    }
    return Transition::stay();
}

Transition ScienceScreen::tick() {
    if (stage_ == Stage::done) {
        return done_ ? done_() : Transition::pop();
    }
    // One pass per tick of the original's 18.2 Hz clock (the screen clock runs at 60 Hz).
    constexpr std::int32_t kClockPerScreenTick = 18207, kClockPerPass = 60000;
    clock_ += kClockPerScreenTick;
    if (clock_ >= kClockPerPass) {
        clock_ -= kClockPerPass;
        pass();
    }
    return Transition::stay();
}

void ScienceScreen::draw(Surface& surface) {
    surface.clear_clip();
    if (!art_) {
        return;
    }
    if (art_->blends) {
        surface.set_blend_colours(*art_->blends);
    }
    if (art_->palette) {
        surface.apply(*art_->palette);
    }
    if (art_->scientist_palette) {
        surface.apply(*art_->scientist_palette);
    }
    if (app_ < art_->apps.size() && art_->apps[app_].palette) {
        surface.apply(*art_->apps[app_].palette);
    }
    surface.pixels() = scientist_;
    if (drawn_room_ < art_->room.size()) {
        surface.draw(*art_->room[drawn_room_], {0, 0});
    }
    if (app_visible_) {
        surface.draw(*art_->apps[app_].frames[drawn_app_], {0, 0});
    }
    if (monitor_visible_ && stage_ != Stage::done) {
        surface.draw(*art_->monitor[drawn_monitor_], {0, 0});
    }
    if (!text_visible_ || !art_->fonts || stage_ == Stage::done) {
        return;
    }
    render::Framebuffer8& fb = surface.pixels();
    if (stage_ == Stage::close && drawn_monitor_ < kCloseAt.size()) {
        // The original's shrinking: nearest pixel, steps of 1 / 256.
        const std::size_t f = drawn_monitor_;
        const std::int32_t w = kPanel.w * kCloseWidth[f] / 100, h = kPanel.h * kCloseHeight[f] / 100;
        const std::int32_t sx = 25600 / kCloseWidth[f], sy = 25600 / kCloseHeight[f];
        for (std::int32_t y = 0; y < h; ++y) {
            for (std::int32_t x = 0; x < w; ++x) {
                if (const std::uint8_t c = panel_.at({x * sx / 256, y * sy / 256}); c != 0) {
                    fb.put({kCloseAt[f].x + x, kCloseAt[f].y + y}, c);
                }
            }
        }
    } else {
        // A new text gathers: part of its pixels stand a few columns away (the original draws them at random).
        std::uint32_t random = passes_ * 2654435761U + 1;
        for (std::int32_t y = 0; y < kPanel.h; ++y) {
            for (std::int32_t x = 0; x < kPanel.w; ++x) {
                const std::uint8_t c = panel_.at({x, y});
                if (c == 0) {
                    continue;
                }
                std::int32_t to = x;
                if (dissolve_ > 0) {
                    random = random * 1664525U + 1013904223U;
                    const auto r = static_cast<std::int32_t>(random >> 16);
                    if (r % 100 < dissolve_) {
                        const std::int32_t far = (r / 100) % (scatter_ + 1);
                        to = std::clamp((r & 0x4000) != 0 ? x + far : x - far, 0, kPanel.w - 1);
                    }
                }
                fb.put({kPanelAt.x + to, kPanelAt.y + y}, c);
            }
        }
    }
    if (stage_ == Stage::show) {
        const render::TextStyle caption{.font = kCaptionFont,
                                        .colours = kCaptionColours,
                                        .outline_style = kCaptionOutline,
                                        .outline_colour = 0,
                                        .outline_slot0 = kCaptionColours[0]};
        draw_centred(fb, *art_->fonts, caption, {kCaptionX, kCaptionY}, kCaptionWidth, art_->caption);
    }
}

}  // namespace openmoo2::ui
