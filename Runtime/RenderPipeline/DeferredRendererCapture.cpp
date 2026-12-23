#include "pch.h"

#include "RenderPipeline/DeferredRendererCapture.h"

#include <algorithm>
#include <array>

#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/ReflectionProbeCapture.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;
    }

    Result<void> DeferredRenderer::CaptureReflectionProbes(Rhi::CommandList& commands, const RenderScene& scene,
                                                           std::span<const GpuModel> models, MaterialCache& materials)
    {
        DeferredPassData& d = this->data;
        const std::array<float, 32> atmosphere = ComputeAtmosphereParams(scene);
        const std::span<const ReflectionProbeData> probes(
            scene.reflection_probes.data(), std::min<size_t>(scene.reflection_probes.size(), MAX_REFLECTION_PROBES));
        // 撮り直しが要らないときは、何も作らず何も積まない。
        if (!d.reflection_probes->BeginCapture(commands, probes, atmosphere))
        {
            return {};
        }
        constexpr uint32_t SIZE = EnvironmentSizes::CUBE;
        if (!this->capture)
        {
            auto state = std::make_unique<CaptureState>();
            // 1 回の撮影を 1 フレームとして測る。区画の数は FrameResources と同じ（GpuTimer.h）。
            auto pool = RenderGraph::TransientResourcePool::Create(*this->capture_device, this->heap);
            auto timer = RenderGraph::GpuTimer::Create(*this->capture_device, this->frame_count);
            const std::array<float, 4> clear = {0.0f, 0.0f, 0.0f, 1.0f};
            auto depth = Rhi::Texture::CreateDepthStencil(*this->capture_device, SIZE, SIZE);
            auto output =
                Rhi::Texture::CreateRenderTarget(*this->capture_device, SIZE, SIZE, this->output_format, clear);
            if (!pool || !timer || !depth || !output)
            {
                LogError("Reflection Probe のキャプチャのリソースを作れない");
                return std::unexpected(!pool    ? pool.error()
                                       : !timer ? timer.error()
                                       : !depth ? depth.error()
                                                : output.error());
            }
            state->pool = std::move(*pool);
            state->timer = std::move(*timer);
            state->depth = std::move(*depth);
            state->output = std::move(*output);
            // 作ったままの描画先は、使う前にクリアで中身を決める。
            commands.ClearRenderTarget(*state->output, {0.0f, 0.0f, 0.0f, 1.0f});
            this->capture = std::move(state);
        }
        CaptureState& state = *this->capture;
        // 面ごとの向きと上。Sh9.hlsli の CubeTexelDirection と同じ（面 0 から 5: +X -X +Y -Y +Z -Z）。
        struct Face
        {
            Float3 forward;
            Float3 up;
        };
        static constexpr Face FACES[6] = {{{1, 0, 0}, {0, 1, 0}},  {{-1, 0, 0}, {0, 1, 0}}, {{0, 1, 0}, {0, 0, -1}},
                                          {{0, -1, 0}, {0, 0, 1}}, {{0, 0, 1}, {0, 1, 0}},  {{0, 0, -1}, {0, 1, 0}}};
        // 撮影の Render は、捨てた数の読み戻しの枠（render_counter）を回すので、メインの Render のために戻す。
        const uint32_t saved_counter = this->render_counter;
        ReflectionProbeCapture* const capture_target = d.reflection_probes.get();
        const Rhi::RootSignature* const root = d.root.get();
        Rhi::DescriptorHeap* const heap_pointer = &this->heap;
        if (const auto begun = state.timer->BeginFrame(commands); !begun)
        {
            LogError("Reflection Probe の GPU タイマーを始められない");
            this->render_counter = saved_counter;
            return std::unexpected(begun.error());
        }
        for (uint32_t probe = 0; probe < probes.size(); ++probe)
        {
            const Float3 eye = probes[probe].capture_position;
            for (uint32_t face = 0; face < 6; ++face)
            {
                state.graph.Reset();
                // 撮影は変わったときだけなので、キューを分ける得が無い。全パスを Graphics に固定する。
                state.graph.SetAsyncComputeEnabled(false);
                const RenderGraph::TextureHandle output =
                    state.graph.ImportTexture("Probe Output", {.width = SIZE,
                                                               .height = SIZE,
                                                               .format = this->output_format,
                                                               .initial_state = Rhi::ResourceState::RenderTarget,
                                                               .final_state = Rhi::ResourceState::RenderTarget});
                state.graph.SetImportedTexture(output, *state.output);
                RenderView view;
                const Float3 target = {eye.x + FACES[face].forward.x, eye.y + FACES[face].forward.y,
                                       eye.z + FACES[face].forward.z};
                view.camera = Camera::LookAt(eye, target, FACES[face].up);
                view.camera->fov_y = 1.5707963f;
                view.width = SIZE;
                view.height = SIZE;
                view.depth = state.depth.get();
                // 撮る値は露出を掛けない輝度（使う側の Deferred Lighting がプリエクスポージャを掛ける）。
                // 面ごとの Post がメインのビューの露出のバッファを書くと、次の面とメインのフレームの係数が狂う。
                view.skip_exposure_and_post = true;
                this->Render(state.graph, scene, view, models, materials, output);
                const RenderGraph::TextureHandle scene_color = this->GetSceneColor();
                state.graph.AddPass(
                    "Probe Face Copy",
                    [scene_color](RenderGraph::RenderGraphBuilder& builder) {
                        builder.Read(scene_color, RenderGraph::Access::ComputeShaderRead);
                        builder.AllowPassCulling(false);
                    },
                    [=](RenderGraph::RenderGraphContext& context) {
                        context.GetCommandList().SetDescriptorHeaps(*heap_pointer);
                        capture_target->CopyFace(context.GetCommandList(), *root, probe, face,
                                                 context.GetSrvIndex(scene_color));
                    });
                state.graph.Compile();
                state.markers.ClearRecords();
                const auto executed = state.graph.Execute(*state.pool, commands, state.markers, *state.timer);
                if (!executed)
                {
                    LogError("Reflection Probe の面を描けない");
                    this->render_counter = saved_counter;
                    return std::unexpected(executed.error());
                }
            }
            commands.SetDescriptorHeaps(this->heap);
            state.timer->BeginPass(commands, "Probe Prefilter");
            capture_target->Prefilter(commands, *root, probe);
            state.timer->EndPass(commands);
        }
        state.timer->EndFrame(commands);
        this->render_counter = saved_counter;
        return {};
    }

    std::vector<RenderGraph::PassTiming> DeferredRenderer::CollectCaptureTimings()
    {
        std::vector<RenderGraph::PassTiming> sums;
        if (!this->capture || !this->capture->timer->CollectLatest())
        {
            return sums;
        }
        // 面ごとに同じ名前のパスが並ぶので、名前ごとに足す。
        for (const RenderGraph::PassTiming& timing : this->capture->timer->GetPassTimings())
        {
            const auto found = std::ranges::find(sums, timing.name, &RenderGraph::PassTiming::name);
            if (found == sums.end())
            {
                sums.push_back(timing);
            }
            else
            {
                found->milliseconds += timing.milliseconds;
            }
        }
        return sums;
    }
}
