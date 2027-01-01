#include "pch.h"
#include "EditorLink/Protocol/Envelope.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        Result<std::optional<int64_t>, EnvelopeError> ReadOptionalInteger(const nlohmann::json& object,
                                                                          std::string_view key)
        {
            const auto found = object.find(key);
            if (found == object.end())
            {
                return std::optional<int64_t>();
            }
            if (!found->is_number_integer())
            {
                return std::unexpected(EnvelopeError::BadFieldType);
            }
            return std::optional<int64_t>(found->get<int64_t>());
        }
    }

    std::optional<MessageKind> ParseMessageKind(std::string_view text)
    {
        for (const MessageKind kind :
             {MessageKind::Command, MessageKind::Query, MessageKind::Response, MessageKind::Event})
        {
            if (ToString(kind) == text)
            {
                return kind;
            }
        }
        return std::nullopt;
    }

    Result<Envelope, EnvelopeError> Envelope::Parse(std::string_view json)
    {
        // 例外を使わない版で読む。壊れた JSON は呼び出し側が接続を閉じる（毎フレームのループの中では投げない）。
        const nlohmann::json root = nlohmann::json::parse(json, nullptr, false);
        if (root.is_discarded())
        {
            return std::unexpected(EnvelopeError::InvalidJson);
        }
        if (!root.is_object())
        {
            return std::unexpected(EnvelopeError::NotAnObject);
        }

        const auto kind = root.find("kind");
        const auto type = root.find("type");
        const auto body = root.find("body");
        if (kind == root.end() || type == root.end() || body == root.end())
        {
            return std::unexpected(EnvelopeError::MissingField);
        }
        if (!kind->is_string() || !type->is_string() || !body->is_object())
        {
            return std::unexpected(EnvelopeError::BadFieldType);
        }
        const auto parsed_kind = ParseMessageKind(kind->get<std::string>());
        if (!parsed_kind)
        {
            return std::unexpected(EnvelopeError::UnknownKind);
        }
        if (type->get<std::string>().empty())
        {
            return std::unexpected(EnvelopeError::BadFieldType);
        }

        Envelope envelope;
        envelope.kind = *parsed_kind;
        envelope.type = type->get<std::string>();
        envelope.body = *body;

        const auto epoch = ReadOptionalInteger(root, "epoch");
        const auto seq = ReadOptionalInteger(root, "seq");
        const auto corr = ReadOptionalInteger(root, "corr");
        for (const auto* result : {&epoch, &seq, &corr})
        {
            if (!*result)
            {
                return std::unexpected(result->error());
            }
        }
        envelope.epoch = *epoch;
        envelope.seq = *seq;
        envelope.corr = *corr;

        if (const auto ok = root.find("ok"); ok != root.end())
        {
            if (!ok->is_boolean())
            {
                return std::unexpected(EnvelopeError::BadFieldType);
            }
            envelope.ok = ok->get<bool>();
        }
        if (const auto error = root.find("error"); error != root.end())
        {
            if (!error->is_object())
            {
                return std::unexpected(EnvelopeError::BadFieldType);
            }
            envelope.error = *error;
        }
        return envelope;
    }

    std::string Envelope::ToJson() const
    {
        nlohmann::json root = nlohmann::json::object();
        root["kind"] = ToString(this->kind);
        root["type"] = this->type;
        root["body"] = this->body;
        if (this->epoch)
        {
            root["epoch"] = *this->epoch;
        }
        if (this->seq)
        {
            root["seq"] = *this->seq;
        }
        if (this->corr)
        {
            root["corr"] = *this->corr;
        }
        if (this->ok)
        {
            root["ok"] = *this->ok;
        }
        if (this->error)
        {
            root["error"] = *this->error;
        }
        // アセットから読んだ名前は、正しい UTF-8 とは限らない。既定の dump は例外を投げるので、置き換えて送る。
        return root.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }
}
