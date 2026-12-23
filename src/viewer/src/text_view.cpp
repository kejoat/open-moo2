// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Text view of the viewer (issue #69): string tables by number, record tables, message entries and diplomacy entries
// (all wordings of one message), with control codes and placeholders shown as tokens. Names of game texts never appear
// in the sources; the view shows whatever the player's own data holds.
#include <algorithm>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/viewer/game_text.hpp"
#include "openmoo2/viewer/mini_font.hpp"
#include "openmoo2/viewer/text_tokens.hpp"
#include "openmoo2/viewer/wrap.hpp"
#include "views.hpp"

namespace openmoo2::viewer {
namespace {

// The number column left of the text.
constexpr std::int32_t kLabelChars = 6;
constexpr std::int32_t kLabelScale = 2;
constexpr std::int32_t kTextX = 8 + kLabelChars * 4 * kLabelScale;
constexpr std::size_t kTextWidth = 640 - 8 - kTextX;  // pixels left for the text

// One line on screen.
struct DisplayLine {
    std::string label{};  // number of the string / record / slot on its first line, empty on continuation lines
    std::string text{};
    bool heading = false;
};

// The archive's name without ".LBX", and the layouts that are texts.
std::string stem_of(const std::string& archive_name) {
    std::string s = upper_ascii(archive_name);
    if (s.size() > 4 && s.ends_with(".LBX")) {
        s.resize(s.size() - 4);
    }
    return s;
}

bool shown_as_text(formats::LayoutKind k) {
    using enum formats::LayoutKind;
    return k == packed || k == packed_noheader || k == diplomacy || k == message || k == records_text ||
           k == records_mixed;
}

// One string, record or wording: wrapped at the window edge (measured with the font that draws it) into one or more
// display lines; only the first carries the label.
void add_item(std::vector<DisplayLine>& lines, const TextStyle& style, const std::string& label,
              std::string_view text) {
    std::vector<std::string> parts =
        wrap_words(mark_codes(text), kTextWidth, [&style](std::string_view s) { return style.width(s); });
    if (parts.empty()) {
        parts.emplace_back("-");
    }
    for (std::size_t i = 0; i < parts.size(); ++i) {
        lines.push_back({i == 0 ? label : std::string{}, std::move(parts[i]), false});
    }
}

// The scrolling list of an entry's texts.
class TextView final : public EntryView {
public:
    TextView(std::string summary, std::vector<DisplayLine> lines, std::size_t items, TextStyle style)
        : summary_(std::move(summary)), lines_(std::move(lines)), items_(items), style_(std::move(style)) {}

    void draw(ViewCanvas& t) override {
        t.palette = ui_palette();
        t.canvas.fill(0);
        const std::int32_t rh = style_.row_height();
        rows_ = std::max(1, (t.height - 16) / rh);
        clamp();
        draw_text(t.canvas, 8, 2, header(), 4);
        for (int r = 0; r < rows_; ++r) {
            const std::size_t i = first_ + static_cast<std::size_t>(r);
            if (i >= lines_.size()) {
                break;
            }
            const std::int32_t y = 16 + r * rh;
            draw_text(t.canvas, 8, y + (rh - 10) / 2, lines_[i].label, lines_[i].heading ? 4 : 2, kLabelScale);
            style_.draw(t.canvas, kTextX, y, lines_[i].text, 1, 4);
        }
    }

    bool on_key(KeyPress k) override {
        const std::size_t page = static_cast<std::size_t>(std::max(1, rows_ - 1));
        switch (k.key) {
            case Key::up:
                first_ = first_ > 0 ? first_ - 1 : 0;
                return true;
            case Key::down:
                ++first_;
                break;
            case Key::page_up:
                first_ = first_ > page ? first_ - page : 0;
                return true;
            case Key::page_down:
                first_ += page;
                break;
            case Key::home:
                first_ = 0;
                return true;
            case Key::end:
                first_ = lines_.size();
                break;
            default:
                return false;
        }
        clamp();
        return true;
    }

    [[nodiscard]] std::string status() const override {
        const std::size_t last = std::min(lines_.size(), first_ + static_cast<std::size_t>(rows_));
        return std::format("text, {}, line {}-{} of {}", summary_, lines_.empty() ? 0 : first_ + 1, last, line_count());
    }

    [[nodiscard]] std::vector<std::string> help() const override {
        return {"TEXT",
                "Up Down  one line    PgUp PgDn  one page    Home End  start / end",
                "Numbers on the left: string, record or slot number; long ones wrap onto",
                "several display lines (shown without a number). Codes are tokens in the",
                "small viewer font: {80} placeholder (replaced by the game), <0A> control",
                "byte, [A0] byte above them. Text uses the game font: " + style_.source() + "."};
    }

private:
    // "812 strings by number" plus, when strings wrap, the number of display lines.
    [[nodiscard]] std::string header() const {
        return items_ == lines_.size() ? summary_
                                       : std::format("{}; {} after wrapping", summary_,
                                                     counted(lines_.size(), "display line", "display lines"));
    }
    [[nodiscard]] std::string line_count() const {
        return items_ == lines_.size() ? std::format("{} lines", lines_.size())
                                       : std::format("{} display lines, long ones wrap", lines_.size());
    }

    void clamp() {
        const std::size_t visible = static_cast<std::size_t>(std::max(1, rows_));
        const std::size_t max_first = lines_.size() > visible ? lines_.size() - visible : 0;
        first_ = std::min(first_, max_first);
    }

