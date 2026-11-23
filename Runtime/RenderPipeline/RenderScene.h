#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/Volume/VolumeInput.h"

namespace SDEngine::RenderPipeline
{
    // モデルの指定が無い印（RenderMaterialRef で、メッシュのプリミティブが持つマテリアルをそのまま使う）。
    constexpr uint32_t NO_MODEL = 0xFFFFFFFFu;

    // 描画項目のマテリアル 1 つ分の指定。model と material は、RenderScene を読む側が持つモデルの表の番号と、
    // そのモデルのマテリアルの番号。model が NO_MODEL のときは、プリミティブが持つマテリアルを使う。
    struct RenderMaterialRef
    {
        uint32_t model = NO_MODEL;
        uint32_t material = 0;
    };

    // メッシュを描く項目 1 つ分。model と mesh は、RenderScene を読む側が持つモデルの表の番号と、そのモデルの中の
    // メッシュの番号。マテリアルは RenderScene::materials の material_first から material_count 個で、
    // プリミティブの並びに対応する（足りない分は、プリミティブが持つマテリアル）。
    struct RenderMeshItem
    {
        Matrix4x4 world;
        uint32_t model = 0;
        uint32_t mesh = 0;
        uint32_t material_first = 0;
        uint32_t material_count = 0;
    };

    enum class RenderLightType : int32_t
    {
        Spot,
        Directional,
        Point,
    };

    // 光 1 つ分。to_light は、面から光源へ向かう単位ベクトル（Directional のとき。Point と Spot は position
    // から求める）。 color は線形 RGB、intensity は物理単位（D-CNV-04。Directional は lux、Point と Spot は lm）。
    struct RenderLight
    {
        RenderLightType type = RenderLightType::Directional;
        Float3 position = {0, 0, 0};
        Float3 to_light = {0, 1, 0};
        Float3 color = {1, 1, 1};
        float intensity = 1.0f;
        bool cast_shadows = false;
    };

    struct RenderCamera
    {
        Camera camera;
        // この Camera に効く Volume の Layer（13_Volume §3.2）。
        uint32_t volume_mask = 0xFFFFFFFFu;
    };

    // 描画用のデータのスナップショット（D-ECS-03）。RenderGraph のパスはこれだけを読み、ECS を直接見ない。
    // ECS から作るのは Runtime.exe の RenderExtractSystem（RenderPipeline は Scene を参照しない。D-ENG-52）。
    // コンテナは使い回し、Clear は容量を残す（定常状態でヒープを確保しない。NFR-11）。
    struct RenderScene
    {
        std::vector<RenderMeshItem> meshes;
        std::vector<RenderMaterialRef> materials;
        std::vector<RenderLight> lights;
        // 描画に使う Camera。無いときは何も描かない。
        std::optional<RenderCamera> camera;
        std::vector<VolumeInput> volumes;
        // 環境光（線形 RGB）。簡易ライティング（Deferred 描画の骨格 FR-RND-01 まで）が使う仮のもの。
        Float3 ambient = {0.1f, 0.1f, 0.1f};

        // 中身を空にする。確保した容量は残す。ambient は変えない。
        void Clear() noexcept;
    };
}
