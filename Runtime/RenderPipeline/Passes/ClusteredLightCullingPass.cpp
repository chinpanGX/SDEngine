#include "pch.h"

#include "RenderPipeline/Passes/ClusteredLightCullingPass.h"

#include <array>
#include <cstring>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

namespace SDEngine::RenderPipeline
{
    namespace Rhi = RenderHardwareInterface;

    namespace
    {
        // 捨てた数の読み戻しは、バッファの先頭のこの大きさだけ写す（カウンタは先頭の uint 1 つ。残りは詰め物）。
        constexpr uint64_t DROPPED_READBACK_BYTES = CLUSTER_COUNTS_OFFSET;

        Result<std::unique_ptr<Rhi::ComputePipelineState>> CreateComputePipeline(Rhi::Device& device,
                                                                                 const Rhi::RootSignature& root,
                                                                                 Rhi::ShaderCompiler& compiler,
                                                                                 const std::filesystem::path& file,
                                                                                 const char* entry)
        {
            auto shader = compiler.Compile(file, entry, Rhi::ShaderStage::Compute);
            if (!shader)
            {
                LogError(shader.error().message);
                return std::unexpected(E_FAIL);
            }
            return Rhi::ComputePipelineState::Create(device, root, *shader);
        }
    }

    ClusteredLightCuller::ClusteredLightCuller() = default;
    ClusteredLightCuller::~ClusteredLightCuller() = default;

