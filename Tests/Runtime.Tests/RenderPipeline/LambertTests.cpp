#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ImageFile.h"
#include "Asset/ModelData.h"
#include "Common/TemporaryDirectory.h"
#include "Common/Tolerances.h"
#include "Core/Math.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/SimpleMeshRenderer.h"
#include "RenderPipeline/TextureUploader.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using namespace SDEngine;

    constexpr uint32_t TARGET_SIZE = 64;
    constexpr std::array<float, 4> CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};

    // 後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。
    struct RenderFixture
    {
        RenderFixture()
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
            this->textures =
                std::make_unique<RenderPipeline::TextureUploader>(*this->device, *this->heap, *this->frames);
            this->models = std::make_unique<RenderPipeline::ModelUploader>(*this->device, *this->heap, *this->frames,
                                                                           *this->textures);
            auto created_renderer = RenderPipeline::SimpleMeshRenderer::Create(*this->device, *this->heap,
                                                                               *this->frames, Rhi::Format::Rgba8Unorm);
            REQUIRE(created_renderer.has_value());
            this->renderer = std::move(*created_renderer);
            auto created_target = Rhi::Texture::CreateRenderTarget(*this->device, TARGET_SIZE, TARGET_SIZE,
                                                                   Rhi::Format::Rgba8Unorm, CLEAR_COLOR);
            REQUIRE(created_target.has_value());
            this->target = std::move(*created_target);
            auto created_depth = Rhi::Texture::CreateDepthStencil(*this->device, TARGET_SIZE, TARGET_SIZE);
            REQUIRE(created_depth.has_value());
            this->depth = std::move(*created_depth);
            auto created_readback = Rhi::ReadbackBuffer::Create(*this->device, *this->target);
            REQUIRE(created_readback.has_value());
            this->readback = std::move(*created_readback);
        }

        ~RenderFixture()
        {
            // 記録済みのコマンドを GPU が終えてから、リソースを壊す。
            (void)this->frames->WaitIdle();
        }

        // model を 1 フレーム描いて、読み戻した画素（RGBA8）を返す。
        std::vector<uint8_t> Render(const Asset::ModelData& model, const RenderPipeline::Camera& camera,
                                    const RenderPipeline::SimpleLighting& lighting)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            this->models->Collect();
            auto uploaded = this->models->Upload(model);
            REQUIRE(uploaded.has_value());
            Rhi::CommandList& commands = this->frames->GetCommandList();
            commands.ClearRenderTarget(*this->target, CLEAR_COLOR);
            this->renderer->Render(*uploaded, camera, lighting, *this->target, *this->depth);
            commands.CopyTextureToReadback(*this->target, *this->readback);
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
            auto pixels = this->readback->Read();
            REQUIRE(pixels.has_value());
            this->models->Release(std::move(*uploaded));
            return std::move(*pixels);
        }

        std::unique_ptr<Rhi::Device> device;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::FrameResources> frames;
        std::unique_ptr<RenderPipeline::TextureUploader> textures;
        std::unique_ptr<RenderPipeline::ModelUploader> models;
        std::unique_ptr<RenderPipeline::SimpleMeshRenderer> renderer;
        std::unique_ptr<Rhi::Texture> target;
        std::unique_ptr<Rhi::Texture> depth;
        std::unique_ptr<Rhi::ReadbackBuffer> readback;
    };

    // 2 x 2 の平面（y = 0、法線は +Y）。上から見て時計回りの表（D3D の既定の表）。
    // 上から見るカメラで、画面の右が +x、上が +z。
    Asset::MeshPrimitive MakePlane(uint32_t material)
    {
        Asset::MeshPrimitive plane;
        plane.vertices = {{{-1, 0, -1}, {0, 1, 0}, {0, 1}},
                          {{-1, 0, 1}, {0, 1, 0}, {0, 0}},
                          {{1, 0, 1}, {0, 1, 0}, {1, 0}},
                          {{1, 0, -1}, {0, 1, 0}, {1, 1}}};
        plane.indices = {0, 1, 2, 0, 2, 3};
        plane.material = material;
        return plane;
    }

    // 真上から平面を見るカメラ。平面が画面の 8 割を占める。
    RenderPipeline::Camera MakeTopDownCamera(float height)
    {
        RenderPipeline::Camera camera = RenderPipeline::Camera::LookAt({0, height, 0}, {0, 0, 0}, {0, 0, 1});
        camera.fov_y = 2 * std::atan(1.25f / height);
        return camera;
    }

    float SrgbToLinear(float value)
    {
        return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
    }

    std::array<uint8_t, 4> PixelAt(const std::vector<uint8_t>& pixels, uint32_t x, uint32_t y)
    {
        const size_t offset = (static_cast<size_t>(y) * TARGET_SIZE + x) * 4;
        return {pixels[offset], pixels[offset + 1], pixels[offset + 2], pixels[offset + 3]};
    }
}

