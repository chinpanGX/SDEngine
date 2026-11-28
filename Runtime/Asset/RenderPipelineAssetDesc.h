#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Asset
{
    // Rendering Path の選択肢（S-10。いまは Deferred だけ）。値は YAML に整数で書く（D-ENG-61）。
    enum class RenderingPath : int32_t
    {
        Deferred = 0,
    };

    // HDR Output（S-10、FR-PP-07）。Game View と単独ウィンドウの出力の色空間。Scene View は SDR のまま。
    enum class HdrOutput : int32_t
    {
        Off = 0,
        Hdr10 = 1,
        ScRgb = 2,
    };

    // Grading Mode（S-10。URP の ColorGradingMode と同じ値）。
    enum class GradingMode : int32_t
    {
        LowDynamicRange = 0,
        HighDynamicRange = 1,
    };

    // Render Pipeline Asset（.renderpipeline。D-ENG-60）を読んだ値。既定値は S-10 の図の値。
    // 動きにつなぐのは Shadows と Default Volume Profile
    // だけ（FR-INS-09）。ほかは値を持つだけで、それぞれの機能を作るときにつなぐ。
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

        GradingMode grading_mode = GradingMode::HighDynamicRange;
        int32_t lut_size = 32;

        // Default Volume Profile（Volume の Default Profile。FR-VOL-01）。無参照なら Default Profile 無し。
        AssetRef default_volume_profile;

        bool toon_receive_ssao = false;
        bool toon_receive_ssr = false;

        // Renderer Features の型名（YAML の m_RendererFeatures）。Toon と Surface Cache GI
        // は、それぞれの機能を作るときに足す。
        std::vector<std::string> renderer_features;
    };
}
