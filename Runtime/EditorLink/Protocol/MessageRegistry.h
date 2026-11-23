#pragma once

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Reflection/Reflect.h"
#include "Core/Reflection/TypeInfo.h"

namespace SDEngine::EditorLink
{
    // エンベロープの kind（21_通信と同期 3.4 節のメッセージの形式）。
    enum class MessageKind
    {
        Command,
        Query,
        Response,
        Event,
    };

    struct MessageInfo
    {
        std::string type_name;
        MessageKind kind = MessageKind::Command;
        // 本文のフィールド。書き方はコンポーネントと同じ。
        std::vector<FieldInfo> fields;
    };

    // メッセージの一覧の正（N-21-01）。登録は静的初期化のあいだ（単一スレッド）だけに行い、実行中は読むだけにする。
    class MessageRegistry
    {
      public:
        [[nodiscard]] static MessageRegistry& Get();

        // 同じ名前を 2 回登録するのはバグとして止める。
        void Register(MessageInfo info);

        // 型名の順。
        [[nodiscard]] std::span<const MessageInfo> GetMessages() const;

        // 返す参照は、次の登録まで使える。
        [[nodiscard]] std::optional<std::reference_wrapper<const MessageInfo>> Find(std::string_view type_name) const;

      private:
        MessageRegistry() = default;

        std::vector<MessageInfo> messages;
    };

    // SDENGINE_MESSAGE の静的な変数が作る。
    class MessageRegistration
    {
      public:
        MessageRegistration(std::string_view type_name, MessageKind kind, std::vector<FieldInfo> fields);
    };

    [[nodiscard]] std::string_view ToString(MessageKind kind);
}

// メッセージを登録する（U-14）。.cpp のファイルの先頭の階層に、型ごとに 1 回だけ書く。
// kind は ::SDEngine::EditorLink::MessageKind の値。フィールドは SDENGINE_FIELD で並べる。
// EditorLink.lib の自己登録は、リンクで消えないよう /WHOLEARCHIVE:EditorLink.lib で残す（D-PH-15）。
#define SDENGINE_MESSAGE(Type, kind, ...)                                                                              \
    namespace                                                                                                          \
    {                                                                                                                  \
        [[maybe_unused]] const ::SDEngine::EditorLink::MessageRegistration SDENGINE_DETAIL_CONCAT(                     \
            sd_message_registration_, __COUNTER__)(#Type, kind, []() {                                                 \
            using SdSelf = Type;                                                                                       \
            [[maybe_unused]] constexpr bool SdAllowJson = true;                                                        \
            return std::vector<::SDEngine::FieldInfo>{__VA_ARGS__};                                                    \
        }());                                                                                                          \
    }
