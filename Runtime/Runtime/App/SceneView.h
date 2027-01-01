#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

#include "RenderPipeline/ViewRenderState.h"
#include "Asset/AssetRegistry.h"
#include "EditorLink/Picking.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "RenderPipeline/EditorMeshRenderer.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"
#include "RenderPipeline/EditorPasses/IdBufferPass.h"
#include "RenderPipeline/EditorPasses/PickReadback.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/Particles/ParticleMaterialCache.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/TemporalAA/TemporalHistory.h"
#include "RenderPipeline/TextureUploader.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/SceneAssetLoader.h"
#include "Runtime/UnusedAssetRelease.h"

namespace SDEngine::App
{
    // ECS のシーンを窓に描くための一式。RenderExtractSystem が作る RenderScene を、DeferredRenderer
    // が描く。 device、heap、frames より先に壊す（Run の中で、それらより後に宣言する）。
    struct SceneView
    {
        SceneView(SDEngine::RenderHardwareInterface::Device& device,
                  SDEngine::RenderHardwareInterface::DescriptorHeap& heap,
                  SDEngine::RenderHardwareInterface::FrameResources& frames,
                  const SDEngine::Asset::AssetRegistry& registry, std::filesystem::path project_root)
            : textures(device, heap, frames), uploader(device, heap, frames, textures), library(registry, project_root),
              asset_loader(registry, std::move(project_root), library, textures, uploader)
        {
        }

        SDEngine::RenderPipeline::TextureUploader textures;
        SDEngine::RenderPipeline::ModelUploader uploader;
        SDEngine::ModelLibrary library;
        // Deferred 描画。シーンの描画はこれ。材質の表は textures より先に壊す（宣言の逆順）。
        std::unique_ptr<SDEngine::RenderPipeline::MaterialCache> materials;
        // 粒用の材質の表。画像を materials から引くので、すぐ後ろに宣言して、先に壊す。
        std::unique_ptr<SDEngine::RenderPipeline::ParticleMaterialCache> particle_materials;
        // 裏で読むシーンのアセット。2 つの材質の表を指すので、そのあとに宣言して、先に壊す。
        SDEngine::SceneAssetLoader asset_loader;
        SDEngine::UnusedAssetRelease unused_assets;
        std::unique_ptr<SDEngine::RenderPipeline::DeferredRenderer> deferred;
        std::unique_ptr<SDEngine::RenderGraph::TransientResourcePool> graph_pool;
        // Game View のグラフの一時リソース。Scene View とパスの並びが違うので、プールを分ける
        // （1 つを共有すると、フレームごとに 2 回作り直す）。
        std::unique_ptr<SDEngine::RenderGraph::TransientResourcePool> game_graph_pool;
        SDEngine::RenderGraph::RenderGraph graph;
        SDEngine::RenderHardwareInterface::GpuMarkers graph_markers;
        // 選択マスク（アウトライン）と ID バッファ（クリック選択）は、まだ EditorMeshRenderer が描く。
        std::unique_ptr<SDEngine::RenderPipeline::EditorMeshRenderer> renderer;
        std::unique_ptr<SDEngine::RenderHardwareInterface::Texture> depth;
        // Game View の描画の状態。Game View の子ウィンドウができて、最初に描くときに作る。
        std::unique_ptr<SDEngine::RenderPipeline::ViewRenderState> game_view_state;
        // game_view_state を作ったときのバックバッファの形式。HDR Output で変わったら作り直す。
        SDEngine::RenderHardwareInterface::Format game_view_format{};
        std::unique_ptr<SDEngine::RenderHardwareInterface::Texture> game_depth;
        // TAA の履歴。main_history はヘッドレスとエディタのメインのビュー、game_history は Game View。
        // Scene View のカメラは Anti-aliasing が None なので、main_history に触れない。
        SDEngine::RenderPipeline::TemporalHistory main_history;
        SDEngine::RenderPipeline::TemporalHistory game_history;
        SDEngine::RenderGraph::RenderGraph game_graph;
        SDEngine::RenderHardwareInterface::GpuMarkers game_graph_markers;
        // エディタのビューに足す表示。エディタにつないでいるときだけ作る。作れなかったら、overlay_failed
        // を立てて 二度と作らない。textures、uploader より先に壊す。
        std::unique_ptr<SDEngine::RenderPipeline::EditorOverlay> overlay;
        bool overlay_failed = false;
        // Game View の Rendering Debugger のオーバーレイを出しているあいだだけ使う表示。ImGui のフォーカス
        // とナビゲーションを Scene View と分けるため、コンテキストを別に持つ。最初に出したときに作る。
        std::unique_ptr<SDEngine::RenderPipeline::EditorOverlay> game_overlay;
        bool game_overlay_failed = false;
        // クリック選択の ID バッファと読み戻し。最初の頼みで作る。作れなかったら、pick_failed を立てて
        // 二度と作らない。textures、uploader より先に壊す（宣言の逆順）。
        std::unique_ptr<SDEngine::RenderPipeline::IdBufferPass> id_pass;
        std::unique_ptr<SDEngine::RenderPipeline::PickReadback> pick_readback;
        bool pick_failed = false;
        // 深度の読み戻し（PickAt の depth）を頼んだときのカメラ。結果が戻るまで（1
        // フレーム遅れてよい）持つ。
        struct DepthPickEntry
        {
            uint64_t id = 0;
            SDEngine::EditorLink::DepthPickContext context;
        };
        std::vector<DepthPickEntry> depth_picks;
    };

    // クリック選択の GPU の仕事。PollPicking は、GPU が終えた読み戻しを Picking に返す（毎フレーム）。
    // RenderPicking は、頼みがあれば ID バッファを描いて 1 画素ずつ読み戻す（シーンを描いたあと、Editor Overlay
    // より前）。ui が nullptr なら、World Space の UI を選ばせない。
    void PollPicking(EditorLink::Picking& picking, SceneView& view);
    void CancelPendingPicks(EditorLink::Picking& picking);
    void RenderPicking(EditorLink::Picking& picking, SceneView& view, RenderHardwareInterface::Device& device,
                       RenderHardwareInterface::DescriptorHeap& heap, RenderHardwareInterface::FrameResources& frames,
                       const RenderPipeline::RenderScene& scene, uint64_t scene_id,
                       const RenderHardwareInterface::Texture& back_buffer, float pivot_distance, bool draw_icons,
                       const RenderPipeline::UiDrawList* ui);
} // namespace SDEngine::App
