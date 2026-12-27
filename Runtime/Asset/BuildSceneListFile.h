#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "Asset/AssetGuid.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    // 書き出すシーンの一覧の 1 行。
    struct BuildScene
    {
        // プロジェクトの根からの / 区切り（UTF-8）。ファイルに無いときは空。
        std::string path;
        AssetGuid guid;
        bool enabled = true;

        [[nodiscard]] bool operator==(const BuildScene&) const = default;
    };

    struct BuildSceneMatch
    {
        // オンの行だけに、上から 0、1、2 と付けた番号。
        int32_t build_index = 0;
        std::string path;
    };

    // 書き出すシーンの一覧（Unity の Build Settings の Scenes In Build）。引くときは、オフの行を飛ばす。
    struct BuildSceneList
    {
        // オフの行も含む。並びはファイルと同じ。
        std::vector<BuildScene> scenes;

        // path の全体か、path の拡張子の無いファイル名で引く。大文字と小文字は区別しない。同じ名前なら上の行。
        // 失敗の文字列は、そのまま Console に出せる。渡した値と、一覧のアセットの場所を含む。
        [[nodiscard]] Result<BuildSceneMatch, std::string> FindByName(std::string_view name_or_path) const;
        [[nodiscard]] Result<BuildSceneMatch, std::string> FindByIndex(int32_t build_index) const;

        [[nodiscard]] bool operator==(const BuildSceneList&) const = default;
    };

    struct BuildSceneListError
    {
        std::string message;
    };

    // 書き出すシーンの一覧（EditorBuildSettings.asset）の YAML を読む。エディタの EditorBuildSettingsSerializer
    // が同じファイルを読み書きする。値の読み方の決まりを変えるときは、番号がずれないように、両方を変える。
    [[nodiscard]] Result<BuildSceneList, BuildSceneListError> LoadBuildSceneList(std::string_view yaml);

    [[nodiscard]] Result<BuildSceneList, BuildSceneListError> LoadBuildSceneListFile(const std::filesystem::path& path);
}
