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
#include "code_word.hpp"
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
    trial::ProvenConnection line(nullptr, "ABCDEFGH", trial::Side::calls);
    std::printf("open: %d\n", line.open() ? 1 : 0);
#endif
    std::puts("done");
    return 0;
}
