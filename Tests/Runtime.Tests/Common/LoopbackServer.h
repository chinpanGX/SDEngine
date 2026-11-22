#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <winsock2.h>

namespace SDEngine::Tests
{
    // テストの中の小さな待ち受け（127.0.0.1 の空いているポート）。エディタの代わりに TcpConnection の相手をする。
    class LoopbackServer
    {
      public:
        LoopbackServer();
        ~LoopbackServer();
        LoopbackServer(const LoopbackServer&) = delete;
        LoopbackServer& operator=(const LoopbackServer&) = delete;

        [[nodiscard]] uint16_t GetPort() const;

        // 接続を 1 本受ける。待つのは timeout_ms まで。受けられなければ false。
        [[nodiscard]] bool Accept(uint32_t timeout_ms = 5000);

        // 受けた接続から、フレーム 1 つ分の本文を読む。timeout_ms 待っても届かない、または閉じられたら nullopt。
        [[nodiscard]] std::optional<std::string> ReadFrame(uint32_t timeout_ms = 5000);

        void Write(std::span<const uint8_t> bytes);

        // 接続を閉じる（相手の recv は 0 を返す）。
        void ClosePeer();

        // 受けた接続を相手（TcpConnection）が閉じたか。timeout_ms のあいだ待つ。
        [[nodiscard]] bool IsPeerClosed(uint32_t timeout_ms = 1000);

      private:
        SOCKET listener = INVALID_SOCKET;
        SOCKET peer = INVALID_SOCKET;
        uint16_t port = 0;
        std::vector<uint8_t> pending;
    };
}
