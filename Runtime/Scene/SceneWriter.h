#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "Core/Result.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"

namespace SDEngine::Scene
{
    // 世界を、シーンのファイルの形の YAML に書く。ランタイムはシーンのファイルを書かないので、
    // 読み込みの結果を元のファイルと比べるテストと、DumpWorld のためだけに使う。
    // エンティティは根から深さ優先（親が先、兄弟は並びの順）。コンポーネントのドキュメントの並びは、
    // Transform を先にして、ほかは型名の順（序数の比較）にする（ランタイムは読んだ並びを持たないため）。
    // C# の SceneYaml.Write も同じ並びで書く（エディタが持つ並びは、ファイルの並びに出ない）。
    // 型情報で書けない値があるときは、SceneLoadError。
    // スクリプトのコンポーネントの型名から、その型を宣言する .h の GUID（ハイフンなし、小文字の 16 進数 32 桁）を引く。
    // 無ければ std::nullopt。
    using ScriptGuidSource = std::function<std::optional<std::string>(std::string_view type_name)>;

    // script_guids で GUID を引けたスクリプトのコンポーネントは、エディタが保存する形（m_Script）で書く。
    // script_guids が空のときと、引けない型は、m_TypeName で書く。
    [[nodiscard]] Result<std::string, SceneLoadError> WriteSceneYaml(Scene& scene,
                                                                     const ScriptGuidSource& script_guids = {});
}
