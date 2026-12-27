#include "pch.h"
#include "Asset/PhysicsMaterialFile.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>

#include <ryml_std.hpp>

#include "Asset/SettingsYaml.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view TOP_KEY = "PhysicsMaterial";
        constexpr int32_t MAX_COMBINE = 3;

        std::unexpected<PhysicsMaterialError> Fail(std::string message)
        {
            return std::unexpected(PhysicsMaterialError{.message = std::move(message)});
        }

        // 項目が無いときと、値が空のときは fallback。0〜3 の整数でないときは空。
        std::optional<int32_t> ReadCombine(c4::yml::ConstNodeRef map, std::string_view key, int32_t fallback)
        {
            if (IsContainer(map, key))
            {
                return std::nullopt;
            }
            if (GetText(map, key).empty())
            {
                return fallback;
            }
            const auto value = ReadNumber<int32_t>(map, key);
            return value && *value >= 0 && *value <= MAX_COMBINE ? value : std::nullopt;
        }

        Result<PhysicsMaterialData, PhysicsMaterialError> ReadData(c4::yml::ConstNodeRef object)
        {
            PhysicsMaterialData data;
            const auto dynamic_friction = ReadFloat(object, "m_DynamicFriction", data.dynamic_friction);
            const auto static_friction = ReadFloat(object, "m_StaticFriction", data.static_friction);
            const auto bounciness = ReadFloat(object, "m_Bounciness", data.bounciness);
            if (!dynamic_friction || !static_friction || !bounciness)
            {
                return Fail("摩擦か Bounciness が有限の数でない");
            }
            const auto friction_combine = ReadCombine(object, "m_FrictionCombine", data.friction_combine);
            const auto bounce_combine = ReadCombine(object, "m_BounceCombine", data.bounce_combine);
            if (!friction_combine || !bounce_combine)
            {
                return Fail("混ぜ方が 0〜3 の整数でない");
            }
            data.dynamic_friction = std::max(*dynamic_friction, 0.0f);
            data.static_friction = std::max(*static_friction, 0.0f);
            data.bounciness = std::clamp(*bounciness, 0.0f, 1.0f);
            data.friction_combine = *friction_combine;
            data.bounce_combine = *bounce_combine;
            return data;
        }
    }

    Result<PhysicsMaterialData, PhysicsMaterialError> LoadPhysicsMaterial(std::string_view yaml)
    {
        try
        {
            std::string body = ExtractBody(yaml);
            const c4::yml::Tree tree = c4::yml::parse_in_place(c4::substr(body.data(), body.size()));
            const c4::yml::ConstNodeRef root = tree.rootref();
            // 古い Unity の PhysicMaterial は読まない。混ぜ方の番号の意味が違う見込みのため。
            if (!root.is_map() || !root.has_child(ToSubstr(TOP_KEY)) || !root[ToSubstr(TOP_KEY)].is_map())
            {
                return Fail("最上位の鍵が PhysicsMaterial でない");
            }
            return ReadData(root[ToSubstr(TOP_KEY)]);
        }
        catch (const c4::yml::ExceptionBasic&)
        {
            return Fail("Physics Material が YAML として読めない");
        }
    }

    Result<PhysicsMaterialData, PhysicsMaterialError> LoadPhysicsMaterialFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return Fail("ファイルを開けない");
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return LoadPhysicsMaterial(buffer.str());
    }
}
