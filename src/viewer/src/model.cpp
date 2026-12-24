// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The viewer's state: which archive and entry is shown, its keys, the lists, help and status line.
#include "openmoo2/viewer/model.hpp"

#include <algorithm>
#include <filesystem>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/viewer/mini_font.hpp"
#include "openmoo2/viewer/wrap.hpp"
#include "views.hpp"

namespace openmoo2::viewer {
namespace {

// First pixel row of a list, and how many rows fit.
constexpr std::size_t kListTop = 18;

std::size_t rows_in(std::int32_t height) {
    return static_cast<std::size_t>(std::max(1, (height - static_cast<std::int32_t>(kListTop)) / kRowHeight));
}

// The tail of a long path, so the title fits the line.
std::string short_path(const std::filesystem::path& p) {
    const std::string s = p.generic_string();
    return s.size() <= 40 ? s : "..." + s.substr(s.size() - 37);
}

// Section titles of the help ("PICTURE", "FONT FILE"): non-empty and without a lower-case letter.
bool is_heading(const std::string& line) {
    return !line.empty() && std::ranges::none_of(line, [](char c) { return c >= 'a' && c <= 'z'; });
}

// A size in bytes, or in KB from 10 KB on.
std::string kib(std::uint64_t n) {
    return n >= 10 * 1024 ? std::format("{} KB", n / 1024) : std::format("{} B", n);
}

}  // namespace

ViewerModel::ViewerModel(Catalog& catalog) : catalog_(catalog), providers_(builtin_providers()) {
    providers_.push_back(hex_provider());
}

void ViewerModel::set_audio(audio::AudioDevice* device) {
    const bool shown = level_ == Level::entry;
    view_.reset();  // a view may hold the old device
    audio_ = device != nullptr ? device : &silent_audio_;
    if (shown) {  // the open entry again, with the new device
        level_ = Level::entries;
        enter_entry(entry_cursor_);
    }
}

void ViewerModel::register_provider(EntryViewProvider provider) {
    providers_.insert(providers_.begin(), std::move(provider));
}

void ViewerModel::move_cursor(std::size_t& cursor, std::size_t count, KeyPress key, std::size_t page) {
    if (count == 0) {
        return;
    }
    switch (key.key) {
        case Key::up:
            cursor = cursor > 0 ? cursor - 1 : count - 1;
            break;
        case Key::down:
            cursor = cursor + 1 < count ? cursor + 1 : 0;
            break;
        case Key::page_up:
            cursor = cursor > page ? cursor - page : 0;
            break;
        case Key::page_down:
            cursor = std::min(count - 1, cursor + page);
            break;
        case Key::home:
            cursor = 0;
            break;
        case Key::end:
            cursor = count - 1;
            break;
        default:
            break;
    }
}

bool ViewerModel::open(std::string_view archive, std::optional<std::size_t> entry) {
    message_.clear();
    const auto index = catalog_.find(archive);
    if (!index) {
        message_ = std::format("no archive '{}' in '{}'", archive, catalog_.dir().string());
        message_ += did_you_mean(catalog_.similar_names(archive, 3));
        OPENMOO2_LOG_DEBUG("viewer", "no archive '{}' among {}", log::untrusted(archive), catalog_.archives().size());
        return false;
    }
    archive_cursor_ = *index;
    enter_archive();
    if (level_ != Level::entries) {
        return false;
    }
    if (entry) {
        if (*entry >= archive_->file.archive.count()) {
            message_ = std::format("{} has {}, not entry {}", archive_->name,
                                   counted(archive_->file.archive.count(), "entry", "entries"), *entry);
            OPENMOO2_LOG_DEBUG("viewer", "{} has {} entries, not entry {}", archive_->name,
                               archive_->file.archive.count(), *entry);
            return false;
        }
        entry_cursor_ = *entry;
        enter_entry(*entry);
    }
    return message_.empty();
}

void ViewerModel::enter_archive() {
    if (archive_cursor_ >= catalog_.archives().size()) {
        return;
    }
    auto a = catalog_.open(catalog_.archives()[archive_cursor_].name);
    if (!a) {
        message_ = a.error();
        return;
    }
    if ((*a)->file.kind != formats::LbxFileKind::archive) {
        const auto& v = (*a)->file.video;
        message_ = std::format("{} is a {} video ({}x{}, {} frames), not an archive", (*a)->name, v.signature, v.width,
                               v.height, v.frames);
        OPENMOO2_LOG_DEBUG("viewer", "{} is a video, not opened as an archive", (*a)->name);
        return;
    }
    archive_ = *a;
    entry_cursor_ = 0;
    level_ = Level::entries;
}

void ViewerModel::enter_entry(std::size_t index) {
    if (!archive_ || index >= archive_->file.archive.count()) {
        return;
    }
    const auto& bytes = archive_->file.archive.entries[index];
    EntryContext ctx{catalog_, archive_, index, bytes, formats::guess_entry_type(bytes), audio_};
    for (const EntryViewProvider& p : providers_) {
        if (p.accepts(ctx)) {
            view_ = p.create(ctx);
            entry_cursor_ = index;
            level_ = Level::entry;
            OPENMOO2_LOG_DEBUG("viewer", "{}:{} shown by the {} view", archive_->name, index, p.name);
            return;
        }
    }
}

bool ViewerModel::on_key(KeyPress key) {
    // Help and quit first, then the keys of the view or list on screen.
    message_.clear();
    if (key.key == Key::none) {
        return !quit_;
    }
    if (key.key == Key::f1) {
        show_help_ = !show_help_;
        return true;
    }
    if (show_help_) {
        show_help_ = false;  // any key closes the help
        return true;
    }
    if (key.key == Key::character && key.ch == 'q') {
        quit_ = true;
        return false;
    }
    if (key.key == Key::character && key.ch == 'h') {
        hide_ui_ = !hide_ui_;
        return true;
    }
    const bool back = key.key == Key::backspace || key.key == Key::escape;
    if (level_ == Level::entry) {
        if (view_ && view_->on_key(key)) {
            return true;
        }
        if (back) {
            view_.reset();
            level_ = Level::entries;
        } else if (key.key == Key::character && (key.ch == '[' || key.ch == ']')) {
            const std::size_t n = archive_->file.archive.count();
            const std::size_t next = key.ch == ']' ? (entry_cursor_ + 1) % n : (entry_cursor_ + n - 1) % n;
            enter_entry(next);
        }
        return true;
    }
    const std::size_t page = rows_in(kCanvasSize.h - kStatusHeight) - 1;
    if (level_ == Level::entries) {
        if (back) {
            level_ = Level::archives;
            archive_.reset();
        } else if (key.key == Key::enter) {
            enter_entry(entry_cursor_);
        } else {
            move_cursor(entry_cursor_, archive_->file.archive.count(), key, page);
        }
        return true;
    }
    if (key.key == Key::escape) {
        quit_ = true;
        return false;
    }
    if (key.key == Key::enter) {
        enter_archive();
    } else {
        move_cursor(archive_cursor_, catalog_.archives().size(), key, page);
    }
    return true;
}

void ViewerModel::tick(std::uint32_t elapsed_ms) {
    audio_->advance(elapsed_ms);
    if (view_) {
        view_->tick(elapsed_ms);
    }
}

// One row of the entry list: number, guessed type, size and what a picture or palette holds.
std::string ViewerModel::entry_line(std::size_t i) {
    const auto& bytes = archive_->file.archive.entries[i];
    const formats::EntryType type = formats::guess_entry_type(bytes);
    std::string info;
    if (type == formats::EntryType::image || type == formats::EntryType::image_anim) {
        if (auto pic = formats::parse_picture(bytes)) {
            info = std::format("{}x{} {} {}", pic->width, pic->height, pic->frame_count,
                               pic->frame_count == 1 ? "frame" : "frames");
            if (pic->palette) {
                info += " +palette";
            }
        }
    } else if (bytes.size() == formats::kPaletteEntrySize) {
        info = "palette + 20 cursors";
    }
    return std::format("{:4}  {:<11} {:>9}  {}", i, formats::to_string(type), kib(bytes.size()), info);
}

// The list of archives or of entries, scrolled so the cursor stays in the middle.
void ViewerModel::draw_list(ViewCanvas& t) {
    t.palette = ui_palette();
    t.canvas.fill(0);
    const bool at_archives = level_ == Level::archives;
    const std::size_t count = at_archives ? catalog_.archives().size() : archive_->file.archive.count();
    const std::size_t cursor = at_archives ? archive_cursor_ : entry_cursor_;
    const std::string title =
        at_archives ? std::format("OPENMOO2 ASSET VIEWER  -  {} IN {}",
                                  upper_ascii(counted(count, "archive", "archives")), short_path(catalog_.dir()))
                    : std::format("{}  -  {}", archive_->name, upper_ascii(counted(count, "entry", "entries")));
    draw_text(t.canvas, 8, 4, title.substr(0, 78), 4);
    if (count == 0) {
        draw_text(t.canvas, 8, 24, catalog_.error().empty() ? "NOTHING TO SHOW" : catalog_.error().substr(0, 78), 5);
        return;
    }
    const std::size_t rows = rows_in(t.height);
    const std::size_t first = std::min(cursor > rows / 2 ? cursor - rows / 2 : 0, count > rows ? count - rows : 0);
    for (std::size_t r = 0; r < rows && first + r < count; ++r) {
        const std::size_t i = first + r;
        const std::int32_t y = static_cast<std::int32_t>(kListTop + r * kRowHeight);
        std::string line;
        if (at_archives) {
            const ArchiveInfo& a = catalog_.archives()[i];
            line = std::format("{:<16}{:>10}  {}", a.name, kib(a.size), catalog_.summary(i));
        } else {
            line = entry_line(i);
        }
        const bool sel = i == cursor;
        if (sel) {
            t.canvas.fill_rect({4, y - 1, 632, kRowHeight}, 1);
        }
        draw_text(t.canvas, 8, y, line.substr(0, 78), sel ? 0 : 2);
    }
}

std::vector<std::string> ViewerModel::help_lines() const {
    std::vector<std::string> lines = {"KEYS",
                                      "",
                                      "Up Down PgUp PgDn Home End  move / scroll      Enter  open",
                                      "Backspace or Esc  back (Esc at the top quits)  Q  quit",
                                      "[ ]  previous / next entry                     F11 Alt+Enter  fullscreen",
                                      "H  hide the status line and this overlay       F1  this help",
                                      "(--keys names: plus minus space tab esc pgup pgdn, letters, digits)",
                                      ""};
    if (view_ && level_ == Level::entry) {
        for (const std::string& l : view_->help()) {
            lines.push_back(l);
        }
    } else if (level_ == Level::archives) {
        lines.insert(lines.end(), {"ARCHIVE LIST", "Up Down PgUp PgDn Home End  select    Enter  open the archive"});
    } else {
        lines.insert(lines.end(), {"ENTRY LIST", "Up Down PgUp PgDn Home End  select    Enter  show the entry",
                                   "Backspace  back to the archives"});
    }
    return lines;
}

void ViewerModel::draw_help(ViewCanvas& t) {
    const std::vector<std::string> lines = help_lines();
    const UiColours ui = UiColours::nearest_in(t.palette);
    const std::int32_t h = static_cast<std::int32_t>(lines.size()) * kRowHeight + 12;
    t.canvas.fill_rect({16, 16, 608, h}, ui.black);
    t.canvas.fill_rect({16, 16, 608, 1}, ui.white);
    t.canvas.fill_rect({16, 16 + h - 1, 608, 1}, ui.white);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        draw_text(t.canvas, 24, 22 + static_cast<std::int32_t>(i) * kRowHeight, lines[i].substr(0, 74),
                  is_heading(lines[i]) ? ui.accent : ui.white);
    }
}

