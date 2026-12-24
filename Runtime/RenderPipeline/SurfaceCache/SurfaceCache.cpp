#include "pch.h"

#include "RenderPipeline/SurfaceCache/SurfaceCache.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/RaytracingPipeline.h"
#include "RenderHardwareInterface/ResourceState.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderPipeline/LitMaterial.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/PunctualLights.h"
#include "RenderPipeline/RaytracingScene.h"
#include "RenderPipeline/RenderScene.h"
#include "Shaders/SurfaceCache/SurfaceCacheKey.h"
#include "Shaders/SurfaceCache/SurfaceCacheTypes.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        constexpr float DEGREES_TO_RADIANS = 3.14159265358979f / 180.0f;
        constexpr uint32_t COUNTER_COUNT = 16;
        // 空の SH9 がまだ渡されていない印。シェーダは、この番号のとき空の光を 0 にする。
        constexpr uint32_t NO_SKY = 0xFFFFFFFFu;
        // 空の表の 1 行（TraceCommon.hlsli と SurfaceCacheResolveCommon.hlsli が float4 として読む）。
        struct SkyRow
        {
            uint32_t sh_uav_index = NO_SKY;
            float intensity = 0.0f;
            float padding[2] = {};
        };
        // TraceSer.hlsl の TracePayload の大きさ（uint 1 つ）。
        constexpr uint32_t TRACE_PAYLOAD_BYTES = 4;

        // shortcut: 表の行（MaterialRow、LightRow）と詰め方は PathTracer.cpp の写し、
        // 3 つ目の利用者が出たら 1 か所にまとめる
        struct MaterialRow
        {
            float base_color[4];
            float emission[3];
            float metallic;
            float smoothness;
            uint32_t base_texture;
            uint32_t emission_texture;
            uint32_t padding;
        };
        static_assert(sizeof(MaterialRow) == 48);

        struct LightRow
        {
            float position[3];
            uint32_t type;
            float direction[3];
            float range;
            float radiance[3];
            float spot_scale;
            float spot_offset;
            float padding[3];
        };
        static_assert(sizeof(LightRow) == 64);

        // 並びは SurfaceCacheCommon.hlsli の PatchGeometry と同じ。
        struct PatchGeometry
        {
            float position[3];
            uint32_t winner;
            float normal[3];
            float padding1;
        };

        void Store(float* target, const Float3& value)
        {
            target[0] = value.x;
            target[1] = value.y;
            target[2] = value.z;
        }

        LitMaterialGpu ResolveMaterial(const RaytracingRowSource& source, const RenderScene& scene,
                                       std::span<const GpuModel> models, MaterialCache& materials, uint32_t white)
        {
            LitMaterialGpu fallback;
            fallback.base_texture = white;
            fallback.emission_texture = white;
            if (source.item >= scene.meshes.size())
            {
                return fallback;
            }
            const RenderMeshItem& item = scene.meshes[source.item];
            const RenderMaterialRef* reference = source.primitive < item.material_count
                                                     ? &scene.materials[item.material_first + source.primitive]
                                                     : nullptr;
            if (reference != nullptr && reference->asset.guid != Guid{})
            {
                const LitMaterialGpu* found = materials.Find(reference->asset);
                return found != nullptr ? *found : fallback;
            }
            if (item.model >= models.size())
            {
                return fallback;
            }
            const GpuModel* material_model = &models[item.model];
            const GpuMaterial* material = nullptr;
            if (item.mesh < material_model->meshes.size() &&
                source.primitive < material_model->meshes[item.mesh].primitives.size())
            {
                const uint32_t index = material_model->meshes[item.mesh].primitives[source.primitive].material;
                if (index < material_model->materials.size())
                {
                    material = &material_model->materials[index];
                }
            }
            if (reference != nullptr && reference->model != NO_MODEL && reference->model < models.size() &&
                reference->material < models[reference->model].materials.size())
            {
                material_model = &models[reference->model];
                material = &material_model->materials[reference->material];
            }
            return material != nullptr ? MakeLitMaterial(*material, *material_model, white) : fallback;
        }

        LightRow MakeLightRow(const RenderLight& light)
        {
            LightRow row = {};
            row.type = static_cast<uint32_t>(light.type);
            row.range = light.range;
            row.spot_scale = 0.0f;
            row.spot_offset = 1.0f;
            Store(row.position, light.position);
            float intensity = light.intensity;
            if (light.type == RenderLightType::Directional)
            {
                Store(row.direction, light.to_light);
            }
            else
            {
                intensity = LumensToCandela(light.intensity);
                Store(row.direction, {-light.to_light.x, -light.to_light.y, -light.to_light.z});
            }
            if (light.type == RenderLightType::Spot)
            {
                const float outer = std::clamp(light.spot_angle, 1.0f, 179.0f);
                const float inner = std::clamp(light.inner_spot_angle, 0.0f, outer);
                const float cos_outer = std::cos(outer * 0.5f * DEGREES_TO_RADIANS);
                const float cos_inner = std::cos(inner * 0.5f * DEGREES_TO_RADIANS);
                row.spot_scale = 1.0f / std::max(cos_inner - cos_outer, 1.0e-4f);
                row.spot_offset = -cos_outer * row.spot_scale;
            }
            Store(row.radiance, {light.color.x * intensity, light.color.y * intensity, light.color.z * intensity});
            return row;
        }

        Result<std::unique_ptr<Rhi::Buffer>> CreateBuffer(Rhi::Device& device, Rhi::DescriptorHeap& descriptor_heap,
                                                          uint32_t count, uint32_t stride, bool unordered_access)
        {
            auto buffer = Rhi::Buffer::Create(
                device, {.size_bytes = uint64_t{std::max(count, 1u)} * stride,
                         .heap = unordered_access ? Rhi::BufferHeap::Default : Rhi::BufferHeap::Upload,
                         .stride = stride,
                         .allow_unordered_access = unordered_access});
            if (!buffer)
            {
                return std::unexpected(buffer.error());
            }
            const Result<void> view =
                unordered_access ? (*buffer)->CreateUav(descriptor_heap) : (*buffer)->CreateSrv(descriptor_heap);
            if (!view)
            {
                return std::unexpected(view.error());
            }
            return std::move(*buffer);
        }
    }

    SurfaceCacheTraceMode ResolveSurfaceCacheTraceMode(SurfaceCacheTraceMode requested,
                                                       Rhi::ShaderExecutionReorderingSupport support) noexcept
    {
        if (support == Rhi::ShaderExecutionReorderingSupport::None)
        {
            return SurfaceCacheTraceMode::RayQuery;
        }
        return requested;
    }

    SurfaceCache::SurfaceCache() = default;
    SurfaceCache::~SurfaceCache() = default;

    Result<std::unique_ptr<SurfaceCache>> SurfaceCache::Create(
        Rhi::Device& device, Rhi::DescriptorHeap& descriptor_heap, const Rhi::RootSignature& root,
        Rhi::ShaderCompiler& compiler, const std::filesystem::path& shader_directory, uint32_t sample_capacity,
        uint32_t row_capacity, uint32_t light_capacity, uint32_t patch_capacity, SurfaceCacheTraceMode trace_mode)
    {
        // シェーダはハッシュを容量 - 1 でマスクする。
        Check(std::has_single_bit(patch_capacity), "SCGI のパッチの表の容量が 2 のべき乗でない");
        std::unique_ptr<SurfaceCache> self(new SurfaceCache());
        self->heap = &descriptor_heap;
        self->patch_capacity = patch_capacity;
        self->max_samples = std::max(sample_capacity, 1u);
        self->max_rows = std::max(row_capacity, 1u);
        self->max_lights = std::max(light_capacity, 1u);
        {
            auto gpu_samples =
                Rhi::Buffer::Create(device, {.size_bytes = uint64_t{self->max_samples} * sizeof(SurfaceCacheSample),
                                             .heap = Rhi::BufferHeap::Default,
                                             .stride = sizeof(SurfaceCacheSample),
                                             .allow_unordered_access = true});
            if (!gpu_samples)
            {
                return std::unexpected(gpu_samples.error());
            }
            if (const Result<void> srv = (*gpu_samples)->CreateSrv(descriptor_heap); !srv)
            {
                return std::unexpected(srv.error());
            }
            if (const Result<void> uav = (*gpu_samples)->CreateUav(descriptor_heap); !uav)
            {
                return std::unexpected(uav.error());
            }
            self->gpu_samples = std::move(*gpu_samples);
        }

        struct BufferSlot
        {
            std::unique_ptr<Rhi::Buffer>* target;
            uint32_t count;
            uint32_t stride;
            bool unordered_access;
        };
        const BufferSlot buffers[] = {
            {&self->patches, patch_capacity, sizeof(PatchEntry), true},
            {&self->geometry, patch_capacity, sizeof(PatchGeometry), true},
            {&self->counters, COUNTER_COUNT, sizeof(uint32_t), true},
            // Patch Budget は Volume で変わるため、上限の容量で作る。
            {&self->update_list, patch_capacity, sizeof(uint32_t), true},
            {&self->sample_table, self->max_samples, sizeof(SurfaceCacheSample), false},
            {&self->material_table, self->max_rows, sizeof(MaterialRow), false},
            {&self->light_table, self->max_lights, sizeof(LightRow), false},
            {&self->sky_table, 1, sizeof(SkyRow), false},
        };
        for (const BufferSlot& slot : buffers)
        {
            auto buffer = CreateBuffer(device, descriptor_heap, slot.count, slot.stride, slot.unordered_access);
            if (!buffer)
            {
                return std::unexpected(buffer.error());
            }
            *slot.target = std::move(*buffer);
        }
        const SkyRow no_sky;
        std::memcpy(self->sky_table->Map().data(), &no_sky, sizeof(no_sky));

        struct PassSlot
        {
            std::unique_ptr<SurfaceCachePass>* target;
            const char* file;
        };
        const PassSlot passes[] = {{&self->allocate, "Allocate.hlsl"},
                                   {&self->schedule, "Schedule.hlsl"},
                                   {&self->trace, "Trace.hlsl"},
                                   {&self->evict, "Evict.hlsl"}};
        for (const PassSlot& slot : passes)
        {
            auto pass = SurfaceCachePass::Create(device, root, compiler, shader_directory / slot.file);
            if (!pass)
            {
                return std::unexpected(pass.error());
            }
            *slot.target = std::move(*pass);
        }

        self->root = &root;
        self->trace_mode = ResolveSurfaceCacheTraceMode(trace_mode, Rhi::SupportsShaderExecutionReordering(device));
        if (self->trace_mode != trace_mode)
        {
            LogWarning("SurfaceCache", "SER の並べ替えを使えないので、Trace を RayQuery の版で行う");
        }
        if (self->trace_mode == SurfaceCacheTraceMode::ShaderExecutionReordering)
        {
            const auto library =
                compiler.Compile(shader_directory / "TraceSer.hlsl", "RayGenMain", Rhi::ShaderStage::RayGeneration);
            // SER あり版を作れなくても、キャッシュ全体は RayQuery の版で作り続ける。
            if (!library)
            {
                LogWarning("SurfaceCache",
                           std::format("TraceSer.hlsl をコンパイルできないので、Trace を RayQuery の版で行う: {}",
                                       library.error().message));
                self->trace_mode = SurfaceCacheTraceMode::RayQuery;
            }
            else
            {
                auto pipeline = Rhi::RaytracingPipeline::Create(device, root, *library, L"RayGenMain", L"MissMain",
                                                                TRACE_PAYLOAD_BYTES);
                if (pipeline)
                {
                    self->trace_reordered = std::move(*pipeline);
                }
                else
                {
                    LogWarning(
                        "SurfaceCache",
                        std::format("SER の RaytracingPipeline を作れないので、Trace を RayQuery の版で行う: 0x{:08X}",
                                    static_cast<unsigned>(pipeline.error())));
                    self->trace_mode = SurfaceCacheTraceMode::RayQuery;
                }
            }
        }
        return self;
    }

    void SurfaceCache::SetSamples(std::span<const SurfaceCacheSample> samples)
    {
        this->sample_total = static_cast<uint32_t>(std::min<size_t>(samples.size(), this->max_samples));
        std::memcpy(this->sample_table->Map().data(), samples.data(),
                    size_t{this->sample_total} * sizeof(SurfaceCacheSample));
    }

    void SurfaceCache::SetSkyIrradiance(uint32_t sh_uav_index, float intensity)
    {
        const SkyRow row{.sh_uav_index = sh_uav_index, .intensity = intensity};
        std::memcpy(this->sky_table->Map().data(), &row, sizeof(row));
    }

    void SurfaceCache::Prepare(const SurfaceCacheFrameInputs& inputs)
    {
        if (inputs.scene == nullptr || inputs.raytracing == nullptr || inputs.materials == nullptr)
        {
            return;
        }
        const RenderScene& scene = *inputs.scene;
        const uint32_t white = inputs.materials->GetWhiteTextureIndex();
        const std::span<const RaytracingRowSource> sources = inputs.raytracing->GetRowSources();
        const size_t row_count = std::min<size_t>(sources.size(), this->max_rows);
        std::byte* const material_bytes = this->material_table->Map().data();
        for (size_t index = 0; index < row_count; ++index)
        {
            const LitMaterialGpu material =
                ResolveMaterial(sources[index], scene, inputs.models, *inputs.materials, white);
            MaterialRow row = {};
            row.base_color[0] = material.base_color.x;
            row.base_color[1] = material.base_color.y;
            row.base_color[2] = material.base_color.z;
            row.base_color[3] = material.base_color.w;
            row.emission[0] = material.emission_color.x;
            row.emission[1] = material.emission_color.y;
            row.emission[2] = material.emission_color.z;
            row.metallic = material.metallic;
            row.smoothness = material.smoothness;
            row.base_texture = material.base_texture;
            row.emission_texture = material.emission_texture;
            std::memcpy(material_bytes + index * sizeof(MaterialRow), &row, sizeof(row));
        }
        // shortcut: ライトは先頭から light_capacity 個まで、足りないシーンが出たらパッチに近い順に選ぶ
        const size_t light_count = std::min<size_t>(scene.lights.size(), this->max_lights);
        std::byte* const light_bytes = this->light_table->Map().data();
        for (size_t index = 0; index < light_count; ++index)
        {
            const LightRow row = MakeLightRow(scene.lights[index]);
            std::memcpy(light_bytes + index * sizeof(LightRow), &row, sizeof(row));
        }

        ++this->frame_index;
        SurfaceCachePassConstants& c = this->constants;
        c.patch_table_uav = static_cast<uint32_t>(this->patches->GetUavIndex());
        c.geometry_uav = static_cast<uint32_t>(this->geometry->GetUavIndex());
        c.counter_uav = static_cast<uint32_t>(this->counters->GetUavIndex());
        c.update_list_uav = static_cast<uint32_t>(this->update_list->GetUavIndex());
        const Rhi::Buffer& samples = this->use_gpu_samples ? *this->gpu_samples : *this->sample_table;
        c.sample_buffer_srv = static_cast<uint32_t>(samples.GetSrvIndex());
        c.sample_total = this->use_gpu_samples ? this->gpu_sample_count : this->sample_total;
        c.tlas_index = static_cast<uint32_t>(inputs.raytracing->GetTlas().GetSrvIndex());
        c.instance_table_index = inputs.raytracing->GetInstanceTableSrvIndex(inputs.raytracing_slot);
        c.material_table_index = static_cast<uint32_t>(this->material_table->GetSrvIndex());
        c.light_table_index = static_cast<uint32_t>(this->light_table->GetSrvIndex());
        c.light_count = static_cast<uint32_t>(light_count);
        c.sampler_index = static_cast<uint32_t>(Rhi::LINEAR_WRAP_SAMPLER_INDEX);
        c.sky_sh_index = static_cast<uint32_t>(this->sky_table->GetSrvIndex());
        c.frame_index = this->frame_index;
        c.mode = SURFACE_CACHE_MODE_DEFAULT;
        const uint32_t rays = std::clamp(inputs.ray_count, 1u, RAY_COUNT_MASK);
        const float warm_up = std::round(static_cast<float>(rays) * std::max(inputs.warmup_multiplier, 1.0f));
        const uint32_t warm_up_rays = std::min(static_cast<uint32_t>(warm_up), kMaxWarmUpRayCount);
        c.ray_count = rays | (std::max(warm_up_rays, rays) << RAY_COUNT_SHIFT);
        Store(c.camera_position, inputs.camera_position);
        c.clipmap_size = std::max(inputs.size, 1.0f);
        c.temporal_smoothing = std::clamp(inputs.temporal_smoothing, 0.0f, 1.0f);
        c.distance_fallback = inputs.distance_fallback ? 1u : 0u;
        c.patch_budget = std::clamp(inputs.patch_budget, 1u, this->patch_capacity);
        c.seed = 0;
        this->prepared = true;
    }

    // Record* が出す UavBarrier は、同じバッファを UAV のまま使うディスパッチどうしの順番を守る。Render Graph の
    // バリアはパスの境目の状態の遷移だけで、パスの中のディスパッチも、UAV
    // のまま続くパスどうしも見ないので、ここに残す。
    void SurfaceCache::RecordAllocate(Rhi::CommandList& commands)
    {
        if (!this->prepared)
        {
            return;
        }
        SurfaceCachePassConstants c = this->constants;
        if (!this->cleared)
        {
            // 作ったばかりのバッファの中身は決まっていないので、最初のフレームに表とカウンタを 0 にする。
            c.mode = SURFACE_CACHE_MODE_RESET;
            this->allocate->Record(commands, *this->heap, c, this->patch_capacity);
            commands.UavBarrier(*this->patches);
            commands.UavBarrier(*this->geometry);
            commands.UavBarrier(*this->counters);
            this->cleared = true;
            c.mode = SURFACE_CACHE_MODE_DEFAULT;
        }
        this->allocate->Record(commands, *this->heap, c, c.sample_total);
        commands.UavBarrier(*this->patches);
        commands.UavBarrier(*this->geometry);
        // 同じパッチのサンプルのうち番号が最小のものを代表点にする（NFR-03。スレッドの順で結果が変わらない）。
        c.mode = SURFACE_CACHE_MODE_SECOND;
        this->allocate->Record(commands, *this->heap, c, c.sample_total);
        commands.UavBarrier(*this->geometry);
    }

    void SurfaceCache::RecordSchedule(Rhi::CommandList& commands)
    {
        if (!this->prepared)
        {
            return;
        }
        SurfaceCachePassConstants c = this->constants;
        c.mode = SURFACE_CACHE_MODE_RESET;
        this->schedule->Record(commands, *this->heap, c, 1);
        commands.UavBarrier(*this->counters);
        c.mode = SURFACE_CACHE_MODE_DEFAULT;
        this->schedule->Record(commands, *this->heap, c, this->patch_capacity);
        commands.UavBarrier(*this->counters);
        commands.UavBarrier(*this->update_list);
    }

    void SurfaceCache::RecordTrace(Rhi::CommandList& commands)
    {
        if (!this->prepared)
        {
            return;
        }
        if (this->trace_reordered != nullptr)
        {
            if (this->constants.patch_budget != 0)
            {
                std::array<uint32_t, 24> values = {};
                static_assert(sizeof(this->constants) <= sizeof(values));
                std::memcpy(values.data(), &this->constants, sizeof(this->constants));
                commands.SetDescriptorHeaps(*this->heap);
                commands.SetRaytracingPipeline(*this->root, *this->trace_reordered);
                commands.SetComputeRootConstants(values);
                commands.DispatchRays(*this->trace_reordered, this->constants.patch_budget);
            }
        }
        else
        {
            this->trace->Record(commands, *this->heap, this->constants, this->constants.patch_budget);
        }
        commands.UavBarrier(*this->patches);
        // 他のパッチの放射照度を読む Trace と、書く反映を別のディスパッチにする（NFR-03）。
        SurfaceCachePassConstants c = this->constants;
        c.mode = SURFACE_CACHE_MODE_SECOND;
        this->trace->Record(commands, *this->heap, c, c.patch_budget);
        commands.UavBarrier(*this->patches);
    }

    void SurfaceCache::RecordEvict(Rhi::CommandList& commands)
    {
        if (!this->prepared)
        {
            return;
        }
        this->evict->Record(commands, *this->heap, this->constants, this->patch_capacity);
        commands.UavBarrier(*this->patches);
        this->prepared = false;
    }

    void SurfaceCache::Record(Rhi::CommandList& commands)
    {
        this->RecordAllocate(commands);
        this->RecordSchedule(commands);
        this->RecordTrace(commands);
        this->RecordEvict(commands);
    }

    void SurfaceCache::UseGpuSamples(uint32_t count) noexcept
    {
        this->use_gpu_samples = true;
        this->gpu_sample_count = std::min(count, this->max_samples);
    }

    uint32_t SurfaceCache::GetGpuSampleUavIndex() const noexcept
    {
        return static_cast<uint32_t>(this->gpu_samples->GetUavIndex());
    }

    SurfaceCacheGraphResources SurfaceCache::ImportResources(RenderGraph::RenderGraph& graph,
                                                             RenderGraph::BufferHandle acceleration_structures)
    {
        return ImportResources(graph, this, acceleration_structures);
    }

    SurfaceCacheGraphResources SurfaceCache::ImportResources(RenderGraph::RenderGraph& graph, SurfaceCache* cache,
                                                             RenderGraph::BufferHandle acceleration_structures)
    {
        const RenderGraph::ImportedBufferDesc desc{.initial_state = Rhi::ResourceState::UnorderedAccess,
                                                   .final_state = Rhi::ResourceState::UnorderedAccess};
        const SurfaceCacheGraphResources resources{.patches = graph.ImportBuffer("SCGI Patches", desc),
                                                   .geometry = graph.ImportBuffer("SCGI Geometry", desc),
                                                   .counters = graph.ImportBuffer("SCGI Counters", desc),
                                                   .update_list = graph.ImportBuffer("SCGI Update List", desc),
                                                   .gpu_samples = graph.ImportBuffer("SCGI Samples", desc),
                                                   .acceleration_structures = acceleration_structures,
                                                   .environment_sh9 = {}};
        if (cache != nullptr)
        {
            graph.SetImportedBuffer(resources.patches, *cache->patches);
            graph.SetImportedBuffer(resources.geometry, *cache->geometry);
            graph.SetImportedBuffer(resources.counters, *cache->counters);
            graph.SetImportedBuffer(resources.update_list, *cache->update_list);
            graph.SetImportedBuffer(resources.gpu_samples, *cache->gpu_samples);
        }
        return resources;
    }

    // Prepare は実行時（前のパスの中）に呼ばれることがあるので、ここでは prepared を見ない。Record* が見る。
    void SurfaceCache::AddPasses(RenderGraph::RenderGraph& graph, const SurfaceCacheGraphResources& resources)
    {
        AddPasses(graph, this, resources);
    }

    void SurfaceCache::AddPasses(RenderGraph::RenderGraph& graph, SurfaceCache* cache,
                                 const SurfaceCacheGraphResources& resources)
    {
        // 4 つとも Compute だけなので、async compute のキューで動かす。シェーダが RWStructuredBuffer で開くバッファは
        // 書き、StructuredBuffer と TLAS は読み。別のキューのパスとの順番は、この宣言から決まる。
        using RenderGraph::Access;
        using Builder = RenderGraph::RenderGraphBuilder;
        const auto begin = [](Builder& builder) {
            builder.AllowPassCulling(false);
            builder.SetQueue(RenderGraph::QueueType::Compute);
        };
        const auto allocate_setup = [begin, resources](Builder& builder) {
            begin(builder);
            builder.Read(resources.gpu_samples, Access::ComputeShaderRead);
            builder.Write(resources.patches, Access::UnorderedAccess);
            builder.Write(resources.geometry, Access::UnorderedAccess);
            builder.Write(resources.counters, Access::UnorderedAccess);
        };
        const auto schedule_setup = [begin, resources](Builder& builder) {
            begin(builder);
            builder.Write(resources.patches, Access::UnorderedAccess);
            builder.Write(resources.counters, Access::UnorderedAccess);
            builder.Write(resources.update_list, Access::UnorderedAccess);
        };
        const auto trace_setup = [begin, resources](Builder& builder) {
            begin(builder);
            builder.Read(resources.acceleration_structures, Access::AccelerationStructureRead);
            if (resources.environment_sh9.IsValid())
            {
                // シェーダは UAV の記述子で読むだけ。状態は、書くパスと同じ UnorderedAccess のまま。
                builder.Read(resources.environment_sh9, Access::UnorderedAccess);
            }
            builder.Write(resources.patches, Access::UnorderedAccess);
            builder.Write(resources.geometry, Access::UnorderedAccess);
            builder.Write(resources.counters, Access::UnorderedAccess);
            builder.Write(resources.update_list, Access::UnorderedAccess);
        };
        const auto evict_setup = [begin, resources](Builder& builder) {
            begin(builder);
            builder.Write(resources.patches, Access::UnorderedAccess);
        };
        graph.AddPass("SurfaceCacheAllocate", allocate_setup, [cache](RenderGraph::RenderGraphContext& context) {
            cache->RecordAllocate(context.GetCommandList());
        });
        graph.AddPass("SurfaceCacheSchedule", schedule_setup, [cache](RenderGraph::RenderGraphContext& context) {
            cache->RecordSchedule(context.GetCommandList());
        });
        graph.AddPass("SurfaceCacheTrace", trace_setup, [cache](RenderGraph::RenderGraphContext& context) {
            cache->RecordTrace(context.GetCommandList());
        });
        graph.AddPass("SurfaceCacheEvict", evict_setup, [cache](RenderGraph::RenderGraphContext& context) {
            cache->RecordEvict(context.GetCommandList());
        });
    }
}
