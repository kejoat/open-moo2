// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/pointer_set.hpp"

#include <algorithm>
#include <charconv>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::ui {
namespace {

using Texts = std::array<std::string_view, kPointerSets>;

// The drawings, one text for each people (docs/design/mouse-pointers.md "The form of the drawings").
constexpr Texts kNormal{
#include "pointer_sets/normal.inc"
};
constexpr Texts kAttack{
#include "pointer_sets/attack.inc"
};
constexpr Texts kScan{
#include "pointer_sets/scan.inc"
};
constexpr Texts kBoarding{
#include "pointer_sets/boarding.inc"
};
constexpr Texts kDenied{
#include "pointer_sets/denied.inc"
};
constexpr Texts kWaiting{
#include "pointer_sets/waiting.inc"
};
constexpr Texts kMoveE{
#include "pointer_sets/move_e.inc"
};
constexpr Texts kMoveNe{
#include "pointer_sets/move_ne.inc"
};
constexpr Texts kMoveN{
#include "pointer_sets/move_n.inc"
};
constexpr Texts kMoveNw{
#include "pointer_sets/move_nw.inc"
};
constexpr Texts kMoveW{
#include "pointer_sets/move_w.inc"
};
constexpr Texts kMoveSw{
#include "pointer_sets/move_sw.inc"
};
constexpr Texts kMoveS{
#include "pointer_sets/move_s.inc"
};
constexpr Texts kMoveSe{
#include "pointer_sets/move_se.inc"
};

struct Kind {
    std::string_view name;
    const Texts* texts;
};
constexpr std::array<Kind, kPointerShapes> kKinds{{{"normal", &kNormal},
                                                   {"attack", &kAttack},
                                                   {"scan", &kScan},
                                                   {"boarding", &kBoarding},
                                                   {"denied", &kDenied},
                                                   {"waiting", &kWaiting},
                                                   {"move-e", &kMoveE},
                                                   {"move-ne", &kMoveNe},
                                                   {"move-n", &kMoveN},
                                                   {"move-nw", &kMoveNw},
                                                   {"move-w", &kMoveW},
                                                   {"move-sw", &kMoveSw},
                                                   {"move-s", &kMoveS},
                                                   {"move-se", &kMoveSe}}};

constexpr std::int32_t kSide = 32;
constexpr std::int32_t kMostMs = 10'000;
using Dot = std::array<std::uint8_t, 4>;

// The words of a line. `count` goes on behind the last one that is kept, so a line with too many is seen as wrong.
struct Words {
    std::array<std::string_view, 3> word{};
    std::size_t count = 0;
};
Words words_of(std::string_view line) {
    Words out;
    while (!line.empty()) {
        const std::size_t end = std::min(line.find(' '), line.size());
        if (out.count < out.word.size()) {
            out.word[out.count] = line.substr(0, end);
        }
        ++out.count;
        line.remove_prefix(std::min(end + 1, line.size()));
    }
    return out;
}

// A whole number from 0 to `most`; -1 = none.
std::int32_t number_of(std::string_view text, std::int32_t most, int base = 10) {
    std::int32_t out = -1;
    const char* const last = text.data() + text.size();
    const auto [end, fault] = std::from_chars(text.data(), last, out, base);
    return fault == std::errc{} && end == last && out >= 0 && out <= most ? out : -1;
}

// Reads one text line by line. A picture begins as the one before it, and its lines say what is different.
class ShapeReader {
public:
    std::optional<PointerLooks> read(std::string_view text) {
        while (!text.empty()) {
            const std::size_t end = std::min(text.find('\n'), text.size());
            if (!take(text.substr(0, end))) {
                return std::nullopt;
            }
            text.remove_prefix(std::min(end + 1, text.size()));
        }
        const auto finished = [this](std::size_t state) -> render::PointerFilmPtr {
            const auto& film = films_[state];
            if (!film || film->pictures.empty()) {
                return nullptr;
            }
            film->hot = hot_;
            return film;
        };
        PointerLooks out{finished(0), finished(1), finished(2)};
        return out.idle ? std::optional{std::move(out)} : std::nullopt;
    }

private:
    bool take(std::string_view line) {
        const Words w = words_of(line);
        const std::string_view first = w.word[0];
        if (first == "hot") {
            hot_ = {number_of(w.word[1], kSide - 1), number_of(w.word[2], kSide - 1)};
            return w.count == 3 && hot_.x >= 0 && hot_.y >= 0;
        }
        constexpr std::array<std::string_view, 3> kStates{"idle", "click", "hover"};
        if (const auto at = std::ranges::find(kStates, first); at != kStates.end()) {
            const std::int32_t ms = number_of(w.word[1], kMostMs);
            now_ = std::make_shared<render::PointerFilm>();
            now_->each = std::chrono::milliseconds{ms};
            films_[static_cast<std::size_t>(at - kStates.begin())] = now_;
            return w.count == 2 && ms > 0;
        }
        if (!now_) {
            return colour(w);
        }
        if (first == "=") {  // one of the pictures before
            const std::int32_t at = number_of(w.word[1], static_cast<std::int32_t>(seen_.size()) - 1);
            if (w.count != 2 || at < 0) {
                return false;
            }
            grid_ = seen_[static_cast<std::size_t>(at)];
            now_->pictures.push_back(grid_);
            fresh_ = false;
            return true;
        }
        if (first == "+") {
            now_->pictures.push_back(grid_);
            seen_.push_back(grid_);
            fresh_ = true;
            return w.count == 1;
        }
        return row(w);
    }