TEST_CASE("a plane with a known normal and light direction matches the Lambert formula within 2/255")
{
    // ベースカラーは、1 x 1 の既知の色のテクスチャ（PNG で書き、sRGB として読む）。
    constexpr std::array<uint8_t, 4> TEXTURE_COLOR = {200, 120, 60, 255};
    SDEngine::Tests::TemporaryDirectory directory;
    const std::filesystem::path texture_path = directory.GetPath() / "base.png";
    REQUIRE(Asset::SaveImagePng(texture_path, TEXTURE_COLOR, 1, 1).has_value());

    Asset::ModelData model;
    Asset::MaterialData material;
    const std::u8string utf8_path = texture_path.generic_u8string();
    material.base_color_texture_path = std::string(utf8_path.begin(), utf8_path.end());
    model.materials.push_back(material);
    model.meshes.push_back({{MakePlane(0)}});
    model.nodes.push_back({.parent = -1, .local = {}, .mesh = 0});

    // N = (0, 1, 0)、L = (sqrt(3) / 2, 1 / 2, 0) なので、N・L = 0.5。
    // 光の色と環境光は単位なしの係数で、露出は掛けない。
    RenderPipeline::SimpleLighting lighting;
    lighting.to_light = {std::sqrt(3.0f) / 2, 0.5f, 0};
    lighting.light_color = {1.0f, 0.8f, 0.6f};
    lighting.ambient = {0.1f, 0.05f, 0.2f};

    RenderFixture fixture;
    const std::vector<uint8_t> pixels = fixture.Render(model, MakeTopDownCamera(5.0f), lighting);

    const double tolerance = SDEngine::Tests::GetTolerance("lambert.channel_error");
    const std::array<float, 3> light = {lighting.light_color.x, lighting.light_color.y, lighting.light_color.z};
    const std::array<float, 3> ambient = {lighting.ambient.x, lighting.ambient.y, lighting.ambient.z};
    // 平面は画面の 8 割（6.4 から 57.6 画素）を占める。その内側（12 から 51）の全画素を調べる。
    uint32_t checked = 0;
    double worst_error = 0;
    for (uint32_t y = 12; y < 52; ++y)
    {
        for (uint32_t x = 12; x < 52; ++x)
        {
            const auto pixel = PixelAt(pixels, x, y);
            for (size_t channel = 0; channel < 3; ++channel)
            {
                const float base = SrgbToLinear(TEXTURE_COLOR[channel] / 255.0f);
                const double expected = base * (light[channel] * 0.5f + ambient[channel]) * 255.0;
                const double error = std::abs(static_cast<double>(pixel[channel]) - expected);
                worst_error = std::max(worst_error, error);
                if (error > tolerance)
                {
                    CHECK_MESSAGE(false, "pixel (", x, ",", y, ") channel ", channel, ": ", int(pixel[channel]),
                                  " expected ", expected);
                    return;
                }
            }
            ++checked;
        }
    }
    CHECK(checked == 40 * 40);
    MESSAGE("worst channel error (1/255): ", worst_error);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("the depth buffer uses D32_FLOAT_S8X24_UINT with Reverse-Z") // D-RND-10、D-CNV-02
{
    RenderFixture fixture;
    CHECK(fixture.depth->GetFormat() == Rhi::Format::D32FloatS8X24Uint);

    // 同じ大きさの平面を 2 枚、上下に重ねる。近い（y = 2）赤を先に、遠い（y = 0）青を後に描く。
    // 深度テストが無ければ、後から描いた青が残る。
    Asset::ModelData model;
    Asset::MaterialData red;
    red.base_color_factor = {1, 0, 0, 1};
    Asset::MaterialData blue;
    blue.base_color_factor = {0, 0, 1, 1};
    model.materials = {red, blue};
    model.meshes.push_back({{MakePlane(0)}});
    model.meshes.push_back({{MakePlane(1)}});
    model.nodes.push_back({.parent = -1, .local = MakeTranslation({0, 2, 0}), .mesh = 0});
    model.nodes.push_back({.parent = -1, .local = {}, .mesh = 1});

    RenderPipeline::SimpleLighting lighting;
    lighting.to_light = {0, 1, 0};
    lighting.light_color = {1, 1, 1};
    lighting.ambient = {0, 0, 0};
    const std::vector<uint8_t> pixels = fixture.Render(model, MakeTopDownCamera(5.0f), lighting);

    const auto center = PixelAt(pixels, TARGET_SIZE / 2, TARGET_SIZE / 2);
    CHECK(center[0] == 255);
    CHECK(center[1] == 0);
    CHECK(center[2] == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}
