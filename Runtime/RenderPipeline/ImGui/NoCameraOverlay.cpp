#include "pch.h"

#include "RenderPipeline/ImGui/NoCameraOverlay.h"

#include <imgui.h>

namespace SDEngine::RenderPipeline
{
    const char* NoCameraOverlay::GetMessage() noexcept
    {
        return "No Main Camera";
    }

    void NoCameraOverlay::Draw(uint32_t width, uint32_t height)
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        const ImVec2 text_size = ImGui::CalcTextSize(GetMessage());
        const ImVec2 size(text_size.x + style.WindowPadding.x * 2.0f, text_size.y + style.WindowPadding.y * 2.0f);
        constexpr ImGuiWindowFlags FLAGS = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                                           ImGuiWindowFlags_NoInputs;
        ImGui::SetNextWindowPos(ImVec2((static_cast<float>(width) - size.x) * 0.5f,
                                       (static_cast<float>(height) - size.y) * 0.5f));
        ImGui::SetNextWindowSize(size);
        ImGui::SetNextWindowBgAlpha(0.0f);
        if (ImGui::Begin("NoCamera", nullptr, FLAGS))
        {
            ImGui::TextUnformatted(GetMessage());
        }
        ImGui::End();
    }
}
