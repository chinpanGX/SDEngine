#pragma once

#include <cstdint>
#include <filesystem>

#include "Asset/SceneFile.h"
#include "Core/Guid.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    class AssetRegistry;

    // シーンの PrefabInstance（クラス ID 1001）を、元の Prefab の中身と上書きから、GameObject とコンポーネントの
    // ドキュメントに置き換える。stripped
    // のドキュメントは、展開したドキュメントの別名として外の参照を付け替えてから外す。 元の Prefab
    // が引けない、読めない、自分自身を含むときは、空の「Missing Prefab」を 1 つ作り、ログに警告を出す。 Prefab の中の
    // PrefabInstance も同じ手順でたどる。
    // 元の Prefab の中の m_Script の型名は、scripts で引く（ResolveScriptTypes）。
    [[nodiscard]] Result<void, SceneFileError> ExpandPrefabs(SceneFileData& data, const PrefabTextSource& source,
                                                             const ScriptTypeSource& scripts = {});

    // 展開したエンティティの GUID。インスタンスの fileID と、Prefab の中の GameObject の fileID から決まる
    // （エディタの PrefabInstanceBuilder.EntityIdFor と同じ計算。何度読んでも同じ値になる）。
    [[nodiscard]] Guid PrefabEntityGuid(int64_t instance_file_id, int64_t source_file_id);

    // GUID の表からパスを引き、project_root の下の .prefab を読む PrefabTextSource。
    // registry は、返した関数を呼ぶあいだ生きていること。
    [[nodiscard]] PrefabTextSource MakePrefabTextSource(const AssetRegistry& registry,
                                                        std::filesystem::path project_root);

    // GUID の表からパスを引き、.h のファイル名（拡張子を除く）を型名として返す ScriptTypeSource。
    // スクリプトのコンポーネントは、型名と同じ名前の .h で宣言する決まりなので、ファイル名が型名になる。
    // registry は、返した関数を呼ぶあいだ生きていること。
    [[nodiscard]] ScriptTypeSource MakeScriptTypeSource(const AssetRegistry& registry);
}
