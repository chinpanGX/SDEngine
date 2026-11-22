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
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::EditorLink
{
    struct Endpoint
    {
        std::string host;
        uint16_t port = 0;
    };

    // "127.0.0.1:<port>" の形（Runtime.exe の --editor の値）。ほかの形は nullopt。
    [[nodiscard]] std::optional<Endpoint> ParseEndpoint(std::string_view text);

    // 接続の最初に送る Hello を作る。protocolHash と schemaHash は、自分の登録内容から求める
    // （--emit-protocol が書く protocol.json と schema.json の値と同じ。FR-EDT-02）。
    // build は表示だけで、エディタは比べない。
    [[nodiscard]] Hello BuildHello(std::string_view session, int32_t pid);

    // HelloReject を受けたときの終了コード（Runtime.exe の 1 は FAIL。D-ENG-57）。
    inline constexpr int32_t HELLO_REJECT_EXIT_CODE = 1;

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

        // HelloReject を受けたら、終了コードが入る。main が見て、後片付けをしてその終了コードで終わる（FR-EDT-16）。
        // 何も無ければ nullopt。
        [[nodiscard]] std::optional<int32_t> GetExitRequest() const;

      private:
        explicit EditorSession(std::unique_ptr<TcpConnection> connection);

        void HandleHelloReject(const Envelope& envelope);

        std::unique_ptr<TcpConnection> connection;
        std::optional<int32_t> exit_request;
    };
}
