#include "pch.h"
#include "Asset/ProjectSettingsFile.h"

#include <format>
#include <fstream>
#include <sstream>
#include <utility>

#include <ryml_std.hpp>

#include "Asset/SettingsYaml.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view TOP_KEY = "PlayerSettings";

        std::unexpected<ProjectSettingsError> Fail(std::string message)
        {
            return std::unexpected(ProjectSettingsError{.message = std::move(message)});
        }
    }

    Result<ProjectSettings, ProjectSettingsError> LoadProjectSettings(std::string_view yaml)
    {
        std::string body = ExtractBody(yaml);
        // rapidyaml のエラーは例外で来る。この関数の中で捕まえて Result に変える。
        try
        {
            const c4::yml::Tree tree = c4::yml::parse_in_place(c4::substr(body.data(), body.size()));
            const c4::yml::ConstNodeRef root = tree.rootref();
            if (!root.is_map() || !root.has_child(ToSubstr(TOP_KEY)) || !root[ToSubstr(TOP_KEY)].is_map())
            {
                return Fail("最上位の鍵が PlayerSettings でない");
            }
            const c4::yml::ConstNodeRef object = root[ToSubstr(TOP_KEY)];
            ProjectSettings settings;
            const std::pair<std::string_view, std::string*> items[] = {
                {"companyName", &settings.company_name},
                {"productName", &settings.product_name},
                {"bundleVersion", &settings.version},
            };
            for (const auto& [key, value] : items)
            {
                if (IsContainer(object, key))
                {
                    return Fail(std::format("{} が 1 つの値でない", key));
                }
                if (const std::string_view text = GetText(object, key); !text.empty())
                {
                    *value = text;
                }
            }
            return settings;
        }
        catch (const c4::yml::ExceptionBasic&)
        {
            return Fail("プロジェクトの設定が YAML として読めない");
        }
    }

    Result<ProjectSettings, ProjectSettingsError> LoadProjectSettingsFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return Fail("ファイルを開けない");
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return LoadProjectSettings(buffer.str());
    }
}
