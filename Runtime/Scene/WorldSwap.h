#pragma once

#include <memory>
#include <string_view>

#include "Core/Result.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"

namespace SDEngine::Scene
{
    // シーンのファイルと同じ YAML の文字列（SyncDoc の中身。D-ENG-59 (E)）から、新しい Scene を作って返す。
    // 呼ぶ側が、次のフレームの先頭で SceneHolder::Replace に渡して入れ替える。失敗したときは Scene を返さないので、
    // 今のワールドが残る。全体送りの入れ替えと、再生の停止の入れ替え（FR-TIME-02）が使う。
    [[nodiscard]] Result<std::unique_ptr<Scene>, SceneLoadError> RebuildFromSceneYaml(std::string_view yaml);
}
