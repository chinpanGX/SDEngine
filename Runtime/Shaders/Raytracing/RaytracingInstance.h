#pragma once

// C++ と HLSL の両方からコンパイルできる、インスタンスの表の 1 行（FR-GI-01 の決めたこと 4）。
// 項目を足すときは、この構造体とサイズの static_assert だけを直す。
#ifdef __cplusplus
#include <cstdint>
#define RT_UINT uint32_t
#define RT_FLOAT4 float
#else
#define RT_UINT uint
#define RT_FLOAT4 float
#endif

#ifdef __cplusplus
namespace SDEngine::RenderPipeline
{
#endif
    struct RaytracingInstanceData
    {
        // 頂点（Asset::Vertex の並び）とインデックス（uint32）のバイトアドレスバッファの bindless の番号。
        RT_UINT vertex_index;
        RT_UINT index_index;
        // 1 頂点のバイト数。
        RT_UINT vertex_stride;
        // GpuModel::materials の番号。
        RT_UINT material_index;
        // オブジェクトからワールドへの 3x4 行列（行優先、列ベクトル。平行移動は右端の列）。
        RT_FLOAT4 object_to_world[12];
    };
#ifdef __cplusplus
    static_assert(sizeof(RaytracingInstanceData) == 64);
}
#endif
