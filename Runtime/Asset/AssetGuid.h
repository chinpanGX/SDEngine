#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "Core/Guid.h"

namespace SDEngine::Asset
{
    // アセットの GUID（128bit。FR-PRJ-05）。エンティティの GUID
    // とは形式が同じで、別々の表で管理する（D-CNV-07）ので、型も分ける。 表記はハイフンなし、小文字の 16 進数 32
    // 桁（02_規約 §3.3）。発番はエディタだけが行う（D-ENG-13）。
    class AssetGuid
    {
      public:
        constexpr AssetGuid() noexcept = default;

        explicit constexpr AssetGuid(const Guid& value) noexcept : value(value)
        {
        }

        // ハイフンなし、小文字の 16 進数 32 桁だけを受ける。ほかの形は std::nullopt。
        [[nodiscard]] static std::optional<AssetGuid> Parse(std::string_view text) noexcept;

        [[nodiscard]] std::string ToString() const;

        [[nodiscard]] constexpr const Guid& GetGuid() const noexcept
        {
            return this->value;
        }

        [[nodiscard]] constexpr auto operator<=>(const AssetGuid&) const noexcept = default;
        [[nodiscard]] constexpr bool operator==(const AssetGuid&) const noexcept = default;

      private:
        Guid value;
    };

    // std::unordered_map のキーに AssetGuid を使うためのハッシュ。
    struct AssetGuidHash
    {
        [[nodiscard]] size_t operator()(const AssetGuid& guid) const noexcept
        {
            return GuidHash{}(guid.GetGuid());
        }
    };
}
