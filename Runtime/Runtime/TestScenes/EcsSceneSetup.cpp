#include "Runtime/TestScenes/EcsSceneRun.h"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <utility>

#include "Asset/RenderPipelineAssetLoader.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/RenderPipelineAsset.h"
#include "Scene/Animator.h"
#include "Scene/AnimatorSystem.h"
#include "Scene/UI/UiFonts.h"

namespace SDEngine::TestScenes
{
    void EcsSceneRun::UpdateScenePreload()
    {
        if (this->asset_loader && this->asset_loader->IsActive())
        {
            this->asset_loader->Update();
        }
        // 裏の読み込みが受け取りを終えたあと、モデルを載せる前に捨てる。裏の読み込みが動いていないフレームでも呼ぶ。
        if (this->library && this->uploader)
        {
            (void)this->unused_assets.Update(
                this->scene_manager, this->scene, this->extract,
                {.models = *this->library,
                 .uploader = *this->uploader,
                 .materials = this->material_cache.get(),
                 .particle_materials = this->particle_materials.get(),
                 .default_profile = this->volume_profile ? &*this->volume_profile : nullptr});
        }
    }

    Result<void> EcsSceneRun::CreateRenderer()
    {
        constexpr std::array<float, 4> CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};
        auto created_heap = Report(Rhi::DescriptorHeap::Create(this->device), "ディスクリプタヒープを作れない");
        if (!created_heap)
        {
            return std::unexpected(created_heap.error());
        }
        this->heap = std::move(*created_heap);
        Rhi::CreateDefaultSamplers(this->device, *this->heap);
        auto created_frames = Report(Rhi::FrameResources::Create(this->device), "フレームの資源を作れない");
        if (!created_frames)
        {
            return std::unexpected(created_frames.error());
        }
        this->frames = std::move(*created_frames);
        this->barrier_mode = this->request.barrier_mode;
        if (this->barrier_mode == Rhi::BarrierMode::Enhanced && !this->device.SupportsEnhancedBarriers())
        {
            LogWarning("この GPU は Enhanced Barriers を使えないので、従来のバリアで描く");
            this->barrier_mode = Rhi::BarrierMode::Legacy;
        }
        this->frames->GetCommandList().SetBarrierMode(this->barrier_mode);
        this->textures.emplace(this->device, *this->heap, *this->frames);
        this->uploader.emplace(this->device, *this->heap, *this->frames, *this->textures);
        // GPU に載せたモデルは uploader などより先に壊す（宣言をあとにする）。
        this->library.emplace(this->registry, this->project_root);
        this->extract.models = &*this->library;
        this->font_library.emplace(this->registry, this->project_root);
        this->extract.fonts = &*this->font_library;
        Scene::SetUiFonts(&*this->font_library);
        this->ui_content.emplace(this->registry, this->project_root, *this->font_library, this->extract.text_cache);
        Scene::SetUiContentProvider(&*this->ui_content);
        this->audio_clip_library.emplace(this->registry, this->project_root);
        Scene::SetAudioClipProvider(&*this->audio_clip_library);
        this->audio_mixer_library.emplace(this->registry, this->project_root);
        Scene::SetAudioMixerProvider(&*this->audio_mixer_library);
        this->animation_library.emplace(this->registry, this->project_root);
        Scene::SetAnimationProvider(&*this->animation_library);
        this->physics_materials.emplace(this->registry, this->project_root);
        this->physics_meshes.emplace(this->registry, this->project_root);
        // library は physics_meshes より前に宣言してあり、あとに壊れる。
        this->physics_meshes->SetModels(&*this->library);
        // Deferred 描画。出力は、仮の出力のパスが sRGB にして Rgba8Unorm へ書く。
        auto created_deferred = Report(
            RenderPipeline::DeferredRenderer::Create(this->device, *this->heap, *this->frames, Rhi::Format::Rgba8Unorm),
            "Deferred 描画を作れない");
        if (!created_deferred)
        {
            return std::unexpected(created_deferred.error());
        }
        this->deferred = std::move(*created_deferred);
        this->deferred->SetSurfaceCacheTraceMode(this->request.surface_cache_trace);
        // volume_manager に敷いた Default Profile を、renderer の Volume のブレンドにも渡す。
        this->deferred->SetDefaultVolumeProfileProvider(
            [profile = &this->volume_profile]() -> const RenderPipeline::VolumeProfile* {
                return *profile ? &**profile : nullptr;
            });
        // --render-pipeline-asset、無ければ --project-dir のときだけ、ふつうのシーンの読み込みと同じく
        // <根>/Assets/Settings から選ぶ。
        const std::optional<std::filesystem::path> pipeline_asset_file =
            this->request.render_pipeline_asset
                ? std::optional<std::filesystem::path>(this->request.render_pipeline_asset->is_absolute()
                                                           ? *this->request.render_pipeline_asset
                                                           : this->repo_root / *this->request.render_pipeline_asset)
                : (this->request.project_dir
                       ? Asset::SelectRenderPipelineAssetFile(*this->request.project_dir / "Assets" / "Settings")
                       : std::nullopt);
        if (pipeline_asset_file)
        {
            // 影の設定と拡散項だけを当てる（PCSS と Burley の画像）。
            const std::filesystem::path& asset_path = *pipeline_asset_file;
            auto loaded = Asset::LoadRenderPipelineAssetFile(asset_path);
            if (!loaded)
            {
                LogError(std::format("Render Pipeline Asset を読めない: {} {}", asset_path.generic_string(),
                                     loaded.error().message));
                return std::unexpected(E_INVALIDARG);
            }
            RenderPipeline::RenderPipelineAsset pipeline_asset;
            pipeline_asset.SetDesc(std::move(*loaded));
            if (!Report(this->deferred->SetShadowSettings(this->device, pipeline_asset.GetShadowSettings()),
                        "影の設定を当てられない") ||
                !Report(this->deferred->SetDiffuseModel(this->device, pipeline_asset.GetDiffuseModel()),
                        "拡散項を当てられない"))
            {
                return std::unexpected(E_FAIL);
            }
        }
        auto created_material_cache =
            Report(RenderPipeline::MaterialCache::Create(*this->textures, this->registry, this->project_root),
                   "マテリアルの表を作れない");
        if (!created_material_cache)
        {
            return std::unexpected(created_material_cache.error());
        }
        this->material_cache = std::move(*created_material_cache);
        this->particle_materials = std::make_unique<RenderPipeline::ParticleMaterialCache>(
            *this->material_cache, this->registry, this->project_root);
        this->asset_loader.emplace(this->registry, this->project_root, *this->library, *this->textures,
                                   *this->uploader);
        this->asset_loader->SetMaterials(this->material_cache.get(), this->particle_materials.get());
        this->asset_loader->SetUiContent(&*this->ui_content);
        this->asset_loader->SetPhysicsMeshes(&*this->physics_meshes);
        this->scene_manager.SetAssetPreloader(&*this->asset_loader);
        // エディタ用の表示の選択マスクと ID バッファは、EditorMeshRenderer が描く（Editor Overlay のときだけ）。
        if (this->request.editor_overlay || this->options.always_editor_overlay)
        {
            auto simple = Report(RenderPipeline::EditorMeshRenderer::Create(this->device, *this->heap, *this->frames),
                                 "エディタ用メッシュ描画を作れない");
            if (!simple)
            {
                return std::unexpected(simple.error());
            }
            this->renderer = std::move(*simple);
        }
        // エディタ用の表示（Editor Overlay と ImGui）。Stats は描かない（値が毎回変わり、画像で比べられない）。
        if (this->overlay_enabled)
        {
            auto created = Report(RenderPipeline::EditorOverlay::Create(this->device, *this->heap, *this->frames,
                                                                        *this->textures, Rhi::Format::Rgba8Unorm),
                                  "エディタ用の表示を作れない");
            if (!created)
            {
                return std::unexpected(created.error());
            }
            this->overlay = std::move(*created);
        }
        auto created_target = Report(Rhi::Texture::CreateRenderTarget(this->device, this->width, this->height,
                                                                      Rhi::Format::Rgba8Unorm, CLEAR_COLOR),
                                     "描画先のテクスチャを作れない");
        if (!created_target)
        {
            return std::unexpected(created_target.error());
        }
        this->target = std::move(*created_target);
        auto created_depth =
            Report(Rhi::Texture::CreateDepthStencil(this->device, this->internal_size.x, this->internal_size.y),
                   "深度を作れない");
        if (!created_depth)
        {
            return std::unexpected(created_depth.error());
        }
        this->depth = std::move(*created_depth);
        return {};
    }

    Result<void> EcsSceneRun::CreateReadbacks()
    {
        auto created_readback =
            Report(Rhi::ReadbackBuffer::Create(this->device, *this->target), "読み戻しのバッファを作れない");
        if (!created_readback)
        {
            return std::unexpected(created_readback.error());
        }
        this->readback = std::move(*created_readback);
        auto created_pool =
            Report(RenderGraph::TransientResourcePool::Create(this->device, *this->heap), "プールを作れない");
        if (!created_pool)
        {
            return std::unexpected(created_pool.error());
        }
        this->pool = std::move(*created_pool);
        auto created_timer = Report(RenderGraph::GpuTimer::Create(this->device, this->frames->GetFrameCount()),
                                    "GPU のタイマを作れない");
        if (!created_timer)
        {
            return std::unexpected(created_timer.error());
        }
        this->timer = std::move(*created_timer);
        if (this->request.pass_timings != nullptr)
        {
            // 捨てたあとの残りをすべて平均する。残りが無い呼び出しでも窓を 0 にしない。
            this->averager.emplace(
                std::max<uint32_t>(1, RenderGraph::GetAveragedFrameCount(this->request.frame_count,
                                                                         this->request.pass_timings->discard_frames)));
        }
        if (this->request.indirect_diffuse_frames > 0)
        {
            this->deferred->SetLightingMode(RenderPipeline::DeferredLightingMode::IndirectDiffuseOnly);
        }

        this->graph.SetBarrierMode(this->barrier_mode);
        this->graph.SetAsyncComputeEnabled(this->request.async_compute);
        if (this->barrier_mode == Rhi::BarrierMode::Enhanced)
        {
            // 従来の API で作った出力先の、Enhanced への移し替え（1 回だけ）は、計測するフレームの外で、
            // 別の記録として出して待つ。フレームの中で出したバリアは全部数える。
            auto prepared = this->frames->BeginFrame();
            if (prepared)
            {
                this->frames->GetCommandList().PrepareForEnhancedBarriers(*this->target);
                prepared = this->frames->EndFrame();
            }
            if (prepared)
            {
                prepared = this->frames->WaitIdle();
            }
            if (!prepared)
            {
                LogError(std::format("出力先の Enhanced への移し替えができない: 0x{:08X}",
                                     static_cast<uint32_t>(prepared.error())));
                return std::unexpected(prepared.error());
            }
        }
        if (this->request.capture_motion_vectors)
        {
            auto created =
                Report(Rhi::ReadbackBuffer::Create(this->device, this->width, this->height, Rhi::Format::Rg16Float),
                       "モーションベクトルの読み戻しのバッファを作れない");
            if (!created)
            {
                return std::unexpected(created.error());
            }
            this->motion_readback = std::move(*created);
        }
        // --report-exposure: 最後のフレームの Scene Color と露出のバッファを読み戻す。
        if (this->request.exposure_report || this->request.indirect_diffuse_frames > 0)
        {
            auto color =
                Report(Rhi::ReadbackBuffer::Create(this->device, this->width, this->height, Rhi::Format::Rgba16Float),
                       "Scene Color の読み戻しのバッファを作れない");
            if (!color)
            {
                return std::unexpected(color.error());
            }
            this->exposure_color_readback = std::move(*color);
            auto state =
                Report(Rhi::ReadbackBuffer::CreateForBuffer(this->device, RenderPipeline::EXPOSURE_BUFFER_SIZE),
                       "露出のバッファの読み戻しのバッファを作れない");
            if (!state)
            {
                return std::unexpected(state.error());
            }
            this->exposure_state_readback = std::move(*state);
        }
        return {};
    }
}
