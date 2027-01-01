#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/TextureImporter.h"
#include "Common/TestData.h"
#include "Common/TexturedQuadRenderer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderPipeline/TextureUploader.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using SDEngine::RenderPipeline::GpuTexture;
    using SDEngine::RenderPipeline::TextureUploader;

    constexpr uint32_t TARGET_SIZE = 64;

    // 後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。
    struct UploaderFixture
    {
        UploaderFixture()
        {
            auto created_device =
                Rhi::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
            REQUIRE(created_device.has_value());
            this->device = std::move(*created_device);
            auto created_heap = Rhi::DescriptorHeap::Create(*this->device);
            REQUIRE(created_heap.has_value());
            this->heap = std::move(*created_heap);
            Rhi::CreateDefaultSamplers(*this->device, *this->heap);
            auto created_frames = Rhi::FrameResources::Create(*this->device);
            REQUIRE(created_frames.has_value());
            this->frames = std::move(*created_frames);
            this->uploader = std::make_unique<TextureUploader>(*this->device, *this->heap, *this->frames);
            this->renderer = std::make_unique<SDEngine::Tests::TexturedQuadRenderer>(*this->device, TARGET_SIZE);
        }

        ~UploaderFixture()
        {
            // 記録済みのコマンドを GPU が終えてから、リソースを壊す。
            (void)this->frames->WaitIdle();
        }

        std::unique_ptr<Rhi::Device> device;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::FrameResources> frames;
        std::unique_ptr<TextureUploader> uploader;
        std::unique_ptr<SDEngine::Tests::TexturedQuadRenderer> renderer;
    };
}

TEST_CASE("a small texture goes through the shared upload ring")
{
    UploaderFixture fixture;
    REQUIRE(fixture.frames->BeginFrame().has_value());
    fixture.uploader->Collect();
    auto texture = fixture.uploader->Upload(SDEngine::Tests::MakePatternImage(TARGET_SIZE, TARGET_SIZE));
    REQUIRE(texture.has_value());
    fixture.renderer->Record(fixture.frames->GetCommandList(), *fixture.heap, texture->GetSrvIndex(),
                             Rhi::POINT_SAMPLER_INDEX);
    REQUIRE(fixture.frames->EndFrame().has_value());
    REQUIRE(fixture.frames->WaitIdle().has_value());

    // リングから場所を取ったので、一時的なバッファは作っていない。
    CHECK(fixture.uploader->GetRingUploadCount() == 1);
    CHECK(fixture.uploader->GetTemporaryUploadCount() == 0);
    CHECK(fixture.uploader->GetTemporaryBufferCount() == 0);
    CHECK(fixture.renderer->Read() == SDEngine::Tests::MakePatternPixels(TARGET_SIZE, TARGET_SIZE));
    CHECK(fixture.device->GetDebugMessageCount() == 0);
    fixture.uploader->Release(std::move(*texture));
}

