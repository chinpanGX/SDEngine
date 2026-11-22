#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "Core/Result.h"
#include "EditorLink/Protocol/MessageRegistry.h"

namespace SDEngine::EditorLink
{
    enum class EnvelopeError
    {
        InvalidJson,
        NotAnObject,
        MissingField,
        UnknownKind,
        BadFieldType,
        WrongType,
        BadBody,
    };

    // 1 フレームの JSON（21_通信と同期 3.4 節の「メッセージの形式」）。
    // epoch と seq はドキュメントの命令だけ、corr は問い合わせと応答だけ、ok と error は応答だけが持つ。
    // 整数は JSON の number に収まる範囲（seq は 2^53 未満に保つ）。
    struct Envelope
    {
        MessageKind kind = MessageKind::Event;
        std::string type;
        nlohmann::json body = nlohmann::json::object();
        std::optional<int64_t> epoch;
        std::optional<int64_t> seq;
        std::optional<int64_t> corr;
        std::optional<bool> ok;
        std::optional<nlohmann::json> error;

        // 未知のフィールドは無視する。kind、type、body が無い、または形が違うものは不正。
        [[nodiscard]] static Result<Envelope, EnvelopeError> Parse(std::string_view json);

        // キーは名前の順に、詰めて書く。
        [[nodiscard]] std::string ToJson() const;
    };

    [[nodiscard]] std::optional<MessageKind> ParseMessageKind(std::string_view text);
}
