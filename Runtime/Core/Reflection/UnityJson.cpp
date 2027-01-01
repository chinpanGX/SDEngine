#include "pch.h"
#include "Core/Reflection/UnityJson.h"

#include <array>
#include <cmath>
#include <ranges>
#include <span>
#include <string_view>

#include "Core/Assert.h"

namespace SDEngine
{
    namespace
    {
        constexpr std::array<std::string_view, 4> XYZW{"x", "y", "z", "w"};
        constexpr std::array<std::string_view, 4> RGBA{"r", "g", "b", "a"};

        [[nodiscard]] std::unexpected<std::string> Mismatch()
        {
            return std::unexpected(std::string{});
        }

        [[nodiscard]] Result<nlohmann::ordered_json, std::string> NumberToJson(double value)
        {
            if (!std::isfinite(value))
            {
                return Mismatch();
            }
            // -0 は、符号を落として書く（Unity と同じ）。
            return nlohmann::ordered_json(value == 0.0 ? 0.0 : value);
        }

        [[nodiscard]] Result<nlohmann::ordered_json, std::string> ComponentsToJson(
            std::span<const std::string_view> names, std::span<const float> values)
        {
            nlohmann::ordered_json object = nlohmann::ordered_json::object();
            for (const auto& [index, name] : std::views::enumerate(names))
            {
                auto number = NumberToJson(static_cast<double>(values[static_cast<size_t>(index)]));
                if (!number)
                {
                    return number;
                }
                object[std::string(name)] = std::move(*number);
            }
            return object;
        }

        // values は、呼ぶ側が作った写し。失敗したときに、途中まで書き換わっていてよい。
        [[nodiscard]] Result<void, std::string> ComponentsFromJson(const nlohmann::json& json,
                                                                   std::span<const std::string_view> names,
                                                                   std::span<float> values)
        {
            if (!json.is_object())
            {
                return Mismatch();
            }
            for (const auto& [index, name] : std::views::enumerate(names))
            {
                const auto found = json.find(std::string(name));
                if (found == json.end())
                {
                    continue;
                }
                if (!FieldFromJson(*found, values[static_cast<size_t>(index)]))
                {
                    return Mismatch();
                }
            }
            return {};
        }

