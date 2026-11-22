#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Core/Math.h"

namespace SDEngine::Asset
{
    // マテリアルを持たないプリミティブの印。
    constexpr uint32_t NO_MATERIAL = 0xFFFFFFFFu;

    struct Vertex
    {
        Float3 position;
        Float3 normal;
        Float2 uv;
    };

    // 1 つのマテリアルで描く三角形の組（glTF の primitive）。座標は左手系（D-CNV-01）。
    struct MeshPrimitive
    {
        std::vector<Vertex> vertices;
        // 三角形のリスト。左手系で表から見て時計回り（D3D の既定の表）。
        std::vector<uint32_t> indices;
        uint32_t material = NO_MATERIAL;
    };

    // glTF の mesh。複数のノードから指されることがある。
    struct MeshData
    {
        std::vector<MeshPrimitive> primitives;
    };

    struct MaterialData
    {
        Float4 base_color_factor = {1, 1, 1, 1};
        // ベースカラーのテクスチャのパス（UTF-8、glTF のあるフォルダからたどった形）。空なら、テクスチャなし。
        std::string base_color_texture_path;
        bool double_sided = false;
    };

    struct NodeData
    {
        // 親のノードの番号。根は -1。
        int32_t parent = -1;
        // 親からの行列（左手系、行ベクトル）。
        Matrix4x4 local;
        // 指す mesh の番号。無ければ -1。
        int32_t mesh = -1;
    };

    // glTF などから読んだモデルの CPU のデータ（中間データ）。GPU への転送は RenderPipeline が行う（D-ENG-53）。
    struct ModelData
    {
        std::vector<MeshData> meshes;
        std::vector<MaterialData> materials;
        std::vector<NodeData> nodes;

        // glTF の meshes の数。
        [[nodiscard]] uint32_t CountMeshes() const noexcept;
        // glTF の materials の数。
        [[nodiscard]] uint32_t CountMaterials() const noexcept;
        // 全プリミティブのインデックス数 ÷ 3 の合計（メッシュごとに 1 回だけ数える）。
        [[nodiscard]] uint64_t CountTriangles() const noexcept;

        // ノードごとのワールド行列（local * 親のワールド）。nodes と同じ並び。
        [[nodiscard]] std::vector<Matrix4x4> ComputeWorldMatrices() const;

        // シーン全体の箱。メッシュを指すノードごとに、そのメッシュの全頂点の局所の箱を作り、
        // 8 つの角をワールド行列で変換して広げる（TransformBounds）。メッシュを指すノードが無ければ空の箱。
        [[nodiscard]] Bounds ComputeBounds() const;
    };
}
