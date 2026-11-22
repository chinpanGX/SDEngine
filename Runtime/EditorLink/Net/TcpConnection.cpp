#include "pch.h"
#include "EditorLink/Net/TcpConnection.h"

#include <deque>

#include <winsock2.h>
#include <ws2tcpip.h>

#include "Core/Log.h"
#include "Core/Thread.h"
#include "EditorLink/Protocol/FrameCodec.h"

// 静的ライブラリに書いておくと、リンクする exe に伝わる。
#pragma comment(lib, "ws2_32.lib")

namespace SDEngine::EditorLink
{
    namespace
    {
        // WSAStartup は数えられるので、テストの exe のように別の所で呼んでいても問題ない。
        // 終わりの WSACleanup は呼ばない（プロセスの終わりで OS が片付ける）。
        HRESULT EnsureWinsock()
        {
            static std::once_flag once;
            static int32_t result = 0;
            std::call_once(once, []() {
                WSADATA data{};
                result = WSAStartup(MAKEWORD(2, 2), &data);
            });
            return result == 0 ? S_OK : HRESULT_FROM_WIN32(static_cast<DWORD>(result));
        }

        // 溜まった受信を読むのをやめているときに、取り出されたかを見に戻る間隔。
        constexpr DWORD THROTTLED_POLL_MS = 10;
        // 破棄のときに、送信待ちを送り切るのを待つ上限。
        constexpr uint32_t FLUSH_ON_CLOSE_MS = 1000;
        constexpr uint32_t RECEIVE_CHUNK_BYTES = 64 * 1024;
    }

    struct TcpConnection::Impl
    {
        SOCKET socket = INVALID_SOCKET;
        WSAEVENT socket_event = WSA_INVALID_EVENT;
        WSAEVENT wake_event = WSA_INVALID_EVENT;
        TcpConnectionLimits limits;

        std::atomic<bool> open = true;
        std::atomic<bool> aborted = false;

        std::mutex mutex;
        std::deque<std::string> received;
        uint64_t received_bytes = 0;
        std::deque<std::vector<uint8_t>> send_queue;
        uint64_t pending_send_bytes = 0;

        // ここから下は、ネットワークスレッドだけが触る。
        FrameReader reader;
        std::vector<uint8_t> current_send;
        uint64_t current_send_offset = 0;
        std::vector<uint8_t> receive_buffer = std::vector<uint8_t>(RECEIVE_CHUNK_BYTES);

        // スレッドは最後のメンバにして、ほかのメンバより先に破棄する（~TcpConnection で止める）。
        std::jthread thread;

        ~Impl()
        {
            if (this->socket != INVALID_SOCKET)
            {
                closesocket(this->socket);
            }
            if (this->socket_event != WSA_INVALID_EVENT)
            {
                WSACloseEvent(this->socket_event);
            }
            if (this->wake_event != WSA_INVALID_EVENT)
            {
                WSACloseEvent(this->wake_event);
            }
        }

        [[nodiscard]] bool IsThrottled()
        {
            const std::lock_guard lock(this->mutex);
            return this->received_bytes >= this->limits.receive_queue_bytes;
        }

        void CloseFromNetworkThread()
        {
            this->open = false;
            // 相手に閉じたことが伝わるようにする。ソケットそのものは破棄のときに閉じる。
            shutdown(this->socket, SD_BOTH);
        }

        void ReadAvailable()
        {
            while (this->open && !this->IsThrottled())
            {
                const int32_t chunk_size = recv(this->socket, reinterpret_cast<char*>(this->receive_buffer.data()),
                                              static_cast<int32_t>(this->receive_buffer.size()), 0);
                if (chunk_size == 0)
                {
                    this->open = false;
                    return;
                }
                if (chunk_size < 0)
                {
                    if (WSAGetLastError() != WSAEWOULDBLOCK)
                    {
                        this->open = false;
                    }
                    return;
                }

                auto frames = this->reader.Feed(
                    std::span<const uint8_t>(this->receive_buffer).first(static_cast<uint32_t>(chunk_size)));
                if (!frames)
                {
                    LogError(std::format("[EditorLink] フレームの形が壊れている（{}）。接続を閉じる",
                                         static_cast<int32_t>(frames.error())));
                    this->CloseFromNetworkThread();
                    return;
                }
                const std::lock_guard lock(this->mutex);
                for (std::string& frame : *frames)
                {
                    this->received_bytes += frame.size();
                    this->received.push_back(std::move(frame));
                }
            }
        }

        [[nodiscard]] bool HasPendingSend()
        {
            if (this->current_send_offset < this->current_send.size())
            {
                return true;
            }
            const std::lock_guard lock(this->mutex);
            return !this->send_queue.empty();
        }

        void FlushSend()
        {
            while (this->open)
            {
                if (this->current_send_offset >= this->current_send.size())
                {
                    const std::lock_guard lock(this->mutex);
                    if (this->send_queue.empty())
                    {
                        return;
                    }
                    this->current_send = std::move(this->send_queue.front());
                    this->send_queue.pop_front();
                    this->current_send_offset = 0;
                }

                const uint64_t remaining = this->current_send.size() - this->current_send_offset;
                const int32_t sent =
                    send(this->socket, reinterpret_cast<const char*>(this->current_send.data()) + this->current_send_offset,
                         static_cast<int32_t>(std::min<uint64_t>(remaining, 1u << 20)), 0);
                if (sent < 0)
                {
                    if (WSAGetLastError() != WSAEWOULDBLOCK)
                    {
                        this->open = false;
                    }
                    return;
                }
                this->current_send_offset += static_cast<uint64_t>(sent);
                const std::lock_guard lock(this->mutex);
                this->pending_send_bytes -= static_cast<uint64_t>(sent);
            }
        }

