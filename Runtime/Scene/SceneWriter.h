#pragma once

#include <string>

#include "Core/Result.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"

namespace SDEngine::Scene
{
    // 世界を、シーンのファイルの形の YAML に書く。ランタイムはシーンのファイルを書かない（D-EDT-03）ので、
    // 読み込みの結果を元のファイルと比べるテストと、DumpWorld のためだけに使う。
    // エンティティは根から深さ優先（親が先、兄弟は並びの順。D-ENG-62）。コンポーネントのドキュメントの並びは、
    // Transform を先にして、ほかは型名の順（序数の比較）にする（ランタイムは読んだ並びを持たないため）。
    // C# の SceneYaml.Write も同じ並びで書く（エディタが持つ並びは、ファイルの並びに出ない）。
    // 型情報で書けない値があるときは、SceneLoadError。
    [[nodiscard]] Result<std::string, SceneLoadError> WriteSceneYaml(Scene& scene);
}
