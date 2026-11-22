#include "Runtime/TestScenes.h"

#include <array>
#include <format>

#include "Core/Log.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"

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
            auto pipeline = Report(
                Rhi::GraphicsPipelineState::Create(device, **root, *vertex, *pixel, Rhi::Format::Rgba8Unorm),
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

        struct TestScene
        {
            std::string_view name;
            RenderTestSceneFunction render = nullptr;
        };

        constexpr std::array<TestScene, 1> TEST_SCENES = {{{"test_triangle", &RenderTriangle}}};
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
