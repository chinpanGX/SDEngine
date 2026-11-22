#include "pch.h"
#include "EditorLink/EditorSession.h"

#include <charconv>

#include "Core/Log.h"
#include "Core/Reflection/SchemaWriter.h"
#include "EditorLink/Protocol/ProtocolWriter.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        // WriteProtocolJson / WriteSchemaJson が書く文字列から、ハッシュの欄を読む。
        std::string ReadHashField(const std::string& json_text, std::string_view key)
        {
            const auto document = nlohmann::json::parse(json_text);
            return document.at(std::string(key)).get<std::string>();
        }

        std::string_view ToString(HelloRejectCode code)
        {
            switch (code)
            {
            case HelloRejectCode::ProtocolMismatch:
                return "ProtocolMismatch";
            case HelloRejectCode::SchemaMismatch:
                return "SchemaMismatch";
            case HelloRejectCode::BadSession:
                return "BadSession";
            }
            return "Unknown";
        }
    }

    Hello BuildHello(std::string_view session, int32_t pid)
    {
        Hello hello;
        hello.protocol_hash = ReadHashField(WriteProtocolJson(), "protocolHash");
        hello.schema_hash = ReadHashField(WriteSchemaJson(), "schemaHash");
        hello.build = IS_DEBUG ? "Runtime (Debug)" : "Runtime (Release)";
        hello.pid = pid;
        hello.session = std::string(session);
        return hello;
    }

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
            if (envelope->type == HelloReject::TYPE_NAME)
            {
                this->HandleHelloReject(*envelope);
                ++handled;
                continue;
            }
            handler(*envelope);
            ++handled;
        }
        return handled;
    }

    void EditorSession::HandleHelloReject(const Envelope& envelope)
    {
        const auto reject = ReadMessage<HelloReject>(envelope);
        if (reject)
        {
            LogError(std::format("[EditorLink] エディタに接続を断られた（{}）: {}", ToString(reject->code),
                                 reject->message));
        }
        else
        {
            LogError("[EditorLink] エディタに接続を断られた（HelloReject の本文を読めない）");
        }
        // 断られたあとは、つなぎ直さない。後片付けをして終わるよう、main に頼む。
        this->connection->Abort();
        this->exit_request = HELLO_REJECT_EXIT_CODE;
    }

    std::optional<int32_t> EditorSession::GetExitRequest() const
    {
        return this->exit_request;
    }

    bool EditorSession::IsConnected() const
    {
        return this->connection->IsOpen();
    }
}
