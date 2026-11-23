#include "pch.h"

#include "RenderPipeline/ImGui/StatsOverlay.h"

#include <imgui.h>

#include "Core/FrameStats.h"

namespace SDEngine::RenderPipeline
{
    StatsValues StatsOverlay::ReadValues(const FrameStats& stats)
    {
        return {.fps = stats.GetFps(),
                .cpu_milliseconds = stats.GetCpuMilliseconds(),
                .gpu_milliseconds = stats.GetGpuMilliseconds()};
    }

    std::string StatsOverlay::FormatFps(const StatsValues& values)
    {
        return std::format("FPS {:.1f}", values.fps);
    }

    std::string StatsOverlay::FormatCpu(const StatsValues& values)
    {
        return std::format("CPU {:.2f} ms", values.cpu_milliseconds);
    }

    std::string StatsOverlay::FormatGpu(const StatsValues& values)
    {
        return std::format("GPU {:.2f} ms", values.gpu_milliseconds);
    }

    void StatsOverlay::Draw(const FrameStats& stats)
    {
        const StatsValues values = ReadValues(stats);
        const std::string lines[3] = {FormatFps(values), FormatCpu(values), FormatGpu(values)};
        // 大きさは文字から求めて固定する（自動で大きさを決める窓は、最初の 1 フレームを隠すため）。
        const ImGuiStyle& style = ImGui::GetStyle();
        float text_width = 0.0f;
        for (const std::string& line : lines)
        {
            text_width = std::max(text_width, ImGui::CalcTextSize(line.c_str()).x);
        }
        const float text_height = ImGui::GetTextLineHeightWithSpacing() * 3.0f - style.ItemSpacing.y;
        constexpr ImGuiWindowFlags FLAGS = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                                           ImGuiWindowFlags_NoInputs;
        ImGui::SetNextWindowPos(ImVec2(8.0f, 8.0f));
        ImGui::SetNextWindowSize(
            ImVec2(text_width + style.WindowPadding.x * 2.0f, text_height + style.WindowPadding.y * 2.0f));
        ImGui::SetNextWindowBgAlpha(0.55f);
        if (ImGui::Begin("Stats", nullptr, FLAGS))
        {
            for (const std::string& line : lines)
            {
                ImGui::TextUnformatted(line.c_str());
            }
        }
        ImGui::End();
    }
}
