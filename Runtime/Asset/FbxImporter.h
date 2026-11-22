#pragma once

#include <string_view>

#include "Asset/ModelData.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    // FBX（ASCII とバイナリ）を ufbx で読み、CPU のデータだけを返す（GPU のバッファは作らない）。パスは UTF-8。
    // ufbx の軸と単位の変換の設定で、左手系・Y-up・メートルにそろえる（D-CNV-01）。座標系の向きを反転するときは、
    // 三角形の巻き順も反転する（ufbx が行う）。
    // 対応は、静的メッシュ、ノード階層、マテリアルの基本（拡散色と拡散テクスチャをベースカラーに、ほかは既定値）、外部と
    // 埋め込みのテクスチャ。スキンとアニメーションは読まない（26_Project 3.5 節）。
    // UV の V は、FBX の下が原点から、glTF と同じ上が原点に直す。
    // ファイルが無い、壊れているときは HRESULT で返す（理由はログに書く）。
    [[nodiscard]] Result<ModelData> ImportFbx(std::string_view path);
}
