#include "pch.h"
#include "Asset/AssetGuid.h"

namespace SDEngine::Asset
{
    std::optional<AssetGuid> AssetGuid::Parse(std::string_view text) noexcept
    {
        const std::optional<Guid> guid = Guid::Parse(text);
        if (!guid)
        {
            return std::nullopt;
        }
        return AssetGuid(*guid);
    }

    std::string AssetGuid::ToString() const
    {
        return this->value.ToString();
    }
}
