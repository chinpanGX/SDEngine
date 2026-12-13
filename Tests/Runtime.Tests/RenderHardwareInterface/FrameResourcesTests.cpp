#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>

#include <d3d12.h>
#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "Common/Tolerances.h"
#include "Core/ProcessMemory.h"
#include "RenderHardwareInterface/CommandAllocatorPool.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Fence.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/MemoryAllocator.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;

    constexpr uint32_t SIZE = 256;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
    constexpr std::array<float, 24> VERTICES = {-0.75f, 0.75f, 0, 1, 1, 0,      0, 1, 0.75f, 0.5f, 0, 1,
                                                0,      1,     0, 1, 0, -0.75f, 0, 1, 0,     0,    1, 1};
    constexpr uint32_t FRAME_COUNT = 1000;
    constexpr uint32_t MEASURED_FRAME = 100;
    // 上限は 8 MB。
    constexpr uint64_t PRIVATE_BYTES_GROWTH_LIMIT = 8 * 1024 * 1024;

    // フレーム 100 と 1000 の、D3D12MA の統計とプライベートバイト数を比べる。
    void RunFrames(uint32_t frames_in_flight)
    {
        const auto device = Rhi::Device::Create({.enable_debug_layer = true});
        REQUIRE(device.has_value());
        const auto directory = Rhi::GetShaderDirectory();
        REQUIRE(directory.has_value());
        Rhi::ShaderCompiler compiler;
        const auto vertex = compiler.Compile(*directory / "Triangle.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
        const auto pixel = compiler.Compile(*directory / "Triangle.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
        REQUIRE(vertex.has_value());
        REQUIRE(pixel.has_value());
        const auto heap = Rhi::DescriptorHeap::Create(**device);
        REQUIRE(heap.has_value());
        const auto root = Rhi::RootSignature::Create(**device);
        REQUIRE(root.has_value());
        const auto pipeline =
            Rhi::GraphicsPipelineState::Create(**device, **root, *vertex, *pixel, Rhi::Format::Rgba8Unorm);
        REQUIRE(pipeline.has_value());
        const auto target =
            Rhi::Texture::CreateRenderTarget(**device, SIZE, SIZE, Rhi::Format::Rgba8Unorm, CLEAR_COLOR);
        REQUIRE(target.has_value());
        const auto readback = Rhi::ReadbackBuffer::Create(**device, **target);
        REQUIRE(readback.has_value());
        const auto frames = Rhi::FrameResources::Create(**device, frames_in_flight);
        REQUIRE(frames.has_value());
        CHECK((*frames)->GetFrameCount() == frames_in_flight);

        Rhi::MemoryStatistics at_frame_100 = {};
        uint64_t private_bytes_at_100 = 0;
        for (uint32_t frame = 1; frame <= FRAME_COUNT; ++frame)
        {
            REQUIRE((*frames)->BeginFrame().has_value());
            const auto constants = (*frames)->GetUploadRing().Allocate(256);
            REQUIRE(constants.has_value());
            std::ranges::fill(constants->data, static_cast<std::byte>(frame & 0xFF));

            Rhi::CommandList& commands = (*frames)->GetCommandList();
            commands.ClearRenderTarget(**target, CLEAR_COLOR);
            commands.SetDescriptorHeaps(**heap);
            commands.SetPipeline(**root, **pipeline, **target);
            commands.SetRootConstants(VERTICES);
            commands.SetViewportAndScissor(SIZE, SIZE);
            commands.Draw(3);
            commands.CopyTextureToReadback(**target, **readback);
            REQUIRE((*frames)->EndFrame().has_value());

            if (frame == MEASURED_FRAME)
            {
                at_frame_100 = (*device)->GetMemoryAllocator().GetStatistics();
                private_bytes_at_100 = SDEngine::GetPrivateBytes();
            }
        }
        REQUIRE((*frames)->WaitIdle().has_value());

        const auto at_frame_1000 = (*device)->GetMemoryAllocator().GetStatistics();
        CHECK(at_frame_1000.allocation_bytes == at_frame_100.allocation_bytes);
        CHECK(at_frame_1000.allocation_count == at_frame_100.allocation_count);
        CHECK(at_frame_100.allocation_count > 0);

        // 減ることもあるので、符号なしの引き算をしない。
        const uint64_t private_bytes_at_1000 = SDEngine::GetPrivateBytes();
        const uint64_t growth =
            private_bytes_at_1000 > private_bytes_at_100 ? private_bytes_at_1000 - private_bytes_at_100 : 0;
        MESSAGE("private bytes growth (frame 100 -> 1000, ", frames_in_flight, " frames in flight): ", growth,
                " bytes (at 100: ", private_bytes_at_100, ", at 1000: ", private_bytes_at_1000, ")");
        CHECK(growth <= PRIVATE_BYTES_GROWTH_LIMIT);

        // 描いた画像が壊れていないことも確かめる（重心の色。三角形のテストと同じ）。
        const auto pixels = (*readback)->Read();
        REQUIRE(pixels.has_value());
        constexpr std::array<int32_t, 4> CENTROID = {85, 85, 85, 255};
        const double tolerance = SDEngine::Tests::GetTolerance("triangle.centroid_color_error");
        for (uint32_t channel = 0; channel < CENTROID.size(); ++channel)
        {
            CHECK(std::abs((*pixels)[4 * (106 * SIZE + 128) + channel] - CENTROID[channel]) <= tolerance);
        }
        CHECK((*device)->GetDebugMessageCount() == 0);
    }
}

TEST_CASE("1000 frames keep D3D12MA statistics identical between frame 100 and frame 1000")
{
    RunFrames(Rhi::FrameResources::DEFAULT_FRAME_COUNT);
}

TEST_CASE("FrameResources runs 1000 frames with 3 frames in flight as well")
{
    RunFrames(3);
}

TEST_CASE("Fence reports signal values in order and waits until the GPU passes them")
{
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    Rhi::Fence& fence = (*device)->GetFence();

    const auto first = fence.Signal(*(*device)->GetDirectQueue());
    const auto second = fence.Signal(*(*device)->GetDirectQueue());
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(*second == *first + 1);
    REQUIRE(fence.Wait(*second).has_value());
    CHECK(fence.GetCompletedValue() >= *second);
    // 過ぎた値を待っても返ってくる。
    CHECK(fence.Wait(*first).has_value());
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("CommandAllocatorPool reuses an allocator only after the GPU passed its fence value")
{
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto pool = Rhi::CommandAllocatorPool::Create(*(*device)->GetD3D12Device(), 2);
    REQUIRE(pool.has_value());

    auto first = (*pool)->Acquire(0);
    REQUIRE(first.has_value());
    ID3D12CommandAllocator* first_pointer = first->Get();
    (*pool)->Release(std::move(*first), 5);

    // 値 5 を過ぎていないうちは、新しく作る。
    auto second = (*pool)->Acquire(4);
    REQUIRE(second.has_value());
    CHECK(second->Get() != first_pointer);
    (*pool)->Release(std::move(*second), 6);

    auto reused = (*pool)->Acquire(5);
    REQUIRE(reused.has_value());
    CHECK(reused->Get() == first_pointer);
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("UploadRingBuffer waits for the oldest frame and retries when earlier frames hold the space")
{
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto ring = Rhi::UploadRingBuffer::Create(**device, 1024);
    REQUIRE(ring.has_value());

    const auto first = (*ring)->Allocate(600);
    REQUIRE(first.has_value());
    CHECK(first->offset == 0);
    CHECK(first->data.size() == 600);
    const auto signaled = (*device)->GetFence().Signal(*(*device)->GetDirectQueue());
    REQUIRE(signaled.has_value());
    (*ring)->Retire(*signaled);

    // 前のフレームの範囲が空きを塞いでいても、Check にはならず、待ってから先頭に戻って取れる。
    const auto second = (*ring)->Allocate(600);
    REQUIRE(second.has_value());
    CHECK(second->offset == 0);
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("UploadRingBuffer hands out aligned GPU addresses inside one mapped buffer")
{
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto ring = Rhi::UploadRingBuffer::Create(**device, 4096);
    REQUIRE(ring.has_value());

    const auto first = (*ring)->Allocate(100);
    const auto second = (*ring)->Allocate(100);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(second->offset == 256);
    CHECK(second->gpu_address == first->gpu_address + 256);
    CHECK(second->data.data() == first->data.data() + 256);
    CHECK((*ring)->GetSize() == 4096);
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// フレーム数と、リングの大きさの違反は、プログラムのバグとして Check
// で止まる。プロセスが終わるので、子プロセスで確かめる。
TEST_CASE("child: FrameResources with 1 frame in flight" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto frames = Rhi::FrameResources::Create(**device, 1);
}

TEST_CASE("child: FrameResources with 4 frames in flight" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto frames = Rhi::FrameResources::Create(**device, 4);
}

TEST_CASE("child: UploadRingBuffer needing more than the ring in one frame" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto ring = Rhi::UploadRingBuffer::Create(**device, 1024);
    REQUIRE(ring.has_value());
    const auto allocation = (*ring)->Allocate(2048);
}

TEST_CASE("child: UploadRingBuffer when the current frame alone fills the ring" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    const auto device = Rhi::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto ring = Rhi::UploadRingBuffer::Create(**device, 1024);
    REQUIRE(ring.has_value());
    // 前のフレームを待っても、今のフレームの分で埋まっている。
    const auto first = (*ring)->Allocate(512, 16);
    const auto second = (*ring)->Allocate(512, 16);
    const auto third = (*ring)->Allocate(512, 16);
}

TEST_CASE("FrameResources stops with Check when the frame count is outside 2 to 3")
{
    for (const char* name :
         {"child: FrameResources with 1 frame in flight", "child: FrameResources with 4 frames in flight"})
    {
        const SDEngine::Tests::ChildProcessResult result = SDEngine::Tests::RunTestCaseInChildProcess(name);
        INFO(result.output);
        // Check の失敗は std::abort() まで届き、3 で終わる（ダイアログが出ると -2）。
        CHECK(result.exit_code == 3);
        CHECK(result.output.find("フレーム・イン・フライトの数は 2 か 3") != std::string::npos);
    }
}

TEST_CASE("UploadRingBuffer stops with Check only when one frame alone needs more than the ring")
{
    for (const char* name : {"child: UploadRingBuffer needing more than the ring in one frame",
                             "child: UploadRingBuffer when the current frame alone fills the ring"})
    {
        const SDEngine::Tests::ChildProcessResult result = SDEngine::Tests::RunTestCaseInChildProcess(name);
        INFO(result.output);
        CHECK(result.exit_code == 3);
        CHECK(result.output.find("1 フレームで使う量だけで足りない") != std::string::npos);
    }
}
