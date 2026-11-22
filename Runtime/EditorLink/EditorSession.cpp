#include "pch.h"
#include "EditorLink/EditorSession.h"

#include <charconv>

#include "Core/Log.h"

namespace SDEngine::EditorLink
{
    std::optional<Endpoint> ParseEndpoint(std::string_view text)
    {
        const size_t separator = text.rfind(':');
        if (separator == std::string_view::npos || separator == 0 || separator + 1 >= text.size())
        {
            return std::nullopt;
        }
        const std::string_view port_text = text.substr(separator + 1);
        uint32_t port = 0;
        const auto [end, error] = std::from_chars(port_text.data(), port_text.data() + port_text.size(), port);
        if (error != std::errc() || end != port_text.data() + port_text.size() || port == 0 || port > 65535)
        {
            return std::nullopt;
        }
        return Endpoint{std::string(text.substr(0, separator)), static_cast<uint16_t>(port)};
    }

    EditorSession::EditorSession(std::unique_ptr<TcpConnection> connection) : connection(std::move(connection))
    {
    }

    Result<std::unique_ptr<EditorSession>> EditorSession::Connect(const Endpoint& endpoint, TcpConnectionLimits limits)
    {
        auto connection = TcpConnection::Connect(endpoint.host, endpoint.port, limits);
        if (!connection)
        {
            return std::unexpected(connection.error());
        }
        return std::unique_ptr<EditorSession>(new EditorSession(std::move(*connection)));
    }

    Result<void, SendError> EditorSession::Send(const Envelope& envelope)
    {
        return this->connection->Send(envelope.ToJson());
    }

    uint32_t EditorSession::ProcessReceived(const std::function<void(const Envelope&)>& handler)
    {
        uint32_t handled = 0;
        while (auto message = this->connection->TryReceive())
        {
            const auto envelope = Envelope::Parse(*message);
            if (!envelope)
            {
                // 壊れたメッセージのあとの順序は信用できないので、残りも捨てて閉じる。
                LogError(std::format("[EditorLink] 受けたメッセージを読めない（{}）。接続を閉じる",
                                     static_cast<int32_t>(envelope.error())));
                this->connection->Abort();
                while (this->connection->TryReceive())
                {
                }
                break;
            }
            handler(*envelope);
            ++handled;
        }
        return handled;
    }

    bool EditorSession::IsConnected() const
    {
        return this->connection->IsOpen();
    }
}
