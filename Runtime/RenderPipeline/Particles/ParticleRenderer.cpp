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
#include "RenderPipeline/GBuffer.h"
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
    }

    ParticleRenderer::ParticleRenderer(Rhi::FrameResources& frames_) : frames(frames_)
    {
    }

    ParticleRenderer::~ParticleRenderer() = default;

    Result<std::unique_ptr<ParticleRenderer>> ParticleRenderer::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                                       Rhi::FrameResources& frames,
                                                                       const Rhi::RootSignature& root,
                                                                       Rhi::ShaderCompiler& compiler,
                                                                       const std::filesystem::path& shader_directory)
    {
        // リングの SRV は、DeferredRenderer が作ったものをルート定数で受ける。
        static_cast<void>(heap);
        std::unique_ptr<ParticleRenderer> renderer(new ParticleRenderer(frames));
        const auto vertex =
            compiler.Compile(shader_directory / "Particles.hlsl", "ParticleVS", Rhi::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(shader_directory / "Particles.hlsl", "ParticlePS", Rhi::ShaderStage::Pixel);
        if (!vertex || !pixel)
        {
            LogError(!vertex ? vertex.error().message : pixel.error().message);
            return std::unexpected(E_FAIL);
        }
        for (uint32_t index = 0; index < renderer->pipelines.size(); ++index)
        {
            Rhi::GraphicsPipelineOptions options;
            options.depth_format = DEPTH_FORMAT;
            // 粒は不透明の物に隠れるが、ほかの粒や透明の物を隠さない。
            options.depth_write = false;
            // 負の幅と高さで裏返した四角も描く。
            options.double_sided = true;
            options.premultiplied_alpha = index == 0;
            options.additive_blend = index == 1;
            options.multiply_blend = index == 2;
            // Scene Color のアルファは、背景が残っている割合。重ねた分だけ減らす。
            options.attenuate_destination_alpha = true;
            auto pipeline =
                Rhi::GraphicsPipelineState::Create(device, root, *vertex, *pixel, SCENE_COLOR_FORMAT, options);
            if (!pipeline)
            {
                LogError(std::format("粒の PSO を作れない: 0x{:08X}", static_cast<uint32_t>(pipeline.error())));
                return std::unexpected(pipeline.error());
            }
            renderer->pipelines[index] = std::move(*pipeline);
        }
        return renderer;
    }

    const Rhi::GraphicsPipelineState& ParticleRenderer::GetPipeline(ParticleBlendMode blend) const noexcept
    {
        return *this->pipelines[PipelineIndex(blend)];
    }

    void ParticleRenderer::AppendDraws(const RenderScene& scene, const RenderView& view,
                                       std::vector<TransparentDrawItem>& draws)
    {
        if (view.particle_materials == nullptr || !view.camera || view.width == 0 || view.height == 0)
        {
            return;
        }
        this->pending.clear();
        uint32_t total = 0;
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
            const uint32_t count = std::min(batch.particle_count, MAX_PARTICLE_COUNT - total);
            over_limit = count < batch.particle_count;
            if (count > 0)
            {
                // Find の返すポインタは、次の材質の編集までしか使えないので、値を写す。
                this->pending.push_back({.batch = index, .count = count, .material = *material});
                total += count;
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

        const uint64_t constants_size = this->pending.size() * sizeof(ParticleBatchConstants);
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
        for (uint32_t index = 0; index < this->pending.size(); ++index)
        {
            const Pending& entry = this->pending[index];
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
            const ParticleBatchConstants constants{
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
            };
            const uint32_t constants_offset = index * static_cast<uint32_t>(sizeof(ParticleBatchConstants));
            std::memcpy(base + constants_offset, &constants, sizeof(constants));

            const float dx = batch.center.x - camera_position.x;
            const float dy = batch.center.y - camera_position.y;
            const float dz = batch.center.z - camera_position.z;
            TransparentDrawItem item;
            item.draw.index_count = 6 * entry.count;
            item.draw.object_offset = base_offset + constants_offset;
            item.draw.double_sided = true;
            item.sort_distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            item.order = static_cast<uint32_t>(draws.size());
            item.particle_blend = entry.material.blend_mode;
            draws.push_back(item);
            particle_offset += entry.count * static_cast<uint32_t>(sizeof(ParticleDrawData));
        }
    }
}
