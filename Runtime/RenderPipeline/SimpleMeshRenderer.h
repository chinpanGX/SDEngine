#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
    class GraphicsPipelineState;
    class RootSignature;
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    // 簡易ライティングの光。色と強さは単位なしの係数で、露出は掛けない（Deferred 描画の骨格 FR-RND-01
    // までの仮のもの）。
    struct SimpleLighting
    {
        // 光へ向かう向き（面から光源へ）。正規化して渡す。
        Float3 to_light = {0, 1, 0};
        Float3 light_color = {1, 1, 1};
        Float3 ambient = {0.1f, 0.1f, 0.1f};
    };

    // GpuModel を、カメラ、Directional ライト 1 灯、環境光で描く（FR-RHI-06）。
    // 頂点とマテリアルは bindless の番号をルート定数で渡す（D-ENG-03）。フレームごとの定数（視点と投影の行列、光）は、
    // FrameResources のアップロードのリング（フレームごとにフェンスで範囲を返す。D-ENG-09、D-ENG-68）から取って書く。
    // リングの SRV の番号と、取った範囲のオフセットをルート定数で渡す。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。heap にサンプラ（CreateDefaultSamplers）を作ってから使う。
    // device、heap、frames より先に壊す。
    class SimpleMeshRenderer
    {
      public:
        // color_format は描画先の形式。深度は D32_FLOAT_S8X24_UINT（D-RND-10）。
        [[nodiscard]] static Result<std::unique_ptr<SimpleMeshRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, RenderHardwareInterface::Format color_format);

        ~SimpleMeshRenderer();
        SimpleMeshRenderer(const SimpleMeshRenderer&) = delete;
        SimpleMeshRenderer& operator=(const SimpleMeshRenderer&) = delete;

        // 今のフレーム（BeginFrame と EndFrame のあいだ）のコマンドリストに記録する。深度をクリアして、scene を描く
        // （FR-ECS-04。パスは RenderScene だけを読み、ECS を見ない）。scene の model は models の番号。
        // 描くのは、RenderScene::camera のカメラと、最初の有効な Directional の光（色 x 強さ。単位なしの係数として
        // 使う仮のもの）、RenderScene::ambient。カメラが無いときは、深度のクリアだけをして何も描かない。
        // target のクリアは呼び出し側。target と depth の大きさは同じにする。
        void Render(const RenderScene& scene, std::span<const GpuModel> models,
                    RenderHardwareInterface::Texture& target, RenderHardwareInterface::Texture& depth);

        // scene の selected なメッシュだけを、白（RGBA すべて 1）で mask に塗る（選択アウトラインのマスク。FR-SV-02）。
        // 深度は見ない（隠れた部分も塗る）。mask は Rgba8Unorm の描画先で、まず 0 でクリアする。選んだメッシュが無い、
        // またはカメラが無いときは何もせず false（mask はクリアしない）。塗ったら true。
        bool RenderSelectionMask(const RenderScene& scene, std::span<const GpuModel> models,
                                 RenderHardwareInterface::Texture& mask);

        // scene のメッシュ（entity_index が 0 でないもの）を、エンティティの番号で id_target（R32_UINT）へ描く（ID
        // バッファ。FR-SV-04）。id_depth（id_target と同じ大きさ）の深度テストで、手前のものが残る。両面を描く。
        // id_target と id_depth のクリアは呼び出し側（IdBufferPass）。カメラが無いときは何もせず false。
        bool RenderIds(const RenderScene& scene, std::span<const GpuModel> models,
                       RenderHardwareInterface::Texture& id_target, RenderHardwareInterface::Texture& id_depth);

        // model 1 つを、camera と lighting で描く（ECS を通さない簡易の入口。--gltf の窓とテスト用）。
        // model の draws から RenderScene を組み立てて、上の Render に渡す。
        void Render(const GpuModel& model, const Camera& camera, const SimpleLighting& lighting,
                    RenderHardwareInterface::Texture& target, RenderHardwareInterface::Texture& depth);

      private:
        SimpleMeshRenderer(RenderHardwareInterface::DescriptorHeap& heap,
                           RenderHardwareInterface::FrameResources& frames);

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> pipeline;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> double_sided_pipeline;
        // 選択アウトラインのマスク用（両面、深度なし、Rgba8Unorm）。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> mask_pipeline;
        // ID バッファ用（両面、深度あり、R32_UINT）。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> id_pipeline;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> id_double_sided_pipeline;
        // アップロードのリング全体の SRV の番号（リングの持ち物。ここでは返さない）。
        RenderHardwareInterface::DescriptorIndex ring_srv_index = 0;
        // 1 モデルの入口が組み立てる RenderScene（使い回す）。
        RenderScene single_model_scene;
    };
}
