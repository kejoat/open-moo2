// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/design_sort.hpp"

#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/text_input.hpp"

namespace openmoo2::ui {

void DesignSort::press(DesignColumn on) noexcept {
    if (column != on) {
        *this = {.column = on};
    } else if (!turned) {
        turned = true;
    } else {
        *this = {};
    }
}

bool DesignSort::rises() const noexcept {
    const bool words = column == DesignColumn::name || column == DesignColumn::text;
    return words != turned;
}

DesignSortKey design_words_key(std::string_view text, DataLanguage language) {
    DesignSortKey out{.words = fold_for_search(render::font_text_to_utf8(text, language), false)};
    out.words.erase(0, std::min(out.words.find_first_not_of(' '), out.words.size()));  // some names begin with a blank
    return out;
}

bool design_sorts_before(const DesignSortKey& a, const DesignSortKey& b, bool turned) noexcept {
    if (a.empty() || b.empty()) {
        return !a.empty() && b.empty();
    }
    if (a.number && b.number) {
        return turned ? *a.number < *b.number : *a.number > *b.number;
    }
    return turned ? a.words > b.words : a.words < b.words;
}

}  // namespace openmoo2::ui
