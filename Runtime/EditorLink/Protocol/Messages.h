#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "Core/Assert.h"
#include "Core/Result.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/MessageRegistry.h"

namespace SDEngine::EditorLink
{
    // 接続のメッセージ（notes C §3.2）。型名は C# に生成される record の名前と同じ。
    // 整数は型情報が int32 だけなので、seq と frameIndex は int32 に収まる範囲で使う。

    struct Hello
    {
        static constexpr std::string_view TYPE_NAME = "Hello";

        std::string protocol_hash;
        std::string schema_hash;
        std::string build;
        int32_t pid = 0;
        std::string session;
        std::string phase = "initializing";
    };

    struct HelloAck
    {
        static constexpr std::string_view TYPE_NAME = "HelloAck";
    };

    // Busy は作らない。2 本目の接続は HelloReject を送らずに閉じる（D-EDT-16）。
    enum class HelloRejectCode : int32_t
    {
        ProtocolMismatch,
        SchemaMismatch,
        BadSession,
    };

    struct HelloReject
    {
        static constexpr std::string_view TYPE_NAME = "HelloReject";

        HelloRejectCode code = HelloRejectCode::ProtocolMismatch;
        std::string message;
    };

    struct Heartbeat
    {
        static constexpr std::string_view TYPE_NAME = "Heartbeat";

        int32_t n = 0;
        // ランタイムだけが入れる。
        int32_t frame_index = 0;
        std::string play_state;
        int32_t epoch = 0;
        int32_t last_applied_seq = 0;
        int32_t queue_depth = 0;
        // 長い処理の予告（待ってほしいミリ秒）。0 は予告なし。
        int32_t busy = 0;
    };

    struct Bye
    {
        static constexpr std::string_view TYPE_NAME = "Bye";
    };

    struct Shutdown
    {
        static constexpr std::string_view TYPE_NAME = "Shutdown";

        std::string reason;
    };

    // ギズモのツールの状態（21_通信と同期 3.4 節、notes C §3 の制御のコマンド。最新が勝つので seq は付けない）。
    // ランタイムの受け取り（ギズモの種類の切り替え）は FR-SV-05。それまでは、受けても何もしない。
    enum class GizmoTool : int32_t
    {
        Hand,
        Move,
        Rotate,
        Scale,
    };

    enum class GizmoPivot : int32_t
    {
        Pivot,
        Center,
    };

    enum class GizmoSpace : int32_t
    {
        Global,
        Local,
    };

    struct SetTool
    {
        static constexpr std::string_view TYPE_NAME = "SetTool";

        GizmoTool tool = GizmoTool::Move;
        GizmoPivot pivot = GizmoPivot::Pivot;
        GizmoSpace space = GizmoSpace::Global;
    };

    template <typename T>
    concept Message = requires {
        { T::TYPE_NAME } -> std::convertible_to<std::string_view>;
    } && std::default_initializable<T>;

    namespace Detail
    {
        [[nodiscard]] nlohmann::json WriteMessageBody(const MessageInfo& info, const void* message);

        // 本文に無いフィールドは、メッセージの既定値のまま。未知のフィールドは無視する。
        // 失敗したときは、message の一部だけが書き換わることがある。
        [[nodiscard]] Result<void, EnvelopeError> ReadMessageBody(const MessageInfo& info, const nlohmann::json& body,
                                                                  void* message);
    }

    // 登録されていないメッセージはバグとして止める（登録は SDENGINE_MESSAGE）。
    template <typename T>
        requires Message<T>
    [[nodiscard]] Envelope MakeEnvelope(const T& message)
    {
        const auto info = MessageRegistry::Get().Find(T::TYPE_NAME);
        Check(info.has_value(), "登録されていないメッセージを Envelope にしようとした");
        Envelope envelope;
        envelope.kind = info->get().kind;
        envelope.type = std::string(T::TYPE_NAME);
        envelope.body = Detail::WriteMessageBody(info->get(), &message);
        return envelope;
    }

    template <typename T>
        requires Message<T>
    [[nodiscard]] Result<T, EnvelopeError> ReadMessage(const Envelope& envelope)
    {
        if (envelope.type != T::TYPE_NAME)
        {
            return std::unexpected(EnvelopeError::WrongType);
        }
        const auto info = MessageRegistry::Get().Find(T::TYPE_NAME);
        Check(info.has_value(), "登録されていないメッセージを読もうとした");
        T message;
        if (const auto result = Detail::ReadMessageBody(info->get(), envelope.body, &message); !result)
        {
            return std::unexpected(result.error());
        }
        return message;
    }
}