TEST_CASE("a texture larger than the upload ring is uploaded through a temporary buffer")
{
    constexpr uint32_t LARGE_SIZE = 4096;
    UploaderFixture fixture;
    REQUIRE(fixture.frames->BeginFrame().has_value());
    fixture.uploader->Collect();
    // 4096 x 4096 x 4 バイト = 64 MiB は、32 MiB のリングに入らない。
    auto texture = fixture.uploader->Upload(SDEngine::Tests::MakePatternImage(LARGE_SIZE, LARGE_SIZE));
    REQUIRE(texture.has_value());
    CHECK(fixture.uploader->GetTemporaryUploadCount() == 1);
    CHECK(fixture.uploader->GetRingUploadCount() == 0);
    CHECK(fixture.uploader->GetTemporaryBufferCount() == 1);
    fixture.renderer->Record(fixture.frames->GetCommandList(), *fixture.heap, texture->GetSrvIndex(),
                             Rhi::POINT_SAMPLER_INDEX);
    REQUIRE(fixture.frames->EndFrame().has_value());
    REQUIRE(fixture.frames->WaitIdle().has_value());

    // 64 x 64 の描画先の各画素は、点のサンプラで、元の 64 x 64 の区画の中心のテクセルを読む。
    const std::vector<uint8_t> pixels = fixture.renderer->Read();
    REQUIRE(pixels.size() == static_cast<size_t>(TARGET_SIZE) * TARGET_SIZE * 4);
    constexpr uint32_t BLOCK = LARGE_SIZE / TARGET_SIZE;
    uint32_t mismatches = 0;
    for (uint32_t y = 0; y < TARGET_SIZE; ++y)
    {
        for (uint32_t x = 0; x < TARGET_SIZE; ++x)
        {
            const auto expected = SDEngine::Tests::PatternPixel(x * BLOCK + BLOCK / 2, y * BLOCK + BLOCK / 2);
            const uint8_t* actual = &pixels[4 * (static_cast<size_t>(y) * TARGET_SIZE + x)];
            if (!std::equal(expected.begin(), expected.end(), actual))
            {
                ++mismatches;
            }
        }
    }
    CHECK(mismatches == 0);

    // GPU がそのフレームのフェンスを過ぎたので、Collect で一時的なバッファが消える。
    fixture.uploader->Collect();
    CHECK(fixture.uploader->GetTemporaryBufferCount() == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
    fixture.uploader->Release(std::move(*texture));
}

TEST_CASE("a released texture and its descriptor index are freed only after the GPU has finished the frame")
{
    UploaderFixture fixture;
    REQUIRE(fixture.frames->BeginFrame().has_value());
    auto texture = fixture.uploader->Upload(SDEngine::Tests::MakePatternImage(TARGET_SIZE, TARGET_SIZE));
    REQUIRE(texture.has_value());
    CHECK(fixture.heap->GetLiveResourceIndexCount() == 1);

    // フレームの信号は EndFrame が出すので、このフレームの中では GPU はまだ過ぎていない。
    fixture.uploader->Release(std::move(*texture));
    fixture.uploader->Collect();
    CHECK(fixture.uploader->GetPendingReleaseCount() == 1);
    CHECK(fixture.heap->GetLiveResourceIndexCount() == 1);

    REQUIRE(fixture.frames->EndFrame().has_value());
    REQUIRE(fixture.frames->WaitIdle().has_value());
    fixture.uploader->Collect();
    CHECK(fixture.uploader->GetPendingReleaseCount() == 0);
    CHECK(fixture.heap->GetLiveResourceIndexCount() == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("a texture loaded from a PNG by the importer is drawn with its pixels")
{
    UploaderFixture fixture;
    const auto image = SDEngine::Asset::ImportTexture(SDEngine::Tests::TestDataPath("Textures/known_2x2.png"),
                                                      SDEngine::Asset::ColorSpace::Linear);
    REQUIRE(image.has_value());
    REQUIRE(fixture.frames->BeginFrame().has_value());
    fixture.uploader->Collect();
    auto texture = fixture.uploader->Upload(*image);
    REQUIRE(texture.has_value());
    fixture.renderer->Record(fixture.frames->GetCommandList(), *fixture.heap, texture->GetSrvIndex(),
                             Rhi::POINT_SAMPLER_INDEX);
    REQUIRE(fixture.frames->EndFrame().has_value());
    REQUIRE(fixture.frames->WaitIdle().has_value());

    const std::vector<uint8_t> pixels = fixture.renderer->Read();
    const auto pixel_at = [&pixels](uint32_t x, uint32_t y) {
        const uint8_t* p = &pixels[4 * (static_cast<size_t>(y) * TARGET_SIZE + x)];
        return std::array<int32_t, 4>{p[0], p[1], p[2], p[3]};
    };
    // 左上、右上、左下、右下の順に、赤、緑、青、白。
    CHECK(pixel_at(16, 16) == std::array<int32_t, 4>{255, 0, 0, 255});
    CHECK(pixel_at(48, 16) == std::array<int32_t, 4>{0, 255, 0, 255});
    CHECK(pixel_at(16, 48) == std::array<int32_t, 4>{0, 0, 255, 255});
    CHECK(pixel_at(48, 48) == std::array<int32_t, 4>{255, 255, 255, 255});
    CHECK(fixture.device->GetDebugMessageCount() == 0);
    fixture.uploader->Release(std::move(*texture));
}

TEST_CASE("the staging size is known before the upload")
{
    UploaderFixture fixture;
    auto imported = SDEngine::Asset::ImportTexture(SDEngine::Tests::TestDataPath("Textures/known_2x2.png"),
                                                   SDEngine::Asset::ColorSpace::Srgb);
    REQUIRE(imported.has_value());
    std::vector<SDEngine::Asset::TextureImage> images;
    images.push_back(std::move(*imported));
    images.push_back(SDEngine::Tests::MakePatternImage(1, 1));
    images.push_back(SDEngine::Tests::MakePatternImage(TARGET_SIZE, TARGET_SIZE));
    // 行の幅が 256 バイトの倍数でない大きさ。
    images.push_back(SDEngine::Tests::MakePatternImage(100, 37));
    REQUIRE(fixture.frames->BeginFrame().has_value());
    fixture.uploader->Collect();
    for (const SDEngine::Asset::TextureImage& image : images)
    {
        auto texture = fixture.uploader->Upload(image);
        REQUIRE(texture.has_value());
        CHECK(fixture.uploader->GetStagingBytes(image) == texture->GetTexture().GetCopyableFootprints().total_bytes);
        fixture.uploader->Release(std::move(*texture));
    }
    REQUIRE(fixture.frames->EndFrame().has_value());
    REQUIRE(fixture.frames->WaitIdle().has_value());
    CHECK(fixture.uploader->GetStagingBytes(SDEngine::Asset::TextureImage{}) == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("an image whose mips do not match the texture is rejected")
{
    UploaderFixture fixture;
    REQUIRE(fixture.frames->BeginFrame().has_value());
    SDEngine::Asset::TextureImage image = SDEngine::Tests::MakePatternImage(8, 8);
    image.mips[0].pixels.pop_back();
    CHECK_FALSE(fixture.uploader->Upload(image).has_value());
    REQUIRE(fixture.frames->EndFrame().has_value());
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}
