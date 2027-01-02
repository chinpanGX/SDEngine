#include "pch.h"

#include "RenderPipeline/Particles/ParticleRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/DeferredPipelines.h"
#include "RenderPipeline/GBuffer.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/Particles/ParticleMaterialCache.h"
#include "RenderPipeline/Particles/ParticleSort.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/RenderView.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        uint32_t PipelineIndex(ParticleBlendMode blend) noexcept
        {
            switch (blend)
            {
            case ParticleBlendMode::Additive:
                return 1;
            case ParticleBlendMode::Multiply:
                return 2;
            default:
                return 0;
            }
        }

        struct GeometryChoice
        {
            ParticleGeometry geometry = ParticleGeometry::Quad;
            bool double_sided = true;
            // 行が、右、上、前。
            Float3 right{1.0f, 0.0f, 0.0f};
            Float3 up{0.0f, 1.0f, 0.0f};
            Float3 forward{0.0f, 0.0f, 1.0f};
        };

        void SetBasis(GeometryChoice& choice, const Matrix4x4& rotation) noexcept
        {
            choice.right = {rotation.m[0][0], rotation.m[0][1], rotation.m[0][2]};
            choice.up = {rotation.m[1][0], rotation.m[1][1], rotation.m[1][2]};
            choice.forward = {rotation.m[2][0], rotation.m[2][1], rotation.m[2][2]};
        }

        GeometryChoice ChooseVertical(const Matrix4x4& camera) noexcept
        {
            // カメラが真上か真下を向くと、右が決まらない。0 にすると、四角が線になり、描かれない。
            constexpr float MIN_LENGTH = 0.0001f;
            GeometryChoice choice{.geometry = ParticleGeometry::FlatQuad};
            const float x = camera.m[2][2];
            const float z = camera.m[0][2];
            const float length = std::hypot(x, z);
            choice.right = length >= MIN_LENGTH ? Float3{x / length, 0.0f, z / length} : Float3{0.0f, 0.0f, 0.0f};
            // 右 × 上。
            choice.forward = {-choice.right.z, 0.0f, choice.right.x};
            return choice;
        }

        GeometryChoice ChooseGeometry(const ParticleBatch& batch, const Matrix4x4& camera) noexcept
        {
            const bool is_mesh = batch.render_mode == ParticleRenderMode::Mesh;
            switch (batch.render_mode)
            {
            case ParticleRenderMode::Stretch:
                return {.geometry = ParticleGeometry::Stretched};
            case ParticleRenderMode::HorizontalBillboard:
                return {.geometry = ParticleGeometry::FlatQuad,
                        .double_sided = false,
                        .up = {0.0f, 0.0f, 1.0f},
                        .forward = {0.0f, -1.0f, 0.0f}};
            case ParticleRenderMode::VerticalBillboard:
                return ChooseVertical(camera);
            default:
                break;
            }
            GeometryChoice choice;
            choice.geometry = is_mesh ? ParticleGeometry::Mesh : ParticleGeometry::Quad;
            choice.double_sided = false;
            switch (batch.render_alignment)
            {
            case ParticleRenderAlignment::World:
                choice.geometry = is_mesh ? ParticleGeometry::Mesh : ParticleGeometry::WorldQuad;
                break;
            case ParticleRenderAlignment::Local:
                SetBasis(choice, batch.world);
                break;
            case ParticleRenderAlignment::Facing:
                choice.geometry = is_mesh ? ParticleGeometry::FacingMesh : ParticleGeometry::FacingQuad;
                choice.double_sided = !is_mesh;
                break;
            case ParticleRenderAlignment::Velocity:
                choice.geometry = is_mesh ? ParticleGeometry::VelocityMesh : ParticleGeometry::VelocityQuad;
                break;
            default:
                SetBasis(choice, camera);
                choice.double_sided = !is_mesh;
                break;
            }
            return choice;
        }

        // 読み込みの途中と、解放したあとのモデルは、meshes が空。
        std::span<const GpuPrimitive> FindPrimitives(const ParticleBatch& batch, std::span<const GpuModel> models)
        {
            if (batch.model >= models.size() || batch.mesh >= models[batch.model].meshes.size())
            {
                return {};
            }
            return models[batch.model].meshes[batch.mesh].primitives;
        }

        Result<ParticleRenderer::Pipelines> CreatePipelines(Rhi::Device& device, const Rhi::RootSignature& root,
                                                            const ShaderPair& shaders)
        {
            ParticleRenderer::Pipelines pipelines;
            for (uint32_t index = 0; index < pipelines.size(); ++index)
            {
                Rhi::GraphicsPipelineOptions options;
                options.depth_format = DEPTH_FORMAT;
                // 粒は不透明の物に隠れるが、ほかの粒や透明の物を隠さない。
                options.depth_write = false;
                options.double_sided = index % 2 == 1;
                options.premultiplied_alpha = index / 2 == 0;
                options.additive_blend = index / 2 == 1;
                options.multiply_blend = index / 2 == 2;
                // Scene Color のアルファは、背景が残っている割合。重ねた分だけ減らす。
                options.attenuate_destination_alpha = true;
                auto pipeline = Report(Rhi::GraphicsPipelineState::Create(device, root, shaders.vertex, shaders.pixel,
                                                                          SCENE_COLOR_FORMAT, options),
                                       "粒の PSO を作れない");
                if (!pipeline)
                {
                    return std::unexpected(pipeline.error());
                }
                pipelines[index] = std::move(*pipeline);
            }
            return pipelines;
        }
    }

    ParticleRenderer::ParticleRenderer(Rhi::FrameResources& frames_) : frames(frames_)
    {
    }

    ParticleRenderer::~ParticleRenderer() = default;

    Result<std::unique_ptr<ParticleRenderer>> ParticleRenderer::Create(
        Rhi::Device& device, Rhi::DescriptorHeap& heap, Rhi::FrameResources& frames, const Rhi::RootSignature& root,
        Rhi::ShaderCompiler& compiler, const std::filesystem::path& shader_directory, DiffuseModel diffuse_model)
    {
        // リングの SRV は、DeferredRenderer が作ったものをルート定数で受ける。
        static_cast<void>(heap);
        std::unique_ptr<ParticleRenderer> renderer(new ParticleRenderer(frames));
        const auto shaders = CompilePair(compiler, shader_directory, "Particles.hlsl", "ParticleVS", "ParticlePS");
        if (!shaders)
        {
            return std::unexpected(shaders.error());
        }
        auto unlit = CreatePipelines(device, root, *shaders);
        if (!unlit)
        {
            return std::unexpected(unlit.error());
        }
        auto lit = CreateLitPipelines(device, root, compiler, shader_directory, diffuse_model);
        if (!lit)
        {
            return std::unexpected(lit.error());
        }
        renderer->pipelines = std::move(*unlit);
        renderer->lit_pipelines = std::move(*lit);
        return renderer;
    }

    Result<ParticleRenderer::Pipelines> ParticleRenderer::CreateLitPipelines(
        Rhi::Device& device, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory, DiffuseModel diffuse_model)
    {
        const auto shaders = CompileLitPair(compiler, shader_directory, "ParticlesLit.hlsl", "ParticleLitVS",
                                            diffuse_model, "ParticleLitPS");
        if (!shaders)
        {
            return std::unexpected(shaders.error());
        }
        return CreatePipelines(device, root, *shaders);
    }

    void ParticleRenderer::SetLitPipelines(Pipelines new_pipelines) noexcept
    {
        this->lit_pipelines = std::move(new_pipelines);
    }

    const Rhi::GraphicsPipelineState& ParticleRenderer::GetPipeline(ParticleBlendMode blend, bool double_sided,
                                                                    bool lit) const noexcept
    {
        const Pipelines& chosen = lit ? this->lit_pipelines : this->pipelines;
        return *chosen[PipelineIndex(blend) * 2 + (double_sided ? 1 : 0)];
    }

    void ParticleRenderer::AppendDraws(const RenderScene& scene, const RenderView& view,
                                       std::span<const GpuModel> models, std::vector<TransparentDrawItem>& draws)
    {
        this->has_soft_particles = false;
        if (view.particle_materials == nullptr || !view.camera || view.width == 0 || view.height == 0)
        {
            return;
        }
        this->pending.clear();
        uint32_t total = 0;
        uint32_t draw_total = 0;
        bool over_limit = false;
        for (uint32_t index = 0; index < scene.particle_batches.size(); ++index)
        {
            const ParticleBatch& batch = scene.particle_batches[index];
            if (batch.particle_count == 0)
            {
                continue;
            }
            Check(static_cast<uint64_t>(batch.first_particle) + batch.particle_count <= scene.particles.size(),
                  "粒の部品の範囲が、粒の一覧を超えた");
            const ParticleMaterialGpu* material = view.particle_materials->Find(batch.material);
            if (material == nullptr)
            {
                continue;
            }
            // 描かない部品の粒を、上限に数えない。
            const uint32_t draw_count = batch.render_mode == ParticleRenderMode::Mesh
                                            ? static_cast<uint32_t>(FindPrimitives(batch, models).size())
                                            : 1u;
            if (draw_count == 0)
            {
                continue;
            }
            const uint32_t count = std::min(batch.particle_count, MAX_PARTICLE_COUNT - total);
            over_limit = count < batch.particle_count;
            if (count > 0)
            {
                // Find の返すポインタは、次の材質の編集までしか使えないので、値を写す。
                this->pending.push_back({.batch = index, .count = count, .material = *material});
                total += count;
                draw_total += draw_count;
            }
            if (over_limit)
            {
                break;
            }
        }
        if (over_limit && !this->limit_warned)
        {
            this->limit_warned = true;
            LogWarning(std::format("粒の数が上限（{}）を超えた。超えた分は描かない", MAX_PARTICLE_COUNT));
        }
        if (total == 0)
        {
            return;
        }

        const uint64_t constants_size = uint64_t{draw_total} * sizeof(ParticleBatchConstants);
        const uint64_t size = constants_size + static_cast<uint64_t>(total) * sizeof(ParticleDrawData);
        const auto allocation = this->frames.GetUploadRing().Allocate(size);
        Check(allocation.has_value(), "粒をリングから取れない");
        Check(allocation->offset + size <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        const uint32_t base_offset = static_cast<uint32_t>(allocation->offset);
        std::byte* const base = allocation->data.data();

        const Camera& camera = *view.camera;
        const Matrix4x4 rotation = MakeRotation(camera.rotation);
        const float aspect = static_cast<float>(view.width) / static_cast<float>(view.height);
        const float projection_x = camera.GetProjectionMatrix(aspect).m[0][0];
        const Vector3 camera_position{camera.position.x, camera.position.y, camera.position.z};

        uint32_t particle_offset = static_cast<uint32_t>(constants_size);
        uint32_t constants_offset = 0;
        for (const Pending& entry : this->pending)
        {
            const ParticleBatch& batch = scene.particle_batches[entry.batch];
            const std::span<const ParticleDrawData> particles(scene.particles.data() + batch.first_particle,
                                                              entry.count);
            SortParticles(particles, batch.sort_mode, camera_position, this->order);
            std::byte* target = base + particle_offset;
            for (const uint32_t source : this->order)
            {
                std::memcpy(target, &particles[source], sizeof(ParticleDrawData));
                target += sizeof(ParticleDrawData);
            }
            const GeometryChoice choice = ChooseGeometry(batch, rotation);
            const bool soft = entry.material.soft_particles_enabled;
            ParticleBatchConstants constants{
                .base_color = entry.material.base_color,
                .emission_color = entry.material.emission_color,
                .camera_right = {rotation.m[0][0], rotation.m[0][1], rotation.m[0][2]},
                .projection_x = projection_x,
                .camera_up = {rotation.m[1][0], rotation.m[1][1], rotation.m[1][2]},
                .min_screen_size = batch.min_screen_size,
                .max_screen_size = batch.max_screen_size,
                .base_texture = entry.material.base_texture,
                .blend_mode = static_cast<uint32_t>(entry.material.blend_mode),
                .particle_offset = base_offset + particle_offset,
                // 0 で割らないように、1 以上にする。
                .sheet_columns = std::max(batch.sheet_columns, 1u),
                .sheet_rows = std::max(batch.sheet_rows, 1u),
                .soft_near_fade = soft ? entry.material.soft_near_fade : 0.0f,
                // far が near 以下なら、near の所で 0 から 1 に切り替わる。
                .soft_inverse_range =
                    soft ? 1.0f / std::max(entry.material.soft_far_fade - entry.material.soft_near_fade, 0.0001f)
                         : 0.0f,
                .basis_right = choice.right,
                .speed_scale = batch.speed_scale,
                .basis_up = choice.up,
                .length_scale = batch.length_scale,
                .basis_forward = choice.forward,
                .geometry = static_cast<uint32_t>(choice.geometry),
                .size_scale = {batch.size_scale.x, batch.size_scale.y, batch.size_scale.z},
                .metallic = entry.material.metallic,
                .smoothness = entry.material.smoothness,
                .normal_scale = entry.material.normal_scale,
                .normal_texture = entry.material.normal_texture,
            };

            const float dx = batch.center.x - camera_position.x;
            const float dy = batch.center.y - camera_position.y;
            const float dz = batch.center.z - camera_position.z;
            TransparentDrawItem item;
            item.draw.double_sided = choice.double_sided;
            item.sort_distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            item.particle_blend = entry.material.blend_mode;
            item.particle_lit = entry.material.lit;
            const auto add_draw = [&] {
                // 頂点の数が 32 ビットを超える分の粒は、描かない。
                const uint32_t count = std::min(entry.count, UINT32_MAX / constants.vertices_per_particle);
                std::memcpy(base + constants_offset, &constants, sizeof(constants));
                item.draw.index_count = constants.vertices_per_particle * count;
                item.draw.object_offset = base_offset + constants_offset;
                item.order = static_cast<uint32_t>(draws.size());
                draws.push_back(item);
                this->has_soft_particles |= soft;
                constants_offset += static_cast<uint32_t>(sizeof(ParticleBatchConstants));
            };
            if (batch.render_mode == ParticleRenderMode::Mesh)
            {
                for (const GpuPrimitive& primitive : FindPrimitives(batch, models))
                {
                    if (primitive.index_count == 0)
                    {
                        continue;
                    }
                    constants.vertices_per_particle = primitive.index_count;
                    item.draw.vertex_index = primitive.vertices->GetSrvIndex();
                    item.draw.index_index = primitive.indices->GetSrvIndex();
                    add_draw();
                }
            }
            else
            {
                add_draw();
            }
            particle_offset += entry.count * static_cast<uint32_t>(sizeof(ParticleDrawData));
        }
    }
}