    Result<std::unique_ptr<ClusteredLightCuller>> ClusteredLightCuller::Create(Rhi::Device& device,
                                                                               Rhi::DescriptorHeap& heap,
                                                                               const Rhi::RootSignature& root,
                                                                               uint32_t frame_count)
    {
        std::unique_ptr<ClusteredLightCuller> culler(new ClusteredLightCuller());
        auto buffer = Rhi::Buffer::Create(
            device,
            {.size_bytes = CLUSTER_BUFFER_SIZE, .heap = Rhi::BufferHeap::Default, .allow_unordered_access = true});
        if (!buffer)
        {
            return std::unexpected(buffer.error());
        }
        culler->buffer = std::move(*buffer);
        if (const auto srv = culler->buffer->CreateSrv(heap); !srv)
        {
            return std::unexpected(srv.error());
        }
        if (const auto uav = culler->buffer->CreateUav(heap); !uav)
        {
            return std::unexpected(uav.error());
        }

        const auto directory = Rhi::GetShaderDirectory();
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        const auto file = *directory / "ClusteredLightCulling.hlsl";
        auto clear = CreateComputePipeline(device, root, compiler, file, "ClearMain");
        if (!clear)
        {
            return std::unexpected(clear.error());
        }
        culler->clear_pipeline = std::move(*clear);
        auto cull = CreateComputePipeline(device, root, compiler, file, "CSMain");
        if (!cull)
        {
            return std::unexpected(cull.error());
        }
        culler->cull_pipeline = std::move(*cull);

        for (uint32_t index = 0; index < frame_count; ++index)
        {
            auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, DROPPED_READBACK_BYTES);
            if (!readback)
            {
                return std::unexpected(readback.error());
            }
            culler->readbacks.push_back(std::move(*readback));
        }
        culler->slot_written.assign(frame_count, 0);
        return culler;
    }

    Rhi::DescriptorIndex ClusteredLightCuller::GetSrvIndex() const noexcept
    {
        return this->buffer->GetSrvIndex();
    }

    void ClusteredLightCuller::Record(Rhi::CommandList& commands, const Rhi::RootSignature& root,
                                      Rhi::DescriptorIndex ring_index, uint32_t constants_offset,
                                      uint32_t lights_offset, uint32_t slot)
    {
        Check(slot < this->readbacks.size(), "捨てた数の読み戻しの枠の番号が範囲の外");
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {};
        values[0] = ring_index;
        values[1] = constants_offset;
        values[2] = lights_offset;
        values[3] = this->buffer->GetUavIndex();

        commands.TransitionBuffer(*this->buffer, this->state, Rhi::ResourceState::UnorderedAccess);
        // 毎フレームの最初に、捨てた数のカウンタを 0 にする。
        commands.SetComputePipeline(root, *this->clear_pipeline);
        commands.SetComputeRootConstants(values);
        commands.Dispatch(1, 1, 1);
        commands.UavBarrier(*this->buffer);
        commands.SetComputePipeline(root, *this->cull_pipeline);
        commands.SetComputeRootConstants(values);
        commands.Dispatch((CLUSTER_COUNT + 63) / 64, 1, 1);
        // 捨てた数を読み戻す（UAV から、コピー元を経て UAV へ戻る）。
        commands.CopyBufferToReadback(*this->buffer, *this->readbacks[slot]);
        this->slot_written[slot] = 1;
        commands.TransitionBuffer(*this->buffer, Rhi::ResourceState::UnorderedAccess,
                                  Rhi::ResourceState::AllShaderResource);
        this->state = Rhi::ResourceState::AllShaderResource;
    }

    void ClusteredLightCuller::RecordCopyToReadback(Rhi::CommandList& commands, const Rhi::ReadbackBuffer& readback)
    {
        commands.TransitionBuffer(*this->buffer, this->state, Rhi::ResourceState::UnorderedAccess);
        commands.CopyBufferToReadback(*this->buffer, readback);
        commands.TransitionBuffer(*this->buffer, Rhi::ResourceState::UnorderedAccess,
                                  Rhi::ResourceState::AllShaderResource);
        this->state = Rhi::ResourceState::AllShaderResource;
    }

    void ClusteredLightCuller::CollectSlot(uint32_t slot)
    {
        Check(slot < this->readbacks.size(), "捨てた数の読み戻しの枠の番号が範囲の外");
        if (this->slot_written[slot] == 0)
        {
            return;
        }
        // 確保しない読み戻し（毎フレーム呼ぶ）。
        std::array<uint8_t, DROPPED_READBACK_BYTES> bytes;
        if (!this->readbacks[slot]->ReadInto(bytes))
        {
            return;
        }
        std::memcpy(&this->stats.dropped_light_count, bytes.data() + CLUSTER_DROPPED_OFFSET, sizeof(uint32_t));
        this->stats.is_valid = true;
    }

    void AddClusteredLightCullingPass(RenderGraph::RenderGraph& graph, DeferredPassData& data)
    {
        // Record は、UAV にして書いたあと、読む状態に戻して終わる。テストはグラフを使わずに Record を呼ぶので、
        // バリアは Record に残す。グラフには、パスの外ではいつも読む状態のバッファとして取り込む（最初のフレームの
        // 作ったときの状態からの遷移も Record が出す）。
        data.graph_inputs.clusters =
            graph.ImportBuffer("Cluster Light Lists", {.initial_state = Rhi::ResourceState::AllShaderResource,
                                                       .final_state = Rhi::ResourceState::AllShaderResource});
        graph.SetImportedBuffer(data.graph_inputs.clusters, data.cluster_culler->GetBuffer());
        DeferredPassData* pass_data = &data;
        graph.AddPass(
            "Clustered Light Culling",
            [pass_data](RenderGraph::RenderGraphBuilder& builder) {
                builder.AllowPassCulling(false);
                // 書く宣言で、読むパスがこのパスを待つ。状態はパスの前後で変わらないので、読む状態を渡す。
                builder.Write(pass_data->graph_inputs.clusters, RenderGraph::Access::ComputeShaderRead);
            },
            [pass_data](RenderGraph::RenderGraphContext& context) {
                const DeferredPassData& d = *pass_data;
                Rhi::CommandList& commands = context.GetCommandList();
                commands.SetDescriptorHeaps(*d.heap);
                d.cluster_culler->Record(commands, *d.root, d.ring_index, d.cluster_constants_offset,
                                         d.punctual_lights_offset, d.cluster_slot);
            });
    }
}
