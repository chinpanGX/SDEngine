#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "Core/Result.h"

namespace SDEngine::Asset
{
    // 会社名、製品名、版。既定の値は、アセットが無いときの値。エディタの ProjectSettings と同じ表を持つ。
    struct ProjectSettings
    {
        std::string company_name = "DefaultCompany";
        // 空なら、呼ぶ側がプロジェクトのフォルダの名前にする。
        std::string product_name;
        std::string version = "0.1.0";

        [[nodiscard]] bool operator==(const ProjectSettings&) const = default;
    };

    struct ProjectSettingsError
    {
        std::string message;
    };

    // 会社名、製品名、版のアセット（ProjectSettings.asset）の YAML を読む。無い項目と空の項目は既定の値。
    // 最上位の鍵が PlayerSettings でないとき、YAML として読めないとき、項目が辞書か並びのときは ProjectSettingsError。
    // 決まりは、エディタの ProjectSettingsSerializer と同じにする（違うと、エディタの表示と動きが違うため）。
    [[nodiscard]] Result<ProjectSettings, ProjectSettingsError> LoadProjectSettings(std::string_view yaml);

    [[nodiscard]] Result<ProjectSettings, ProjectSettingsError> LoadProjectSettingsFile(
        const std::filesystem::path& path);
}
