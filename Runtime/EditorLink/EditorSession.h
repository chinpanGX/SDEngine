#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "Core/Result.h"
#include "EditorLink/Net/TcpConnection.h"
#include "EditorLink/Protocol/Envelope.h"

namespace SDEngine::EditorLink
{
    struct Endpoint
    {
        std::string host;
        uint16_t port = 0;
    };

    // "127.0.0.1:<port>" の形（Runtime.exe の --editor の値）。ほかの形は nullopt。
    [[nodiscard]] std::optional<Endpoint> ParseEndpoint(std::string_view text);

    // エディタとの接続と受信キューを持ち、フレームの先頭で受けたメッセージを処理する入口。
    // 起動の順序（Hello から全体送りまで）は FR-EDT-13 で足す。
    class EditorSession
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<EditorSession>> Connect(const Endpoint& endpoint,
                                                                            TcpConnectionLimits limits = {});

        [[nodiscard]] Result<void, SendError> Send(const Envelope& envelope);

        // メインスレッドのフレームの先頭で呼ぶ。受信キューのメッセージを、届いた順に handler へ渡す。
        // 壊れた JSON を受けたら、例外にせずログを書いて接続を閉じ、残りは捨てる（毎フレームのループで投げない）。
        // handler に渡した数を返す。
        uint32_t ProcessReceived(const std::function<void(const Envelope&)>& handler);

        [[nodiscard]] bool IsConnected() const;

      private:
        explicit EditorSession(std::unique_ptr<TcpConnection> connection);

        std::unique_ptr<TcpConnection> connection;
    };
}
