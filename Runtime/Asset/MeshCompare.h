#pragma once

#include <cstdint>

#include "Asset/ModelData.h"

namespace SDEngine::Asset
{
    // 位置、法線、UV が同じ頂点をまとめた数（meshoptimizer の generateVertexRemap）。プリミティブごとに数えて足す
    // （頂点バッファがプリミティブごとにあるため）。メッシュは、ノードから何回指されても 1 回だけ数える。
    // FBX と glTF の読み込み結果を比べるときの、頂点数の比べ方（FR-PRJ-06）。シーン全体の箱は
    // ModelData::ComputeBounds() を使い、ここには置かない。
    [[nodiscard]] uint64_t CountUniqueVertices(const ModelData& model);
}