    std::string summary_;
    std::vector<DisplayLine> lines_;
    std::size_t items_ = 0;  // strings, records or wordings before wrapping
    TextStyle style_;
    std::size_t first_ = 0;
    int rows_ = 30;
};

// Builds the lines of an entry; false with `error` set when the layout cannot be shown.
bool build(const EntryContext& c, const TextStyle& style, std::string& summary, std::vector<DisplayLine>& lines,
           std::size_t& items, std::string& error) {
    const std::string stem = stem_of(c.archive->name);
    const std::string name = std::format("{}:{}", c.archive->name, c.index);
    const formats::EntryLayout layout = formats::classify_entry(stem, c.bytes);
    summary = std::string{formats::to_string(layout.kind)};
    using enum formats::LayoutKind;
    switch (layout.kind) {
        case packed:
        case packed_noheader: {
            std::vector<std::string> strings;
            if (layout.kind == packed) {
                auto t = formats::parse_string_table(c.bytes, name);
                if (!t) {
                    error = t.error().message;
                    return false;
                }
                strings = std::move(t->strings);
            } else {
                strings = formats::packed_strings(c.bytes);
            }
            summary += ", " + counted(strings.size(), "string", "strings") + " by number";
            items = strings.size();
            for (std::size_t i = 0; i < strings.size(); ++i) {
                add_item(lines, style, std::to_string(i), strings[i]);
            }
            return true;
        }
        case message: {
            auto m = formats::parse_message(c.bytes, name);
            if (!m) {
                error = m.error().message;
                return false;
            }
            items = 1;
            add_item(lines, style, "1", *m);
            return true;
        }
        case diplomacy: {
            auto d = formats::parse_diplomacy(c.bytes, name);
            if (!d) {
                error = d.error().message;
                return false;
            }
            summary += std::format(", {}, flag {}, header says {} used", counted(d->non_empty(), "wording", "wordings"),
                                   d->flag, d->used_slots);
            lines.push_back({"",
                             std::format("{} of one message (the game picks one at random)",
                                         counted(d->non_empty(), "alternative wording", "alternative wordings")),
                             true});
            for (std::size_t i = 0; i < d->slots.size(); ++i) {
                if (!d->slots[i].empty()) {
                    ++items;
                    add_item(lines, style, std::format("w{}", i), d->slots[i]);
                }
            }
            items += 1;  // the heading line
            return true;
        }
        case records_text:
        case records_mixed: {
            auto t = formats::parse_text_table(c.bytes, name);
            if (!t) {
                error = t.error().message;
                return false;
            }
            summary += std::format(", {} of {} bytes", counted(t->count, "record", "records"), t->record_size);
            items = t->count;
            const bool named = (stem == "MSGENG" || stem == "ENGMSG") && t->record_size > formats::kNamedRecordNameSize;
            if (named) {
                auto recs = formats::parse_named_records(*t, formats::kNamedRecordNameSize, name);
                if (recs) {
                    for (std::size_t i = 0; i < recs->size(); ++i) {
                        add_item(lines, style, std::to_string(i), (*recs)[i].name + ": " + (*recs)[i].text);
                    }
                    return true;
                }
            }
            for (std::size_t i = 0; i < t->count; ++i) {
                const auto s = formats::record_string(*t, i, name);
                add_item(lines, style, std::to_string(i), s ? std::string_view{*s} : std::string_view{});
            }
            return true;
        }
        default:
            error = std::format("{}: layout '{}' is not text", name, formats::to_string(layout.kind));
            return false;
    }
}

}  // namespace

// A string with its codes as tokens: {80} placeholder, <0A> control byte below 0x20, [A0] byte above the placeholders.
std::string render_tokens(std::string_view text) {
    std::string out;
    for (const formats::TextToken& t : formats::tokenize(text)) {
        switch (t.kind) {
            case formats::TokenKind::literal:
                out += t.text;
                break;
            case formats::TokenKind::control:
                out += std::format("<{:02X}>", t.code);
                break;
            case formats::TokenKind::placeholder:
                out += std::format("{{{:02X}}}", t.code);
                break;
            case formats::TokenKind::high:
                out += std::format("[{:02X}]", t.code);
                break;
        }
    }
    return out;
}

// Takes the entries of text archives that have a text layout.
EntryViewProvider text_provider() {
    return {.name = "text",
            .accepts =
                [](const EntryContext& c) {
                    const std::string stem = stem_of(c.archive->name);
                    return formats::is_text_archive(stem) && shown_as_text(formats::classify_entry(stem, c.bytes).kind);
                },
            .create = [](const EntryContext& c) -> std::unique_ptr<EntryView> {
                std::string summary;
                std::vector<DisplayLine> lines;
                std::string error;
                std::size_t items = 0;
                TextStyle style = TextStyle::open(c.catalog, stem_of(c.archive->name));
                if (!build(c, style, summary, lines, items, error)) {
                    OPENMOO2_LOG_DEBUG("viewer", "text of {}:{} cannot be shown: {}", c.archive->name, c.index,
                                       log::untrusted(error));
                    lines.push_back({"", error, false});
                    summary = "cannot show";
                    items = 1;
                }
                OPENMOO2_LOG_DEBUG("viewer", "text view of {}:{}: {} items in {} lines", c.archive->name, c.index,
                                   items, lines.size());
                return std::make_unique<TextView>(std::move(summary), std::move(lines), items, std::move(style));
            }};
}

}  // namespace openmoo2::viewer
