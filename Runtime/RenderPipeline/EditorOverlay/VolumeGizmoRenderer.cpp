#include "pch.h"

#include "RenderPipeline/EditorOverlay/VolumeGizmoRenderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/EditorOverlay/EditorOverlayColors.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // EditorVolumeGizmo.hlsl のルート定数の並び（24 個の 32 ビット値）。
        struct GizmoConstants
        {
            Matrix4x4 transform;
            std::array<float, 4> color;
            float viewport_width;
            float viewport_height;
            float line_width;
            // 形（0 = Box、1 = Sphere）+ 2 * 破線（0 = 実線、1 = 破線）。
            float mode;
        };
        static_assert(sizeof(GizmoConstants) == Rhi::RootSignature::CONSTANT_COUNT * 4);

        // シェーダが作る頂点の数。
        constexpr uint32_t BOX_LINE_VERTICES = 12 * 6;
        constexpr uint32_t SPHERE_LINE_VERTICES = 3 * 64 * 6;
        constexpr uint32_t BOX_FILL_VERTICES = 6 * 6;
        constexpr uint32_t SPHERE_FILL_VERTICES = 8 * 16 * 6;

        template <typename T> Result<T> Report(Result<T> result, std::string_view what)
        {
            if (!result)
            {
                LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
            }
            return result;
        }

        Matrix4x4 ToMatrix(const DirectX::XMFLOAT4X4& value) noexcept
        {
            Matrix4x4 result;
            static_assert(sizeof(result.m) == sizeof(value.m));
            std::memcpy(result.m, value.m, sizeof(result.m));
            return result;
        }

        // 単位形状（Box は [-1, 1]、Sphere は半径 1）から、クリップ空間への行列。extra は、範囲を広げるワールドの距離。
        Matrix4x4 MakeTransform(const VolumeInput& volume, float extra, const Matrix4x4& view_projection)
        {
            const Float3 half = VolumeGizmoRenderer::ComputeLocalHalfExtent(volume, extra);
            const Matrix4x4 local =
                Multiply(MakeScaling(half), MakeTranslation({volume.center.x, volume.center.y, volume.center.z}));
            return Multiply(Multiply(local, ToMatrix(volume.local_to_world)), view_projection);
        }

        // local_to_world の軸（行）の拡大率。
        float AxisScale(const DirectX::XMFLOAT4X4& matrix, uint32_t axis) noexcept
        {
            const float x = matrix.m[axis][0];
            const float y = matrix.m[axis][1];
            const float z = matrix.m[axis][2];
            return std::sqrt(x * x + y * y + z * z);
        }
    }

    Float3 VolumeGizmoRenderer::ComputeLocalHalfExtent(const VolumeInput& volume, float extra) noexcept
    {
        if (volume.shape == VolumeShape::Sphere)
        {
            float max_scale = 0.0f;
            for (uint32_t axis = 0; axis < 3; ++axis)
            {
                max_scale = std::max(max_scale, AxisScale(volume.local_to_world, axis));
            }
            // ワールドの半径は 半径 * 最大拡大率 + extra（最大の拡大率の軸で DistanceToVolume
            // と一致する。拡大率が軸ごとに違うときは楕円体で近似する）。
            const float radius = std::abs(volume.radius) + (max_scale > 0.0f ? extra / max_scale : 0.0f);
            return {radius, radius, radius};
        }
        const std::array<float, 3> size{volume.size.x, volume.size.y, volume.size.z};
        std::array<float, 3> half{};
        for (uint32_t axis = 0; axis < 3; ++axis)
        {
            // 拡大率が 0 の軸は、つぶれた面で距離に入れないので、extra を足さない。
            const float scale = AxisScale(volume.local_to_world, axis);
            half[axis] = std::abs(size[axis]) * 0.5f + (scale > 0.0f ? extra / scale : 0.0f);
        }
        return {half[0], half[1], half[2]};
    }

    VolumeGizmoRenderer::VolumeGizmoRenderer(Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_,
                                             Rhi::Format color_format_)
        : heap(heap_), frames(frames_), color_format(color_format_)
    {
    }

    VolumeGizmoRenderer::~VolumeGizmoRenderer() = default;

    Result<std::unique_ptr<VolumeGizmoRenderer>> VolumeGizmoRenderer::Create(Rhi::Device& device,
                                                                             Rhi::DescriptorHeap& heap,
                                                                             Rhi::FrameResources& frames,
                                                                             Rhi::Format color_format)
    {
        std::unique_ptr<VolumeGizmoRenderer> renderer(new VolumeGizmoRenderer(heap, frames, color_format));
        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        const auto line_vertex =
            compiler.Compile(*directory / "EditorVolumeGizmo.hlsl", "VSLine", Rhi::ShaderStage::Vertex);
        const auto line_pixel =
            compiler.Compile(*directory / "EditorVolumeGizmo.hlsl", "PSLine", Rhi::ShaderStage::Pixel);
        const auto fill_vertex =
            compiler.Compile(*directory / "EditorVolumeGizmo.hlsl", "VSFill", Rhi::ShaderStage::Vertex);
        const auto fill_pixel =
            compiler.Compile(*directory / "EditorVolumeGizmo.hlsl", "PSFill", Rhi::ShaderStage::Pixel);
        if (!line_vertex || !line_pixel || !fill_vertex || !fill_pixel)
        {
            LogError(!line_vertex   ? line_vertex.error().message
                     : !line_pixel  ? line_pixel.error().message
                     : !fill_vertex ? fill_vertex.error().message
                                    : fill_pixel.error().message);
            return std::unexpected(E_FAIL);
        }
        auto root = Report(Rhi::RootSignature::Create(device), "ルートシグネチャを作れない");
        if (!root)
        {
            return std::unexpected(root.error());
        }
        renderer->root = std::move(*root);

        // シーンの深度でテストする。深度には書かない。線は四角形（裏も表も描く）、面は裏面を捨てる。
        Rhi::GraphicsPipelineOptions line_options;
        line_options.depth_format = Rhi::Format::D32FloatS8X24Uint;
        line_options.depth_write = false;
        line_options.double_sided = true;
        line_options.alpha_blend = true;
        auto line_pipeline = Report(Rhi::GraphicsPipelineState::Create(device, *renderer->root, *line_vertex,
                                                                       *line_pixel, color_format, line_options),
                                    "Volume のギズモの線の PSO を作れない");
        if (!line_pipeline)
        {
            return std::unexpected(line_pipeline.error());
        }
        renderer->line_pipeline = std::move(*line_pipeline);
        Rhi::GraphicsPipelineOptions fill_options = line_options;
        fill_options.double_sided = false;
        auto fill_pipeline = Report(Rhi::GraphicsPipelineState::Create(device, *renderer->root, *fill_vertex,
                                                                       *fill_pixel, color_format, fill_options),
                                    "Volume のギズモの面の PSO を作れない");
        if (!fill_pipeline)
        {
            return std::unexpected(fill_pipeline.error());
        }
        renderer->fill_pipeline = std::move(*fill_pipeline);
        return renderer;
    }

    void VolumeGizmoRenderer::Render(const RenderScene& scene, Rhi::Texture& target, Rhi::Texture& depth)
    {
        Check(target.GetWidth() == depth.GetWidth() && target.GetHeight() == depth.GetHeight(),
              "描画先と深度の大きさが違う");
        if (!scene.camera)
        {
            return;
        }
        const Camera& camera = scene.camera->camera;
        const float aspect = static_cast<float>(target.GetWidth()) / static_cast<float>(target.GetHeight());
        const Matrix4x4 view_projection = camera.GetViewProjectionMatrix(aspect);
        Rhi::CommandList& commands = this->frames.GetCommandList();
        bool descriptor_heap_set = false;

        // 1 回の描画（面、または線）。
        const auto draw = [&](const Rhi::GraphicsPipelineState& pipeline, const VolumeInput& volume, float extra,
                              float alpha, bool dashed, uint32_t vertex_count) {
            if (!descriptor_heap_set)
            {
                commands.SetDescriptorHeaps(this->heap);
                descriptor_heap_set = true;
            }
            const bool sphere = volume.shape == VolumeShape::Sphere;
            std::array<float, 4> color = ToTargetColor(VOLUME_GIZMO_COLOR, this->color_format);
            color[3] *= alpha;
            const GizmoConstants constants = {.transform = MakeTransform(volume, extra, view_projection),
                                              .color = color,
                                              .viewport_width = static_cast<float>(target.GetWidth()),
                                              .viewport_height = static_cast<float>(target.GetHeight()),
                                              .line_width = LINE_WIDTH,
                                              .mode = (sphere ? 1.0f : 0.0f) + (dashed ? 2.0f : 0.0f)};
            std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values;
            std::memcpy(values.data(), &constants, sizeof(constants));
            commands.SetPipeline(*this->root, pipeline, target, depth);
            commands.SetViewportAndScissor(target.GetWidth(), target.GetHeight());
            commands.SetRootConstants(std::span<const uint32_t>(values));
            commands.Draw(vertex_count);
        };

        for (const VolumeInput& volume : scene.volumes)
        {
            if (volume.mode != VolumeMode::Local || !volume.enabled)
            {
                continue;
            }
            const bool sphere = volume.shape == VolumeShape::Sphere;
            if (volume.selected)
            {
                draw(*this->fill_pipeline, volume, 0.0f, VOLUME_GIZMO_SELECTED_FILL_ALPHA, false,
                     sphere ? SPHERE_FILL_VERTICES : BOX_FILL_VERTICES);
            }
            const uint32_t line_vertices = sphere ? SPHERE_LINE_VERTICES : BOX_LINE_VERTICES;
            if (volume.blend_distance > 0.0f)
            {
                draw(*this->line_pipeline, volume, volume.blend_distance,
                     volume.selected ? VOLUME_GIZMO_SELECTED_BLEND_ALPHA : VOLUME_GIZMO_BLEND_ALPHA, true,
                     line_vertices);
            }
            draw(*this->line_pipeline, volume, 0.0f,
                 volume.selected ? VOLUME_GIZMO_SELECTED_SHAPE_ALPHA : VOLUME_GIZMO_SHAPE_ALPHA, false, line_vertices);
        }
    }
}
