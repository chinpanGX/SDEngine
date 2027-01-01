#pragma once

#include <vector>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    class Scene;

    // 型の情報から、scene の全部の部品（無効の部品を含む）のアセットの参照を集める。
    // 無参照は入れない。重なりは除く。Volume の Profile は GUID の文字列なので、参照に直して足す。
    [[nodiscard]] std::vector<AssetRef> CollectAssetReferences(Scene& scene);
}
