#pragma once

#include <cstdint>

#include "Asset/LitMaterialDesc.h"
#include "Core/Math.h"
#include "RenderPipeline/ModelUploader.h"

namespace SDEngine::RenderPipeline
{
    // Lit マテリアルを描くときの値。定数と、テクスチャの bindless
    // の番号。テクスチャが無い欄は、 白の内蔵テクスチャを指す（Normal は has_normal_map
    // が true のときだけ読む）。
    // 物体ごとの定数（ObjectConstants）に、描くたびにコピーするので、GPU のバッファは持たない。
    struct LitMaterialGpu
    {
        Float4 base_color = {1, 1, 1, 1};
        Float4 emission_color = {0, 0, 0, 1};
        float metallic = 0.0f;
        float smoothness = 0.5f;
        float occlusion_strength = 1.0f;
        // 0 は捨てない。
        float alpha_cutoff = 0.0f;
        uint32_t base_texture = 0;
        uint32_t metallic_gloss_texture = 0;
        uint32_t occlusion_texture = 0;
        uint32_t emission_texture = 0;
        // 法線マップ（_BumpMap。線形で読む）と強さ（_BumpScale）。
        uint32_t normal_texture = 0;
        float normal_scale = 1.0f;
        bool has_metallic_gloss_map = false;
        bool has_normal_map = false;
        bool double_sided = false;
        bool transparent = false;
    };

    // glTF などのモデルのマテリアル（ベースカラーだけ）を Lit にする。Metallic 0、Smoothness は URP の Lit の既定
    // （0.5）。アルファは 0.5 より小さい画素を捨てる（簡易描画と同じ。
    // 半透明の合成は透明のまとまりで入れる）。
    [[nodiscard]] LitMaterialGpu MakeLitMaterial(const GpuMaterial& material, const GpuModel& model,
                                                 uint32_t white_texture);
}
