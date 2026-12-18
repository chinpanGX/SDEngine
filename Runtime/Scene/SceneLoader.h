#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "Asset/SceneFile.h"
#include "Core/Guid.h"
#include "Core/Result.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    // シーンのファイルを世界にするときの失敗。どの行のどのエンティティかを持つ。
    struct SceneLoadError
    {
        // 1 始まり。ファイルの行に結び付かないときは 0。
        uint32_t line = 0;
        // 該当するエンティティの GUID。無ければ空。
        std::string entity;
        std::string message;
    };

    // GameObject の fileID。エンティティの GUID の下位 64 bit（表記の後ろ 16 桁）を符号付きにしたもの。
    [[nodiscard]] int64_t EntityFileId(const Guid& guid) noexcept;

    // コンポーネントの fileID。エンティティの GUID の 16 バイトに型名の UTF-8 をつないだものの Hash64 を、
    // 符号付きにしたもの。保存のたびに変わらない。
    [[nodiscard]] int64_t ComponentFileId(const Guid& guid, std::string_view type_name);

    // Asset が読んだシーンのファイルから、エンティティとコンポーネントを scene に作る。
    // すべてのエンティティを作ってから、Transform の m_Father と m_Children で親子と並び順をつなぐ。
    // 各ドキュメントの serializedVersion が、その型の現行の版でなければエラー（移行はエディタだけ）。
    // RenderSettings（クラス ID 104）は Scene の GetRenderSettings に読む。
    // このランタイムに登録の無い型のドキュメントは読まずに捨てる。
    // 失敗したとき、scene は途中まで作ったままなので、捨てる。
    [[nodiscard]] Result<void, SceneLoadError> BuildWorld(Scene& scene, const Asset::SceneFileData& file);

    // ParseSceneYaml と BuildWorld をつなぐ入口。YAML の例外はここまでに Result に変わっている。
    // PrefabInstance は、prefabs で引いた元の Prefab から展開する（Asset/PrefabExpander.h）。prefabs が空のときは、
    // どのインスタンスも「Missing Prefab」になる。
    // m_Script で指すスクリプトのコンポーネントの型は、scripts で .h の GUID から引く。scripts
    // が空のときは、そのコンポーネントを読まずに捨てる。
    [[nodiscard]] Result<void, SceneLoadError> LoadSceneYaml(Scene& scene, std::string_view text,
                                                             const Asset::PrefabTextSource& prefabs = {},
                                                             const Asset::ScriptTypeSource& scripts = {});
}
