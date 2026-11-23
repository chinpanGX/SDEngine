// MToon のアウトライン（FR-TOON-04、D-TOON-03）の、膨らませる量と、描くかどうかの判定。
// C++ と HLSL の両方がそのまま読む（MToonShading.h と同じ置き方）。
#ifndef SDENGINE_MTOON_OUTLINE_H
#define SDENGINE_MTOON_OUTLINE_H

#ifndef __HLSL_VERSION
#include "HlslCompat.h"
#define MTOON_FN inline
#else
#define MTOON_FN
#endif

// outlineWidthMode の値（Asset::OutlineWidthMode と同じ並び）。
#define MTOON_OUTLINE_NONE 0
#define MTOON_OUTLINE_WORLD 1
#define MTOON_OUTLINE_SCREEN 2

// worldCoordinates: 頂点をワールドの法線の向きに動かす量（m）。outlineWidthFactor x 幅テクスチャの G。
MTOON_FN float3 MToonOutlineOffsetWorld(float3 normal_ws, float width_factor, float width_texture_g)
{
    return normal_ws * (width_factor * width_texture_g);
}

// screenCoordinates: 画面の縦の大きさに対する割合 width_factor x G を、ビュー空間の法線の xy の向きに、NDC でずらす量
// （xy。z は 0）。aspect は 横 / 縦。ピクセルでの幅は、距離に依らない。
MTOON_FN float3 MToonOutlineOffsetScreen(float3 normal_vs, float width_factor, float width_texture_g, float aspect)
{
    // ピクセルでの向きは、ビュー空間の法線の xy（画素は正方形）。NDC の縦は 2、横は 2 / aspect の画面の縦に当たる。
    const float length_xy = max(sqrt(normal_vs.x * normal_vs.x + normal_vs.y * normal_vs.y), 1e-5f);
    const float width = 2.0f * width_factor * width_texture_g;
    float3 offset;
    offset.x = normal_vs.x / length_xy * width / aspect;
    offset.y = normal_vs.y / length_xy * width;
    offset.z = 0.0f;
    return offset;
}

#ifndef __HLSL_VERSION
#include "Asset/Vrm/MToonMaterialDesc.h"

namespace SDEngine::RenderPipeline
{
    // パス 10 でアウトラインを描くか。描くかどうかの判定は、ここ 1 か所（決めたこと 5、6）。
    [[nodiscard]] inline bool ShouldDrawOutline(Asset::OutlineWidthMode mode, Asset::AlphaMode alpha_mode) noexcept
    {
        return mode != Asset::OutlineWidthMode::None && alpha_mode != Asset::AlphaMode::Blend;
    }
}
#endif

#endif