std::string ViewerModel::status_line() const {
    if (!message_.empty()) {
        return message_;
    }
    switch (level_) {
        case Level::archives:
            return std::format("archive {}/{}  Enter open  F1 help  Esc quit", archive_cursor_ + 1,
                               catalog_.archives().size());
        case Level::entries:
            return std::format("{}  entry {}/{}  Enter open  Backspace back  F1 help", archive_->name, entry_cursor_,
                               archive_->file.archive.count());
        case Level::entry:
            return std::format("{}:{}  {}", archive_->name, entry_cursor_, view_->status());
    }
    return {};
}

std::vector<std::string> ViewerModel::status_lines() const {
    std::vector<std::string> lines = wrap_chars(status_line(), kStatusLineChars);
    if (lines.size() > kStatusMaxLines) {
        lines.resize(kStatusMaxLines);
    }
    if (lines.empty()) {
        lines.emplace_back();
    }
    return lines;
}

std::int32_t ViewerModel::status_height() const {
    return 2 + kStatusLineHeight * static_cast<std::int32_t>(status_lines().size());
}

void ViewerModel::draw(render::Framebuffer8& canvas, formats::Palette& palette) {
    if (canvas.size() != kCanvasSize) {
        canvas.resize(kCanvasSize);
    }
    const std::vector<std::string> status = hide_ui_ ? std::vector<std::string>{} : status_lines();
    const std::int32_t bar = hide_ui_ ? 0 : status_height();
    ViewCanvas t{canvas, palette, kCanvasSize.h - bar};
    if (level_ == Level::entry && view_) {
        view_->draw(t);
    } else if (level_ == Level::entries || (level_ == Level::archives)) {
        draw_list(t);
    }
    if (hide_ui_) {
        return;
    }
    const UiColours ui = UiColours::nearest_in(palette);
    if (show_help_) {
        draw_help(t);
    }
    canvas.fill_rect({0, kCanvasSize.h - bar, kCanvasSize.w, bar}, ui.black);
    canvas.fill_rect({0, kCanvasSize.h - bar, kCanvasSize.w, 1}, ui.dark);
    for (std::size_t i = 0; i < status.size(); ++i) {
        draw_text(canvas, 4, kCanvasSize.h - bar + 2 + static_cast<std::int32_t>(i) * kStatusLineHeight, status[i],
                  message_.empty() ? ui.white : ui.accent);
    }
}

}  // namespace openmoo2::viewer
