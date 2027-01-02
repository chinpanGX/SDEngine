#include "pch.h"

#include "RenderPipeline/DeferredRenderer.h"

#include <optional>

#include "Core/Assert.h"
#include "Core/AutoRegistry.h"
#include "Core/PhysicalCamera.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/DeferredSurfaceCache.h"
#include "RenderPipeline/Exposure.h"
#include "RenderPipeline/Particles/ParticleRenderer.h"
#include "RenderPipeline/Passes/AerialPerspectivePass.h"
#include "RenderPipeline/Passes/ClusteredLightCullingPass.h"
#include "RenderPipeline/Passes/DebugViewPass.h"
#include "RenderPipeline/Passes/DeferredLightingPass.h"
#include "RenderPipeline/Passes/DepthPrepass.h"
#include "RenderPipeline/Passes/GBufferPass.h"
#include "RenderPipeline/Passes/ParticleDepthPass.h"
#include "RenderPipeline/Passes/ShadowMapPass.h"
#include "RenderPipeline/Passes/SkyPass.h"
#include "RenderPipeline/Passes/TransparentPass.h"
#include "RenderPipeline/Passes/WireframePass.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/ReflectionProbeCapture.h"
#include "RenderPipeline/RenderFeature.h"
#include "RenderPipeline/ScreenSpace/ContactShadows.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceAmbientOcclusion.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceReflection.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheDebugPanel.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheFeature.h"
#include "RenderPipeline/TemporalAA/TemporalHistory.h"
#include "RenderPipeline/Toon/ToonDebugView.h"
#include "RenderPipeline/Toon/ToonRenderFeature.h"
#include "RenderPipeline/ViewRenderState.h"
#include "RenderPipeline/Volume/Overrides/AerialPerspective.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // 画面空間の AO のパスが、登録のあいだに受け渡す値。
        struct AmbientOcclusionPasses
        {
            DepthPyramid pyramid; // SSR も読む。作らなければ段の数は 0
            GtaoInputs gtao_inputs;
            RenderGraph::TextureHandle gtao_half;
        };

        // 画面空間の AO。SSAO か SSR が効いているときだけ深度のピラミッドを作り、AO は Deferred Lighting が読む。
        // Material の Ambient Occlusion の表示も GTAO と掛けるので、デバッグ表示の経路からも呼ぶ。
        // GTAO（compute のキュー）と、その結果を読む GTAO Upsample は、分けて足す。通常の経路は、あいだに graphics
        // のパスを足して、2 つのキューの仕事を重ねる。
        void AddGtaoCompute(RenderGraph::RenderGraph& graph, const VolumeStack& stack, DeferredPassData& d,
                            AmbientOcclusionPasses& passes)
        {
            if (NeedsDepthPyramid(stack))
            {
                passes.pyramid =
                    AddDepthPyramidPasses(graph, d.depth_pyramid_resources, d.targets.depth, d.width, d.height);
                if (stack.IsActive<ScreenSpaceAmbientOcclusion>() && passes.pyramid.level_count > 1)
                {
                    const auto& ssao = stack.Get<ScreenSpaceAmbientOcclusion>();
                    passes.gtao_inputs = {.ring_index = d.ring_index,
                                          .frame_offset = d.frame_offset,
                                          .depth = d.targets.depth,
                                          .half_depth = passes.pyramid.levels[1],
                                          .gbuffer2 = d.targets.gbuffer[2],
                                          .width = d.width,
                                          .height = d.height,
                                          .toon_receive = d.toon_receive_ssao};
                    passes.gtao_half = AddGtaoComputePass(graph, d.gtao_resources, passes.gtao_inputs, ssao);
                    d.ao_direct_lighting_strength = ssao.direct_lighting_strength.value;
                }
            }
        }

        // AddGtaoCompute の結果を読む。GTAO を足さなかったときは、無効なハンドルになる。
        void AddGtaoUpsample(RenderGraph::RenderGraph& graph, DeferredPassData& d, const AmbientOcclusionPasses& passes)
        {
            d.ambient_occlusion = AddGtaoUpsamplePass(graph, d.gtao_resources, passes.gtao_inputs, passes.gtao_half);
        }

        // SSR と、次のフレームの SSR のための履歴のコピーを足す。
        void AddReflectionPasses(RenderGraph::RenderGraph& graph, const RenderView& view, const VolumeStack& stack,
                                 const DepthPyramid& pyramid, bool keep_ssr_history, bool indirect_diffuse_only,
                                 DeferredPassData& d)
        {
            // 画面空間の反射。前のフレームの色（TAA の履歴）を拾うので、履歴が有効なときだけ足す（無ければ寄与は 0）。
            // 半透明は深度に書かないので、Transparent の前に合成する。
            if (!indirect_diffuse_only && stack.IsActive<ScreenSpaceReflection>() && pyramid.level_count > 1 &&
                !view.IsUpscaling() && view.temporal_history != nullptr && view.temporal_history->valid &&
                d.atmosphere_luts != nullptr && d.reflection_probes != nullptr)
            {
                TemporalHistory& history = *view.temporal_history;
                d.ssr_inputs = {.ring_index = d.ring_index,
                                .frame_offset = d.frame_offset,
                                .depth = d.targets.depth,
                                .pyramid = pyramid,
                                .gbuffer0 = d.targets.gbuffer[0],
                                .gbuffer1 = d.targets.gbuffer[1],
                                .gbuffer2 = d.targets.gbuffer[2],
                                .ambient_occlusion = d.ambient_occlusion,
                                .scene_color = d.scene_color,
                                .history = history.color[history.write_index ^ 1u].get(),
                                .prefilter_index = d.atmosphere_luts->GetPrefilter().GetUavIndex(),
                                .dfg_index = d.atmosphere_luts->GetDfg().GetUavIndex(),
                                .probe_index = d.reflection_probes->GetProbeSrvIndex(),
                                .reflection_intensity = d.reflection_intensity,
                                .width = d.width,
                                .height = d.height,
                                .toon_receive = d.toon_receive_ssr};
                d.screen_space_reflection =
                    AddSsrPasses(graph, d.ssr_resources, d.ssr_inputs, stack.Get<ScreenSpaceReflection>());
            }
            // TAA でないフレームは TAA が履歴を書かないので、次のフレームの SSR のために Scene Color を写す。
            if (keep_ssr_history && view.temporal_history != nullptr)
            {
                TemporalHistory& history = *view.temporal_history;
                if (!view.skip_exposure_and_post && pyramid.level_count > 1 &&
                    history.color[history.write_index] != nullptr)
                {
                    AddSsrHistoryCopyPass(graph, d.ssr_resources, d.scene_color, *history.color[history.write_index],
                                          d.ring_index, d.frame_offset);
                    history.write_index ^= 1u;
                    ++history.frame_index;
                    history.valid = true;
                    history.ssr_copy = true;
                }
                else
                {
                    history.valid = false;
                }
            }
        }
    }

    void DeferredRenderer::Render(RenderGraph::RenderGraph& graph, const RenderScene& scene, const RenderView& view,
                                  std::span<const GpuModel> models, MaterialCache& materials,
                                  RenderGraph::TextureHandle output, const VolumeStack* volume_stack,
                                  ViewRenderState* view_state)
    {
        this->active_post = view_state != nullptr ? view_state->post_state.get() : this->post_state.get();
        // 後処理を飛ばしたフレームで、前のグラフのハンドルを返さないように消しておく。
        this->active_post->final_input = {};
        Check(view.depth != nullptr, "RenderView の深度が空");
        Check(view.depth->GetWidth() == view.width && view.depth->GetHeight() == view.height,
              "RenderView の大きさと深度の大きさが違う");
        if (!view.depth->HasSrv())
        {
            // 深度のテクスチャごとに 1 回。番号は、heap から取ったまま返さない（深度は、ほぼ起動から終了まで 1 枚）。
            const auto created = view.depth->CreateDepthSrv(this->heap);
            Check(created.has_value(), "深度の SRV を作れない");
        }

        DeferredPassData& d = this->data;
        d.scene_color = {};
        d.debug_view = {};
        d.targets = {};
        d.scgi_irradiance = {};
        d.particle_depth = {};
        d.width = view.width;
        d.height = view.height;
        // カメラが無い（Scene View など）ときは、既定の物理カメラの値で露出を決める。
        d.camera_ev100 = scene.camera
                             ? ComputeEv100(scene.camera->aperture, scene.camera->shutter_speed, scene.camera->iso)
                             : ComputeEv100(DEFAULT_CAMERA_APERTURE, DEFAULT_CAMERA_SHUTTER_SPEED, DEFAULT_CAMERA_ISO);
        d.dither = scene.camera && scene.camera->dithering;
        // 背景の色。値があれば、Sky のパスが、何も描かれていない画素をこの色で塗る。
        // 反射プローブの撮影は、同じカメラの設定で呼ばれる。塗るとプローブに背景の色が写るので、塗らない。
        const std::optional<Float3> background = ResolveBackgroundColor(scene);
        d.fill_background = background.has_value() && !view.skip_exposure_and_post;
        d.background_color = background.value_or(Float3{0, 0, 0});
        this->skinning->Prepare(scene, models);
        const VolumeStack& screen_space_stack = volume_stack != nullptr ? *volume_stack : *default_volume;
        // アップスケール中は履歴が出力の大きさなので、SSR は履歴を使わない（今の制限:
        // 内部解像度の色を残すようにしたら使う）。
        const bool keep_ssr_history = view.anti_aliasing != AntiAliasingMode::TemporalAntiAliasing &&
                                      !view.IsUpscaling() && screen_space_stack.IsActive<ScreenSpaceReflection>();
        this->PrepareDraws(scene, view, models, materials, keep_ssr_history);
        // 捨てた数の読み戻しの枠。同じ枠は frame_count 回前の Render が使い、BeginFrame がその GPU の完了を待っている。
        d.cluster_slot = this->render_counter % this->frame_count;
        ++this->render_counter;
        d.cluster_culler->CollectSlot(d.cluster_slot);
        // ハンドルは、このグラフだけのもの。書くパスを足さない経路（デバッグ表示）で、前のグラフのものを使わない。
        d.graph_inputs = {};

        const RenderGraph::TextureHandle depth =
            graph.ImportTexture("Depth", {.width = view.width,
                                          .height = view.height,
                                          .format = DEPTH_FORMAT,
                                          .initial_state = Rhi::ResourceState::DepthWrite,
                                          .final_state = Rhi::ResourceState::DepthWrite});
        graph.SetImportedTexture(depth, *view.depth);

        this->skinning->AddPass(graph);
        AddDepthPrepass(graph, depth, d);
        if (!view.camera)
        {
            return;
        }
        if (view.draw_mode == DrawMode::Wireframe)
        {
            // 辺だけ。GBuffer 以降の Shaded のパスは登録しない（Scene View のクリア色の上に黒の線）。
            AddWireframePass(graph, output, true, d);
            return;
        }
        AddGBufferPass(graph, depth, d);
        d.toon_debug_view = static_cast<uint32_t>(GetToonDebugSettings().view);
        d.lighting_debug = view.debug_view_mode == DebugViewMode::LightingOnly                    ? 1u
                           : view.debug_view_mode == DebugViewMode::ShadowCascades                ? 2u
                           : this->lighting_mode == DeferredLightingMode::IndirectDiffuseOnly     ? 4u
                           : GetSurfaceCacheDebugSettings().view == SurfaceCacheDebugView::GiOnly ? 3u
                                                                                                  : 0u;
        // Motion Vectors と TAA の棄却は、通常の経路を通してから、ポストプロセスのあとに出力を上書きする。
        const bool post_taa_view = view.debug_view_mode == DebugViewMode::MotionVectors ||
                                   view.debug_view_mode == DebugViewMode::TaaHistoryRejection;
        d.ambient_occlusion = {};
        d.screen_space_reflection = {};
        d.ao_direct_lighting_strength = 0.0f;
        if (view.debug_view_mode != DebugViewMode::None && !UsesExposureAndTonemap(view.debug_view_mode) &&
            !post_taa_view)
        {
            // Deferred Lighting から Tonemap までの代わり。露出もトーンマップも通さない（Material の表示）。
            // ライティングのみと CSM の分割は、下の通常の経路で Deferred Lighting
            // のシェーダが出す（UsesExposureAndTonemap）。
            if (view.debug_view_mode == DebugViewMode::AmbientOcclusion &&
                screen_space_stack.IsActive<ScreenSpaceAmbientOcclusion>())
            {
                AmbientOcclusionPasses ambient_occlusion;
                AddGtaoCompute(graph, screen_space_stack, d, ambient_occlusion);
                AddGtaoUpsample(graph, d, ambient_occlusion);
            }
            // デバッグ表示のフレームは SSR History Copy を足さないので、通常の表示に戻したフレームで古い色を使わない。
            if (keep_ssr_history && view.temporal_history != nullptr)
            {
                view.temporal_history->valid = false;
            }
            AddDebugViewPass(graph, output, view.debug_view_mode, d);
        }
        else
        {
            this->AddLitPasses(graph, depth, scene, view, models, materials, screen_space_stack, keep_ssr_history);
            if (!view.skip_exposure_and_post)
            {
                this->AddPostPasses(graph, scene, view, materials, screen_space_stack, output);
            }
        }
        if (view.draw_mode == DrawMode::ShadedWireframe)
        {
            AddWireframePass(graph, output, false, d);
        }
    }

    void DeferredRenderer::AddLitPasses(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle depth,
                                        const RenderScene& scene, const RenderView& view,
                                        std::span<const GpuModel> models, MaterialCache& materials,
                                        const VolumeStack& stack, bool keep_ssr_history)
    {
        DeferredPassData& d = this->data;
        // compute のキューのパス（GTAO と SCGI のキャッシュの 4 パス）を先に足し、その結果を読むパス（GTAO
        // Upsample と SCGI の Resolve）とのあいだに、結果を読まない graphics のパスを置く。Render Graph
        // は登録の順に実行するので、続けて足すと、graphics のキューは compute の完了を待つだけになる。
        // Environment だけは SCGI の前に置く。SCGI の Trace が、同じフレームの空の SH9 を読むため。後ろに置くと、
        // SH9 を書く Environment が Trace の読み終わりを待つので、どちらにしても SCGI とは重ならない。
        AmbientOcclusionPasses ambient_occlusion;
        AddGtaoCompute(graph, stack, d, ambient_occlusion);
        AddEnvironmentPass(graph, d);
        // Render Pipeline Asset で無効にしたときは、SCGI のパスを足さない。
        const std::optional<SurfaceCacheGraphResources> scgi_resources =
            this->IsRenderFeatureDisabled(SurfaceCacheGIFeature::NAME)
                ? std::nullopt
                : this->surface_cache->AddUpdate(graph, scene, view, models, materials, stack);
        AddShadowMapPass(graph, d);
        if (!view.skip_exposure_and_post)
        {
            AddExposurePreparePass(graph, *this->active_post->exposure_state, this->heap, *this->active_post->root);
        }
        AddClusteredLightCullingPass(graph, d);
        AddGtaoUpsample(graph, d, ambient_occlusion);
        // 接触影。Contact Shadows が無効ならパスを足さない（Deferred Lighting はマスクを 1 として扱う）。
        d.contact_shadows_mask = {};
        d.contact_shadows_opacity = 0.0f;
        if (stack.IsActive<ContactShadows>())
        {
            const auto& contact = stack.Get<ContactShadows>();
            d.contact_shadows_mask = AddContactShadowsPass(graph, d.contact_shadows_resources,
                                                           {.ring_index = d.ring_index,
                                                            .frame_offset = d.frame_offset,
                                                            .depth = d.targets.depth,
                                                            .width = d.width,
                                                            .height = d.height},
                                                           contact);
            d.contact_shadows_opacity = contact.opacity.value;
        }
        d.scgi_irradiance = scgi_resources ? this->surface_cache->AddResolve(graph, *scgi_resources, stack)
                                           : RenderGraph::TextureHandle{};
        AddDeferredLightingPass(graph, d);
        // 空気遠近。シーンの Volume をカメラの位置で解き、Aerial Perspective のオーバーライドが
        // あって Enabled のときだけ、2 つのパスを足す。一様な環境（大気が無い）のときは足さない。
        const auto& eye = view.camera->position;
        // Render Pipeline Asset の Default Profile を、シーンの Volume の下に敷く。
        this->scene_volume_manager.SetDefaultProfile(this->default_profile_provider ? this->default_profile_provider()
                                                                                    : nullptr);
        this->scene_volume_manager.Update(this->scene_volume_stack, scene.volumes, Vector3{eye.x, eye.y, eye.z},
                                          LayerMask{scene.camera ? scene.camera->volume_mask : 0xFFFFFFFFu});
        d.aerial_perspective_enabled =
            !scene.uniform_environment && ShouldAddAerialPerspectivePasses(this->scene_volume_stack);
        // 間接拡散だけの測定（lighting_debug 4）は、パストレーサの間接拡散だけの正解と同じ量にするため、
        // 空、トゥーン（直接光で描く）、空気遠近、SSR、半透明を Scene Color に足さない。
        // GI パネルの GiOnly（3）は、これらを足す前の動作のまま。
        const bool indirect_diffuse_only = d.lighting_debug == 4u;
        if (!indirect_diffuse_only)
        {
            AddSkyPass(graph, d);
        }
        if (!view.skip_render_features)
        {
            for (const RenderFeatureEntry& feature : AutoRegistry<RenderFeatureEntry>::GetEntries())
            {
                if (!this->IsRenderFeatureDisabled(feature.name) &&
                    !(indirect_diffuse_only && feature.name == ToonRenderFeature::NAME))
                {
                    feature.add_passes(graph, depth, d);
                }
            }
        }
        // Render Feature（トゥーン）が Scene Color に描く不透明にも掛けるので、そのあと、Transparent の前に足す。
        // 深度 0 の画素（空）はシェーダが捨てるので、Sky のあとでも空は変わらない。
        if (d.aerial_perspective_enabled && !indirect_diffuse_only)
        {
            AddAerialPerspectiveLutPass(graph, d);
            AddAerialPerspectivePass(graph, d);
        }
        AddReflectionPasses(graph, view, stack, ambient_occlusion.pyramid, keep_ssr_history, indirect_diffuse_only, d);
        if (!d.transparent_draws.empty() && !indirect_diffuse_only)
        {
            if (d.particle_renderer->HasSoftParticles())
            {
                AddParticleDepthPass(graph, depth, d);
            }
            AddTransparentPass(graph, depth, d);
        }
    }
}
