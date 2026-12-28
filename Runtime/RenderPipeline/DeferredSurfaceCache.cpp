#include "pch.h"

#include "RenderPipeline/DeferredSurfaceCache.h"

#include <filesystem>

#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/RaytracingSupport.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/DeferredPipelines.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/Passes/SurfaceCacheDebugViewPass.h"
#include "RenderPipeline/RaytracingScene.h"
#include "RenderPipeline/Skinning/SkinningPass.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheDebugPanel.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheResolver.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheSettings.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheStatistics.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // GatherSamples と Resolve は、同じフレームの入力を読む。
        SurfaceCacheResolveInputs MakeSurfaceCacheResolveInputs(const DeferredPassData& d)
        {
            return {.depth = d.targets.depth,
                    .normal = d.targets.gbuffer[2],
                    .motion = d.targets.motion_vectors,
                    .ring_index = d.ring_index,
                    .frame_offset = d.frame_offset,
                    .width = d.width,
                    .height = d.height};
        }
    }

    DeferredSurfaceCache::DeferredSurfaceCache(Rhi::Device& device_, Rhi::DescriptorHeap& heap_,
                                               Rhi::FrameResources& frames_, DeferredPassData& data_,
                                               const SkinningPass& skinning_, Rhi::Format output_format_)
        : device(device_), heap(heap_), frames(frames_), data(data_), skinning(skinning_), output_format(output_format_)
    {
    }

    DeferredSurfaceCache::~DeferredSurfaceCache() = default;

    void DeferredSurfaceCache::SetTraceMode(SurfaceCacheTraceMode mode) noexcept
    {
        this->trace_mode = mode;
    }

    std::optional<SurfaceCacheGraphResources> DeferredSurfaceCache::AddUpdate(
        RenderGraph::RenderGraph& graph, const RenderScene& scene, const RenderView& view,
        std::span<const GpuModel> models, MaterialCache& materials, const VolumeStack& stack)
    {
        // スタックの override_state は、どれかの Profile がこのパラメータを上書きしたときだけ true（AerialPerspective
        // と同じ）。
        const auto& state = stack.Get<SurfaceCacheGlobalIllumination>().state;
        if (this->unavailable || view.skip_render_features || !state.override_state ||
            state.value != SurfaceCacheState::Enabled || !Rhi::SupportsRayQuery(this->device))
        {
            return {};
        }
        DeferredPassData& d = this->data;
        // GatherSamples は半解像度の画素ごとに 1 つのサンプルを書く。
        const uint32_t needed_samples = ((d.width + 1) / 2) * ((d.height + 1) / 2);
        const SurfaceCacheSettings settings = ResolveSurfaceCacheSettings(stack.Get<SurfaceCacheGlobalIllumination>());
        if (this->cache != nullptr &&
            (this->cache->GetSampleCapacity() < needed_samples || this->cache->GetPatchCapacity() != settings.capacity))
        {
            // 今の制限: 画面が大きくなったら GPU の完了を待ってキャッシュを作り直し、パッチを捨てる。
            // ウィンドウの大きさを変えるたびに止まるのが目立ったら、容量に余裕を持たせて作る。
            // パッチの表の容量（Quality）が変わったときも作り直す。
            if (!Report(this->frames.WaitIdle(), "SCGI を作り直す前に GPU を待てない"))
            {
                return {};
            }
            this->cache.reset();
        }
        if (this->raytracing == nullptr || this->cache == nullptr || this->resolver == nullptr)
        {
            // 1 つでも作れなければ、SCGI を止める（間接拡散は環境光に戻る）。
            this->unavailable = true;
            const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
            if (!directory)
            {
                return {};
            }
            const std::filesystem::path shader_directory = *directory / "SurfaceCache";
            Rhi::ShaderCompiler compiler;
            constexpr uint32_t MAX_INSTANCES = 1024;
            constexpr uint32_t ROW_CAPACITY = 1024;
            constexpr uint32_t LIGHT_CAPACITY = 256;
            if (this->raytracing == nullptr)
            {
                auto created = Report(
                    RaytracingScene::Create(this->device, this->heap, this->frames.GetFrameCount(), MAX_INSTANCES),
                    "SCGI のレイトレーシングのシーンを作れない");
                if (!created)
                {
                    return {};
                }
                this->raytracing = std::move(*created);
            }
            if (this->cache == nullptr)
            {
                auto created = Report(SurfaceCache::Create(this->device, this->heap, *d.root, compiler,
                                                           shader_directory, needed_samples, ROW_CAPACITY,
                                                           LIGHT_CAPACITY, settings.capacity, this->trace_mode),
                                      "SCGI のキャッシュを作れない");
                if (!created)
                {
                    return {};
                }
                this->cache = std::move(*created);
            }
            if (this->resolver == nullptr)
            {
                auto created =
                    Report(SurfaceCacheResolver::Create(this->device, this->heap, *d.root, compiler, shader_directory),
                           "SCGI の Resolve を作れない");
                if (!created)
                {
                    return {};
                }
                this->resolver = std::move(*created);
            }
            if (this->statistics == nullptr)
            {
                auto created = Report(SurfaceCacheStatistics::Create(this->device, this->frames.GetFrameCount()),
                                      "SCGI の統計の読み戻しを作れない");
                if (!created)
                {
                    return {};
                }
                this->statistics = std::move(*created);
            }
            if (this->debug_view == nullptr)
            {
                auto created = Report(SurfaceCacheDebugViewPass::Create(this->device, *d.root, compiler,
                                                                        shader_directory, this->output_format),
                                      "SCGI のデバッグ表示を作れない");
                if (!created)
                {
                    return {};
                }
                this->debug_view = std::move(*created);
            }
            this->unavailable = false;
        }

        this->frame = SurfaceCacheFrameInputs{.scene = &scene,
                                              .raytracing = this->raytracing.get(),
                                              .raytracing_slot = d.cluster_slot,
                                              .models = models,
                                              .materials = &materials,
                                              .camera_position = view.camera ? view.camera->position : Float3{},
                                              .size = settings.size,
                                              .ray_count = settings.sample_count,
                                              .temporal_smoothing = settings.temporal_smoothing,
                                              .distance_fallback = settings.distance_fallback,
                                              .warmup_multiplier = settings.warmup_multiplier,
                                              .patch_budget = settings.patch_budget};
        // キャッシュを作り直すと空の表も初めに戻るので、変わったときだけでなく毎フレーム渡す。強さは、SCGI が
        // 置き換える SH9 の拡散と同じ Environment Intensity。
        this->cache->SetSkyIrradiance(static_cast<uint32_t>(d.atmosphere_luts->GetSh9().GetUavIndex()),
                                      scene.environment_intensity);
        this->sample_count = needed_samples;
        // GI パネル（と Lighting ウィンドウ）の Reset Cache。Resolve の履歴の有無はグラフを組むときに
        // 読むので、パスを足す前に受け取り、このフレームの Allocate と Resolve から捨てた状態にする。
        ConsumeSurfaceCacheReset(*this->cache, this->resolver.get());
        // TLAS の構築（下の Update）の前に、スキニングした BLAS を今のポーズにする。
        const RenderGraph::BufferHandle acceleration_structures = this->raytracing->ImportAccelerationStructures(graph);
        SurfaceCacheGraphResources resources = this->cache->ImportResources(graph, acceleration_structures);
        // Environment のパスを先に足していないグラフでは無効のままで、読みは宣言されない。
        resources.environment_sh9 = d.graph_inputs.atmosphere_luts[LightingGraphInputs::ENVIRONMENT_SH9];
        this->blas_update.AddPass(graph, *this->raytracing, scene, models, &materials, this->skinning,
                                  acceleration_structures);
        graph.AddPass(
            "SurfaceCacheSceneUpdate",
            [acceleration_structures](RenderGraph::RenderGraphBuilder& builder) {
                builder.AllowPassCulling(false);
                // Prepare が書く表は Upload ヒープで、CPU が記録のときに書き終えるので宣言しない。
                builder.Write(acceleration_structures, RenderGraph::Access::AccelerationStructureWrite);
            },
            [this](RenderGraph::RenderGraphContext& context) {
                const SurfaceCacheFrameInputs& inputs = this->frame;
                Rhi::CommandList& commands = context.GetCommandList();
                if (!Report(inputs.raytracing->Update(commands, *inputs.scene, inputs.models, inputs.materials,
                                                      inputs.raytracing_slot),
                            "SCGI のレイトレーシングのシーンを更新できない"))
                {
                    return;
                }
                this->cache->UseGpuSamples(this->sample_count);
                this->cache->Prepare(inputs);
            });
        this->resolver->AddGatherPass(graph, *this->cache, resources, MakeSurfaceCacheResolveInputs(d));
        this->cache->AddPasses(graph, resources);
        return resources;
    }

    RenderGraph::TextureHandle DeferredSurfaceCache::AddResolve(RenderGraph::RenderGraph& graph,
                                                                const SurfaceCacheGraphResources& resources,
                                                                const VolumeStack& stack)
    {
        const SurfaceCacheSettings settings = ResolveSurfaceCacheSettings(stack.Get<SurfaceCacheGlobalIllumination>());
        graph.AddPass(
            "SurfaceCacheStatistics",
            [counters = resources.counters](RenderGraph::RenderGraphBuilder& builder) {
                builder.AllowPassCulling(false);
                builder.Read(counters, RenderGraph::Access::CopySource);
            },
            [this](RenderGraph::RenderGraphContext& context) {
                // 前に積んだ写しを読んでからパネルへ渡し、今のフレームのカウンタを次のスロットへ写す。
                if (Report(this->statistics->Update(), "SCGI の統計を読み戻せない"))
                {
                    PushSurfaceCacheDebugStatistics(this->statistics->GetUsedPatches(),
                                                    this->statistics->GetPatchCapacity());
                }
                this->statistics->RecordFromCopySource(context.GetCommandList(), *this->cache);
            });
        const auto irradiance =
            Report(this->resolver->AddPasses(graph, *this->cache, resources, MakeSurfaceCacheResolveInputs(this->data),
                                             SurfaceCacheResolveSettings{.intensity = settings.intensity}),
                   "SCGI の Resolve のパスを足せない");
        return irradiance ? *irradiance : RenderGraph::TextureHandle{};
    }

    void DeferredSurfaceCache::AddDebugPasses(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output,
                                              PostProcessViewState& post)
    {
        if (this->debug_view == nullptr || this->cache == nullptr || this->unavailable)
        {
            return;
        }
        // GI パネルの Cell Index などは、露出とトーンマップを通さずに出力を上書きする（Off と GI Only
        // は積まない）。
        const SurfaceCacheDebugSettings& gi = GetSurfaceCacheDebugSettings();
        this->debug_view->AddPass(graph, output, this->data, post, *this->cache, gi.view);
        this->debug_view->AddRayPass(graph, output, this->data, post, *this->cache, gi);
    }

    void DeferredSurfaceCache::DiscardHistory() noexcept
    {
        if (this->cache != nullptr)
        {
            this->cache->ResetCache();
            this->cache->RestartFrameIndex();
        }
        if (this->resolver != nullptr)
        {
            this->resolver->InvalidateHistory();
        }
    }
}
