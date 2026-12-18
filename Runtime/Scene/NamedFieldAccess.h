#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "Core/Guid.h"
#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    // コンポーネントの C++ の型を知らない呼び出し側（Runtime.exe など）が、型の名前とフィールドの名前で値を
    // 触るための関数。名前は、型情報の名前（フィールドは camelCase）。
    // 名前は呼ぶたびに引く。型の登録が増えると前に引いた参照が使えなくなるので、引いた結果を持ち続けない。
    // 読み書きと探索は、ヒープを確保しない（out と stack の確保は使い回す）。

    // Hierarchy の順（根から深さ優先）で、最初に type_name を持つエンティティ。登録の無い名前は nullopt。
    // stack は走査用の使い回しの置き場。
    [[nodiscard]] std::optional<Entity> FindFirstWithComponent(Scene& scene, std::string_view type_name,
                                                               std::vector<Guid>& stack);

    // out を空にしてから、type_name を持つエンティティを、コンポーネントが追加された順に入れる。
    // 登録の無い名前は空のまま。
    void CollectWithComponent(Scene& scene, std::string_view type_name, std::vector<Entity>& out);

    // float のフィールドを読む。登録の無い名前、エンティティが持たない型、float でないフィールドは nullopt。
    [[nodiscard]] std::optional<float> ReadFloatField(const Entity& entity, std::string_view type_name,
                                                      std::string_view field_name);

    // float のフィールドに書く。書けたら true。書けない条件は ReadFloatField と同じで、そのときは何も変えない。
    // 型情報の min と range では丸めない（C++ でフィールドに直に代入するのと同じ）。
    bool WriteFloatField(const Entity& entity, std::string_view type_name, std::string_view field_name, float value);

    // 型情報に書いた float のフィールドの下限（min）。登録の無い名前と、下限の無いフィールドは nullopt。
    [[nodiscard]] std::optional<float> FindFloatFieldMin(std::string_view type_name, std::string_view field_name);

    // type_name を持つすべてのエンティティのフィールドを value にして、シーンに固定の値として覚えさせる
    // （Scene::SetFixedFloatField）。固定の値をどう扱うかは、その型のシステムが決める。
    void SetFixedFloatField(Scene& scene, std::string_view type_name, std::string_view field_name, float value);
}
