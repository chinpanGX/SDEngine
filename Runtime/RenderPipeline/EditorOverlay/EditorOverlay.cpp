#include "pch.h"

#include "RenderPipeline/EditorOverlay/EditorOverlay.h"

#include <imgui.h>

#include "Core/Log.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/EditorOverlay/ColliderGizmoRenderer.h"
#include "RenderPipeline/EditorOverlay/GridRenderer.h"
#include "RenderPipeline/EditorOverlay/IconRenderer.h"
#include "RenderPipeline/EditorOverlay/SelectionOutlinePass.h"
#include "RenderPipeline/EditorOverlay/VolumeGizmoRenderer.h"
#include "RenderPipeline/ImGui/ImGuiRenderer.h"
#include "RenderPipeline/ImGui/NoCameraOverlay.h"
#include "RenderPipeline/ImGui/StatsOverlay.h"

namespace SDEngine::RenderPipeline
{
    EditorOverlay::EditorOverlay() = default;
    EditorOverlay::~EditorOverlay() = default;

    Result<std::unique_ptr<EditorOverlay>> EditorOverlay::Create(RenderHardwareInterface::Device& device,
                                                                 RenderHardwareInterface::DescriptorHeap& heap,
                                                                 RenderHardwareInterface::FrameResources& frames,
                                                                 TextureUploader& textures,
                                                                 RenderHardwareInterface::Format color_format)
    {
        return Create(device, heap, frames, textures, color_format, GetIconFontPath());
    }

    Result<std::unique_ptr<EditorOverlay>> EditorOverlay::Create(RenderHardwareInterface::Device& device,
                                                                 RenderHardwareInterface::DescriptorHeap& heap,
                                                                 RenderHardwareInterface::FrameResources& frames,
                                                                 TextureUploader& textures,
                                                                 RenderHardwareInterface::Format color_format,
                                                                 const std::filesystem::path& icon_font_path)
    {
        std::unique_ptr<EditorOverlay> overlay(new EditorOverlay());
        auto grid = GridRenderer::Create(device, heap, frames, color_format);
        if (!grid)
        {
            return std::unexpected(grid.error());
        }
        overlay->grid = std::move(*grid);
        auto outline = SelectionOutlinePass::Create(device, heap, frames, color_format);
        if (!outline)
        {
            return std::unexpected(outline.error());
        }
        overlay->outline = std::move(*outline);
        auto volume_gizmo = VolumeGizmoRenderer::Create(device, heap, frames, color_format);
        if (!volume_gizmo)
        {
            return std::unexpected(volume_gizmo.error());
        }
        overlay->volume_gizmo = std::move(*volume_gizmo);
        auto collider_gizmo = ColliderGizmoRenderer::Create(device, heap, frames, color_format);
        if (!collider_gizmo)
        {
            return std::unexpected(collider_gizmo.error());
        }
        overlay->collider_gizmo = std::move(*collider_gizmo);
        auto imgui = ImGuiRenderer::Create(device, heap, frames, textures, color_format);
        if (!imgui)
        {
            return std::unexpected(imgui.error());
        }
        overlay->imgui = std::move(*imgui);
        overlay->icons = std::make_unique<IconRenderer>(*overlay->imgui, icon_font_path);
        return overlay;
    }

    void EditorOverlay::RenderOverlay(const RenderScene& scene, std::span<const GpuModel> models,
                                      EditorMeshRenderer& mesh_renderer, RenderHardwareInterface::Texture& target,
                                      RenderHardwareInterface::Texture& depth, const EditorOverlayOptions& options)
    {
        if (options.draw_grid)
        {
            this->grid->Render(scene, target, depth);
        }
        if (options.draw_volumes)
        {
            this->volume_gizmo->Render(scene, target, depth);
        }
        if (options.draw_colliders)
        {
            this->collider_gizmo->Render(scene, target, depth);
        }
        if (options.draw_audio_ranges)
        {
            this->collider_gizmo->RenderAudioRanges(scene, target, depth);
        }
        if (options.draw_particle_shapes)
        {
            this->collider_gizmo->RenderParticleShapes(scene, target, depth);
        }
        if (options.draw_selection_outline)
        {
            this->outline->Render(scene, models, mesh_renderer, target);
        }
    }

    void EditorOverlay::RenderImGui(const RenderScene& scene, RenderHardwareInterface::Texture& target,
                                    const EditorOverlayOptions& options)
    {
        if (options.imgui_client != nullptr)
        {
            // 入力は、ImGui のフレームを始める前に io へ渡す（NewFrame が受け取る）。
            ImGui::SetCurrentContext(this->imgui->GetContext());
            options.imgui_client->BeforeFrame(target.GetWidth(), target.GetHeight());
        }
        this->imgui->BeginFrame(target.GetWidth(), target.GetHeight());
        if (options.draw_icons)
        {
            this->icons->Draw(scene, target.GetWidth(), target.GetHeight());
        }
        if (options.stats != nullptr)
        {
            StatsOverlay::Draw(*options.stats);
        }
        if (options.draw_no_camera)
        {
            NoCameraOverlay::Draw(target.GetWidth(), target.GetHeight());
        }
        if (options.imgui_client != nullptr)
        {
            options.imgui_client->Draw(scene, target.GetWidth(), target.GetHeight());
        }
        this->imgui->Render(target);
    }
}
