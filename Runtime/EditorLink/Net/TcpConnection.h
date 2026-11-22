#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "Core/Result.h"

namespace SDEngine::EditorLink
{
    enum class SendError
    {
        Closed,
        QueueFull,
    };

    // 暫定値（案）。測った値を記録し、最後の人の確認で決める（21_通信と同期 3.4 節）。
    struct TcpConnectionLimits
    {
        uint64_t receive_queue_bytes = 32ull * 1024 * 1024;
        uint32_t send_queue_messages = 10000;
        uint64_t send_queue_bytes = 64ull * 1024 * 1024;
    };

    // ランタイムがエディタにつなぐ側（Q-EDT-13）。送受信は専用のネットワークスレッドが行い、
    // メインスレッドは Send と TryReceive で届けるだけにする（Q-EDT-03）。TCP_NODELAY を有効にする。
    class TcpConnection
    {
      public:
        // つながるまで待つ（呼び出したスレッドを止める）。再試行は呼び出し側が行う。
        [[nodiscard]] static Result<std::unique_ptr<TcpConnection>> Connect(std::string_view host, uint16_t port,
                                                                            TcpConnectionLimits limits = {});

        // 送信待ちを送れる分だけ送ってから、ネットワークスレッドを止めて閉じる。
        ~TcpConnection();
        TcpConnection(const TcpConnection&) = delete;
        TcpConnection& operator=(const TcpConnection&) = delete;

        // json は UTF-8 の JSON 1 つ（フレームにして送る）。送信待ちが上限を超えるときは QueueFull を返す。
        [[nodiscard]] Result<void, SendError> Send(std::string_view json);

        // 届いた順に 1 つ返す。無ければ nullopt。受信キューが上限に達すると、ネットワークスレッドは
        // ここで取り出されるまで読むのをやめる（送り手が OS のバッファで待つ）。メッセージは捨てない。
        [[nodiscard]] std::optional<std::string> TryReceive();

        // 相手が閉じた、またはフレームの形が壊れたら false。閉じたあとも、受信済みのメッセージは取り出せる。
        [[nodiscard]] bool IsOpen() const;

        // 接続を閉じる（呼び出し側が壊れたメッセージを受けたとき）。送信待ちは送らずに捨てる。
        void Abort();

      private:
        struct Impl;
        explicit TcpConnection(std::unique_ptr<Impl> impl);

        std::unique_ptr<Impl> impl;
    };
}
