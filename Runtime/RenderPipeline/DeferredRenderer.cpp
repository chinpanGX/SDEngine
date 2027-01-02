#include "pch.h"

#include "RenderPipeline/DeferredRenderer.h"

#include "RenderPipeline/UI/UiRenderer.h"
#include "RenderPipeline/Particles/ParticleRenderer.h"

#include <algorithm>

#include "Core/Assert.h"
#include "Core/AutoRegistry.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/AerialPerspectiveLut.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/DeferredPipelines.h"
#include "RenderPipeline/DeferredRendererCapture.h"
#include "RenderPipeline/DeferredSurfaceCache.h"
#include "RenderPipeline/Passes/ClusteredLightCullingPass.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"
#include "RenderPipeline/PostProcess/PostProcessPass.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/ReflectionProbeCapture.h"
#include "RenderPipeline/RenderFeature.h"
#include "RenderPipeline/Skinning/SkinningPass.h"
#include "RenderPipeline/ViewRenderState.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine
{
    template class SDENGINE_API AutoRegistry<RenderPipeline::RenderFeatureEntry>;
}

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;
    }

    Result<void> DeferredRenderer::SetDiffuseModel(Rhi::Device& device, DiffuseModel model)
    {
        if (model == this->diffuse_model)
        {
            return {};
        }
        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        // 使っている PSO を差し替えるので、GPU の完了を待つ。
        if (const auto idle = this->frames.WaitIdle(); !idle)
        {
            return std::unexpected(idle.error());
        }
        Rhi::ShaderCompiler compiler;
        // どちらかが失敗したら、粒もメッシュも前の PSO のままにする。
        auto particles = ParticleRenderer::CreateLitPipelines(device, *this->data.root, compiler, *directory, model);
        if (!particles)
        {
            return std::unexpected(particles.error());
        }
        if (const auto created = CreateLitPipelines(device, this->data, compiler, *directory, model); !created)
        {
            return created;
        }
        this->particle_renderer->SetLitPipelines(std::move(*particles));
        this->diffuse_model = model;
        return {};
    }

    DeferredRenderer::DeferredRenderer(Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_)
        : heap(heap_), frames(frames_)
    {
        this->data.heap = &heap_;
    }

    Result<void> DeferredRenderer::SetShadowSettings(Rhi::Device& device, const ShadowSettings& shadow_settings)
    {
        DeferredPassData& d = this->data;
        const bool recreate = shadow_settings.resolution != d.shadow_settings.resolution ||
                              shadow_settings.cascade_count != d.shadow_settings.cascade_count;
        if (recreate)
        {
            if (const auto idle = this->frames.WaitIdle(); !idle)
            {
                return std::unexpected(idle.error());
            }
            auto cascade_map =
                Report(Rhi::Texture::CreateShadowMap(device, shadow_settings.resolution, shadow_settings.resolution,
                                                     shadow_settings.cascade_count),
                       "カスケードの影のテクスチャを作れない");
            if (!cascade_map)
            {
                return std::unexpected(cascade_map.error());
            }
            if (!Report((*cascade_map)->CreateSrv(this->heap), "カスケードの影の SRV を作れない"))
            {
                return std::unexpected(E_FAIL);
            }
            // GPU は待ったあとなので、古い番号はすぐ返せる。
            this->heap.FreeResourceIndex(d.cascade_shadow_map->GetSrvIndex(), 0);
            d.cascade_shadow_map = std::move(*cascade_map);
        }
        d.shadow_settings = shadow_settings;
        return {};
    }

    Result<std::unique_ptr<DeferredRenderer>> DeferredRenderer::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                                       Rhi::FrameResources& frames,
                                                                       Rhi::Format output_format,
                                                                       const ShadowSettings& shadow_settings)
    {
        // shortcut: HDR の形式では、Final のほかに出力へ書くパス（デバッグ表示、ワイヤーフレーム）は符号化しない,
        // HDR の出力でそれらを正しい明るさで出すときに、PQ と scRGB の符号化を足す。
        Check(output_format == Rhi::Format::Rgba8Unorm || output_format == Rhi::Format::Rgba8UnormSrgb ||
                  output_format == Rhi::Format::Rgb10A2Unorm || output_format == Rhi::Format::Rgba16Float,
              "出力は Rgba8Unorm、Rgba8UnormSrgb、Rgb10A2Unorm、Rgba16Float だけ");
        std::unique_ptr<DeferredRenderer> renderer(new DeferredRenderer(heap, frames));
        renderer->capture_device = &device;
        renderer->output_format = output_format;
        DeferredPassData& data = renderer->data;
        data.encode_srgb = output_format == Rhi::Format::Rgba8Unorm;
        data.shadow_settings = shadow_settings;

        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        auto root = Report(Rhi::RootSignature::Create(device), "ルートシグネチャを作れない");
        if (!root)
        {
            return std::unexpected(root.error());
        }
        data.root = std::move(*root);

        // SRV と UAV の番号は作る順番で決まるので、下の呼び出しの順番を変えない。
        if (const auto created = CreateGeometryPipelines(device, data, compiler, *directory); !created)
        {
            return std::unexpected(created.error());
        }
        if (const auto created = CreateShadowResources(device, heap, data, compiler, *directory); !created)
        {
            return std::unexpected(created.error());
        }
        // Deferred Lighting と Transparent は、拡散項を変えたときに作り直すので、SetDiffuseModel と同じ関数で作る。
        if (const auto lit = CreateLitPipelines(device, data, compiler, *directory, renderer->diffuse_model); !lit)
        {
            return std::unexpected(lit.error());
        }

        auto post_state =
            Report(PostProcessViewState::Create(device, heap, *data.root, compiler, *directory, output_format),
                   "PostProcess の準備ができない");
        if (!post_state)
        {
            return std::unexpected(post_state.error());
        }
        renderer->post_state = std::move(*post_state);
        renderer->post_state->output_encoding = GetOutputEncoding(output_format);
        // Volume が渡されないときの既定: 従来の見た目を保つ PBR Neutral。
        renderer->default_volume = std::make_unique<VolumeStack>();
        static_cast<Tonemapping&>(
            renderer->default_volume->GetComponent(VolumeComponentRegistry::Get().FindRequired(typeid(Tonemapping))))
            .mode.value = TonemappingMode::PbrNeutral;
        if (const auto created = CreateAtmosphereResources(device, heap, data, compiler, *directory); !created)
        {
            return std::unexpected(created.error());
        }
        if (const auto created = CreateScreenSpacePipelines(device, data, compiler, *directory); !created)
        {
            return std::unexpected(created.error());
        }
        auto probes = Report(ReflectionProbeCapture::Create(device, heap, *data.root, compiler, *directory),
                             "Reflection Probe のキャプチャを作れない");
        if (!probes)
        {
            return std::unexpected(probes.error());
        }
        data.reflection_probes = std::move(*probes);
        auto atmosphere_buffer = Report(
            Rhi::Buffer::Create(
                device, {.size_bytes = sizeof(data.atmosphere_params), .heap = Rhi::BufferHeap::Upload, .stride = 16}),
            "大気のパラメータのバッファを作れない");
        if (!atmosphere_buffer || !Report((*atmosphere_buffer)->CreateSrv(heap), "大気のパラメータの SRV を作れない"))
        {
            return std::unexpected(E_FAIL);
        }
        data.atmosphere_buffer = std::move(*atmosphere_buffer);

        auto culler = Report(ClusteredLightCuller::Create(device, heap, *data.root, frames.GetFrameCount()),
                             "Clustered Light Culling の準備ができない");
        if (!culler)
        {
            return std::unexpected(culler.error());
        }
        data.cluster_culler = std::move(*culler);
        auto skinning = Report(SkinningPass::Create(device, heap, frames, *data.root), "スキニングの準備ができない");
        if (!skinning)
        {
            return std::unexpected(skinning.error());
        }
        renderer->skinning = std::move(*skinning);
        renderer->frame_count = frames.GetFrameCount();
        renderer->surface_cache =
            std::make_unique<DeferredSurfaceCache>(device, heap, frames, data, *renderer->skinning, output_format);
        if (const auto created = CreateDebugPipelines(device, data, compiler, *directory, output_format); !created)
        {
            return std::unexpected(created.error());
        }

        const auto ring_srv = Report(frames.GetUploadRing().GetOrCreateSrv(heap), "リングの SRV を作れない");
        if (!ring_srv)
        {
            return std::unexpected(ring_srv.error());
        }
        data.ring_index = *ring_srv;
        auto ui_renderer =
            Report(UiRenderer::Create(device, heap, frames, *data.root, compiler, *directory), "UI の準備ができない");
        if (!ui_renderer)
        {
            return std::unexpected(ui_renderer.error());
        }
        renderer->ui_renderer = std::move(*ui_renderer);
        data.ui_renderer = renderer->ui_renderer.get();
        auto particle_renderer = Report(
            ParticleRenderer::Create(device, heap, frames, *data.root, compiler, *directory, renderer->diffuse_model),
            "粒の描画の準備ができない");
        if (!particle_renderer)
        {
            return std::unexpected(particle_renderer.error());
        }
        renderer->particle_renderer = std::move(*particle_renderer);
        data.particle_renderer = renderer->particle_renderer.get();
        return renderer;
    }

    DeferredRenderer::~DeferredRenderer() = default;

    Result<std::unique_ptr<ViewRenderState>> DeferredRenderer::CreateViewRenderState(Rhi::Format view_output_format)
    {
        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        auto post = Report(PostProcessViewState::Create(*this->capture_device, this->heap, *this->data.root, compiler,
                                                        *directory, view_output_format),
                           "PostProcess の準備ができない");
        if (!post)
        {
            return std::unexpected(post.error());
        }
        (*post)->output_encoding = GetOutputEncoding(view_output_format);
        return std::make_unique<ViewRenderState>(std::move(*post));
    }

    LightingStats DeferredRenderer::CollectLightingStats()
    {
        if (this->render_counter == 0)
        {
            return {};
        }
        this->data.cluster_culler->CollectSlot((this->render_counter - 1) % this->frame_count);
        return this->data.cluster_culler->GetStats();
    }

    RenderHardwareInterface::Buffer& DeferredRenderer::GetReflectionProbeCube() noexcept
    {
        return this->data.reflection_probes->GetCube();
    }

    RenderHardwareInterface::Buffer& DeferredRenderer::GetAerialPerspectiveLut() noexcept
    {
        return this->data.aerial_perspective_lut->GetLut();
    }

    RenderGraph::TextureHandle DeferredRenderer::GetSceneColor() const noexcept
    {
        return this->data.scene_color;
    }

    RenderGraph::TextureHandle DeferredRenderer::GetFinalInput() const noexcept
    {
        return this->active_post != nullptr ? this->active_post->final_input : RenderGraph::TextureHandle{};
    }

    const GBufferTargets& DeferredRenderer::GetGBufferTargets() const noexcept
    {
        return this->data.targets;
    }

    ExposureState* DeferredRenderer::GetExposureState() const noexcept
    {
        return this->post_state != nullptr ? this->post_state->exposure_state.get() : nullptr;
    }

    void DeferredRenderer::DiscardHistory(ViewRenderState* view_state)
    {
        if (this->post_state != nullptr)
        {
            this->post_state->exposure_state->RequestReset();
        }
        if (view_state != nullptr && view_state->post_state != nullptr)
        {
            view_state->post_state->exposure_state->RequestReset();
        }
        this->surface_cache->DiscardHistory();
        if (this->data.reflection_probes != nullptr)
        {
            this->data.reflection_probes->Invalidate();
        }
        // 次のフレームで、大気の LUT と環境キューブの全面を作り直す。
        this->data.sun_state = {};
        this->data.atmosphere_valid = false;
        this->data.cube_built = false;
        this->skinning->DiscardHistory();
    }

    RenderGraph::TextureHandle DeferredRenderer::GetDebugView() const noexcept
    {
        return this->data.debug_view;
    }

    RenderGraph::TextureHandle DeferredRenderer::GetAmbientOcclusion() const noexcept
    {
        return this->data.ambient_occlusion;
    }

    RenderGraph::TextureHandle DeferredRenderer::GetScreenSpaceReflection() const noexcept
    {
        return this->data.screen_space_reflection;
    }

    void DeferredRenderer::SetToonScreenSpaceReceive(bool receive_ssao, bool receive_ssr) noexcept
    {
        this->data.toon_receive_ssao = receive_ssao;
        this->data.toon_receive_ssr = receive_ssr;
    }

    void DeferredRenderer::SetRendererFeatures(std::span<const Asset::RendererFeatureDesc> features)
    {
        this->disabled_render_features.clear();
        for (const Asset::RendererFeatureDesc& feature : features)
        {
            if (!feature.enabled)
            {
                this->disabled_render_features.push_back(feature.name);
            }
        }
    }

    bool DeferredRenderer::IsRenderFeatureDisabled(std::string_view name) const noexcept
    {
        return std::ranges::find(this->disabled_render_features, name) != this->disabled_render_features.end();
    }

    void DeferredRenderer::SetLightingMode(DeferredLightingMode mode) noexcept
    {
        this->lighting_mode = mode;
    }

    void DeferredRenderer::SetSurfaceCacheTraceMode(SurfaceCacheTraceMode mode) noexcept
    {
        this->surface_cache->SetTraceMode(mode);
    }

    void DeferredRenderer::SetDefaultVolumeProfileProvider(std::function<const VolumeProfile*()> provider)
    {
        this->default_profile_provider = std::move(provider);
    }
}
