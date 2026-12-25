// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for openmoo2.ini (#1045): any bytes give settings and warnings, never an end of the program. A file
// put into the order of today and a file with its own values written into it read the same as before.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_settings <corpus dir>
// Seeds: py -3 -I tests/fuzz/make_reader_seeds.py
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/utf8.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2;
    const std::string_view bytes(reinterpret_cast<const char*>(data), size);  // NOLINT(*-reinterpret-cast)
    const auto text = config_text(bytes);
    if (!text) {
        return 0;  // no text: the program keeps the file and writes a new one
    }
    (void)first_line_not_utf8(bytes);
    if (kNamesAreText && !is_utf8(*text)) {
        __builtin_trap();
    }
    const PlayerConfig config = parse_config(*text).config;
    const RuleNames rules = app::rule_names();
    const RearrangedConfig sorted = rearrange_config(*text, rules);
    if (sorted.state == RearrangedConfig::State::done && !(parse_config(sorted.text).config == config)) {
        __builtin_trap();
    }
    if (!(parse_config(update_config(*text, config, rules)).config == config)) {
        __builtin_trap();
    }
    (void)changed_settings(config);
    return 0;
}
