#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Asset
{
    // Rendering Path の選択肢（いまは Deferred だけ）。値は YAML に整数で書く。
    enum class RenderingPath : int32_t
    {
        Deferred = 0,
    };

    // HDR Output。Game View と単独ウィンドウの出力の色空間。Scene View は SDR のまま。
    enum class HdrOutput : int32_t
    {
        Off = 0,
        Hdr10 = 1,
        ScRgb = 2,
    };

    // Grading Mode（URP の ColorGradingMode と同じ値）。
    enum class GradingMode : int32_t
    {
        LowDynamicRange = 0,
        HighDynamicRange = 1,
    };

    // Directional の影のフィルタ（FR-RND-09。YAML の directionalShadowFilter）。Point と Spot は PCF 5x5 のまま。
    enum class DirectionalShadowFilter : int32_t
    {
        Pcf5x5 = 0,
        Pcss = 1,
    };

    // 直接光の拡散項（FR-RND-09。YAML の diffuseModel）。
    enum class DiffuseModel : int32_t
    {
        Lambert = 0,
        Burley = 1,
    };

    // Renderer Feature の 1 つ（m_RendererFeatures の要素。D-EDT-41）。
    // enabled が false の Feature は、パイプラインに足さない。
    struct RendererFeatureDesc
    {
        std::string name;
        bool enabled = true;

        bool operator==(const RendererFeatureDesc&) const = default;
    };

    // Render Pipeline Asset（.renderpipeline）を読んだ値。既定値は Inspector の図の値。
    // 動きにつなぐのは Shadows と Default Volume Profile
    // だけ。ほかは値を持つだけで、それぞれの機能を作るときにつなぐ。
    struct RenderPipelineAssetDesc
    {
        RenderingPath rendering_path = RenderingPath::Deferred;
        bool depth_priming = true;

        bool hdr = true;
        HdrOutput hdr_output = HdrOutput::Off;
        float render_scale = 1.0f;

        float shadow_max_distance = 150.0f;
        int32_t shadow_cascade_count = 4;
        int32_t shadow_resolution = 2048;
        DirectionalShadowFilter directional_shadow_filter = DirectionalShadowFilter::Pcf5x5;
        // Directional の PCF の窓の半径（テクセル。YAML の directionalShadowPcfRadius）。0 でフィルタ無し、2 で 5x5。
        // PCSS を選んだときは使わない。
        int32_t directional_shadow_pcf_radius = 2;

        DiffuseModel diffuse_model = DiffuseModel::Lambert;

        GradingMode grading_mode = GradingMode::HighDynamicRange;
        int32_t lut_size = 32;

        // Default Volume Profile（Volume の Default Profile）。無参照なら Default Profile 無し。
        AssetRef default_volume_profile;

        bool toon_receive_ssao = false;
        bool toon_receive_ssr = false;

        // Renderer Features（YAML の m_RendererFeatures）。Toon と Surface Cache GI
        // は、それぞれの機能を作るときに足す。
        std::vector<RendererFeatureDesc> renderer_features;

        // Upscaler Priority（YAML の upscalerPriority。RenderPipeline::UpscalerKind の値の並び）。
        // 既定は DLSS、FSR、XeSS、TAAU（FR-RND-08 決めたこと 4）。
        std::vector<int32_t> upscaler_priority{2, 1, 3, 0};
    };
}