        [[nodiscard]] bool ContainsNull(const nlohmann::json& json)
        {
            if (json.is_null())
            {
                return true;
            }
            if (json.is_structured())
            {
                for (const nlohmann::json& item : json)
                {
                    if (ContainsNull(item))
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        // FieldToJson は、NaN と無限大を null にする。
        [[nodiscard]] Result<nlohmann::ordered_json, std::string> RejectNull(nlohmann::json written)
        {
            if (ContainsNull(written))
            {
                return Mismatch();
            }
            return nlohmann::ordered_json(std::move(written));
        }

        template <typename T> [[nodiscard]] Result<void, std::string> ReadField(const nlohmann::json& json, T& out)
        {
            if (!FieldFromJson(json, out))
            {
                return Mismatch();
            }
            return {};
        }

        [[nodiscard]] std::string JoinPath(std::string_view field, std::string_view inner)
        {
            return inner.empty() ? std::string(field) : std::format("{}.{}", field, inner);
        }
    }

    Result<nlohmann::ordered_json, std::string> StructToUnityJson(const StructInfo& info, const void* value)
    {
        nlohmann::ordered_json object = nlohmann::ordered_json::object();
        for (const FieldInfo& field : info.fields)
        {
            Check(static_cast<bool>(field.read_unity),
                  "SDENGINE_STRUCT か SDENGINE_MESSAGE で登録したフィールドでない");
            auto written = field.read_unity(value);
            if (!written)
            {
                return std::unexpected(JoinPath(field.name, written.error()));
            }
            object[field.name] = std::move(*written);
        }
        return object;
    }

    Result<void, std::string> StructFromUnityJson(const StructInfo& info, void* value, const nlohmann::json& json)
    {
        if (!json.is_object())
        {
            return Mismatch();
        }
        for (const FieldInfo& field : info.fields)
        {
            const auto found = json.find(field.name);
            if (found == json.end())
            {
                continue;
            }
            Check(static_cast<bool>(field.write_unity),
                  "SDENGINE_STRUCT か SDENGINE_MESSAGE で登録したフィールドでない");
            if (const auto read = field.write_unity(value, *found); !read)
            {
                return std::unexpected(JoinPath(field.name, read.error()));
            }
        }
        return {};
    }

    namespace UnityJsonDetail
    {
        Result<nlohmann::ordered_json, std::string> LeafToJson(float value)
        {
            return NumberToJson(static_cast<double>(value));
        }

        Result<nlohmann::ordered_json, std::string> LeafToJson(double value)
        {
            return NumberToJson(value);
        }

        Result<nlohmann::ordered_json, std::string> LeafToJson(const std::string& value)
        {
            return nlohmann::ordered_json(value.substr(0, value.find('\0')));
        }

        Result<nlohmann::ordered_json, std::string> LeafToJson(const Vector2& value)
        {
            const std::array<float, 2> values{value.x, value.y};
            return ComponentsToJson(std::span(XYZW).first(2), values);
        }

        Result<nlohmann::ordered_json, std::string> LeafToJson(const Vector3& value)
        {
            const std::array<float, 3> values{value.x, value.y, value.z};
            return ComponentsToJson(std::span(XYZW).first(3), values);
        }

        Result<nlohmann::ordered_json, std::string> LeafToJson(const Vector4& value)
        {
            const std::array<float, 4> values{value.x, value.y, value.z, value.w};
            return ComponentsToJson(XYZW, values);
        }

        Result<nlohmann::ordered_json, std::string> LeafToJson(const Quaternion& value)
        {
            const std::array<float, 4> values{value.x, value.y, value.z, value.w};
            return ComponentsToJson(XYZW, values);
        }

        Result<nlohmann::ordered_json, std::string> LeafToJson(const Color& value)
        {
            const std::array<float, 4> values{value.r, value.g, value.b, value.a};
            return ComponentsToJson(RGBA, values);
        }

        Result<nlohmann::ordered_json, std::string> LeafToJson(const Curve& value)
        {
            return RejectNull(FieldToJson(value));
        }

        Result<nlohmann::ordered_json, std::string> LeafToJson(const Gradient& value)
        {
            return RejectNull(FieldToJson(value));
        }

        Result<void, std::string> LeafFromJson(const nlohmann::json& json, float& out)
        {
            return ReadField(json, out);
        }

        Result<void, std::string> LeafFromJson(const nlohmann::json& json, double& out)
        {
            return ReadField(json, out);
        }

        Result<void, std::string> LeafFromJson(const nlohmann::json& json, std::string& out)
        {
            if (auto read = ReadField(json, out); !read)
            {
                return read;
            }
            // \u0000 のあとは捨てる（Unity と同じ）。書く側と同じ長さにそろえる。
            if (const size_t end = out.find('\0'); end != std::string::npos)
            {
                out.resize(end);
            }
            return {};
        }

        Result<void, std::string> LeafFromJson(const nlohmann::json& json, Vector2& out)
        {
            std::array<float, 2> values{out.x, out.y};
            if (auto read = ComponentsFromJson(json, std::span(XYZW).first(2), values); !read)
            {
                return read;
            }
            out = Vector2{values[0], values[1]};
            return {};
        }

        Result<void, std::string> LeafFromJson(const nlohmann::json& json, Vector3& out)
        {
            std::array<float, 3> values{out.x, out.y, out.z};
            if (auto read = ComponentsFromJson(json, std::span(XYZW).first(3), values); !read)
            {
                return read;
            }
            out = Vector3{values[0], values[1], values[2]};
            return {};
        }

        Result<void, std::string> LeafFromJson(const nlohmann::json& json, Vector4& out)
        {
            std::array<float, 4> values{out.x, out.y, out.z, out.w};
            if (auto read = ComponentsFromJson(json, XYZW, values); !read)
            {
                return read;
            }
            out = Vector4{values[0], values[1], values[2], values[3]};
            return {};
        }

        Result<void, std::string> LeafFromJson(const nlohmann::json& json, Quaternion& out)
        {
            std::array<float, 4> values{out.x, out.y, out.z, out.w};
            if (auto read = ComponentsFromJson(json, XYZW, values); !read)
            {
                return read;
            }
            out = Quaternion{values[0], values[1], values[2], values[3]};
            return {};
        }

        Result<void, std::string> LeafFromJson(const nlohmann::json& json, Color& out)
        {
            std::array<float, 4> values{out.r, out.g, out.b, out.a};
            if (auto read = ComponentsFromJson(json, RGBA, values); !read)
            {
                return read;
            }
            out = Color{values[0], values[1], values[2], values[3]};
            return {};
        }

        Result<void, std::string> LeafFromJson(const nlohmann::json& json, Curve& out)
        {
            return ReadField(json, out);
        }

        Result<void, std::string> LeafFromJson(const nlohmann::json& json, Gradient& out)
        {
            return ReadField(json, out);
        }
    }
}
