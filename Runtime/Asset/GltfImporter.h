#pragma once

#include <string_view>

#include "Asset/ModelData.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    // glTF（.gltf と外部の .bin、埋め込みのバッファ）を読み、CPU のデータだけを返す（GPU のバッファは作らない）。パスは
    // UTF-8。 読み込みのとき、Z を反転し、三角形の巻き順も反転する（右手系から左手系へ。D-CNV-01）。
    // 法線が無いプリミティブは、面の法線の平均で作る。UV が無ければ 0。三角形以外のプリミティブは読み飛ばす。
    // ファイルが無い、壊れているときは HRESULT で返す（理由はログに書く）。
    [[nodiscard]] Result<ModelData> ImportGltf(std::string_view path);
}
