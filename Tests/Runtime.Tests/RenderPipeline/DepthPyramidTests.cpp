#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/TextureImage.h"
#include "Common/GpuTestContext.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/ScreenSpace/DepthPyramidPass.h"
#include "RenderPipeline/TextureUploader.h"

// 深度のピラミッド。段の大きさ（半分の切り上げで 1x1 まで）と、各段が前の段の 2x2 の最大（奇数の端は重ねて読む）
// になっていることを、CPU で同じ計算をした値と比べる。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using namespace SDEngine::Tests;
    namespace Rhi = SDEngine::RenderHardwareInterface;
    namespace Rg = SDEngine::RenderGraph;

    // 両方とも奇数にして、端の画素の扱いを確かめる。
    constexpr uint32_t WIDTH = 37;
    constexpr uint32_t HEIGHT = 23;

    struct Level
    {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<float> values;
    };

    Level Downsample(const Level& source)
    {
        Level target;
        target.width = std::max(1u, (source.width + 1) / 2);
        target.height = std::max(1u, (source.height + 1) / 2);
        target.values.resize(static_cast<size_t>(target.width) * target.height);
        const auto at = [&source](uint32_t x, uint32_t y) {
            return source.values[static_cast<size_t>(std::min(y, source.height - 1)) * source.width +
                                 std::min(x, source.width - 1)];
        };
        for (uint32_t y = 0; y < target.height; ++y)
        {
            for (uint32_t x = 0; x < target.width; ++x)
            {
                target.values[static_cast<size_t>(y) * target.width + x] =
                    std::max(std::max(at(x * 2, y * 2), at(x * 2 + 1, y * 2)),
                             std::max(at(x * 2, y * 2 + 1), at(x * 2 + 1, y * 2 + 1)));
            }
        }
        return target;
    }
}

TEST_CASE("DepthPyramid: 各段は前の段の 2x2 の最大で、1x1 まで半分の切り上げで小さくなる")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});

    // 画素ごとに違う値の入力（.r を深度として読む）。
    Asset::TextureImage image;
    image.format = Asset::TextureFormat::Rgba8Unorm;
    image.width = WIDTH;
    image.height = HEIGHT;
    Asset::TextureMip mip{WIDTH, HEIGHT, std::vector<uint8_t>(static_cast<size_t>(WIDTH) * HEIGHT * 4, 255)};
    Level expected{WIDTH, HEIGHT, std::vector<float>(static_cast<size_t>(WIDTH) * HEIGHT)};
    for (uint32_t i = 0; i < WIDTH * HEIGHT; ++i)
    {
        const auto value = static_cast<uint8_t>((i * 97u + (i / WIDTH) * 31u) % 256u);
        mip.pixels[static_cast<size_t>(i) * 4] = value;
        expected.values[i] = static_cast<float>(value) / 255.0f;
    }
    image.mips.push_back(std::move(mip));

    auto frames = Rhi::FrameResources::Create(gpu.GetDevice());
    REQUIRE(frames.has_value());
    TextureUploader uploader(gpu.GetDevice(), gpu.GetHeap(), **frames);
    REQUIRE((*frames)->BeginFrame().has_value());
    auto input = uploader.Upload(image);
    REQUIRE(input.has_value());
    REQUIRE((*frames)->EndFrame().has_value());
    REQUIRE((*frames)->WaitIdle().has_value());

    auto pipeline =
        CreateDepthPyramidPipeline(gpu.GetDevice(), gpu.GetRootSignature(), gpu.GetCompiler(), gpu.GetShaderPath(""));
    REQUIRE(pipeline.has_value());

    Rg::RenderGraph graph;
    const Rg::TextureHandle depth =
        graph.ImportTexture("Test Depth", {.width = WIDTH,
                                           .height = HEIGHT,
                                           .format = Rhi::Format::Rgba8Unorm,
                                           .initial_state = Rhi::ResourceState::AllShaderResource,
                                           .final_state = Rhi::ResourceState::AllShaderResource});
    graph.SetImportedTexture(depth, input->GetTexture());
    const DepthPyramidResources resources{&gpu.GetHeap(), &gpu.GetRootSignature(), pipeline->get()};
    const DepthPyramid pyramid = AddDepthPyramidPasses(graph, resources, depth, WIDTH, HEIGHT);

    // 期待する段の大きさ。
    const std::vector<std::pair<uint32_t, uint32_t>> sizes{{37, 23}, {19, 12}, {10, 6}, {5, 3}, {3, 2}, {2, 1}, {1, 1}};
    REQUIRE(pyramid.GetLevels().size() == sizes.size());
    for (size_t i = 0; i < sizes.size(); ++i)
    {
        CHECK(pyramid.GetLevels()[i].width == sizes[i].first);
        CHECK(pyramid.GetLevels()[i].height == sizes[i].second);
    }

    std::vector<std::unique_ptr<Rhi::ReadbackBuffer>> readbacks;
    for (size_t i = 1; i < pyramid.GetLevels().size(); ++i)
    {
        const DepthPyramidLevel level = pyramid.GetLevels()[i];
        auto readback = Rhi::ReadbackBuffer::Create(gpu.GetDevice(), level.width, level.height, Rhi::Format::R32Float);
        REQUIRE(readback.has_value());
        Rhi::ReadbackBuffer* const target = readback->get();
        readbacks.push_back(std::move(*readback));
        graph.AddPass(
            "Test Readback",
            [level](Rg::RenderGraphBuilder& builder) {
                builder.Read(level.texture, Rg::Access::CopySource);
                builder.AllowPassCulling(false);
            },
            [level, target](Rg::RenderGraphContext& context) {
                context.GetCommandList().CopyTextureRegionToReadback(context.GetTexture(level.texture), 0, 0, *target);
            });
    }

    const auto pool = Rg::TransientResourcePool::Create(gpu.GetDevice(), gpu.GetHeap());
    REQUIRE(pool.has_value());
    Rhi::GpuMarkers markers;
    const auto timer = Rg::GpuTimer::Create(gpu.GetDevice(), 1);
    REQUIRE(timer.has_value());
    const auto commands = Rhi::CommandList::Create(gpu.GetDevice());
    REQUIRE(commands.has_value());
    graph.Compile();
    REQUIRE((*commands)->Begin().has_value());
    REQUIRE((*timer)->BeginFrame(**commands).has_value());
    REQUIRE(graph.Execute(**pool, **commands, markers, **timer).has_value());
    (*timer)->EndFrame(**commands);
    REQUIRE((*commands)->End().has_value());
    REQUIRE(gpu.GetDevice().ExecuteAndWait(**commands).has_value());
    (*pool)->Collect(UINT64_MAX);
    gpu.GetHeap().ReclaimResourceIndices(UINT64_MAX);

    for (size_t i = 0; i < readbacks.size(); ++i)
    {
        expected = Downsample(expected);
        CAPTURE(i + 1);
        const auto bytes = readbacks[i]->Read();
        REQUIRE(bytes.has_value());
        REQUIRE(bytes->size() == expected.values.size() * sizeof(float));
        std::vector<float> actual(expected.values.size());
        std::memcpy(actual.data(), bytes->data(), bytes->size());
        for (size_t p = 0; p < actual.size(); ++p)
        {
            CAPTURE(p);
            CHECK(actual[p] == doctest::Approx(expected.values[p]).epsilon(1e-6));
        }
    }
    uploader.Release(std::move(*input));
}
