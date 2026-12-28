#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "Asset/SceneFile.h"
#include "Core/Guid.h"

namespace SDEngine::Asset
{
    struct GuidRemap
    {
        Guid from;
        Guid to;
    };

    // is_taken が真を返す GUID の GameObject に、新しい GUID を付ける。file の entity_guid だけを書き換える。
    // GUID の形でない entity_guid か、file の中の重なりがあれば、何も変えずに空を返す。BuildWorld が断る。
    // 参照は file_id で持つので、書き換えなくても新しい GUID を指す。Prefab の展開のあとに呼ぶ。
    // load_index は、再生を始めてからの読み込みの回数。返すのは、付け直した組。並びはドキュメントの順。
    [[nodiscard]] std::vector<GuidRemap> RemapSceneGuids(SceneFileData& file,
                                                         const std::function<bool(const Guid&)>& is_taken,
                                                         uint32_t load_index);
}
