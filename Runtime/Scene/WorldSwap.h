#pragma once

#include <memory>
#include <string_view>

#include "Core/Result.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"

namespace SDEngine::Scene
{
    // シーンのファイルと同じ YAML の文字列（SyncDoc の中身）から、新しい Scene を作って返す。
    // 呼ぶ側が、次のフレームの先頭で SceneHolder::Replace に渡して入れ替える。失敗したときは Scene を返さないので、
    // 今のワールドが残る。全体送りの入れ替えと、再生の停止の入れ替えが使う。
    // prefabs と scripts は LoadSceneYaml にそのまま渡す（PrefabInstance の元の Prefab と、m_Script の型を引く）。
    [[nodiscard]] Result<std::unique_ptr<Scene>, SceneLoadError> RebuildFromSceneYaml(
        std::string_view yaml, const Asset::PrefabTextSource& prefabs = {},
        const Asset::ScriptTypeSource& scripts = {});
}
