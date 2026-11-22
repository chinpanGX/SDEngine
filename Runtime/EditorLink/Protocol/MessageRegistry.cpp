#include "pch.h"
#include "EditorLink/Protocol/MessageRegistry.h"

#include "Core/Assert.h"

namespace SDEngine::EditorLink
{
    MessageRegistry& MessageRegistry::Get()
    {
        // 静的初期化の順番が決まっていないので、最初に呼ばれたときに作る。
        static MessageRegistry instance;
        return instance;
    }

    void MessageRegistry::Register(MessageInfo info)
    {
        const auto position = std::ranges::lower_bound(this->messages, info.type_name, {}, &MessageInfo::type_name);
        Check(position == this->messages.end() || position->type_name != info.type_name,
              "同じ名前のメッセージを 2 回登録した");
        this->messages.insert(position, std::move(info));
    }

    std::span<const MessageInfo> MessageRegistry::GetMessages() const
    {
        return this->messages;
    }

    std::optional<std::reference_wrapper<const MessageInfo>> MessageRegistry::Find(std::string_view type_name) const
    {
        const auto position = std::ranges::lower_bound(this->messages, type_name, {}, &MessageInfo::type_name);
        if (position == this->messages.end() || position->type_name != type_name)
        {
            return std::nullopt;
        }
        return std::cref(*position);
    }

    MessageRegistration::MessageRegistration(std::string_view type_name, MessageKind kind,
                                             std::vector<FieldInfo> fields)
    {
        MessageRegistry::Get().Register(MessageInfo{std::string(type_name), kind, std::move(fields)});
    }

    std::string_view ToString(MessageKind kind)
    {
        switch (kind)
        {
        case MessageKind::Command:
            return "cmd";
        case MessageKind::Query:
            return "qry";
        case MessageKind::Response:
            return "rsp";
        case MessageKind::Event:
            return "evt";
        }
        Check(false, "知らない MessageKind");
        return {};
    }
}
