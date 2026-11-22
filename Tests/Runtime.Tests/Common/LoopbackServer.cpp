#include "Common/LoopbackServer.h"

#include <cstring>

#include <ws2tcpip.h>

#pragma comment(lib, "ws2_32.lib")

#include "Core/Assert.h"

namespace SDEngine::Tests
{
    namespace
    {
        void EnsureWinsock()
        {
            // テストの exe の中で何度呼んでもよい（WSAStartup は数えられる）。
            WSADATA data{};
            Check(WSAStartup(MAKEWORD(2, 2), &data) == 0, "WSAStartup に失敗した");
        }

        bool WaitReadable(SOCKET socket, uint32_t timeout_ms)
        {
            fd_set set;
            FD_ZERO(&set);
            FD_SET(socket, &set);
            timeval timeout{static_cast<long>(timeout_ms / 1000), static_cast<long>((timeout_ms % 1000) * 1000)};
            return select(0, &set, nullptr, nullptr, &timeout) > 0;
        }
    }

    LoopbackServer::LoopbackServer()
    {
        EnsureWinsock();
        this->listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        Check(this->listener != INVALID_SOCKET, "待ち受けのソケットを作れない");
        sockaddr_in address{};
        address.sin_family = AF_INET;
        inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
        address.sin_port = 0;
        Check(bind(this->listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0, "bind に失敗した");
        Check(listen(this->listener, 4) == 0, "listen に失敗した");
        int32_t length = sizeof(address);
        Check(getsockname(this->listener, reinterpret_cast<sockaddr*>(&address), &length) == 0,
              "getsockname に失敗した");
        this->port = ntohs(address.sin_port);
    }

    LoopbackServer::~LoopbackServer()
    {
        this->ClosePeer();
        closesocket(this->listener);
        WSACleanup();
    }

    uint16_t LoopbackServer::GetPort() const
    {
        return this->port;
    }

    bool LoopbackServer::Accept(uint32_t timeout_ms)
    {
        if (!WaitReadable(this->listener, timeout_ms))
        {
            return false;
        }
        this->peer = accept(this->listener, nullptr, nullptr);
        return this->peer != INVALID_SOCKET;
    }

    std::optional<std::string> LoopbackServer::ReadFrame(uint32_t timeout_ms)
    {
        while (true)
        {
            if (this->pending.size() >= 4)
            {
                uint32_t length = 0;
                std::memcpy(&length, this->pending.data(), 4);
                if (this->pending.size() >= 4 + static_cast<uint64_t>(length))
                {
                    std::string body(this->pending.begin() + 4, this->pending.begin() + 4 + length);
                    this->pending.erase(this->pending.begin(), this->pending.begin() + 4 + length);
                    return body;
                }
            }
            if (this->peer == INVALID_SOCKET || !WaitReadable(this->peer, timeout_ms))
            {
                return std::nullopt;
            }
            std::vector<uint8_t> chunk(65536);
            const int32_t received = recv(this->peer, reinterpret_cast<char*>(chunk.data()),
                                          static_cast<int32_t>(chunk.size()), 0);
            if (received <= 0)
            {
                return std::nullopt;
            }
            this->pending.insert(this->pending.end(), chunk.begin(), chunk.begin() + received);
        }
    }

    void LoopbackServer::Write(std::span<const uint8_t> bytes)
    {
        uint64_t sent = 0;
        while (sent < bytes.size())
        {
            const int32_t result = send(this->peer, reinterpret_cast<const char*>(bytes.data() + sent),
                                        static_cast<int32_t>(bytes.size() - sent), 0);
            Check(result > 0, "テストの待ち受けから送れなかった");
            sent += static_cast<uint64_t>(result);
        }
    }

    void LoopbackServer::ClosePeer()
    {
        if (this->peer != INVALID_SOCKET)
        {
            closesocket(this->peer);
            this->peer = INVALID_SOCKET;
        }
    }

    bool LoopbackServer::IsPeerClosed(uint32_t timeout_ms)
    {
        if (!WaitReadable(this->peer, timeout_ms))
        {
            return false;
        }
        char byte = 0;
        return recv(this->peer, &byte, 1, MSG_PEEK) == 0;
    }
}
