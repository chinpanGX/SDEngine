#pragma once

#include <cstddef>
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
        // 元ファイルでの名前（無ければ空）。
        std::string name;
    };

    // モデルの中のテクスチャ 1 つ。外部のファイルか、ファイルの中に埋め込まれた画像のどちらか（どちらも無ければ、
    // 読めないテクスチャ）。
    struct TextureRef
    {
        enum class Kind : uint32_t
        {
            None,
            // path のファイル。
            External,
            // data に入った、符号化されたままの画像（PNG、JPEG、DDS など）。ImportTextureFromMemory で画素にする。
            Embedded,
        };

        // 元ファイルでの名前（無ければ空）。
        std::string name;
        Kind kind = Kind::None;
        // External のとき、画像のパス（UTF-8、モデルのあるフォルダからたどった形）。
        std::string path;
        // Embedded のとき、符号化された画像のバイト列。
        std::vector<std::byte> data;
    };

    struct MaterialData
    {
        // 元ファイルでの名前（無ければ空）。
        std::string name;
        Float4 base_color_factor = {1, 1, 1, 1};
        // ベースカラーのテクスチャのパス（UTF-8、モデルのあるフォルダからたどった形）。空なら、外部のファイルのテクスチャなし。
        // インポータは、base_color_texture が外部のファイルを指すときに、ここにも同じパスを書く。
        std::string base_color_texture_path;
        // ModelData::textures の番号。無ければ -1。埋め込みのテクスチャは、こちらだけで指す。
        int32_t base_color_texture = -1;
        bool double_sided = false;
    };

    struct NodeData
    {
        // 元ファイルでの名前（無ければ空）。
        std::string name;
        // 親のノードの番号。根は -1。
        int32_t parent = -1;
        // 親からの行列（左手系、行ベクトル）。ワールド行列を求めるときは、これを使う。
        Matrix4x4 local;
        // local と同じ変換の、移動、回転（クォータニオン x, y, z, w）、拡縮（左手系）。問い合わせ用の分解した形。
        Float3 translation = {0, 0, 0};
        Float4 rotation = {0, 0, 0, 1};
        Float3 scale = {1, 1, 1};
        // 指す mesh の番号。無ければ -1。
        int32_t mesh = -1;
    };

    enum class SubAssetKind : uint32_t
    {
        Mesh,
        Material,
        Texture,
    };

    // モデルファイルの中のサブアセット 1 つ。fileID は「GUID と .meta」（FR-PRJ-05）で足す（D-CNV-09）。
    struct SubAsset
    {
        SubAssetKind kind = SubAssetKind::Mesh;
        // 種類ごとの、ファイルの中の順番（meshes、materials、textures の添字）。
        uint32_t index = 0;
        std::string name;
        [[nodiscard]] friend bool operator==(const SubAsset&, const SubAsset&) = default;
    };

    // ノード構成の 1 行（Q-EDT-17 の問い合わせへの答え）。
    struct NodeHierarchyEntry
    {
        // ModelData::nodes の添字。
        uint32_t index = 0;
        std::string name;
        // 親の添字。根は -1。
        int32_t parent = -1;
        // 指す mesh の添字。無ければ -1。
        int32_t mesh = -1;
        Float3 translation = {0, 0, 0};
        Float4 rotation = {0, 0, 0, 1};
        Float3 scale = {1, 1, 1};
    };

    // glTF などから読んだモデルの CPU のデータ（中間データ）。GPU への転送は RenderPipeline が行う（D-ENG-53）。
    struct ModelData
    {
        std::vector<MeshData> meshes;
        std::vector<MaterialData> materials;
        std::vector<NodeData> nodes;
        // MaterialData::base_color_texture が指すテクスチャ（glTF では images、FBX では texture の並び）。
        std::vector<TextureRef> textures;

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

    // サブアセット（メッシュ、マテリアル、テクスチャ）の一覧。種類の順（メッシュ、マテリアル、テクスチャ）に、
    // ファイルの中の順番で返す。
    [[nodiscard]] std::vector<SubAsset> ListSubAssets(const ModelData& model);

    // ノード構成。nodes と同じ並びで返す。
    [[nodiscard]] std::vector<NodeHierarchyEntry> GetNodeHierarchy(const ModelData& model);

    // 左手系、行ベクトルの行列を、移動、回転、拡縮に分ける（せん断は無いものとする）。反転は X の拡縮の符号に持たせる。
    void DecomposeMatrix(const Matrix4x4& matrix, Float3& translation, Float4& rotation, Float3& scale) noexcept;
}
