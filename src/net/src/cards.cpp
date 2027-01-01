// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The network cards of this computer as the system lists them (address.hpp). No packet is sent for it.
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/net/address.hpp"

#ifdef _WIN32
// The order matters: winsock2 before everything that brings windows.h.
#include <winsock2.h>
// clang-format off
#include <ws2tcpip.h>
#include <iphlpapi.h>
// clang-format on
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#endif

namespace openmoo2::net {
namespace {

// The bytes of an address in the order of the network.
std::uint32_t ipv4_of(const sockaddr_in& address) {
    std::uint8_t bytes[4]{};
    static_assert(sizeof(address.sin_addr) == sizeof(bytes));
    std::memcpy(bytes, &address.sin_addr, sizeof(bytes));
    return std::uint32_t{bytes[0]} << 24U | std::uint32_t{bytes[1]} << 16U | std::uint32_t{bytes[2]} << 8U | bytes[3];
}

}  // namespace

#ifdef _WIN32

std::vector<Card> cards_of_this_computer() {
    constexpr ULONG kFlags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                             GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME;
    ULONG size = 16U << 10U;
    std::vector<std::byte> room;
    ULONG result = ERROR_BUFFER_OVERFLOW;
    for (int n = 0; n < 4 && result == ERROR_BUFFER_OVERFLOW; ++n) {  // a card can come in between
        room.resize(size);
        result =
            GetAdaptersAddresses(AF_INET, kFlags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(room.data()), &size);
    }
    if (result != NO_ERROR) {
        OPENMOO2_LOG_WARN("net", "the system names no network cards: error {}", result);
        return {};
    }
    std::vector<Card> out;
    for (const auto* card = reinterpret_cast<const IP_ADAPTER_ADDRESSES*>(room.data()); card != nullptr;
         card = card->Next) {
        if (card->OperStatus != IfOperStatusUp || card->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
            continue;
        }
        for (const auto* one = card->FirstUnicastAddress; one != nullptr; one = one->Next) {
            if (one->Address.lpSockaddr != nullptr && one->Address.lpSockaddr->sa_family == AF_INET) {
                out.push_back({.address = ipv4_of(*reinterpret_cast<const sockaddr_in*>(one->Address.lpSockaddr)),
                               .gateway = card->FirstGatewayAddress != nullptr,
                               .bits = one->OnLinkPrefixLength});
            }
        }
    }
    return out;
}

#else

namespace {

// The cards with a way out of their network: the lines of the route table with no target of their own.
std::vector<std::string> cards_with_gateway() {
    std::vector<std::string> out;
    std::ifstream routes("/proc/net/route");
    std::string line;
    std::getline(routes, line);  // the headings
    while (std::getline(routes, line)) {
        std::istringstream words(line);
        std::string card, target, gateway;
        if (words >> card >> target >> gateway && target == "00000000" && gateway != "00000000") {
            out.push_back(card);
        }
    }
    return out;
}

}  // namespace

std::vector<Card> cards_of_this_computer() {
    ifaddrs* first = nullptr;
    if (getifaddrs(&first) != 0) {
        OPENMOO2_LOG_WARN("net", "the system names no network cards");
        return {};
    }
    const std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> all(first, &freeifaddrs);
    const std::vector<std::string> out_of_it = cards_with_gateway();
    std::vector<Card> out;
    for (const ifaddrs* card = all.get(); card != nullptr; card = card->ifa_next) {
        const bool runs = (card->ifa_flags & IFF_UP) != 0 && (card->ifa_flags & IFF_LOOPBACK) == 0;
        if (runs && card->ifa_addr != nullptr && card->ifa_addr->sa_family == AF_INET) {
            out.push_back(
                {.address = ipv4_of(*reinterpret_cast<const sockaddr_in*>(card->ifa_addr)),
                 .gateway = std::ranges::find(out_of_it, std::string{card->ifa_name}) != out_of_it.end(),
                 .bits = card->ifa_netmask == nullptr
                             ? 0
                             : std::popcount(ipv4_of(*reinterpret_cast<const sockaddr_in*>(card->ifa_netmask)))});
        }
    }
    return out;
}

#endif

}  // namespace openmoo2::net
