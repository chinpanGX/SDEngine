#pragma once

#include <cstdint>

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Asset
{
    // URP の Lit の _Surface と同じ値（D-ENG-60）。
    enum class SurfaceType : int32_t
    {
        Opaque = 0,
        Transparent = 1,
    };

    // Lit マテリアルの CPU のデータ（D-RND-03、D-ENG-60）。既定値は URP の Lit の既定。
    // 粗さは Smoothness で持つ（D-CNV-05）。テクスチャは {guid, fileID} で、無参照（guid が 0）の欄は使わない。
    struct LitMaterialDesc
    {
        Float4 base_color = {1.0f, 1.0f, 1.0f, 1.0f};
        AssetRef base_map;
        float metallic = 0.0f;
        AssetRef metallic_gloss_map;
        float smoothness = 0.5f;
        AssetRef bump_map;
        float bump_scale = 1.0f;
        AssetRef occlusion_map;
        float occlusion_strength = 1.0f;
        Float4 emission_color = {0.0f, 0.0f, 0.0f, 1.0f};
        AssetRef emission_map;
        SurfaceType surface_type = SurfaceType::Opaque;
        bool alpha_clip = false;
        float alpha_cutoff = 0.5f;
        bool double_sided = false;
    };
}
