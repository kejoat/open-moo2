// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for a campaign as one file (#465): arbitrary bytes as the archive must never crash or hit undefined
// behaviour. What is accepted has only names and sizes the format allows, and is the same after a save has held it.
// Seeds: make_campaign_file_seeds.py, whole files and files with one fault each.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/campaign/package.hpp"

namespace {

using namespace openmoo2;

void must(bool holds) {
    if (!holds) {
        __builtin_trap();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const auto archive =
        package::Archive::read_bytes(campaign::campaign_format(), std::vector<std::uint8_t>(data, data + size), "fuzz");
    if (!archive) {
        must(!archive.error().sentence(Language::german).empty());
        return 0;
    }
    must((*archive)->sha256().size() == 64);
    auto files = campaign::files_of(**archive, size % 2 == 0);
    if (!files) {
        must(!files.error().empty());
        return 0;
    }
    std::size_t total = 0;
    for (const auto& [name, text] : files->files) {
        must(package::place_of(campaign::campaign_format(), name) != nullptr && text.size() <= campaign::kMaxTextFile);
        total += text.size();
    }
    must(total <= campaign::kMaxPackedSize && campaign::fault_of_files(*files).empty());
    const std::vector<std::uint8_t> packed = campaign::pack_files(*files);
    const auto back = campaign::unpack_files(std::span<const std::uint8_t>{packed});
    must(back && back->files == files->files);
    (void)campaign::title_of(*files, "de");
    const std::string number = files->file_sha256;
    const auto package = campaign::open_package(std::move(*files));
    must(package ? (*package)->files.file_sha256 == number : !campaign::sentences_of(package.error(), true).empty());
    return 0;
}
