#pragma once

#include <string>

namespace SDEngine
{
    class FrameStats;
}

namespace SDEngine::RenderPipeline
{
    // ビューポートの Stats に出す値（FR-SV-02）。Display Stats（FR-DBG-02）のパネルと同じ取得元（FrameStats）から読む。
    struct StatsValues
    {
        float fps = 0.0f;
        float cpu_milliseconds = 0.0f;
        float gpu_milliseconds = 0.0f;
    };

    // Stats（FPS、CPU / GPU 時間）の窓（FR-SV-02）。ビューポートの左上に、枠なしの小さな窓として出す。
    // ImGui のフレームの中（ImGuiRenderer::BeginFrame と Render のあいだ）で呼ぶ。
    class StatsOverlay
    {
      public:
        // FrameStats の今の値。Display Stats のパネルが WriteValues で書く値と同じ。
        [[nodiscard]] static StatsValues ReadValues(const FrameStats& stats);

        // 窓に出す文字（1 行ずつ）。画像では見ない（値は毎回変わる）ので、テストはこの文字と ReadValues を確かめる。
        [[nodiscard]] static std::string FormatFps(const StatsValues& values);
        [[nodiscard]] static std::string FormatCpu(const StatsValues& values);
        [[nodiscard]] static std::string FormatGpu(const StatsValues& values);

        // 窓を出す。
        static void Draw(const FrameStats& stats);
    };
}
