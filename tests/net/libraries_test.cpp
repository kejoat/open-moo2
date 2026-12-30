// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The two libraries of network play are in the build and do what we take them for (#2483). Everything stays inside this
// program: the two ends are a pair in memory, no port opens. Only the library's plain C functions are used: it is built
// without the type information that the sanitizers want for calls through its classes.
#ifndef __APPLE__
#include <sodium.h>
#include <steam/steamnetworkingsockets.h>
#include <steam/steamnetworkingsockets_flat.h>

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>

TEST_CASE("network play: the network library starts, a message goes from one end to the other", "[net][libraries]") {
    SteamNetworkingErrMsg error{};
    const bool started = GameNetworkingSockets_Init(nullptr, error);
    INFO(error);
    REQUIRE(started);
    ISteamNetworkingSockets* all = SteamAPI_SteamNetworkingSockets_v009();
    HSteamNetConnection one = k_HSteamNetConnection_Invalid;
    HSteamNetConnection two = k_HSteamNetConnection_Invalid;
    REQUIRE(SteamAPI_ISteamNetworkingSockets_CreateSocketPair(all, &one, &two, false, nullptr, nullptr));
    const std::string said = "the fleet goes to the third star";
    CHECK(SteamAPI_ISteamNetworkingSockets_SendMessageToConnection(
              all, one, said.data(), static_cast<uint32>(said.size()), k_nSteamNetworkingSend_Reliable, nullptr) ==
          k_EResultOK);
    std::string heard;
    for (int n = 0; n < 2000 && heard.empty(); ++n) {
        SteamNetworkingMessage_t* message = nullptr;
        if (SteamAPI_ISteamNetworkingSockets_ReceiveMessagesOnConnection(all, two, &message, 1) == 1) {
            heard.assign(static_cast<const char*>(message->m_pData), static_cast<std::size_t>(message->m_cbSize));
            message->Release();
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    CHECK(heard == said);
    SteamAPI_ISteamNetworkingSockets_CloseConnection(all, one, 0, nullptr, false);
    SteamAPI_ISteamNetworkingSockets_CloseConnection(all, two, 0, nullptr, false);
    GameNetworkingSockets_Kill();
}

TEST_CASE("network play: libsodium has what the code word needs", "[net][libraries]") {
    REQUIRE(sodium_init() >= 0);
    CHECK(std::string{sodium_version_string()} == "1.0.22");  // docs/design/network-library.md names it
    std::array<std::uint8_t, 32> secret_a{};
    std::array<std::uint8_t, 32> secret_b{};
    crypto_core_ristretto255_scalar_random(secret_a.data());
    crypto_core_ristretto255_scalar_random(secret_b.data());
    std::array<std::uint8_t, 32> a{};
    std::array<std::uint8_t, 32> b{};
    std::array<std::uint8_t, 32> at_a{};
    std::array<std::uint8_t, 32> at_b{};
    REQUIRE(crypto_scalarmult_ristretto255_base(a.data(), secret_a.data()) == 0);
    REQUIRE(crypto_scalarmult_ristretto255_base(b.data(), secret_b.data()) == 0);
    REQUIRE(crypto_scalarmult_ristretto255(at_a.data(), secret_a.data(), b.data()) == 0);
    REQUIRE(crypto_scalarmult_ristretto255(at_b.data(), secret_b.data(), a.data()) == 0);
    CHECK(at_a == at_b);
}
#endif
