#include "pch.h"

#include "RenderPipeline/FrameStatistics.h"

#include <array>
#include <bit>
#include <cstring>

#include "Core/Log.h"
#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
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
        // NaN の数、Inf の数、平均輝度（float のビット）、詰め物。
        constexpr uint64_t RESULT_SIZE = 16;
    }

    FrameStatistics::FrameStatistics() = default;
    FrameStatistics::~FrameStatistics() = default;

    Result<std::unique_ptr<FrameStatistics>> FrameStatistics::Create(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                                     const Rhi::RootSignature& root)
    {
        std::unique_ptr<FrameStatistics> result(new FrameStatistics());
        auto buffer = Rhi::Buffer::Create(
            device, {.size_bytes = RESULT_SIZE, .heap = Rhi::BufferHeap::Default, .allow_unordered_access = true});
        if (!buffer)
        {
            return std::unexpected(buffer.error());
        }
        result->buffer = std::move(*buffer);
        if (const auto uav = result->buffer->CreateUav(heap); !uav)
        {
            return std::unexpected(uav.error());
        }
        auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, RESULT_SIZE);
        if (!readback)
        {
            return std::unexpected(readback.error());
        }
        result->readback = std::move(*readback);
        const auto directory = Rhi::GetShaderDirectory();
        if (!directory)
        {
            return std::unexpected(directory.error());
        }
        Rhi::ShaderCompiler compiler;
        auto shader = compiler.Compile(*directory / "FrameStatistics.hlsl", "CSMain", Rhi::ShaderStage::Compute);
        if (!shader)
        {
            LogError(shader.error().message);
            return std::unexpected(E_FAIL);
        }
        auto pipeline = Rhi::ComputePipelineState::Create(device, root, *shader);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        result->pipeline = std::move(*pipeline);
        return result;
    }

    void FrameStatistics::Record(Rhi::CommandList& commands, const Rhi::RootSignature& root,
                                 Rhi::DescriptorIndex color_srv, uint32_t width, uint32_t height)
    {
        if (!this->is_unordered_access)
        {
            commands.TransitionBuffer(*this->buffer, Rhi::ResourceState::Common, Rhi::ResourceState::UnorderedAccess);
            this->is_unordered_access = true;
        }
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> values = {};
        values[0] = this->buffer->GetUavIndex();
        values[1] = color_srv;
        values[2] = width;
        values[3] = height;
        commands.SetComputePipeline(root, *this->pipeline);
        commands.SetComputeRootConstants(values);
        commands.Dispatch(1, 1, 1);
        commands.UavBarrier(*this->buffer);
        // UAV のままコピー元にする（ExposureState と同じ扱い）。
        commands.CopyBufferToReadback(*this->buffer, *this->readback);
    }

    Result<FrameStatisticsResult> FrameStatistics::Read() const
    {
        std::array<uint8_t, RESULT_SIZE> bytes{};
        if (const auto read = this->readback->ReadInto(bytes); !read)
        {
            return std::unexpected(read.error());
        }
        FrameStatisticsResult result;
        std::memcpy(&result.nan_count, bytes.data(), 4);
        std::memcpy(&result.inf_count, bytes.data() + 4, 4);
        std::memcpy(&result.mean_luminance, bytes.data() + 8, 4);
        return result;
    }

    void AddFrameStatisticsPass(RenderGraph::RenderGraph& graph, FrameStatistics& statistics, Rhi::DescriptorHeap& heap,
                                const Rhi::RootSignature& root, RenderGraph::TextureHandle color, uint32_t width,
                                uint32_t height)
    {
        FrameStatistics* state = &statistics;
        Rhi::DescriptorHeap* heap_pointer = &heap;
        const Rhi::RootSignature* root_pointer = &root;
        graph.AddPass(
            "Frame Statistics",
            [color](RenderGraph::RenderGraphBuilder& builder) {
                builder.Read(color, RenderGraph::Access::ComputeShaderRead);
                builder.AllowPassCulling(false);
            },
            [state, heap_pointer, root_pointer, color, width, height](RenderGraph::RenderGraphContext& context) {
                context.GetCommandList().SetDescriptorHeaps(*heap_pointer);
                state->Record(context.GetCommandList(), *root_pointer, context.GetSrvIndex(color), width, height);
            });
    }
}
