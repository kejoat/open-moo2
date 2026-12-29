// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How much larger a program becomes (#2457): the same few lines without the network library, with it, and with only the
// layer of the code word.
#include <cstdio>
#ifdef TRIAL_WITH_LIBRARY
#include <steam/isteamnetworkingutils.h>
#include <steam/steamnetworkingsockets.h>
#endif
#ifdef TRIAL_WITH_WORD
#include "word_door.hpp"

namespace {
// A Connector that leads nowhere.
class NoLine final : public openmoo2::net::Connector {
public:
    openmoo2::Expected<std::string, std::string> listen() override { return std::string{}; }
    void stop_listening() override {}
    std::unique_ptr<openmoo2::net::Connection> accept() override { return nullptr; }
    std::unique_ptr<openmoo2::net::Connection> connect(const std::string&) override { return nullptr; }
};
}  // namespace
#endif

int main() {
#ifdef TRIAL_WITH_LIBRARY
    SteamNetworkingErrMsg error{};
    if (!GameNetworkingSockets_Init(nullptr, error)) {
        std::printf("the library does not start: %s\n", error);
        return 1;
    }
    std::printf("a pair of ends: %d\n",
                static_cast<int>(SteamNetworkingSockets()->ConnectByIPAddress(SteamNetworkingIPAddr{}, 0, nullptr)));
    GameNetworkingSockets_Kill();
#endif
#ifdef TRIAL_WITH_WORD
    NoLine none;
    trial::WordHost host(
        none, [] { return trial::Millis{}; }, [](const openmoo2::net::Connection&) { return std::string{}; });
    trial::WordGuest guest(none, [] { return trial::Millis{}; });
    std::printf("a word: %d, a line: %d\n", guest.use(host.offer(1)) ? 1 : 0,
                guest.connect("") || host.accept() ? 1 : 0);
#endif
    std::puts("done");
    return 0;
}
