#include "pch.h"

#include "RenderPipeline/SurfaceCache/SurfaceCacheResolver.h"

#include <utility>

#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Passes/SurfaceCachePass.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        constexpr Rhi::Format RESOLVE_FORMAT = Rhi::Format::Rgba16Float;

        // 持続テクスチャを、UAV のまま取り込む（パスの間の遷移は RenderGraph が入れる）。作った直後は CopyDest
        // （Texture::CreateStorage2D の初期状態）なので、最初のフレームだけ CopyDest から取り込む。
        RenderGraph::TextureHandle ImportStorage(RenderGraph::RenderGraph& graph, const char* name,
                                                 Rhi::Texture& texture, uint32_t width, uint32_t height)
        {
            const bool fresh = texture.GetState() == Rhi::ToD3D12State(Rhi::ResourceState::CopyDest);
            const RenderGraph::TextureHandle handle = graph.ImportTexture(
                name, {.width = width,
                       .height = height,
                       .format = RESOLVE_FORMAT,
                       .initial_state = fresh ? Rhi::ResourceState::CopyDest : Rhi::ResourceState::UnorderedAccess,
                       .final_state = Rhi::ResourceState::UnorderedAccess});
            graph.SetImportedTexture(handle, texture);
            return handle;
        }

        Result<std::unique_ptr<Rhi::Texture>> CreateStorage(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                            uint32_t width, uint32_t height)
        {
            auto texture = Rhi::Texture::CreateStorage2D(device, width, height, RESOLVE_FORMAT);
            if (!texture)
            {
                return std::unexpected(texture.error());
            }
            if (auto uav = (*texture)->CreateUav(heap); !uav)
            {
                return std::unexpected(uav.error());
            }
            if (auto srv = (*texture)->CreateSrv(heap); !srv)
            {
                return std::unexpected(srv.error());
            }
            return std::move(*texture);
        }

        // SurfaceCache の定数のうち、Resolve の系統が読む欄を写す。
        void CopyCacheConstants(const SurfaceCachePassConstants& from, SurfaceCacheResolveConstants& to) noexcept
        {
            to.patch_table_uav = from.patch_table_uav;
            to.sky_sh_index = from.sky_sh_index;
            to.camera_position[0] = from.camera_position[0];
            to.camera_position[1] = from.camera_position[1];
            to.camera_position[2] = from.camera_position[2];
            to.clipmap_size = from.clipmap_size;
        }
    }

    Result<std::unique_ptr<SurfaceCacheResolver>> SurfaceCacheResolver::Create(
        Rhi::Device& device, Rhi::DescriptorHeap& heap, const Rhi::RootSignature& root, Rhi::ShaderCompiler& compiler,
        const std::filesystem::path& shader_directory)
    {
        std::unique_ptr<SurfaceCacheResolver> resolver(new SurfaceCacheResolver());
        resolver->device = &device;
        resolver->heap = &heap;
        const std::pair<std::unique_ptr<SurfaceCacheResolvePass>*, const char*> passes[] = {
            {&resolver->resolve, "Resolve.hlsl"},      {&resolver->a_trous, "ATrous.hlsl"},
            {&resolver->temporal, "Temporal.hlsl"},    {&resolver->upsample, "Upsample.hlsl"},
            {&resolver->gather, "GatherSamples.hlsl"},
        };
        for (const auto& [pass, file] : passes)
        {
            auto created = SurfaceCacheResolvePass::Create(device, root, compiler, shader_directory / file);
            if (!created)
            {
                return std::unexpected(created.error());
            }
            *pass = std::move(*created);
        }
        return resolver;
    }

    SurfaceCacheResolver::~SurfaceCacheResolver() = default;

    void SurfaceCacheResolver::AddGatherPass(RenderGraph::RenderGraph& graph, SurfaceCache& cache,
                                             const SurfaceCacheGraphResources& resources,
                                             const SurfaceCacheResolveInputs& inputs)
    {
        const uint32_t half_width = (inputs.width + 1) / 2;
        const uint32_t half_height = (inputs.height + 1) / 2;
        this->gather_constants = {};
        this->gather_constants.frame_ring_index = inputs.ring_index;
        this->gather_constants.frame_ring_offset = inputs.frame_offset;
        this->gather_constants.output_width = half_width;
        this->gather_constants.output_height = half_height;
        this->gather_constants.input_width = half_width;
        this->gather_constants.input_height = half_height;
        const RenderGraph::TextureHandle depth = inputs.depth;
        const RenderGraph::TextureHandle normal = inputs.normal;
        const RenderGraph::BufferHandle gpu_samples = resources.gpu_samples;
        SurfaceCache* cache_pointer = &cache;
        graph.AddPass(
            "SurfaceCacheGatherSamples",
            [=](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(depth, RenderGraph::Access::ComputeShaderRead);
                builder.Read(normal, RenderGraph::Access::ComputeShaderRead);
                builder.Write(gpu_samples, RenderGraph::Access::UnorderedAccess);
                builder.AllowPassCulling(false);
            },
            [this, cache_pointer, depth, normal](RenderGraph::RenderGraphContext& context) {
                SurfaceCacheResolveConstants& constants = this->gather_constants;
                CopyCacheConstants(cache_pointer->GetConstants(), constants);
                constants.depth_srv = context.GetSrvIndex(depth);
                constants.normal_srv = context.GetSrvIndex(normal);
                constants.output_uav = cache_pointer->GetGpuSampleUavIndex();
                this->gather->Record(context.GetCommandList(), *this->heap, constants);
            });
    }

    void SurfaceCacheResolver::InvalidateHistory() noexcept
    {
        this->history_valid = false;
    }

    Rhi::Texture* SurfaceCacheResolver::GetOutput() const noexcept
    {
        return this->output.get();
    }

    Result<void> SurfaceCacheResolver::EnsureTextures(uint32_t full_width, uint32_t full_height)
    {
        if (this->output && this->width == full_width && this->height == full_height)
        {
            return {};
        }
        const uint32_t half_width = (full_width + 1) / 2;
        const uint32_t half_height = (full_height + 1) / 2;
        std::array<std::unique_ptr<Rhi::Texture>*, 5> targets = {&this->half[0], &this->half[1], &this->history[0],
                                                                 &this->history[1], &this->output};
        for (uint32_t index = 0; index < targets.size(); ++index)
        {
            const bool full = index == targets.size() - 1;
            auto created = CreateStorage(*this->device, *this->heap, full ? full_width : half_width,
                                         full ? full_height : half_height);
            if (!created)
            {
                return std::unexpected(created.error());
            }
            if (*targets[index])
            {
                this->retired.push_back(std::move(*targets[index]));
            }
            *targets[index] = std::move(*created);
        }
        this->width = full_width;
        this->height = full_height;
        this->history_valid = false;
        return {};
    }

    Result<RenderGraph::TextureHandle> SurfaceCacheResolver::AddPasses(RenderGraph::RenderGraph& graph,
                                                                       const SurfaceCache& cache,
                                                                       const SurfaceCacheGraphResources& resources,
                                                                       const SurfaceCacheResolveInputs& inputs,
                                                                       const SurfaceCacheResolveSettings& settings)
    {
        if (auto ensured = this->EnsureTextures(inputs.width, inputs.height); !ensured)
        {
            return std::unexpected(ensured.error());
        }
        const uint32_t half_width = (inputs.width + 1) / 2;
        const uint32_t half_height = (inputs.height + 1) / 2;
        const uint32_t current = this->history_index;
        const uint32_t previous = 1 - current;

        const SurfaceCachePassConstants& cache_constants = cache.GetConstants();
        SurfaceCacheResolveConstants base;
        CopyCacheConstants(cache_constants, base);
        base.frame_ring_index = inputs.ring_index;
        base.frame_ring_offset = inputs.frame_offset;
        base.depth_relative_sigma = settings.depth_relative_sigma;
        base.normal_power = settings.normal_power;
        base.temporal_alpha = settings.temporal_alpha;
        base.intensity = settings.intensity;

        const std::array<RenderGraph::TextureHandle, 2> half_handles = {
            ImportStorage(graph, "SCGI Half A", *this->half[0], half_width, half_height),
            ImportStorage(graph, "SCGI Half B", *this->half[1], half_width, half_height)};
        const RenderGraph::TextureHandle history_current =
            ImportStorage(graph, "SCGI History", *this->history[current], half_width, half_height);
        const RenderGraph::TextureHandle history_previous =
            ImportStorage(graph, "SCGI History Previous", *this->history[previous], half_width, half_height);
        const RenderGraph::TextureHandle output_handle =
            ImportStorage(graph, "SCGI Irradiance", *this->output, inputs.width, inputs.height);

        Rhi::DescriptorHeap* heap_pointer = this->heap;
        const SurfaceCache* cache_pointer = &cache;
        // Resolve、À-Trous×N、Temporal、Upsample の数だけ先に確保し、要素のアドレスを変えない。
        this->pass_constants.assign(3 + settings.a_trous_iterations, SurfaceCacheResolveConstants{});
        uint32_t pass_index = 0;
        // 1 つの compute のパスを足す。input と history は読むだけ、output に UAV で書く。patches は、パッチの表を
        // 読むパスだけが渡す（ほかは無効のハンドル）。パッチの表を読むパスは、パッチが無い画素で空の SH9 も読む。
        const auto add_pass = [&](const char* name, RenderGraph::BufferHandle patches,
                                  const SurfaceCacheResolvePass* pass, SurfaceCacheResolveConstants constants,
                                  RenderGraph::TextureHandle input, Rhi::Texture* input_texture,
                                  RenderGraph::TextureHandle history_handle, Rhi::Texture* history_texture,
                                  RenderGraph::TextureHandle output, Rhi::Texture& output_texture) {
            constants.input_srv = input_texture ? input_texture->GetSrvIndex() : 0xFFFFFFFFu;
            constants.history_srv = history_texture ? history_texture->GetSrvIndex() : 0xFFFFFFFFu;
            constants.output_uav = output_texture.GetUavIndex();
            SurfaceCacheResolveConstants* stored = &this->pass_constants[pass_index++];
            *stored = constants;
            const RenderGraph::TextureHandle depth = inputs.depth;
            const RenderGraph::TextureHandle normal = inputs.normal;
            const RenderGraph::TextureHandle motion = inputs.motion;
            graph.AddPass(
                name,
                [=](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(inputs.depth, RenderGraph::Access::ComputeShaderRead);
                    builder.Read(inputs.normal, RenderGraph::Access::ComputeShaderRead);
                    if (inputs.motion.IsValid())
                    {
                        builder.Read(inputs.motion, RenderGraph::Access::ComputeShaderRead);
                    }
                    if (input.IsValid())
                    {
                        builder.Read(input, RenderGraph::Access::ComputeShaderRead);
                    }
                    if (history_handle.IsValid())
                    {
                        builder.Read(history_handle, RenderGraph::Access::ComputeShaderRead);
                    }
                    if (patches.IsValid())
                    {
                        // シェーダは UAV の記述子で読むだけ。状態は、キャッシュの更新のパスと同じ UnorderedAccess。
                        builder.Read(patches, RenderGraph::Access::UnorderedAccess);
                        if (resources.environment_sh9.IsValid())
                        {
                            builder.Read(resources.environment_sh9, RenderGraph::Access::UnorderedAccess);
                        }
                    }
                    builder.Write(output, RenderGraph::Access::UnorderedAccess);
                    builder.AllowPassCulling(false);
                },
                [stored, pass, heap_pointer, cache_pointer, depth, normal,
                 motion](RenderGraph::RenderGraphContext& context) {
                    // SurfaceCache::Prepare は実行時のパスで動くので、パッチ表とカメラはここで取り直す。
                    CopyCacheConstants(cache_pointer->GetConstants(), *stored);
                    stored->depth_srv = context.GetSrvIndex(depth);
                    stored->normal_srv = context.GetSrvIndex(normal);
                    stored->motion_srv = motion.IsValid() ? context.GetSrvIndex(motion) : 0xFFFFFFFFu;
                    pass->Record(context.GetCommandList(), *heap_pointer, *stored);
                });
        };

        SurfaceCacheResolveConstants half_constants = base;
        half_constants.output_width = half_width;
        half_constants.output_height = half_height;
        half_constants.input_width = half_width;
        half_constants.input_height = half_height;
        add_pass("SurfaceCacheResolve", resources.patches, this->resolve.get(), half_constants, {}, nullptr, {},
                 nullptr, half_handles[0], *this->half[0]);
        uint32_t source = 0;
        for (uint32_t iteration = 0; iteration < settings.a_trous_iterations; ++iteration)
        {
            SurfaceCacheResolveConstants a_trous_constants = half_constants;
            a_trous_constants.step = 1u << iteration;
            add_pass("SurfaceCacheATrous", {}, this->a_trous.get(), a_trous_constants, half_handles[source],
                     this->half[source].get(), {}, nullptr, half_handles[1 - source], *this->half[1 - source]);
            source = 1 - source;
        }
        SurfaceCacheResolveConstants temporal_constants = half_constants;
        temporal_constants.history_valid = this->history_valid ? 1u : 0u;
        add_pass("SurfaceCacheTemporal", {}, this->temporal.get(), temporal_constants, half_handles[source],
                 this->half[source].get(), history_previous, this->history[previous].get(), history_current,
                 *this->history[current]);
        SurfaceCacheResolveConstants upsample_constants = base;
        upsample_constants.output_width = inputs.width;
        upsample_constants.output_height = inputs.height;
        upsample_constants.input_width = half_width;
        upsample_constants.input_height = half_height;
        add_pass("SurfaceCacheUpsample", {}, this->upsample.get(), upsample_constants, history_current,
                 this->history[current].get(), {}, nullptr, output_handle, *this->output);

        this->history_index = previous;
        this->history_valid = true;
        return output_handle;
    }
}
