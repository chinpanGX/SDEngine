#include "pch.h"

#include "RenderPipeline/EditorOverlay/ColliderGizmoRenderer.h"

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
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/EditorOverlay/EditorOverlayColors.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // EditorColliderGizmo.hlsl のルート定数の並び（24 個の 32 ビット値）。
        struct GizmoConstants
        {
            Matrix4x4 transform;
            std::array<float, 4> color;
            // 描く先の幅と高さを、線の太さで割った値。
            float scaled_width;
            float scaled_height;
            uint32_t ring_index;
            uint32_t ring_offset;
        };
        static_assert(sizeof(GizmoConstants) == Rhi::RootSignature::CONSTANT_COUNT * 4);
        // シェーダは、1 点を 12 バイトとして読む。
        static_assert(sizeof(Float3) == 12);

        constexpr float TWO_PI = 6.283185307179586f;
        constexpr uint32_t CIRCLE_SEGMENTS = 64;
        constexpr uint32_t BOX_SEGMENTS = 12;
        constexpr uint32_t SPHERE_SEGMENTS = 3 * CIRCLE_SEGMENTS;
        constexpr uint32_t CAPSULE_SEGMENTS = 2 * CIRCLE_SEGMENTS + 4 * (CIRCLE_SEGMENTS / 2) + 4;
        // 深度を比べるときに、線を手前に寄せる量（画素）。面の上の線が、面の深度に負けてまだらになるのを防ぐ。
        constexpr float DEPTH_PULL_PIXELS = 2.0f;

        template <typename T> Result<T> Report(Result<T> result, std::string_view what)
        {
            if (!result)
            {
                LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
            }
            return result;
        }

        bool IsSphere(const ColliderGizmoInput& input) noexcept
        {
            return input.shape == ColliderGizmoShape::Sphere ||
                   (input.shape == ColliderGizmoShape::Capsule && !(input.half_height > 0.0f));
        }

        uint32_t CountSegments(const ColliderGizmoInput& input) noexcept
        {
            if (input.shape == ColliderGizmoShape::Box)
            {
                return BOX_SEGMENTS;
            }
            if (input.shape == ColliderGizmoShape::Mesh)
            {
                return input.line_points ? static_cast<uint32_t>(input.line_points->size() / 2) : 0;
            }
            return IsSphere(input) ? SPHERE_SEGMENTS : CAPSULE_SEGMENTS;
        }

        // 形のローカルの点を、ワールドに移して足す。
        struct LineWriter
        {
            Matrix4x4 local_to_world;
            std::vector<Float3>& points;

            void AddLine(const Float3& a, const Float3& b)
            {
                this->points.push_back(TransformPoint(a, this->local_to_world));
                this->points.push_back(TransformPoint(b, this->local_to_world));
            }

            // center を中心に、axis_u から axis_v へ回る弧。first から count 本（1 周は CIRCLE_SEGMENTS 本）。
            void AddArc(const Float3& center, const Float3& axis_u, const Float3& axis_v, float radius, uint32_t first,
                        uint32_t count)
            {
                const auto point = [&](uint32_t step) {
                    const float angle = TWO_PI * static_cast<float>(step) / static_cast<float>(CIRCLE_SEGMENTS);
                    return Add(center,
                               Add(Scale(axis_u, radius * std::cos(angle)), Scale(axis_v, radius * std::sin(angle))));
                };
                for (uint32_t step = first; step < first + count; ++step)
                {
                    this->AddLine(point(step), point(step + 1));
                }
            }
        };

        constexpr Float3 AXIS_X = {1.0f, 0.0f, 0.0f};
        constexpr Float3 AXIS_Y = {0.0f, 1.0f, 0.0f};
        constexpr Float3 AXIS_Z = {0.0f, 0.0f, 1.0f};
    }

    void AppendColliderLines(const ColliderGizmoInput& input, std::vector<Float3>& points)
    {
        const Float4 rotation = {input.rotation.x, input.rotation.y, input.rotation.z, input.rotation.w};
        LineWriter writer{Multiply(MakeRotation(rotation), MakeTranslation(input.position)), points};
        if (input.shape == ColliderGizmoShape::Box)
        {
            // 4 本ずつ、X、Y、Z に平行な辺。
            const std::array<float, 3> half = {input.half_extents.x, input.half_extents.y, input.half_extents.z};
            for (uint32_t edge = 0; edge < BOX_SEGMENTS; ++edge)
            {
                const uint32_t axis = edge / 4;
                std::array<float, 3> a{};
                a[(axis + 1) % 3] = (edge & 1) != 0 ? half[(axis + 1) % 3] : -half[(axis + 1) % 3];
                a[(axis + 2) % 3] = (edge & 2) != 0 ? half[(axis + 2) % 3] : -half[(axis + 2) % 3];
                std::array<float, 3> b = a;
                a[axis] = -half[axis];
                b[axis] = half[axis];
                writer.AddLine({a[0], a[1], a[2]}, {b[0], b[1], b[2]});
            }
            return;
        }
        if (input.shape == ColliderGizmoShape::Mesh)
        {
            if (input.line_points)
            {
                const std::vector<Float3>& local = *input.line_points;
                for (size_t index = 0; index + 1 < local.size(); index += 2)
                {
                    writer.AddLine(local[index], local[index + 1]);
                }
            }
            return;
        }
        const float radius = input.radius;
        if (IsSphere(input))
        {
            writer.AddArc({}, AXIS_X, AXIS_Y, radius, 0, CIRCLE_SEGMENTS);
            writer.AddArc({}, AXIS_Y, AXIS_Z, radius, 0, CIRCLE_SEGMENTS);
            writer.AddArc({}, AXIS_Z, AXIS_X, radius, 0, CIRCLE_SEGMENTS);
            return;
        }
        const Float3 top = {0.0f, input.half_height, 0.0f};
        const Float3 bottom = {0.0f, -input.half_height, 0.0f};
        constexpr uint32_t HALF = CIRCLE_SEGMENTS / 2;
        writer.AddArc(top, AXIS_X, AXIS_Z, radius, 0, CIRCLE_SEGMENTS);
        writer.AddArc(bottom, AXIS_X, AXIS_Z, radius, 0, CIRCLE_SEGMENTS);
        // 半球の輪郭。上は +Y の側の半円、下は -Y の側の半円。
        writer.AddArc(top, AXIS_X, AXIS_Y, radius, 0, HALF);
        writer.AddArc(bottom, AXIS_X, AXIS_Y, radius, HALF, HALF);
        writer.AddArc(top, AXIS_Z, AXIS_Y, radius, 0, HALF);
        writer.AddArc(bottom, AXIS_Z, AXIS_Y, radius, HALF, HALF);
        for (const Float3& side : {AXIS_X, AXIS_Z})
        {
            for (const float sign : {-radius, radius})
            {
                const Float3 offset = Scale(side, sign);
                writer.AddLine(Add(bottom, offset), Add(top, offset));
            }
        }
    }

    ColliderGizmoRenderer::ColliderGizmoRenderer(Rhi::DescriptorHeap& heap_, Rhi::FrameResources& frames_,
                                                 Rhi::Format color_format_)
        : heap(heap_), frames(frames_), color_format(color_format_)
    {
    }

    ColliderGizmoRenderer::~ColliderGizmoRenderer() = default;

    Result<std::unique_ptr<ColliderGizmoRenderer>> ColliderGizmoRenderer::Create(Rhi::Device& device,
                                                                                 Rhi::DescriptorHeap& heap,
                                                                                 Rhi::FrameResources& frames,
                                                                                 Rhi::Format color_format)
    {
        std::unique_ptr<ColliderGizmoRenderer> renderer(new ColliderGizmoRenderer(heap, frames, color_format));
        const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        const auto vertex =
            compiler.Compile(*directory / "EditorColliderGizmo.hlsl", "VSLine", Rhi::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(*directory / "EditorColliderGizmo.hlsl", "PSLine", Rhi::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            LogError(!vertex ? vertex.error().message : pixel.error().message);
            return std::unexpected(E_FAIL);
        }
        auto root = Report(Rhi::RootSignature::Create(device), "ルートシグネチャを作れない");
        if (!root)
        {
            return std::unexpected(root.error());
        }
        renderer->root = std::move(*root);

        // シーンの深度でテストする。深度には書かない。線は四角形（裏も表も描く）。
        Rhi::GraphicsPipelineOptions options;
        options.depth_format = Rhi::Format::D32FloatS8X24Uint;
        options.depth_write = false;
        options.double_sided = true;
        options.alpha_blend = true;
        auto visible =
            Report(Rhi::GraphicsPipelineState::Create(device, *renderer->root, *vertex, *pixel, color_format, options),
                   "Collider の見える線の PSO を作れない");
        if (!visible)
        {
            return std::unexpected(visible.error());
        }
        renderer->visible_pipeline = std::move(*visible);
        // 見える線の比較の逆。1 つの線の同じ画素を、両方が描くことは無い。
        options.depth_compare = Rhi::DepthCompare::LessEqual;
        auto hidden =
            Report(Rhi::GraphicsPipelineState::Create(device, *renderer->root, *vertex, *pixel, color_format, options),
                   "Collider の隠れた線の PSO を作れない");
        if (!hidden)
        {
            return std::unexpected(hidden.error());
        }
        renderer->hidden_pipeline = std::move(*hidden);
        const auto ring_srv = Report(frames.GetUploadRing().GetOrCreateSrv(heap), "リングの SRV を作れない");
        if (!ring_srv)
        {
            return std::unexpected(ring_srv.error());
        }
        renderer->ring_srv_index = *ring_srv;
        return renderer;
    }

    void ColliderGizmoRenderer::Render(const RenderScene& scene, Rhi::Texture& target, Rhi::Texture& depth)
    {
        this->DrawLines(scene, scene.colliders, COLLIDER_LINE_COLOR, COLLIDER_LINE_ALPHA, "Collider の線",
                        this->has_warned_limit, target, depth);
    }

    void ColliderGizmoRenderer::RenderAudioRanges(const RenderScene& scene, Rhi::Texture& target, Rhi::Texture& depth)
    {
        this->DrawLines(scene, scene.audio_ranges, AUDIO_RANGE_COLOR, AUDIO_RANGE_ALPHA, "音の範囲の線",
                        this->has_warned_audio_limit, target, depth);
    }

    void ColliderGizmoRenderer::RenderParticleShapes(const RenderScene& scene, Rhi::Texture& target,
                                                     Rhi::Texture& depth)
    {
        this->DrawLines(scene, scene.particle_shapes, PARTICLE_SHAPE_COLOR, PARTICLE_SHAPE_ALPHA, "粒の出る形の線",
                        this->has_warned_particle_limit, target, depth);
    }

    void ColliderGizmoRenderer::DrawLines(const RenderScene& scene, std::span<const ColliderGizmoInput> inputs,
                                          const OverlayColor8& color, float alpha, std::string_view lines_name,
                                          bool& has_warned, Rhi::Texture& target, Rhi::Texture& depth)
    {
        Check(target.GetWidth() == depth.GetWidth() && target.GetHeight() == depth.GetHeight(),
              "描画先と深度の大きさが違う");
        if (!scene.camera || inputs.empty())
        {
            return;
        }
        this->points.clear();
        uint32_t segment_count = 0;
        for (const ColliderGizmoInput& collider : inputs)
        {
            const uint32_t count = CountSegments(collider);
            if (segment_count + count > MAX_SEGMENT_COUNT)
            {
                if (!has_warned)
                {
                    has_warned = true;
                    LogWarning(std::format("{}が {} 本を超えた。超えた {}は描かない", lines_name, MAX_SEGMENT_COUNT,
                                           lines_name));
                }
                break;
            }
            AppendColliderLines(collider, this->points);
            segment_count += count;
        }
        if (segment_count == 0)
        {
            return;
        }

        const uint64_t bytes = this->points.size() * sizeof(Float3);
        const auto allocation = this->frames.GetUploadRing().Allocate(bytes);
        Check(allocation.has_value(), "線の点をリングから取れない");
        Check(allocation->offset <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        std::memcpy(allocation->data.data(), this->points.data(), bytes);

        const Camera& camera = scene.camera->camera;
        const float width = static_cast<float>(target.GetWidth());
        const float height = static_cast<float>(target.GetHeight());
        const float aspect = width / height;
        Matrix4x4 transform = camera.GetViewProjectionMatrix(aspect);
        // 点をカメラの位置へ pull の割合で寄せたときの深度にする。寄せた点のクリップ座標を 1 - pull で割ると、
        // x、y、w は元のままで、z だけにこの値が足される。画面の上の位置は変わらない。
        const float pull = DEPTH_PULL_PIXELS * 2.0f * std::tan(camera.fov_y * 0.5f) / height;
        transform.m[3][2] += pull / (1.0f - pull) * camera.GetProjectionMatrix(aspect).m[3][2];

        GizmoConstants constants = {.transform = transform,
                                    .color = ToTargetColor(color, this->color_format),
                                    .scaled_width = width / LINE_WIDTH,
                                    .scaled_height = height / LINE_WIDTH,
                                    .ring_index = this->ring_srv_index,
                                    .ring_offset = static_cast<uint32_t>(allocation->offset)};
        Rhi::CommandList& commands = this->frames.GetCommandList();
        commands.SetDescriptorHeaps(this->heap);
        const auto draw = [&](const Rhi::GraphicsPipelineState& pipeline, float alpha) {
            constants.color[3] = alpha;
            std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values;
            std::memcpy(values.data(), &constants, sizeof(constants));
            commands.SetPipeline(*this->root, pipeline, target, depth);
            commands.SetViewportAndScissor(target.GetWidth(), target.GetHeight());
            commands.SetRootConstants(std::span<const uint32_t>(values));
            commands.Draw(segment_count * 6);
        };
        // 隠れた線を先に描く。
        draw(*this->hidden_pipeline, alpha * COLLIDER_HIDDEN_ALPHA_SCALE);
        draw(*this->visible_pipeline, alpha);
    }
}