    // "a 1040ff" or "a 1040ff80": a letter and its colour, perhaps with how far it covers.
    bool colour(const Words& w) {
        const std::string_view hex = w.word[1];
        if (w.count != 2 || w.word[0].size() != 1 || (hex.size() != 6 && hex.size() != 8)) {
            return false;
        }
        Dot c{0, 0, 0, 255};
        for (std::size_t i = 0; i * 2 < hex.size(); ++i) {
            const std::int32_t part = number_of(hex.substr(i * 2, 2), 255, 16);
            if (part < 0) {
                return false;
            }
            c[i] = static_cast<std::uint8_t>(part);
        }
        colours_.emplace_back(w.word[0][0], c);
        return true;
    }

    // "3 4 kkaab": row, first column and the letters from there on; a point is a clear dot.
    bool row(const Words& w) {
        const std::int32_t y = number_of(w.word[0], kSide - 1);
        const std::int32_t x = number_of(w.word[1], kSide - 1);
        if (w.count != 3 || y < 0 || x < 0 || !fresh_ || w.word[2].size() > static_cast<std::size_t>(kSide - x)) {
            return false;
        }
        const auto from = static_cast<std::ptrdiff_t>((y * kSide + x) * 4);
        auto to = grid_.bytes.begin() + from;
        for (const char letter : w.word[2]) {
            Dot c{};
            if (letter != '.') {
                const auto known = std::ranges::find(colours_, letter, &std::pair<char, Dot>::first);
                if (known == colours_.end()) {
                    return false;
                }
                c = known->second;
            }
            to = std::ranges::copy(c, to).out;
        }
        for (render::Rgba32Image* const picture : {&now_->pictures.back(), &seen_.back()}) {
            std::copy(grid_.bytes.begin() + from, to, picture->bytes.begin() + from);
        }
        return true;
    }

    render::Point hot_{};
    std::vector<std::pair<char, Dot>> colours_{};
    std::array<std::shared_ptr<render::PointerFilm>, 3> films_{};
    std::shared_ptr<render::PointerFilm> now_{};
    std::vector<render::Rgba32Image> seen_{};  // the pictures a later one may be equal to
    bool fresh_ = false;                       // lines of the newest one may follow
    render::Rgba32Image grid_{{kSide, kSide}, std::vector<std::uint8_t>(std::size_t{4} * kSide * kSide)};
};

}  // namespace

std::string_view pointer_shape_name(std::size_t shape) noexcept {
    return shape < kKinds.size() ? kKinds[shape].name : std::string_view{};
}

std::optional<PointerUse> pointer_use(int number, bool battle) noexcept {
    const auto use = [](PointerShape shape, bool over_ship = false) {
        return std::optional{PointerUse{static_cast<std::size_t>(shape), over_ship}};
    };
    if (number == kPointerNormal) {
        return use(PointerShape::normal);
    }
    if (number == kPointerNo) {
        return use(PointerShape::denied);
    }
    if (!battle) {
        return number >= 7 && number <= 10 ? use(PointerShape::waiting) : std::nullopt;
    }
    if (number >= 4 && number <= 11) {
        return PointerUse{static_cast<std::size_t>(PointerShape::move_first) + static_cast<std::size_t>(number - 4)};
    }
    switch (number) {
        case 3:
            return use(PointerShape::boarding, true);  // the original has it over a ship only
        case 12:
            return use(PointerShape::attack, true);
        case 13:
            return use(PointerShape::scan, true);
        case 14:
            return use(PointerShape::scan);
        default:
            return number >= 15 && number <= 18 ? use(PointerShape::waiting) : std::nullopt;
    }
}

std::optional<PointerLooks> read_pointer_shape(std::string_view text) {
    return ShapeReader{}.read(text);
}

PointerSetPtr built_in_pointers(std::size_t race) {
    static std::array<PointerSetPtr, kPointerSets> kept;
    if (race >= kept.size()) {
        return nullptr;
    }
    if (!kept[race]) {
        auto made = std::make_shared<PointerSet>();
        for (std::size_t i = 0; i < kKinds.size(); ++i) {
            if (auto looks = read_pointer_shape((*kKinds[i].texts)[race])) {
                made->shapes[i] = std::move(*looks);
            } else {  // a test reads them all; the original's picture would stand there
                OPENMOO2_LOG_WARN("ui", "pointer set {}: the drawing '{}' cannot be read", race, kKinds[i].name);
            }
        }
        kept[race] = std::move(made);
        OPENMOO2_LOG_DEBUG("ui", "pointer set {} read", race);
    }
    return kept[race];
}

render::PointerFilmPtr original_pointer_film(const formats::PaletteEntry& images, const formats::Palette& palette,
                                             int number, std::int32_t hot) {
    if (number < 1 || number > kPointerCount) {
        return nullptr;
    }
    const auto& image = images.cursors[static_cast<std::size_t>(number - 1)];
    if (std::ranges::all_of(image, [](std::uint8_t index) { return index == 0; })) {
        return nullptr;
    }
    constexpr auto kDots = static_cast<std::int32_t>(formats::kCursorSize);
    render::Rgba32Image picture{{kDots, kDots}, std::vector<std::uint8_t>(image.size() * 4)};
    for (std::size_t i = 0; i < image.size(); ++i) {
        if (image[i] != 0) {
            const auto& c = palette.colors[image[i]];
            std::ranges::copy(Dot{c.r, c.g, c.b, 255}, picture.bytes.begin() + static_cast<std::ptrdiff_t>(i * 4));
        }
    }
    auto film = std::make_shared<render::PointerFilm>();
    film->hot = {hot, hot};
    film->dots = kDots;
    film->pictures.push_back(std::move(picture));
    return film;
}

}  // namespace openmoo2::ui
