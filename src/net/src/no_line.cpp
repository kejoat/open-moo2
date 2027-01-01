// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Stands in for code_word.cpp, word_door.cpp and library_line.cpp on macOS, which is only compiled and has neither of
// their libraries (src/net/CMakeLists.txt): nobody can take part, nothing listens, nobody is called and no word is one.
// What asks can_take_part() first says so to the player.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "openmoo2/net/library_line.hpp"
#include "openmoo2/net/word_door.hpp"

namespace openmoo2::net {

bool can_take_part() {
    return false;
}
void wipe(void* bytes, std::size_t size) noexcept {
    std::fill_n(static_cast<volatile std::uint8_t*>(bytes), size, std::uint8_t{0});
}
bool Known::same(const Known& other) const noexcept {
    return size > 0 && size == other.size && name == other.name && secret.value == other.secret.value;
}
bool Known::seat_secret() const noexcept {
    return false;
}
std::optional<Known> known_from_word(std::string_view /*typed*/) {
    return std::nullopt;
}
Origin origin_of(std::span<const std::uint8_t, 16> /*address*/) {
    return {};
}

// ---- the proof ----

struct WordHost::Visitor {};

WordHost::WordHost(Connector& below, LineClock clock, Address address, LineGrows grow)
    : below_(below), clock_(std::move(clock)), address_(std::move(address)), grow_(std::move(grow)) {}
WordHost::~WordHost() = default;
std::string WordHost::offer(int /*seat*/) {
    return {};
}
bool WordHost::keep(int /*seat*/, const Known& /*his*/) {
    return false;
}
void WordHost::take_back(int /*seat*/) {}
void WordHost::only(Reach /*most*/) {}
WordHost::Offer WordHost::offer_of(int /*seat*/) const {
    return Offer::none;
}
std::optional<std::string> WordHost::word(int /*seat*/) const {
    return std::nullopt;
}
int WordHost::wrong_tries(int /*seat*/) const {
    return 0;
}
std::optional<Known> WordHost::secret(int /*seat*/) const {
    return std::nullopt;
}
std::optional<int> WordHost::seat_of(const Connection& /*line*/) {
    return std::nullopt;
}
Expected<std::string, std::string> WordHost::listen() {
    return Unexpected<std::string>{"network games do not work on macOS yet"};
}
void WordHost::stop_listening() {}
std::unique_ptr<Connection> WordHost::accept() {
    return nullptr;
}
std::unique_ptr<Connection> WordHost::connect(const std::string& /*place*/) {
    return nullptr;
}

WordGuest::WordGuest(Connector& below, LineClock clock, LineGrows grow)
    : below_(below), clock_(std::move(clock)), grow_(std::move(grow)) {}
bool WordGuest::use(std::string_view /*typed*/) {
    return false;
}
bool WordGuest::use(const Known& /*mine*/) {
    return false;
}
std::unique_ptr<Connection> WordGuest::connect(const std::string& /*place*/) {
    return nullptr;
}
bool WordGuest::try_again() {
    return false;
}
std::optional<Known> WordGuest::secret() const {
    return std::nullopt;
}
Expected<std::string, std::string> WordGuest::listen() {
    return Unexpected<std::string>{"a guest does not listen"};
}

// ---- the line ----

struct LibraryPort {};

void LineLibrary::limit(std::optional<Reach> /*most*/) noexcept {}
LineLibrary::LineLibrary(const LineWeather& /*first*/) {}
LineLibrary::~LineLibrary() = default;
bool LineLibrary::started() noexcept {
    return false;
}
void LineLibrary::look_after() {}
std::size_t LineLibrary::leaving() noexcept {
    return 0;
}
void LineLibrary::weather(const LineWeather& /*now*/) {}

LibraryConnector::LibraryConnector(LibraryWay way) : way_(way) {}
LibraryConnector::~LibraryConnector() = default;
Expected<std::string, std::string> LibraryConnector::listen() {
    return Unexpected<std::string>{"network games do not work on macOS yet"};
}
void LibraryConnector::stop_listening() {}
Expected<std::string, std::string> LibraryConnector::open_at(std::uint32_t /*address*/, Reach /*most*/) {
    return listen();
}
void LibraryConnector::let_in(Reach /*most*/) {}
std::unique_ptr<Connection> LibraryConnector::accept() {
    return nullptr;
}
std::unique_ptr<Connection> LibraryConnector::connect(const std::string& /*place*/) {
    return nullptr;
}
std::optional<LineFacts> facts_of(const Connection& /*line*/) {
    return std::nullopt;
}
Origin address_of(const Connection& /*line*/) {
    return {};
}
void take_large(Connection& /*line*/) {}

}  // namespace openmoo2::net
