// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/console_frame.hpp"

#include <algorithm>
#include <format>
#include <span>
#include <vector>

#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/tall_picture.hpp"

namespace openmoo2::ui {
namespace {

// Pictures of the main screen's archive: the frame, then its buttons with the pressed ones as second frames.
constexpr std::string_view kArchive = "BUFFER0.LBX";
constexpr std::size_t kFrameEntry = 0, kGoEntry = 2, kPaletteNumber = 0;
constexpr std::array<std::size_t, kConsoleKeys> kKeyEntries{3, 4, 5, 8, 9, 10};
constexpr std::array<std::size_t, 2> kZoomEntries{6, 7};
// The keys among the buttons of the main screen, in the order of kMapButtonFields.
constexpr std::size_t kFirstLeftKey = 2, kFirstRightKey = 7, kZoomField = 5;

// Columns of the main screen's keys that take our words over the painted ones, and those of the zoom device.
struct Columns {
    std::int32_t from = 0, to = 0;
};
constexpr std::array<Columns, kConsoleKeys> kWords{
    {{17, 82}, {89, 156}, {164, 229}, {314, 380}, {387, 454}, {463, 528}}};
constexpr Columns kZoomWord{247, 296};
constexpr std::int32_t kWordRow = 440, kHeldWordRow = 447, kWordRows = 14;
constexpr render::Rect kGoWord{7, 6, 51, 14};  // in the button's picture

// The rail at the top, in columns of the picture: the corners, the ornament with the plate, and plain columns between.
constexpr Columns kLeftCorner{0, 64}, kRightCorner{578, 640};
constexpr Columns kLeftWing{168, 262}, kRightWing{296, 392}, kPlateGround{255, 303};
constexpr std::int32_t kPlainLeft = 139, kPlainRight = 460, kPlainPlate = 262, kPlainPanel = 549;
constexpr std::int32_t kPlateColumns = 48;
constexpr Columns kRailJoint{524, 549};  // where the pipe beside the panel meets the rail
constexpr std::int32_t kJointMiddle = 541;
constexpr std::int32_t kTitleTop = 8;  // of its capitals

constexpr formats::Vga6 kPanelGround{0, 3, 4};
constexpr Columns kDividerColumns{527, 541};
constexpr Columns kRightPipe{618, 640};

std::int16_t dark_index(const ConsoleFrameArt& art) {
    return ColourFinder(art.colours).closest(kPanelGround);
}

// A dark field in the metal for a word: dark above and left, a little light below and right.
void draw_word_field(NativePainter& painter, render::Rect r) {
    render::Framebuffer8& pixels = painter.surface().pixels();
    pixels.fill_rect(r, painter.colour({34, 34, 38}));
    pixels.fill_rect({r.x, r.y, r.w - 1, r.h - 1}, painter.colour({3, 3, 4}));
    pixels.fill_rect({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, painter.colour(kConsoleGround));
}

// A word in the middle of its field, in the widest letters that have room.
void draw_field_word(NativePainter& painter, render::Rect field, const ConsoleKey& key) {
    draw_word_field(painter, field);
    const std::string words = upper_utf8(key.label);
    const formats::Vga6 colour = !key.enabled ? kConsoleDimWord : key.held ? kConsoleHeldWord : kConsoleWord;
    const std::int32_t room = field.w - 6;
    if (!can_letter(words)) {
        painter.text(TextLook{.font = 2, .shade = colour, .body = colour, .hspace = 1},
                     {field.x + field.w / 2, field.y + 3}, words, TextPlace::centre);
        return;
    }
    // The letters of the dialogs' titles where they need not be made narrow, else those of the buttons.
    constexpr std::size_t kSecondWidth = 1;
    const LetterStyle* style = &kTitleLetters;
    LetterWord word = letter_word(words, kTitleLetters, kSecondWidth);
    for (const LetterStyle* narrower : {&kMetalLetters, &kConsoleLetters}) {
        if (word.size.w > room) {
            style = narrower;
            word = fitted_word(words, *narrower, room);
        }
    }
    if (key.drawn != nullptr) {
        *key.drawn = word.size.w;
    }
    draw_word(painter, word, LetterLook{.body = colour},
              {field.x + (field.w - word.size.w + 1) / 2, field.y + (field.h - style->height) / 2});
}

// One row of the rail: which columns of the picture stand side by side.
std::vector<std::int32_t> rail_columns(const ConsoleFrame& frame, std::int32_t title) {
    std::vector<std::int32_t> out;
    const auto put = [&](Columns c) {
        for (std::int32_t x = c.from; x < c.to; ++x) {
            out.push_back(x);
        }
    };
    const auto plain = [&](std::int32_t column, std::int32_t to) {
        while (static_cast<std::int32_t>(out.size()) < to) {
            out.push_back(column);
        }
    };
    const render::Rect plate = frame.plate(title);
    put(kLeftCorner);
    plain(kPlainLeft, plate.x - (kPlateGround.from - kLeftWing.from));
    put(kLeftWing);
    plain(kPlainPlate, plate.x + plate.w - (kPlateGround.to - kRightWing.from));
    put(kRightWing);
    if (frame.panel > 0) {
        plain(kPlainRight, frame.side().x - (kJointMiddle - kRailJoint.from));
        put(kRailJoint);
        plain(kPlainPanel, frame.canvas.w - (kRightCorner.to - kRightCorner.from));
    } else {
        plain(kPlainRight, frame.canvas.w - (kRightCorner.to - kRightCorner.from));
    }
    put(kRightCorner);
    out.resize(static_cast<std::size_t>(frame.canvas.w), -1);
    return out;
}

MapLayout bar_of(const ConsoleFrame& frame) {
    return MapLayout::for_canvas(frame.canvas);
}

}  // namespace

// ---- places ---------------------------------------------------------------------------------------------------------

render::Rect ConsoleFrame::work() const noexcept {
    return {kPipe, kRail, canvas.w - 2 * kPipe - (panel > 0 ? panel + kDivider : 0), canvas.h - kRail - kBar};
}
render::Rect ConsoleFrame::side() const noexcept {
    return {canvas.w - kPipe - panel, kRail, panel, canvas.h - kRail - kBar};
}
render::Rect ConsoleFrame::key(std::size_t i) const noexcept {
    return bar_of(*this).place(kMapButtonFields.at(i < 3 ? kFirstLeftKey + i : kFirstRightKey + i - 3));
}
render::Rect ConsoleFrame::word(std::size_t i, bool held) const noexcept {
    const Columns& c = kWords.at(i);
    return bar_of(*this).place({c.from, held ? kHeldWordRow : kWordRow, c.to - c.from, kWordRows});
}
render::Rect ConsoleFrame::zoom(std::size_t i) const noexcept {
    return bar_of(*this).place(kMapButtonFields.at(kZoomField + i));
}
render::Rect ConsoleFrame::go() const noexcept {
    return bar_of(*this).place(kTurnButton);
}
render::Rect ConsoleFrame::plate(std::int32_t word) const noexcept {
    // The wings beside the plate keep clear of the corner at the left and of the joint or corner at the right.
    constexpr std::int32_t kLeft = kPlateGround.from - kLeftWing.from, kRight = kRightWing.to - kPlateGround.to;
    const render::Rect window = work();
    const std::int32_t middle = window.x + window.w / 2;
    const std::int32_t first = kLeftCorner.to + kLeft;
    const std::int32_t last =
        window.x + window.w - (panel > 0 ? 0 : kRightCorner.to - kRightCorner.from - kPipe) - kRight;
    const std::int32_t room = 2 * std::min(middle - first, last - middle) / 2 * 2;
    const std::int32_t columns = std::clamp((word + 11) / 2 * 2, kPlateColumns, std::max(room, kPlateColumns));
    return {middle - columns / 2, 0, columns, kRail};
}

// ---- pictures -------------------------------------------------------------------------------------------------------

Expected<std::shared_ptr<const ConsoleFrameArt>, std::string> load_console_frame_art(Assets& assets) {
    auto out = std::make_shared<ConsoleFrameArt>();
    auto colours = galaxy_map_palette(assets);
    auto pointer = assets.font_palette(kPaletteNumber);
    if (!colours || !pointer) {
        return Unexpected<std::string>{!colours ? colours.error() : pointer.error()};
    }
    out->colours = *colours;
    out->pointer_images = std::move(*pointer);
    std::string error;
    const auto load = [&](std::size_t entry, std::size_t picture) {
        const auto sprite = assets.sprite(kArchive, entry, picture);
        if (!sprite) {
            error = error.empty() ? std::format("editor frame: {}", sprite.error()) : error;
            return PixelImage{};
        }
        return to_pixels(**sprite);
    };
    const auto lay_over = [](PixelImage& on, const PixelImage& part, render::Point at) {
        for (std::int32_t y = 0; y < part.size.h; ++y) {
            for (std::int32_t x = 0; x < part.size.w; ++x) {
                if (part.at(x, y) != PixelImage::kClear) {
                    on.set(at.x + x, at.y + y, part.at(x, y));
                }
            }
        }
    };
    out->frame = load(kFrameEntry, 0);
    for (std::size_t k = 0; k < kConsoleKeys; ++k) {
        out->held[k] = out->frame;
        lay_over(out->held[k], load(kKeyEntries[k], 1),
                 kMapButtonPictureAt[k < 3 ? kFirstLeftKey + k : kFirstRightKey + k - 3]);
    }
    for (std::size_t k = 0; k < kZoomEntries.size(); ++k) {
        out->zoom_held[k] = load(kZoomEntries[k], 1);
        out->go[k] = load(kGoEntry, k);
    }
    // The plate without the painted word: its ground is the same in every column.
    for (std::int32_t y = 5; y < ConsoleFrame::kRail - 1; ++y) {
        for (std::int32_t x = kPlateGround.from; x < kPlateGround.to; ++x) {
            out->frame.set(x, y, out->frame.at(kPlateGround.from, y));
        }
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const ConsoleFrameArt>{std::move(out)};
}

PixelImage console_frame_picture(const ConsoleFrameArt& art, const ConsoleFrame& frame, std::int32_t title,
                                 std::optional<std::size_t> held) {
    PixelImage out(frame.canvas);
    const std::int32_t rows = frame.canvas.h - kScreenSize.h, bar = frame.canvas.h - ConsoleFrame::kBar;
    const auto put_row = [&](std::int32_t y, const PixelImage& from, std::int32_t row,
                             std::span<const std::int32_t> columns) {
        for (std::size_t x = 0; x < columns.size(); ++x) {
            if (columns[x] >= 0) {
                out.set(static_cast<std::int32_t>(x), y, from.at(columns[x], row));
            }
        }
    };
    // The rail.
    const std::vector<std::int32_t> rail = rail_columns(frame, title);
    // The pipes between rail and keys: one row repeated where they widen, twelve where they have a pattern.
    const auto taller = [&](RowInsert insert) {
        insert.count = rows;
        return inserted_rows(std::span{&insert, 1}, kScreenSize.h);
    };
    const std::vector<std::int32_t> left = taller({403, 402, 403, 0}), right = taller({394, 393, 394, 0}),
                                    middle = taller({299, 287, 299, 0});
    const auto put_pipe = [&](Columns c, std::int32_t at, const std::vector<std::int32_t>& from) {
        for (std::int32_t y = ConsoleFrame::kRail; y < bar; ++y) {
            for (std::int32_t x = c.from; x < c.to; ++x) {
                out.set(at + x - c.from, y, art.frame.at(x, from[static_cast<std::size_t>(y)]));
            }
        }
    };
    if (frame.panel > 0) {
        const std::int16_t ground = dark_index(art);
        const render::Rect side = frame.side();
        for (std::int32_t y = ConsoleFrame::kRail - 1; y < bar; ++y) {
            for (std::int32_t x = side.x - 3; x < side.x + side.w + 3; ++x) {
                out.set(x, y, ground);
            }
        }
        put_pipe(kDividerColumns, side.x - ConsoleFrame::kDivider, middle);
    }
    for (std::int32_t y = 0; y < ConsoleFrame::kRail; ++y) {
        put_row(y, art.frame, y, rail);
    }
    put_pipe({0, ConsoleFrame::kPipe}, 0, left);
    put_pipe(kRightPipe, frame.canvas.w - ConsoleFrame::kPipe, right);
    // The keys, as on the main screen of this size.
    const MapLayout layout = bar_of(frame);
    for (std::int32_t y = bar; y < frame.canvas.h; ++y) {
        put_row(y, held ? art.held.at(*held) : art.frame, y - rows, layout.columns(y - rows, held));
    }
    return out;
}

// ---- words ----------------------------------------------------------------------------------------------------------

void draw_console_key(NativePainter& painter, const ConsoleFrame& frame, std::size_t i, const ConsoleKey& key) {
    draw_field_word(painter, frame.word(i, key.held), key);
}

void draw_console_zoom(NativePainter& painter, const ConsoleFrameArt& art, const ConsoleFrame& frame,
                       const std::array<ConsoleKey, 2>& ends) {
    const MapLayout layout = MapLayout::for_canvas(frame.canvas);
    render::Framebuffer8& pixels = painter.surface().pixels();
    for (std::size_t i = 0; i < ends.size(); ++i) {
        const render::Rect at = frame.zoom(i);
        if (ends[i].held) {
            painter.image(art.zoom_held[i], {at.x, at.y});
        }
        // The painted sign once more, as bright as the words.
        const std::int32_t down = ends[i].held ? 6 : 0;
        const render::Point sign{at.x + 27, at.y + (i == 0 ? 6 : 7) + down};
        const std::uint8_t colour = painter.colour(!ends[i].enabled ? kConsoleDimWord
                                                   : ends[i].held   ? kConsoleHeldWord
                                                                    : kConsoleWord);
        pixels.fill_rect({sign.x - 3, sign.y - 1, 8, 2}, colour);
        if (i == 0) {
            pixels.fill_rect({sign.x, sign.y - 4, 2, 8}, colour);
        }
    }
    draw_field_word(painter, layout.place({kZoomWord.from, kWordRow, kZoomWord.to - kZoomWord.from, kWordRows}),
                    {.label = "Zoom", .enabled = ends[0].enabled || ends[1].enabled});
}

void draw_console_go(NativePainter& painter, const ConsoleFrameArt& art, const ConsoleFrame& frame,
                     const ConsoleKey& key) {
    const render::Rect at = frame.go();
    painter.image(art.go[key.held ? 1 : 0], {at.x, at.y});
    draw_field_word(painter, {at.x + kGoWord.x, at.y + kGoWord.y, kGoWord.w, kGoWord.h}, key);
}

namespace {

constexpr TextLook kTitleText{.font = 4, .shade = {34, 34, 38}, .body = {58, 58, 62}, .bold = true};

// The title as it has room on the widest plate: in our letters, or in the game's font when a sign has no drawing.
std::string title_words(const NativePainter& painter, const ConsoleFrame& frame, std::string_view title) {
    const std::int32_t room = frame.plate(frame.canvas.w).w - 10;
    std::string words = upper_utf8(title);
    if (!can_letter(words)) {
        return shortened(painter, kTitleText, std::move(words), room);
    }
    const auto too_long = [&](const std::string& text) {
        return letter_word(text, kTitleLetters, kLetterTiers - 1).size.w > room;
    };
    if (!too_long(words)) {
        return words;
    }
    while (!words.empty() && too_long(words + "...")) {
        drop_last_character(words);
    }
    return words + "...";
}

}  // namespace

std::int32_t console_title_width(const NativePainter& painter, const ConsoleFrame& frame, std::string_view title) {
    const std::string words = title_words(painter, frame, title);
    const std::int32_t room = frame.plate(frame.canvas.w).w - 10;
    return can_letter(words) ? fitted_word(words, kTitleLetters, room).size.w : painter.width(kTitleText, words);
}

void draw_console_title(NativePainter& painter, const ConsoleFrame& frame, std::string_view title) {
    const std::string words = title_words(painter, frame, title);
    const render::Rect plate = frame.plate(console_title_width(painter, frame, title));
    if (!can_letter(words)) {
        painter.text(kTitleText, {plate.x + plate.w / 2, kTitleTop - 3}, words, TextPlace::centre);
        return;
    }
    const LetterWord word = fitted_word(words, kTitleLetters, frame.plate(frame.canvas.w).w - 10);
    draw_word(painter, word, LetterLook{.body = kConsoleWord, .shadow = formats::Vga6{4, 4, 5}},
              {plate.x + (plate.w - word.size.w) / 2, kTitleTop});
}

}  // namespace openmoo2::ui
