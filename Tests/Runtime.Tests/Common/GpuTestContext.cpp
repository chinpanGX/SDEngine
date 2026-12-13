#include "Common/GpuTestContext.h"

#include <array>

#include <doctest/doctest.h>

#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"

namespace SDEngine::Tests
{
    namespace Rhi = SDEngine::RenderHardwareInterface;

    GpuTestContext::GpuTestContext(const GpuTestContextOptions& options)
    {
        auto created_device = Rhi::Device::Create(
            {.enable_debug_layer = true, .enable_gpu_based_validation = options.enable_gpu_based_validation});
        REQUIRE(created_device.has_value());
        this->device = std::move(*created_device);
        auto created_heap = Rhi::DescriptorHeap::Create(*this->device);
        REQUIRE(created_heap.has_value());
        this->heap = std::move(*created_heap);
        auto created_root = Rhi::RootSignature::Create(*this->device);
        REQUIRE(created_root.has_value());
        this->root = std::move(*created_root);
        const auto directory = Rhi::GetShaderDirectory();
        REQUIRE(directory.has_value());
        this->shader_directory = *directory;
    }

    GpuTestContext::~GpuTestContext()
    {
        // バッファなどを壊す前に、GPU の作業を終える。
        if (this->device)
        {
            (void)this->device->WaitForIdle();
            // 個々のテストが書き忘れても、Debug Layer のエラーと警告を見逃さない。
            CHECK(this->device->GetDebugMessageCount() == 0);
        }
    }

    std::filesystem::path GpuTestContext::GetShaderPath(std::string_view file_name) const
    {
        return this->shader_directory / std::string(file_name);
    }

    std::vector<std::byte> RunComputeAndReadBackBytes(GpuTestContext& gpu, std::string_view shader_file,
                                                      std::span<const std::byte> input, uint32_t input_stride,
                                                      uint32_t output_stride, uint32_t count)
    {
        REQUIRE(count > 0);
        REQUIRE(input.size() == static_cast<size_t>(input_stride) * count);
        Rhi::Device& device = gpu.GetDevice();

        const auto shader =
            gpu.GetCompiler().Compile(gpu.GetShaderPath(shader_file), "CSMain", Rhi::ShaderStage::Compute);
        if (!shader)
        {
            FAIL(shader.error().message);
        }
        const auto pipeline = Rhi::ComputePipelineState::Create(device, gpu.GetRootSignature(), *shader);
        REQUIRE(pipeline.has_value());

        // 入力はアップロード用のバッファに書き、そのまま SRV で読む。
        const auto input_buffer = Rhi::Buffer::Create(
            device, {.size_bytes = input.size(), .heap = Rhi::BufferHeap::Upload, .stride = input_stride});
        REQUIRE(input_buffer.has_value());
        std::memcpy((*input_buffer)->Map().data(), input.data(), input.size());
        REQUIRE((*input_buffer)->CreateSrv(gpu.GetHeap()).has_value());

        const uint64_t output_bytes = static_cast<uint64_t>(output_stride) * count;
        const auto output_buffer = Rhi::Buffer::Create(device, {.size_bytes = output_bytes,
                                                                .heap = Rhi::BufferHeap::Default,
                                                                .stride = output_stride,
                                                                .allow_unordered_access = true});
        REQUIRE(output_buffer.has_value());
        REQUIRE((*output_buffer)->CreateUav(gpu.GetHeap()).has_value());
        const auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, output_bytes);
        REQUIRE(readback.has_value());

        const auto commands = Rhi::CommandList::Create(device);
        REQUIRE(commands.has_value());
        REQUIRE((*commands)->Begin().has_value());
        (*commands)->SetDescriptorHeaps(gpu.GetHeap());
        (*commands)->SetComputePipeline(gpu.GetRootSignature(), **pipeline);
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
        constants[0] = (*input_buffer)->GetSrvIndex();
        constants[1] = (*output_buffer)->GetUavIndex();
        constants[2] = count;
        (*commands)->SetComputeRootConstants(constants);
        (*commands)->Dispatch((count + 63) / 64, 1, 1);
        (*commands)->CopyBufferToReadback(**output_buffer, **readback);
        REQUIRE((*commands)->End().has_value());
        REQUIRE(device.ExecuteAndWait(**commands).has_value());

        const auto bytes = (*readback)->Read();
        REQUIRE(bytes.has_value());
        std::vector<std::byte> result(bytes->size());
        std::memcpy(result.data(), bytes->data(), bytes->size());
        return result;
    }
}
