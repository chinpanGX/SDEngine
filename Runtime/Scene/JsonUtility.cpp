#include "pch.h"
#include "Scene/JsonUtility.h"

#include <format>
#include <functional>
#include <set>
#include <vector>

#include <nlohmann/json.hpp>

#include "Core/Reflection/UnityJson.h"

namespace SDEngine::Scene::Detail
{
    namespace
    {
        constexpr std::string_view NOT_FINITE = "NaN か無限大は書けない";
        constexpr std::string_view MISMATCH = "値の種類か範囲が合わない";
        constexpr std::string_view NOT_JSON = "JSON として読めない";
        constexpr std::string_view NOT_OBJECT = "JSON のオブジェクトでない";

        [[nodiscard]] std::string Reason(std::string_view field, std::string_view text)
        {
            return field.empty() ? std::string(text) : std::format("{}: {}", field, text);
        }
    }

    Result<nlohmann::json, std::string> ParseJsonObject(std::string_view text)
    {
        // nlohmann/json は、同じ名前の項目があると後のものを残す。先のものを残すため、2 回目の名前を捨てる。
        // 名前の集まりは深さごとに持ち、オブジェクトの始まりで空にする。捨てたオブジェクトでは、
        // 終わりの知らせが来ないことがあるため。
        std::vector<std::set<std::string, std::less<>>> names;
        const nlohmann::json::parser_callback_t keep_first = [&names](int depth, nlohmann::json::parse_event_t event,
                                                                      nlohmann::json& parsed) {
            const size_t level = static_cast<size_t>(depth);
            if (event == nlohmann::json::parse_event_t::object_start)
            {
                if (names.size() <= level)
                {
                    names.resize(level + 1);
                }
                names[level].clear();
            }
            else if (event == nlohmann::json::parse_event_t::key)
            {
                // 名前は、オブジェクトの始まりより 1 つ深い所で知らされる。
                return names[level - 1].insert(parsed.get<std::string>()).second;
            }
            return true;
        };
        // 例外を出さない形。失敗は、捨てられた値で返る。
        nlohmann::json json = nlohmann::json::parse(text.begin(), text.end(), keep_first, false);
        if (json.is_discarded())
        {
            return std::unexpected(std::string(NOT_JSON));
        }
        if (!json.is_object())
        {
            return std::unexpected(std::string(NOT_OBJECT));
        }
        return json;
    }

    Result<nlohmann::ordered_json, std::string> StructToJson(const StructInfo& info, const void* value)
    {
        auto json = StructToUnityJson(info, value);
        if (!json)
        {
            return std::unexpected(Reason(json.error(), NOT_FINITE));
        }
        return json;
    }

    Result<void, std::string> StructFromJson(const StructInfo& info, void* value, const nlohmann::json& json)
    {
        if (!json.is_object())
        {
            return std::unexpected(std::string(NOT_OBJECT));
        }
        if (const auto read = StructFromUnityJson(info, value, json); !read)
        {
            return std::unexpected(Reason(read.error(), MISMATCH));
        }
        return {};
    }

    Result<std::string, std::string> StructToText(const StructInfo& info, const void* value)
    {
        const auto json = StructToJson(info, value);
        if (!json)
        {
            return std::unexpected(json.error());
        }
        // 不正な UTF-8 は、例外にせず U+FFFD に置き換える。
        return json->dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
    }

    Result<void, std::string> StructFromText(const StructInfo& info, void* value, std::string_view text)
    {
        const auto json = ParseJsonObject(text);
        if (!json)
        {
            return std::unexpected(json.error());
        }
        return StructFromJson(info, value, *json);
    }
}
