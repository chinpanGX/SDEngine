#include "pch.h"
#include "Asset/SceneGuidRemap.h"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <unordered_set>

#include "Core/Hash64.h"
#include "Core/Reflection/ClassId.h"

namespace SDEngine::Asset
{
    namespace
    {
        // 元の GUID、load_index、試した回数、上位か下位か。
        constexpr size_t HASH_INPUT_SIZE = Guid::BYTE_COUNT + sizeof(uint32_t) * 2 + 1;

        bool IsGameObject(const SceneDocumentData& document)
        {
            return document.class_id == static_cast<int32_t>(ClassId::GameObject);
        }

        // 時刻と乱数は使わない。同じ順の切り替えなら、同じ GUID にするため。
        Guid MakeGuid(const Guid& from, uint32_t load_index, uint32_t attempt)
        {
            std::array<std::byte, HASH_INPUT_SIZE> input{};
            const std::span<const uint8_t> from_bytes = from.GetBytes();
            for (size_t index = 0; index < from_bytes.size(); ++index)
            {
                input[index] = static_cast<std::byte>(from_bytes[index]);
            }
            for (size_t index = 0; index < sizeof(uint32_t); ++index)
            {
                input[Guid::BYTE_COUNT + index] = static_cast<std::byte>(load_index >> (index * 8));
                input[Guid::BYTE_COUNT + sizeof(uint32_t) + index] = static_cast<std::byte>(attempt >> (index * 8));
            }

            std::array<uint8_t, Guid::BYTE_COUNT> bytes{};
            for (size_t half = 0; half < 2; ++half)
            {
                input.back() = static_cast<std::byte>(half);
                const uint64_t hash = Hash64(std::span<const std::byte>(input));
                for (size_t index = 0; index < sizeof(hash); ++index)
                {
                    bytes[half * sizeof(hash) + index] = static_cast<uint8_t>(hash >> (56 - index * 8));
                }
            }
            return Guid(bytes);
        }
    }

    std::vector<GuidRemap> RemapSceneGuids(SceneFileData& file, const std::function<bool(const Guid&)>& is_taken,
                                           uint32_t load_index)
    {
        // 壊れたファイルの結果が、使われている GUID の有無で変わらないように、書き換える前に全部を調べる。
        std::unordered_set<Guid, GuidHash> used;
        for (const SceneDocumentData& document : file.documents)
        {
            if (!IsGameObject(document))
            {
                continue;
            }
            const auto guid = Guid::Parse(document.entity_guid.value_or(std::string()));
            if (!guid || !used.insert(*guid).second)
            {
                return {};
            }
        }

        std::vector<GuidRemap> remaps;
        for (SceneDocumentData& document : file.documents)
        {
            if (!IsGameObject(document))
            {
                continue;
            }
            const Guid from = *Guid::Parse(*document.entity_guid);
            if (!is_taken(from))
            {
                continue;
            }
            uint32_t attempt = 0;
            Guid to = MakeGuid(from, load_index, attempt);
            while (to == Guid() || is_taken(to) || !used.insert(to).second)
            {
                to = MakeGuid(from, load_index, ++attempt);
            }
            document.entity_guid = to.ToString();
            remaps.push_back({.from = from, .to = to});
        }
        return remaps;
    }
}