        void ConsumeSocketEvents()
        {
            // WSAEnumNetworkEvents がイベントを元に戻す。受け取った内容は使わず、毎回 recv と send を試す。
            WSANETWORKEVENTS network_events{};
            WSAEnumNetworkEvents(this->socket, this->socket_event, &network_events);
        }

        void Run(std::stop_token stop_token)
        {
            // 停止の依頼でも待ちから起こす。
            const std::stop_callback on_stop(stop_token, [this]() { WSASetEvent(this->wake_event); });

            while (!this->aborted && !stop_token.stop_requested())
            {
                if (this->open)
                {
                    this->FlushSend();
                    this->ReadAvailable();
                }

                const bool throttled = this->open && this->IsThrottled();
                WSAEVENT events[2] = {this->wake_event, this->socket_event};
                const DWORD count = this->open ? 2 : 1;
                WSAWaitForMultipleEvents(count, events, FALSE, throttled ? THROTTLED_POLL_MS : WSA_INFINITE, FALSE);
                WSAResetEvent(this->wake_event);
                this->ConsumeSocketEvents();
            }

            if (this->aborted)
            {
                shutdown(this->socket, SD_BOTH);
                return;
            }
            // 破棄のときは、溜まった送信（Bye など）を送ってから閉じる。
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(FLUSH_ON_CLOSE_MS);
            while (this->open && std::chrono::steady_clock::now() < deadline)
            {
                this->FlushSend();
                if (!this->HasPendingSend())
                {
                    break;
                }
                WSAWaitForMultipleEvents(1, &this->socket_event, FALSE, 50, FALSE);
                this->ConsumeSocketEvents();
            }
        }
    };

    Result<std::unique_ptr<TcpConnection>> TcpConnection::Connect(std::string_view host, uint16_t port,
                                                                  TcpConnectionLimits limits)
    {
        if (const HRESULT started = EnsureWinsock(); FAILED(started))
        {
            return std::unexpected(started);
        }

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        if (inet_pton(AF_INET, std::string(host).c_str(), &address.sin_addr) != 1)
        {
            return std::unexpected(E_INVALIDARG);
        }

        auto impl = std::make_unique<Impl>();
        impl->limits = limits;
        impl->socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (impl->socket == INVALID_SOCKET)
        {
            return std::unexpected(HRESULT_FROM_WIN32(static_cast<DWORD>(WSAGetLastError())));
        }
        const BOOL no_delay = TRUE;
        setsockopt(impl->socket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&no_delay),
                   sizeof(no_delay));
        if (connect(impl->socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0)
        {
            return std::unexpected(HRESULT_FROM_WIN32(static_cast<DWORD>(WSAGetLastError())));
        }

        impl->socket_event = WSACreateEvent();
        impl->wake_event = WSACreateEvent();
        // ここでソケットが非同期（ノンブロッキング）になる。
        if (WSAEventSelect(impl->socket, impl->socket_event, FD_READ | FD_WRITE | FD_CLOSE) != 0)
        {
            return std::unexpected(HRESULT_FROM_WIN32(static_cast<DWORD>(WSAGetLastError())));
        }

        Impl* raw = impl.get();
        impl->thread =
            StartThread("SD EditorLink network", [raw](std::stop_token stop_token) { raw->Run(stop_token); });
        return std::unique_ptr<TcpConnection>(new TcpConnection(std::move(impl)));
    }

    TcpConnection::TcpConnection(std::unique_ptr<Impl> impl) : impl(std::move(impl))
    {
    }

    TcpConnection::~TcpConnection()
    {
        // Impl の破棄より先にスレッドを止める（スレッドが Impl のメンバを使うため）。
        this->impl->thread.request_stop();
        this->impl->thread.join();
    }

    Result<void, SendError> TcpConnection::Send(std::string_view json)
    {
        if (!this->impl->open)
        {
            return std::unexpected(SendError::Closed);
        }
        std::vector<uint8_t> frame = FrameWriter::Encode(json);
        {
            const std::lock_guard lock(this->impl->mutex);
            if (this->impl->send_queue.size() >= this->impl->limits.send_queue_messages ||
                this->impl->pending_send_bytes + frame.size() > this->impl->limits.send_queue_bytes)
            {
                return std::unexpected(SendError::QueueFull);
            }
            this->impl->pending_send_bytes += frame.size();
            this->impl->send_queue.push_back(std::move(frame));
        }
        WSASetEvent(this->impl->wake_event);
        return {};
    }

    std::optional<std::string> TcpConnection::TryReceive()
    {
        const std::lock_guard lock(this->impl->mutex);
        if (this->impl->received.empty())
        {
            return std::nullopt;
        }
        std::string message = std::move(this->impl->received.front());
        this->impl->received.pop_front();
        this->impl->received_bytes -= message.size();
        return message;
    }

    bool TcpConnection::IsOpen() const
    {
        return this->impl->open;
    }

    void TcpConnection::Abort()
    {
        this->impl->open = false;
        this->impl->aborted = true;
        WSASetEvent(this->impl->wake_event);
    }
}
