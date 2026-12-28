#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>

#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/Passes/BlasUpdatePass.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
}

namespace SDEngine::RenderPipeline
{
    class MaterialCache;
    class RaytracingScene;
    class SkinningPass;
    class SurfaceCacheDebugViewPass;
    class SurfaceCacheResolver;
    class SurfaceCacheStatistics;
    class VolumeStack;
    struct DeferredPassData;
    struct PostProcessViewState;

    // DeferredRenderer の SCGI の状態と、SCGI のパスの登録。
    // 今の制限: ビューが複数あっても 1 組を共有するので、Temporal の履歴がビューの間で混ざる。
    // Scene View と Game View で SCGI を同時に使うようになったら、ViewRenderState に持たせる。
    class DeferredSurfaceCache
    {
      public:
        // 参照だけを覚える。GPU の資源は、最初に SCGI が有効になった AddUpdate で作る。
        // どの引数も、このオブジェクトより長く残す。
        DeferredSurfaceCache(RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
                             RenderHardwareInterface::FrameResources& frames, DeferredPassData& data,
                             const SkinningPass& skinning, RenderHardwareInterface::Format output_format);
        ~DeferredSurfaceCache();
        DeferredSurfaceCache(const DeferredSurfaceCache&) = delete;
        DeferredSurfaceCache& operator=(const DeferredSurfaceCache&) = delete;

        // Trace の版（RayQuery か SER）。キャッシュを作る前に呼ぶ。作ったあとの呼び出しは効かない。
        void SetTraceMode(SurfaceCacheTraceMode mode) noexcept;
        // SCGI のキャッシュの更新（シーンの更新、サンプルの収集、キャッシュの 4 パス）を足す。キャッシュの 4 パスは
        // compute のキューで動くので、結果を読む AddResolve とのあいだに graphics のパスを足すと、2 つの
        // キューの仕事が重なる。SCGI のオーバーライドが Enabled でないとき、DXR 1.1 が無いとき、作れなかったときは
        // 値なし（このときは AddResolve を呼ばない）。
        [[nodiscard]] std::optional<SurfaceCacheGraphResources> AddUpdate(
            RenderGraph::RenderGraph& graph, const RenderScene& scene, const RenderView& view,
            std::span<const GpuModel> models, MaterialCache& materials, const VolumeStack& stack);
        // AddUpdate の結果を読むパス（統計の読み戻しと Resolve 系）を足し、フル解像度の放射照度を返す。
        // resources は、同じフレームの AddUpdate が返したもの。足せなかったときは無効なハンドル。
        [[nodiscard]] RenderGraph::TextureHandle AddResolve(RenderGraph::RenderGraph& graph,
                                                            const SurfaceCacheGraphResources& resources,
                                                            const VolumeStack& stack);
        // GI パネルの確認表示（Cell Index などと、レイの表示）のパスを足す。キャッシュを作っていないときは足さない。
        void AddDebugPasses(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                            PostProcessViewState& post);
        // キャッシュと Resolve の履歴を捨てる。シーンを切り替えたときに呼ぶ。まだ作っていなければ何もしない。
        void DiscardHistory() noexcept;

      private:
        RenderHardwareInterface::Device& device;
        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        DeferredPassData& data;
        const SkinningPass& skinning;
        RenderHardwareInterface::Format output_format;
        SurfaceCacheTraceMode trace_mode = SurfaceCacheTraceMode::RayQuery;
        std::unique_ptr<RaytracingScene> raytracing;
        // スキニングしたメッシュの BLAS を、変形後の頂点に合わせる（ポーズが変わったフレームだけ登録される）。
        BlasUpdatePass blas_update;
        std::unique_ptr<SurfaceCache> cache;
        std::unique_ptr<SurfaceCacheResolver> resolver;
        // GI パネルの Hash Occupancy と、Cell Index などの表示。SCGI と同じときに作る。
        std::unique_ptr<SurfaceCacheStatistics> statistics;
        std::unique_ptr<SurfaceCacheDebugViewPass> debug_view;
        // SurfaceCacheSceneUpdate パスが実行時に読む入力（キャプチャの上限が 64B なので this から読む）。
        SurfaceCacheFrameInputs frame;
        uint32_t sample_count = 0;
        // 作るのに失敗したら、毎フレームの作り直しとログを止める。
        bool unavailable = false;
    };
}
