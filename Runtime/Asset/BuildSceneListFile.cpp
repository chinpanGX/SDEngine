#include "pch.h"
#include "Asset/BuildSceneListFile.h"

#include <format>
#include <fstream>
#include <sstream>

#include <ryml_std.hpp>

#include "Asset/SettingsYaml.h"
#include "Core/StringConversion.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view TOP_KEY = "EditorBuildSettings";
        constexpr std::string_view SCENES_KEY = "m_Scenes";

        std::unexpected<BuildSceneListError> Fail(std::string message)
        {
            return std::unexpected(BuildSceneListError{.message = std::move(message)});
        }

        Result<BuildScene, BuildSceneListError> ReadScene(c4::yml::ConstNodeRef item)
        {
            if (!item.is_map())
            {
                return Fail("m_Scenes の要素が辞書でない");
            }
            // GetText は辞書と並びを「無い」と同じに返すので、先に値の種類を見る。
            for (const std::string_view key : {"enabled", "path", "guid"})
            {
                if (IsContainer(item, key))
                {
                    return Fail(std::format("{} が 1 つの値でない", key));
                }
            }
            const auto enabled = ReadNumber<int32_t>(item, "enabled");
            if (!enabled)
            {
                return Fail(std::format("enabled が整数でない: {}", GetText(item, "enabled")));
            }
            const auto guid = AssetGuid::Parse(GetText(item, "guid"));
            if (!guid)
            {
                return Fail(std::format("guid の形が違う: {}", GetText(item, "guid")));
            }
            return BuildScene{.path = std::string(GetText(item, "path")), .guid = *guid, .enabled = *enabled != 0};
        }

        // 拡張子の無いファイル名。
        std::wstring_view GetSceneName(std::wstring_view path)
        {
            const std::wstring_view file = path.substr(path.rfind(L'/') + 1);
            return file.substr(0, file.rfind(L'.'));
        }

        bool EqualsIgnoreCase(std::wstring_view left, std::wstring_view right)
        {
            return CompareStringOrdinal(left.data(), static_cast<int>(left.size()), right.data(),
                                        static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
        }

        std::unexpected<std::string> NotFound(std::string_view value)
        {
            return std::unexpected(std::format("シーンが書き出すシーンの一覧に無い: {}（一覧: "
                                               "Assets/Settings/EditorBuildSettings.asset）",
                                               value));
        }
    }

    Result<BuildSceneMatch, std::string> BuildSceneList::FindByName(std::string_view name_or_path) const
    {
        const std::wstring wanted = ToWide(name_or_path);
        int32_t build_index = 0;
        for (const BuildScene& scene : this->scenes)
        {
            if (!scene.enabled)
            {
                continue;
            }
            const std::wstring path = ToWide(scene.path);
            // パスの無い行は、番号だけを使う。空の文字列を渡されても、当たりにしない。
            if (!path.empty() && (EqualsIgnoreCase(path, wanted) || EqualsIgnoreCase(GetSceneName(path), wanted)))
            {
                return BuildSceneMatch{.build_index = build_index, .path = scene.path};
            }
            ++build_index;
        }
        return NotFound(name_or_path);
    }

    Result<BuildSceneMatch, std::string> BuildSceneList::FindByIndex(int32_t build_index) const
    {
        int32_t current = 0;
        for (const BuildScene& scene : this->scenes)
        {
            if (!scene.enabled)
            {
                continue;
            }
            if (current == build_index && !scene.path.empty())
            {
                return BuildSceneMatch{.build_index = build_index, .path = scene.path};
            }
            ++current;
        }
        return NotFound(std::to_string(build_index));
    }

    Result<BuildSceneList, BuildSceneListError> LoadBuildSceneList(std::string_view yaml)
    {
        std::string body = ExtractBody(yaml);
        // rapidyaml のエラーは例外で来る。この関数の中で捕まえて Result に変える。
        try
        {
            const c4::yml::Tree tree = c4::yml::parse_in_place(c4::substr(body.data(), body.size()));
            const c4::yml::ConstNodeRef root = tree.rootref();
            if (!root.is_map() || !root.has_child(ToSubstr(TOP_KEY)) || !root[ToSubstr(TOP_KEY)].is_map())
            {
                return Fail("最上位の鍵が EditorBuildSettings でない");
            }
            const c4::yml::ConstNodeRef object = root[ToSubstr(TOP_KEY)];
            BuildSceneList list;
            if (!object.has_child(ToSubstr(SCENES_KEY)))
            {
                return list;
            }
            const c4::yml::ConstNodeRef items = object[ToSubstr(SCENES_KEY)];
            if (!items.is_seq())
            {
                if (IsContainer(object, SCENES_KEY) || !GetText(object, SCENES_KEY).empty())
                {
                    return Fail("m_Scenes が並びでない");
                }
                return list;
            }
            for (const c4::yml::ConstNodeRef item : items.children())
            {
                auto scene = ReadScene(item);
                if (!scene)
                {
                    return std::unexpected(scene.error());
                }
                list.scenes.push_back(std::move(*scene));
            }
            return list;
        }
        catch (const c4::yml::ExceptionBasic&)
        {
            return Fail("書き出すシーンの一覧が YAML として読めない");
        }
    }

    Result<BuildSceneList, BuildSceneListError> LoadBuildSceneListFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return Fail("ファイルを開けない");
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return LoadBuildSceneList(buffer.str());
    }
}
