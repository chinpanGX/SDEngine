#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace SDEngine::Scene
{
    // 参照しているドキュメント（VolumeProfile、Material）の digest を返す口を、ドキュメントの種類ごとに登録する
    // （21_通信と同期 3.4 節の digest、N-21-03）。ドキュメントを持つのは Scene の外（Runtime.exe の側）なので、
    // 口を登録してもらう。登録の無い種類の参照は、GUID だけを digest に入れる。
    class DocumentDigestRegistry
    {
      public:
        // 戻り値は HashDocument（Core/Reflection/DigestBytes.h）で作った値。持っていない GUID は nullopt。
        using DigestFunction = std::function<std::optional<uint64_t>(std::string_view guid)>;

        // string のフィールドが、GUID で ドキュメントを指すもの。
        struct ReferenceField
        {
            std::string component;
            std::string field;
            std::string kind;
        };

        // Volume の profile を、VolumeProfile を指すフィールドとして持つ。
        DocumentDigestRegistry();

        // 同じ種類を 2 回登録するのはバグとして止める。
        void Register(std::string kind, DigestFunction function);

        void RegisterReferenceField(ReferenceField field);

        [[nodiscard]] bool HasKind(std::string_view kind) const;

        [[nodiscard]] std::span<const ReferenceField> GetReferenceFields() const noexcept;

        [[nodiscard]] std::optional<uint64_t> Find(std::string_view kind, std::string_view guid) const;

      private:
        struct Entry
        {
            std::string kind;
            DigestFunction function;
        };

        std::vector<Entry> entries;
        std::vector<ReferenceField> reference_fields;
    };
}
