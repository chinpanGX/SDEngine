#include "pch.h"

#include "RenderPipeline/DeferredRenderer.h"

#include <array>

#include "Core/Log.h"
#include "Core/ResourceDirectory.h"
#include "RenderPipeline/Debug/PostTaaDebugPasses.h"
#include "RenderPipeline/Debug/PostTaaDebugSettings.h"
#include "RenderPipeline/DeferredSurfaceCache.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/PostProcess/FinalPass.h"
#include "RenderPipeline/PostProcess/LookupTextures.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ColorLookup.h"
#include "RenderPipeline/PostProcess/Overrides/FilmGrain.h"
#include "RenderPipeline/PostProcess/PostProcessPass.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/UI/UiRenderer.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        // FilmGrainLookup の 0〜9 に対応する、同梱のノイズのファイル名（Runtime/Resources/PostProcess/FilmGrain/）。
        constexpr std::array<const char*, 10> GRAIN_FILE_NAMES = {
            "Thin1.png",   "Thin2.png",   "Medium1.png", "Medium2.png", "Medium3.png",
            "Medium4.png", "Medium5.png", "Medium6.png", "Large01.png", "Large02.png"};

        // 引けなかったとき LoadTexture は白を返す。白を掛けると一様に変わるので、0（掛けない）にする。
        uint32_t LoadOptionalTexture(MaterialCache& materials, const AssetRef& reference, bool srgb)
        {
            const uint32_t index = materials.LoadTexture(reference, srgb);
            return index == materials.GetWhiteTextureIndex() ? 0 : index;
        }

        // Color Lookup のテクスチャを引く。条件に合わない LUT は警告を 1 回だけ出して掛けない。
        void PrepareColorLookup(const VolumeStack& stack, MaterialCache& materials, PostProcessViewState& state)
        {
            state.lookup_index = 0;
            if (!stack.IsActive<ColorLookup>())
            {
                state.lookup_warned = false;
                return;
            }
            const ColorLookup& lookup = stack.Get<ColorLookup>();
            const uint32_t index = LoadOptionalTexture(materials, lookup.texture.value, false);
            const auto info = materials.GetTextureInfo(lookup.texture.value, false);
            if (index == 0 || !info || !IsValidLookupTexture(*info))
            {
                if (!state.lookup_warned)
                {
                    state.lookup_warned = true;
                    LogWarning("PostProcess", "Color Lookup のテクスチャが使えない（線形、mip なし、幅 = 高さの 2 乗の "
                                              "PNG が要る）。掛けない");
                }
                return;
            }
            state.lookup_warned = false;
            state.lookup_index = index;
            state.lookup_size = info->height;
            state.lookup_contribution = lookup.contribution.value;
        }

        // Bloom の Dirt と Film Grain のテクスチャの SRV の番号を、state に入れる。0 なら掛けない。
        void PrepareLensTextures(const VolumeStack& stack, MaterialCache& materials, PostProcessViewState& state,
                                 uint32_t frame)
        {
            state.frame = frame;
            state.dirt_index = 0;
            state.grain_index = 0;
            PrepareColorLookup(stack, materials, state);
            if (stack.IsActive<Bloom>())
            {
                const Bloom& bloom = stack.Get<Bloom>();
                if (bloom.dirt_intensity.value > 0.0f && !(bloom.dirt_texture.value == AssetRef{}))
                {
                    state.dirt_index = LoadOptionalTexture(materials, bloom.dirt_texture.value, true);
                }
            }
            if (!stack.IsActive<FilmGrain>())
            {
                return;
            }
            const FilmGrain& grain = stack.Get<FilmGrain>();
            if (grain.type.value == FilmGrainLookup::Custom)
            {
                state.grain_index = LoadOptionalTexture(materials, grain.texture.value, false);
                return;
            }
            const auto index = static_cast<size_t>(grain.type.value);
            if (index >= state.grain_lookup_srv.size())
            {
                return;
            }
            if (!state.grain_lookup_loaded[index])
            {
                state.grain_lookup_loaded[index] = true;
                const auto directory = GetResourceDirectory();
                if (!directory.empty())
                {
                    state.grain_lookup_srv[index] = materials.LoadResourceTexture(
                        directory / "PostProcess" / "FilmGrain" / GRAIN_FILE_NAMES[index]);
                }
            }
            state.grain_index = state.grain_lookup_srv[index];
        }
    }

    void DeferredRenderer::AddPostPasses(RenderGraph::RenderGraph& graph, const RenderScene& scene,
                                         const RenderView& view, MaterialCache& materials, const VolumeStack& stack,
                                         RenderGraph::TextureHandle output)
    {
        DeferredPassData& d = this->data;
        PrepareLensTextures(stack, materials, *this->active_post, this->render_counter);
        this->active_post->delta_seconds = scene.delta_seconds;
        // 背景の色は、露出とトーンマップ（Uber）のあとの Final が塗る。
        this->active_post->fill_background = d.fill_background;
        this->active_post->background_color[0] = d.background_color.x;
        this->active_post->background_color[1] = d.background_color.y;
        this->active_post->background_color[2] = d.background_color.z;
        this->active_post->background_depth = d.targets.depth;
        this->active_post->taa_inputs.motion_vectors = d.targets.motion_vectors;
        this->active_post->taa_inputs.depth = d.targets.depth;
        const FinalPassFeatures features = SelectFinalPassFeatures(view);
        this->active_post->fxaa = features.fxaa;
        AddPostProcessPasses(graph, stack, *this->active_post, view.IsUpscaling() ? view.output_width : d.width,
                             view.IsUpscaling() ? view.output_height : d.height, d.camera_ev100, d.dither,
                             d.scene_color);
        if (features.ui)
        {
            // UI は、トーンマップと FXAA のあと、表示の大きさに縮める前に重ねる。
            const RenderGraph::TextureHandle ui_target = AddFinalPassToUiTarget(graph, *this->active_post);
            this->ui_renderer->AddPass(graph, *view.ui, materials, ui_target, this->active_post->width,
                                       this->active_post->height, view.ui_pixel_to_clip);
            AddUiOutputPass(graph, *this->active_post, ui_target, output);
        }
        else
        {
            AddFinalPass(graph, *this->active_post, output);
        }
        if (view.overlay_exposure_histogram)
        {
            // パネルの EV100 は、デバッグを出すビュー（Scene View とヘッドレス）の露出を読み戻して出す。
            AddExposureEvReadbackPass(graph, *this->active_post->exposure_state,
                                      GetPostTaaDebugSettings().exposure_ev100);
        }
        if (view.debug_view_mode == DebugViewMode::MotionVectors)
        {
            AddMotionVectorDebugPass(graph, output, d, *this->active_post);
        }
        else if (view.debug_view_mode == DebugViewMode::TaaHistoryRejection)
        {
            AddTaaHistoryRejectionDebugPass(graph, output, d, *this->active_post);
        }
        this->surface_cache->AddDebugPasses(graph, output, *this->active_post);
        if (ShouldOverlayExposureHistogram(GetPostTaaDebugSettings().show_exposure_histogram,
                                           view.overlay_exposure_histogram))
        {
            AddExposureHistogramDebugPass(graph, output, d, *this->active_post);
        }
    }
}
