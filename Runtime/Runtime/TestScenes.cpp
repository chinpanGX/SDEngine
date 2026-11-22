#include "Runtime/TestScenes.h"

#include <array>
#include <format>
#include <span>
#include <vector>

#include "Asset/TextureImage.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/TextureUploader.h"

namespace SDEngine
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // Tests/Runtime.Tests の TriangleTests（FR-RHI-02）と同じ大きさ、頂点、色、クリア色。
        constexpr uint32_t TRIANGLE_SIZE = 256;
        constexpr std::array<float, 4> TRIANGLE_CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
        // 各頂点は位置と RGBA の順。上から下へ増える画素座標をクリップ座標へ変換した値。
        constexpr std::array<float, 24> TRIANGLE_VERTICES = {-0.75f, 0.75f, 0, 1, 1, 0,      0, 1, 0.75f, 0.5f, 0, 1,
                                                             0,      1,     0, 1, 0, -0.75f, 0, 1, 0,     0,    1, 1};

        template <typename T> Result<T> Report(Result<T> result, std::string_view what)
        {
            if (!result)
            {
                LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
            }
            return result;
        }

        Result<TestSceneImage> RenderTriangle(Rhi::Device& device, uint32_t frame_count)
        {
            const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
            if (!directory)
            {
                return std::unexpected(directory.error());
            }
            Rhi::ShaderCompiler compiler;
            const auto vertex = compiler.Compile(*directory / "Triangle.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
            const auto pixel = compiler.Compile(*directory / "Triangle.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
            if (!vertex || !pixel)
            {
                LogError(vertex ? pixel.error().message : vertex.error().message);
                return std::unexpected(E_FAIL);
            }
            auto heap = Report(Rhi::DescriptorHeap::Create(device), "ディスクリプタヒープを作れない");
            if (!heap)
            {
                return std::unexpected(heap.error());
            }
            auto root = Report(Rhi::RootSignature::Create(device), "ルートシグネチャを作れない");
            if (!root)
            {
                return std::unexpected(root.error());
            }
            auto pipeline =
                Report(Rhi::GraphicsPipelineState::Create(device, **root, *vertex, *pixel, Rhi::Format::Rgba8Unorm),
                       "描画用の PSO を作れない");
            if (!pipeline)
            {
                return std::unexpected(pipeline.error());
            }
            auto target = Report(Rhi::Texture::CreateRenderTarget(device, TRIANGLE_SIZE, TRIANGLE_SIZE,
                                                                  Rhi::Format::Rgba8Unorm, TRIANGLE_CLEAR_COLOR),
                                 "描画先のテクスチャを作れない");
            if (!target)
            {
                return std::unexpected(target.error());
            }
            auto readback = Report(Rhi::ReadbackBuffer::Create(device, **target), "読み戻しのバッファを作れない");
            if (!readback)
            {
                return std::unexpected(readback.error());
            }
            auto commands = Report(Rhi::CommandList::Create(device), "コマンドリストを作れない");
            if (!commands)
            {
                return std::unexpected(commands.error());
            }

            for (uint32_t frame = 0; frame < frame_count; ++frame)
            {
                auto recorded = (*commands)->Begin();
                if (recorded)
                {
                    (*commands)->ClearRenderTarget(**target, TRIANGLE_CLEAR_COLOR);
                    (*commands)->SetDescriptorHeaps(**heap);
                    (*commands)->SetPipeline(**root, **pipeline, **target);
                    (*commands)->SetRootConstants(TRIANGLE_VERTICES);
                    (*commands)->SetViewportAndScissor(TRIANGLE_SIZE, TRIANGLE_SIZE);
                    (*commands)->Draw(3);
                    (*commands)->CopyTextureToReadback(**target, **readback);
                    recorded = (*commands)->End();
                }
                if (recorded)
                {
                    recorded = device.ExecuteAndWait(**commands);
                }
                if (!recorded)
                {
                    LogError(std::format("フレーム {} を描けない: 0x{:08X}", frame,
                                         static_cast<uint32_t>(recorded.error())));
                    return std::unexpected(recorded.error());
                }
            }

            auto pixels = Report((*readback)->Read(), "描いた画像を読み戻せない");
            if (!pixels)
            {
                return std::unexpected(pixels.error());
            }
            return TestSceneImage{.width = TRIANGLE_SIZE, .height = TRIANGLE_SIZE, .pixels = std::move(*pixels)};
        }

        // 16 x 16 の既知の模様（ミップ 1 段）。4 x 4 の市松模様で、縦に 4 つの色の帯（赤、緑、青、黄）に分ける。
        Asset::TextureImage MakeTexturedQuadImage()
        {
            constexpr uint32_t SIZE = 16;
            constexpr uint32_t CELL = 4;
            constexpr std::array<std::array<uint8_t, 3>, 4> BAND_COLORS = {
                {{230, 40, 40}, {40, 200, 60}, {50, 80, 230}, {240, 220, 40}}};
            constexpr std::array<uint8_t, 3> DARK = {40, 40, 40};
            Asset::TextureMip mip{.width = SIZE, .height = SIZE, .pixels = {}};
            mip.pixels.reserve(SIZE * SIZE * 4);
            for (uint32_t y = 0; y < SIZE; ++y)
            {
                for (uint32_t x = 0; x < SIZE; ++x)
                {
                    const bool is_colored = ((x / CELL) + (y / CELL)) % 2 == 0;
                    const std::array<uint8_t, 3>& color = is_colored ? BAND_COLORS[y / CELL] : DARK;
                    mip.pixels.insert(mip.pixels.end(), {color[0], color[1], color[2], 255});
                }
            }
            Asset::TextureImage image;
            image.format = Asset::TextureFormat::Rgba8Unorm;
            image.width = SIZE;
            image.height = SIZE;
            image.mips.push_back(std::move(mip));
            return image;
        }

        // FR-RHI-04。コードで作った既知の模様のテクスチャを TextureUploader で載せ、
        // bindless で引いて、線形のサンプラで描く。
        Result<TestSceneImage> RenderTexturedQuad(Rhi::Device& device, uint32_t frame_count)
        {
            constexpr uint32_t SIZE = 256;
            constexpr std::array<float, 4> CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};
            const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
            if (!directory)
            {
                return std::unexpected(directory.error());
            }
            Rhi::ShaderCompiler compiler;
            const auto vertex = compiler.Compile(*directory / "TexturedQuad.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
            const auto pixel = compiler.Compile(*directory / "TexturedQuad.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
            if (!vertex || !pixel)
            {
                LogError(vertex ? pixel.error().message : vertex.error().message);
                return std::unexpected(E_FAIL);
            }
            auto heap = Report(Rhi::DescriptorHeap::Create(device), "ディスクリプタヒープを作れない");
            if (!heap)
            {
                return std::unexpected(heap.error());
            }
            Rhi::CreateDefaultSamplers(device, **heap);
            auto root = Report(Rhi::RootSignature::Create(device), "ルートシグネチャを作れない");
            if (!root)
            {
                return std::unexpected(root.error());
            }
            auto pipeline =
                Report(Rhi::GraphicsPipelineState::Create(device, **root, *vertex, *pixel, Rhi::Format::Rgba8Unorm),
                       "描画用の PSO を作れない");
            if (!pipeline)
            {
                return std::unexpected(pipeline.error());
            }
            auto target =
                Report(Rhi::Texture::CreateRenderTarget(device, SIZE, SIZE, Rhi::Format::Rgba8Unorm, CLEAR_COLOR),
                       "描画先のテクスチャを作れない");
            if (!target)
            {
                return std::unexpected(target.error());
            }
            auto readback = Report(Rhi::ReadbackBuffer::Create(device, **target), "読み戻しのバッファを作れない");
            if (!readback)
            {
                return std::unexpected(readback.error());
            }
            auto frames = Report(Rhi::FrameResources::Create(device), "フレームの資源を作れない");
            if (!frames)
            {
                return std::unexpected(frames.error());
            }
            RenderPipeline::TextureUploader uploader(device, **heap, **frames);
            RenderPipeline::GpuTexture texture;

            for (uint32_t frame = 0; frame < frame_count; ++frame)
            {
                auto recorded = (*frames)->BeginFrame();
                if (recorded)
                {
                    uploader.Collect();
                    if (!texture.IsValid())
                    {
                        auto uploaded = Report(uploader.Upload(MakeTexturedQuadImage()), "テクスチャを載せられない");
                        if (!uploaded)
                        {
                            return std::unexpected(uploaded.error());
                        }
                        texture = std::move(*uploaded);
                    }
                    Rhi::CommandList& commands = (*frames)->GetCommandList();
                    std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
                    constants[0] = texture.GetSrvIndex();
                    constants[1] = Rhi::LINEAR_SAMPLER_INDEX;
                    commands.ClearRenderTarget(**target, CLEAR_COLOR);
                    commands.SetDescriptorHeaps(**heap);
                    commands.SetPipeline(**root, **pipeline, **target);
                    commands.SetRootConstants(std::span<const uint32_t>(constants));
                    commands.SetViewportAndScissor(SIZE, SIZE);
                    commands.Draw(6);
                    commands.CopyTextureToReadback(**target, **readback);
                    recorded = (*frames)->EndFrame();
                }
                if (!recorded)
                {
                    LogError(std::format("フレーム {} を描けない: 0x{:08X}", frame,
                                         static_cast<uint32_t>(recorded.error())));
                    return std::unexpected(recorded.error());
                }
            }
            if (const auto idle = (*frames)->WaitIdle(); !idle)
            {
                LogError(std::format("GPU の完了を待てない: 0x{:08X}", static_cast<uint32_t>(idle.error())));
                return std::unexpected(idle.error());
            }
            auto pixels = Report((*readback)->Read(), "描いた画像を読み戻せない");
            if (!pixels)
            {
                return std::unexpected(pixels.error());
            }
            uploader.Release(std::move(texture));
            uploader.Collect();
            return TestSceneImage{.width = SIZE, .height = SIZE, .pixels = std::move(*pixels)};
        }

        struct TestScene
        {
            std::string_view name;
            RenderTestSceneFunction render = nullptr;
        };

        constexpr std::array<TestScene, 2> TEST_SCENES = {
            {{"test_triangle", &RenderTriangle}, {"test_textured_quad", &RenderTexturedQuad}}};
    }

    std::optional<RenderTestSceneFunction> FindTestScene(std::string_view name)
    {
        for (const auto& scene : TEST_SCENES)
        {
            if (scene.name == name)
            {
                return scene.render;
            }
        }
        return std::nullopt;
    }
}
