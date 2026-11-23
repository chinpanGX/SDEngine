#pragma once

#include <cstdint>
#include <memory>
#include <span>

#include "Core/Result.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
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
    // エディタ用の表示のために、メッシュを選択マスクと ID バッファへ描く（FR-SV-02、FR-SV-04）。見た目の描画は
    // Deferred 描画（FR-RND-01）が行い、ここではライティングをしない（FR-RHI-06 の簡易描画 SimpleMeshRenderer を、
    // マスクと ID の描画だけにして置き換えた）。
    // 頂点とマテリアルは bindless の番号をルート定数で渡す（D-ENG-03）。フレームごとの定数（視点と投影の行列）は、
    // FrameResources のアップロードのリング（D-ENG-09、D-ENG-68）から取って書く。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。heap にサンプラ（CreateDefaultSamplers）を作ってから使う。
    // device、heap、frames より先に壊す。
    class EditorMeshRenderer
    {
      public:
        // 深度は D32_FLOAT_S8X24_UINT（D-RND-10）。マスクは Rgba8Unorm、ID は R32_UINT の描画先。
        [[nodiscard]] static Result<std::unique_ptr<EditorMeshRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames);

        ~EditorMeshRenderer();
        EditorMeshRenderer(const EditorMeshRenderer&) = delete;
        EditorMeshRenderer& operator=(const EditorMeshRenderer&) = delete;

        // scene の selected なメッシュだけを、白（RGBA すべて 1）で mask に塗る（選択アウトラインのマスク。FR-SV-02）。
        // 深度は見ない（隠れた部分も塗る）。mask は Rgba8Unorm の描画先で、clear_mask が true ならまず 0
        // でクリアする（false は、呼び出し側が描画先をクリア済みのとき）。選んだメッシュが無い、
        // またはカメラが無いときは何もせず false（mask はクリアしない）。塗ったら true。
        bool RenderSelectionMask(const RenderScene& scene, std::span<const GpuModel> models,
                                 RenderHardwareInterface::Texture& mask, bool clear_mask = true);

        // scene のメッシュ（entity_index が 0 でないもの）を、エンティティの番号で id_target（R32_UINT）へ描く（ID
        // バッファ。FR-SV-04）。id_depth（id_target と同じ大きさ）の深度テストで、手前のものが残る。
        // 片面のマテリアルは裏面を描かない。id_target と id_depth のクリアは呼び出し側（IdBufferPass）。
        // カメラが無いときは何もせず false。
        bool RenderIds(const RenderScene& scene, std::span<const GpuModel> models,
                       RenderHardwareInterface::Texture& id_target, RenderHardwareInterface::Texture& id_depth);

      private:
        EditorMeshRenderer(RenderHardwareInterface::DescriptorHeap& heap,
                           RenderHardwareInterface::FrameResources& frames);

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        // 選択アウトラインのマスク用（両面、深度なし、Rgba8Unorm）。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> mask_pipeline;
        // ID バッファ用（深度あり、R32_UINT）。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> id_pipeline;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> id_double_sided_pipeline;
        // アップロードのリング全体の SRV の番号（リングの持ち物。ここでは返さない）。
        RenderHardwareInterface::DescriptorIndex ring_srv_index = 0;
    };
}
