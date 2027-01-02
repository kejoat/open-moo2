// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finds the still pictures of the data and their palettes (picture_book.hpp).
#include "openmoo2/content/picture_book.hpp"

#include <algorithm>
#include <format>
#include <vector>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/picture_place.hpp"

namespace openmoo2::content {
namespace {

Unexpected<formats::PictureProblem> no_picture(std::string en, std::string de) {
    return Unexpected{formats::PictureProblem{.en = std::move(en), .de = std::move(de), .other_copy = true}};
}
Unexpected<formats::PictureProblem> not_yet(std::string en, std::string de) {
    return Unexpected{formats::PictureProblem{.en = std::move(en), .de = std::move(de), .later = true}};
}

}  // namespace

// The language's own font file holds the letters ASCII lacks (docs/re/formats/lbx-text.md "Letters beyond ASCII"):
// FONTS + G / F / S / I. English, and a language whose file is missing, use FONTS.LBX.
std::string font_archive_name(const DataFiles& files) {
    constexpr std::array<std::string_view, 5> kLetters{"", "G", "F", "S", "I"};
    const auto n = static_cast<std::size_t>(files.language());
    if (n > 0 && n < kLetters.size()) {
        std::string name = std::format("FONTS{}.LBX", kLetters.at(n));
        if (files.file_path(name)) {
            return name;
        }
    }
    return "FONTS.LBX";
}

PictureBook::~PictureBook() {
    for (const std::string& archive : opened_) {
        files_->let_go(archive);
    }
}

PictureBook::Bytes PictureBook::entry(const std::string& archive, std::size_t number) {
    if (!files_->is_open(archive)) {
        opened_.insert(archive);
    }
    return files_->entry(archive, number);
}

const formats::PaletteEntry* PictureBook::base(std::size_t number) {
    const auto [at, fresh] = bases_.try_emplace(number);
    if (fresh) {
        if (const auto bytes = entry(font_archive_name(*files_), number + 1)) {
            if (auto palette = formats::parse_palette_entry(*bytes)) {
                at->second = std::move(*palette);
            }
        }
    }
    return at->second ? &*at->second : nullptr;
}

const formats::PalettePart* PictureBook::part(std::string_view archive, std::size_t number) {
    const auto [at, fresh] = parts_.try_emplace({std::string{archive}, number});
    if (fresh) {
        if (const auto bytes = entry(at->first.first, number)) {
            if (auto picture = formats::parse_picture(*bytes)) {
                at->second = std::move(picture->palette);
            }
        }
    }
    return at->second ? &*at->second : nullptr;
}

// Of each group of pictures that lie under this one the first one counts, then each other one in its place: so every
// number whose colour changes anywhere is seen. False = the palettes cannot be read.
bool PictureBook::add_ways(formats::PictureSlot& slot, std::string_view archive, std::size_t entry) {
    for (const formats::ShownWith& way : formats::shown_with(archive, entry)) {
        const bool no_base = way.base == formats::kNoBasePalette;
        const formats::PaletteEntry* const colours = no_base ? nullptr : base(way.base);
        if (colours == nullptr && !no_base) {
            return false;
        }
        const formats::PalettePart* const own = slot.picture.palette ? &*slot.picture.palette : nullptr;
        // A group with the picture itself in it stands for this one alone, at its place.
        const auto itself = [&](const formats::PaletteUnder& group) {
            return group.archive == archive && entry >= group.first && entry <= group.last;
        };
        const auto add = [&](std::size_t other_group, std::size_t other) {
            std::vector<const formats::PalettePart*> parts;
            bool placed = false;
            for (std::size_t g = 0; g < way.under.size(); ++g) {
                const formats::PaletteUnder& group = way.under[g];
                const bool mine = itself(group);
                placed = placed || mine;
                if (const auto* const p = mine ? own : part(group.archive, g == other_group ? other : group.first)) {
                    parts.push_back(p);
                }
            }
            if (own != nullptr && !placed) {
                parts.push_back(own);
            }
            if (no_base) {  // what none of the parts has, has no colour
                std::array<bool, 256> there{};
                for (const formats::PalettePart* p : parts) {
                    std::fill_n(there.begin() + p->start, p->colours.size(), true);
                }
                for (std::size_t n = 0; n < there.size(); ++n) {
                    slot.without_colour.at(n) = slot.without_colour.at(n) || !there.at(n);
                }
            }
            const formats::Vga6Palette made =
                formats::compose_palette(no_base ? formats::Vga6Palette{} : colours->colours, parts);
            if (std::ranges::find(slot.ways, made) == slot.ways.end()) {
                slot.ways.push_back(made);
            }
        };
        for (const formats::NumberRange& range : way.taken) {  // these do not keep their colour
            std::fill(slot.without_colour.begin() + range.first, slot.without_colour.begin() + range.last + 1, true);
        }
        add(way.under.size(), 0);
        for (std::size_t g = 0; g < way.under.size(); ++g) {
            for (std::size_t other = way.under[g].first + std::size_t{1};
                 other <= way.under[g].last && !itself(way.under[g]); ++other) {
                add(g, other);
            }
        }
    }
    return true;
}

Expected<std::shared_ptr<const formats::PictureSlot>, formats::PictureProblem> PictureBook::find(
    std::string_view archive, std::size_t number) {
    const std::string name = to_upper_ascii(archive);
    if (!files_->file_path(name)) {
        return no_picture(std::format("your copy of the game has no archive {}", name),
                          std::format("deine Kopie des Spiels hat kein Archiv {}", name));
    }
    const bool open = files_->is_open(name);
    const auto all = files_->archive(name);
    if (!all) {
        auto out = no_picture(std::format("{} of your copy of the game cannot be read: {}", name, all.error()),
                              std::format("{} deiner Kopie des Spiels lässt sich nicht lesen: {}", name, all.error()));
        return Unexpected{formats::PictureProblem{.en = out.error.en, .de = out.error.de, .held = true}};
    }
    if (!open) {
        opened_.insert(name);
    }
    const auto none = [&] {
        return no_picture(std::format("{} has no picture {} in your copy of the game", name, number),
                          std::format("{} hat in deiner Kopie des Spiels kein Bild {}", name, number));
    };
    if (number >= (*all)->count()) {
        return none();
    }
    auto slot = std::make_shared<formats::PictureSlot>();
    slot->entry = (*all)->entries[number];
    auto picture = formats::parse_picture(slot->entry, std::format("{}:{}", name, number));
    if (!picture) {
        return none();
    }
    slot->picture = std::move(*picture);
    if (slot->picture.frame_count != 1) {
        return not_yet(std::format("{} {} is an animation or a button with {} pictures, which this version of OpenMOO2 "
                                   "cannot replace yet",
                                   name, number, slot->picture.frame_count),
                       std::format("{} {} ist eine Animation oder ein Knopf mit {} Bildern, die diese Version von "
                                   "OpenMOO2 noch nicht ersetzen kann",
                                   name, number, slot->picture.frame_count));
    }
    if (!formats::decode_frame(slot->entry, slot->picture, 0)) {
        return none();
    }
    if (!add_ways(*slot, name, number)) {
        return Unexpected{formats::PictureProblem{.en = "the palettes of your copy of the game cannot be read",
                                                  .de = "die Paletten deiner Kopie des Spiels lassen sich nicht lesen",
                                                  .held = true}};
    }
    if (slot->ways.empty()) {
        return not_yet(std::format("OpenMOO2 never shows the picture {} {}", name, number),
                       std::format("OpenMOO2 zeigt das Bild {} {} nirgends", name, number));
    }
    if (!blends_) {
        blends_.emplace();
        if (const auto bytes = entry(font_archive_name(*files_), 0)) {
            if (const auto fonts = formats::parse_font_file(*bytes)) {
                blends_ = fonts->blends;
            }
        }
        blends_->front() = {50, 0, 0, 0};  // whatever the file holds (docs/re/formats/lbx-images.md)
    }
    slot->blends = *blends_;
    return std::shared_ptr<const formats::PictureSlot>{std::move(slot)};
}

}  // namespace openmoo2::content
