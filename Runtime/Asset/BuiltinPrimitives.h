#pragma once

#include "Asset/ModelData.h"

namespace SDEngine::Asset
{
    // 内蔵のプリミティブ（FR-PLC-03）の CPU のメッシュ。大きさは Unity と同じ。座標は左手系、Y が上（D-CNV-01）。
    // プリミティブは 1 つで、マテリアルの番号は 0（BuiltinAssets の既定のマテリアル）。GPU への転送は RenderPipeline
    // が行う（D-ENG-53）。

    // 1 m の立方体。面ごとに頂点を分けた 24 頂点、36 インデックス。
    [[nodiscard]] MeshData CreateCubeMesh();

    // 直径 1 m の UV 球。経度 24 × 緯度 16。UV の継ぎ目と極で頂点を分けた (24 + 1) × (16 + 1) = 425 頂点、
    // 極の行は三角形を 1 つずつにした 720 三角形（D-EDT-18）。
    [[nodiscard]] MeshData CreateSphereMesh();

    // 10 m × 10 m の平面。11 × 11 頂点、200 三角形。法線は +Y。
    [[nodiscard]] MeshData CreatePlaneMesh();
}
