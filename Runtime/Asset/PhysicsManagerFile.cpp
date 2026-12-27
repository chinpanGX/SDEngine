#include "pch.h"
#include "Asset/PhysicsManagerFile.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <fstream>
#include <optional>
#include <sstream>

#include <ryml_std.hpp>

#include "Asset/SettingsYaml.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view TOP_KEY = "PhysicsManager";
        constexpr std::string_view GRAVITY_KEY = "m_Gravity";
        constexpr std::string_view FIXED_TIMESTEP_KEY = "m_FixedTimestep";
        constexpr std::string_view MATRIX_KEY = "m_LayerCollisionMatrix";
        constexpr std::string_view LAYER_NAMES_KEY = "m_LayerNames";
        constexpr size_t HEX_DIGITS_PER_LAYER = 8;

        std::unexpected<PhysicsManagerError> Fail(std::string message)
        {
            return std::unexpected(PhysicsManagerError{.message = std::move(message)});
        }

        // 値が辞書か並び。
        bool IsContainer(c4::yml::ConstNodeRef map, std::string_view key)
        {
            return map.has_child(ToSubstr(key)) && map[ToSubstr(key)].is_container();
        }

        // 項目が無いときと、値が空のときは fallback。有限の数として読めないときは空。
        std::optional<float> ReadFloat(c4::yml::ConstNodeRef map, std::string_view key, float fallback)
        {
            if (IsContainer(map, key))
            {
                return std::nullopt;
            }
            if (GetText(map, key).empty())
            {
                return fallback;
            }
            const auto value = ReadNumber<float>(map, key);
            return value && std::isfinite(*value) ? value : std::nullopt;
        }

        // Unity と同じ並び。レイヤーごとに、小さい桁のバイトから 16 進で書いてある。
        std::optional<std::array<uint32_t, LAYER_COUNT>> ParseMatrix(std::string_view text)
        {
            // 古い Unity が書いたファイルには、末尾の u が無い。
            if (text.ends_with('u'))
            {
                text.remove_suffix(1);
            }
            if (text.size() != LAYER_COUNT * HEX_DIGITS_PER_LAYER)
            {
                return std::nullopt;
            }
            std::array<uint32_t, LAYER_COUNT> matrix{};
            for (uint32_t& mask : matrix)
            {
                const char* const end = text.data() + HEX_DIGITS_PER_LAYER;
                uint32_t value = 0;
                const auto result = std::from_chars(text.data(), end, value, 16);
                if (result.ec != std::errc{} || result.ptr != end)
                {
                    return std::nullopt;
                }
                mask = std::byteswap(value);
                text.remove_prefix(HEX_DIGITS_PER_LAYER);
            }
            return matrix;
        }

        Result<PhysicsManagerSettings, PhysicsManagerError> ReadSettings(c4::yml::ConstNodeRef object)
        {
            PhysicsManagerSettings settings;
            if (IsContainer(object, GRAVITY_KEY) && object[ToSubstr(GRAVITY_KEY)].is_map())
            {
                const c4::yml::ConstNodeRef node = object[ToSubstr(GRAVITY_KEY)];
                const auto x = ReadFloat(node, "x", settings.gravity.x);
                const auto y = ReadFloat(node, "y", settings.gravity.y);
                const auto z = ReadFloat(node, "z", settings.gravity.z);
                if (!x || !y || !z)
                {
                    return Fail("m_Gravity の値が有限の数でない");
                }
                settings.gravity = {*x, *y, *z};
            }
            else if (IsContainer(object, GRAVITY_KEY) || !GetText(object, GRAVITY_KEY).empty())
            {
                return Fail("m_Gravity が辞書でない");
            }

            const auto timestep = ReadFloat(object, FIXED_TIMESTEP_KEY, settings.fixed_timestep);
            if (!timestep)
            {
                return Fail("m_FixedTimestep が有限の数でない");
            }
            settings.fixed_timestep = std::clamp(*timestep, MIN_FIXED_TIMESTEP, MAX_FIXED_TIMESTEP);

            if (IsContainer(object, MATRIX_KEY))
            {
                return Fail("m_LayerCollisionMatrix が 1 つの値でない");
            }
            if (const std::string_view text = GetText(object, MATRIX_KEY); !text.empty())
            {
                const auto matrix = ParseMatrix(text);
                if (!matrix)
                {
                    return Fail("m_LayerCollisionMatrix が 256 文字の 16 進でない");
                }
                settings.layer_collision_matrix = *matrix;
            }

            if (IsContainer(object, LAYER_NAMES_KEY) && object[ToSubstr(LAYER_NAMES_KEY)].is_seq())
            {
                settings.layer_names = {};
                uint32_t index = 0;
                for (const c4::yml::ConstNodeRef item : object[ToSubstr(LAYER_NAMES_KEY)].children())
                {
                    if (item.is_container())
                    {
                        return Fail("m_LayerNames の要素が名前でない");
                    }
                    if (index < LAYER_COUNT && !item.val_is_null())
                    {
                        settings.layer_names[index] = std::string(item.val().data(), item.val().size());
                    }
                    ++index;
                }
            }
            else if (IsContainer(object, LAYER_NAMES_KEY) || !GetText(object, LAYER_NAMES_KEY).empty())
            {
                return Fail("m_LayerNames が並びでない");
            }
            return settings;
        }
    }

    std::array<uint32_t, LAYER_COUNT> MakeFullLayerCollisionMatrix()
    {
        std::array<uint32_t, LAYER_COUNT> matrix{};
        matrix.fill(~0u);
        return matrix;
    }

    std::array<std::string, LAYER_COUNT> MakeDefaultLayerNames()
    {
        return {"Default", "TransparentFX", "Ignore Raycast", "", "Water", "UI"};
    }

    bool PhysicsManagerSettings::CanLayersCollide(uint32_t a, uint32_t b) const
    {
        return (this->layer_collision_matrix[a] & (1u << b)) != 0 && (this->layer_collision_matrix[b] & (1u << a)) != 0;
    }

    Result<PhysicsManagerSettings, PhysicsManagerError> LoadPhysicsManager(std::string_view yaml)
    {
        std::string body = ExtractBody(yaml);
        // rapidyaml のエラーは例外で来る。この関数の中で捕まえて Result に変える。
        try
        {
            const c4::yml::Tree tree = c4::yml::parse_in_place(c4::substr(body.data(), body.size()));
            const c4::yml::ConstNodeRef root = tree.rootref();
            if (!root.is_map() || !root.has_child(ToSubstr(TOP_KEY)) || !root[ToSubstr(TOP_KEY)].is_map())
            {
                return Fail("最上位の鍵が PhysicsManager でない");
            }
            return ReadSettings(root[ToSubstr(TOP_KEY)]);
        }
        catch (const c4::yml::ExceptionBasic&)
        {
            return Fail("物理の設定が YAML として読めない");
        }
    }

    Result<PhysicsManagerSettings, PhysicsManagerError> LoadPhysicsManagerFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return Fail("ファイルを開けない");
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return LoadPhysicsManager(buffer.str());
    }
}
