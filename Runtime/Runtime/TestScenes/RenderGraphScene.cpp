#include "Runtime/TestScenes/BasicScenes.h"

#include <array>
#include <cstdint>
#include <format>
#include <memory>
#include <span>
#include <utility>

#include "Core/Log.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::TestScenes
{
    namespace
    {
        // 宣言の順が、壊す順（逆順）を決める。
        struct RenderGraphSceneResources
        {
            std::unique_ptr<Rhi::DescriptorHeap> heap;
            std::unique_ptr<Rhi::RootSignature> root;
            std::unique_ptr<Rhi::GraphicsPipelineState> triangle_pipeline;
            std::unique_ptr<Rhi::GraphicsPipelineState> invert_pipeline;
            std::unique_ptr<Rhi::GraphicsPipelineState> quad_pipeline;
            std::unique_ptr<Rhi::Texture> output;
            std::unique_ptr<Rhi::ReadbackBuffer> readback;
            std::unique_ptr<Rhi::CommandList> commands;
            std::unique_ptr<RenderGraph::TransientResourcePool> pool;
            std::unique_ptr<RenderGraph::GpuTimer> timer;
        };

        // シェーダのコンパイルから、timer の作成まで。
        Result<RenderGraphSceneResources> CreateRenderGraphSceneResources(Rhi::Device& device)
        {
            const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダの場所を取得できない");
            if (!directory)
            {
                return std::unexpected(directory.error());
            }
            Rhi::ShaderCompiler compiler;
            const auto triangle_vertex =
                compiler.Compile(*directory / "Triangle.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
            const auto triangle_pixel =
                compiler.Compile(*directory / "Triangle.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
            const auto invert_vertex = compiler.Compile(*directory / "Invert.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
            const auto invert_pixel = compiler.Compile(*directory / "Invert.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
            const auto quad_vertex =
                compiler.Compile(*directory / "TexturedQuad.hlsl", "VSMain", Rhi::ShaderStage::Vertex);
            const auto quad_pixel =
                compiler.Compile(*directory / "TexturedQuad.hlsl", "PSMain", Rhi::ShaderStage::Pixel);
            for (const auto* compiled :
                 {&triangle_vertex, &triangle_pixel, &invert_vertex, &invert_pixel, &quad_vertex, &quad_pixel})
            {
                if (!*compiled)
                {
                    LogError(compiled->error().message);
                    return std::unexpected(E_FAIL);
                }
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
            auto triangle_pipeline =
                Report(Rhi::GraphicsPipelineState::Create(device, **root, *triangle_vertex, *triangle_pixel,
                                                          Rhi::Format::Rgba8Unorm),
                       "三角形の PSO を作れない");
            auto invert_pipeline = Report(Rhi::GraphicsPipelineState::Create(device, **root, *invert_vertex,
                                                                             *invert_pixel, Rhi::Format::Rgba8Unorm),
                                          "反転の PSO を作れない");
            auto quad_pipeline = Report(
                Rhi::GraphicsPipelineState::Create(device, **root, *quad_vertex, *quad_pixel, Rhi::Format::Rgba8Unorm),
                "写す PSO を作れない");
            if (!triangle_pipeline || !invert_pipeline || !quad_pipeline)
            {
                return std::unexpected(E_FAIL);
            }
            auto output = Report(Rhi::Texture::CreateRenderTarget(device, TRIANGLE_SIZE, TRIANGLE_SIZE,
                                                                  Rhi::Format::Rgba8Unorm, TRIANGLE_CLEAR_COLOR),
                                 "描画先のテクスチャを作れない");
            if (!output)
            {
                return std::unexpected(output.error());
            }
            auto readback = Report(Rhi::ReadbackBuffer::Create(device, **output), "読み戻しのバッファを作れない");
            if (!readback)
            {
                return std::unexpected(readback.error());
            }
            auto commands = Report(Rhi::CommandList::Create(device), "コマンドリストを作れない");
            if (!commands)
            {
                return std::unexpected(commands.error());
            }
            auto pool = Report(RenderGraph::TransientResourcePool::Create(device, **heap), "プールを作れない");
            if (!pool)
            {
                return std::unexpected(pool.error());
            }
            auto timer = Report(RenderGraph::GpuTimer::Create(device, 1), "GPU のタイマを作れない");
            if (!timer)
            {
                return std::unexpected(timer.error());
            }
            return RenderGraphSceneResources{.heap = std::move(*heap),
                                             .root = std::move(*root),
                                             .triangle_pipeline = std::move(*triangle_pipeline),
                                             .invert_pipeline = std::move(*invert_pipeline),
                                             .quad_pipeline = std::move(*quad_pipeline),
                                             .output = std::move(*output),
                                             .readback = std::move(*readback),
                                             .commands = std::move(*commands),
                                             .pool = std::move(*pool),
                                             .timer = std::move(*timer)};
        }

        // フレームのループと読み戻し。ループの中のラムダは、ローカルのハンドルを参照で捕まえるので、グラフを作る部分を
        // 別の関数に分けない。
        Result<TestSceneImage> DrawRenderGraphScene(Rhi::Device& device, const TestSceneRequest& request, bool invert,
                                                    RenderGraphSceneResources& resources)
        {
            const uint32_t frame_count = request.frame_count;
            Rhi::GpuMarkers markers;
            const Rhi::DescriptorHeap* heap_pointer = resources.heap.get();
            const Rhi::RootSignature* root_pointer = resources.root.get();
            const Rhi::GraphicsPipelineState* triangle_pointer = resources.triangle_pipeline.get();
            const Rhi::GraphicsPipelineState* invert_pointer = resources.invert_pipeline.get();
            const Rhi::GraphicsPipelineState* quad_pointer = resources.quad_pipeline.get();
            const auto draw_full_screen = [heap_pointer, root_pointer](RenderGraph::RenderGraphContext& context,
                                                                       const Rhi::GraphicsPipelineState& pipeline,
                                                                       RenderGraph::TextureHandle source,
                                                                       RenderGraph::TextureHandle target,
                                                                       const std::array<float, 4>& clear_color) {
                Rhi::CommandList& list = context.GetCommandList();
                // 作った直後のレンダーターゲットは、最初の操作がクリアでないと Debug Layer がエラーにする。
                list.ClearRenderTarget(context.GetTexture(target), clear_color);
                list.SetDescriptorHeaps(*heap_pointer);
                list.SetPipeline(*root_pointer, pipeline, context.GetTexture(target));
                std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
                constants[0] = context.GetSrvIndex(source);
                constants[1] = Rhi::POINT_SAMPLER_INDEX;
                list.SetRootConstants(std::span<const uint32_t>(constants));
                list.SetViewportAndScissor(TRIANGLE_SIZE, TRIANGLE_SIZE);
                list.Draw(6);
            };

            RenderGraph::RenderGraph graph;
            for (uint32_t frame = 0; frame < frame_count; ++frame)
            {
                PixFrameScope pix_frame(request.pix_capture, frame == request.pix_capture_frame);
                AllocationCountingFrameScope allocation_counting(request.count_allocations, frame);
                graph.Reset();
                // 出力は、グラフのあとで読み戻すので CopySource で終える。次のフレームは、その状態から始まる。
                const RenderGraph::TextureHandle imported_output =
                    graph.ImportTexture("Output", {.width = TRIANGLE_SIZE,
                                                   .height = TRIANGLE_SIZE,
                                                   .format = Rhi::Format::Rgba8Unorm,
                                                   .initial_state = frame == 0 ? Rhi::ResourceState::RenderTarget
                                                                               : Rhi::ResourceState::CopySource,
                                                   .final_state = Rhi::ResourceState::CopySource});
                graph.SetImportedTexture(imported_output, *resources.output);
                // setup が作るハンドルは execute より後に決まるので、execute はローカルを参照でキャプチャする。
                RenderGraph::TextureHandle a;
                RenderGraph::TextureHandle b;
                graph.AddPass(
                    "Draw",
                    [&a](RenderGraph::RenderGraphBuilder& builder) {
                        a = builder.Create("A", {.width = TRIANGLE_SIZE,
                                                 .height = TRIANGLE_SIZE,
                                                 .format = Rhi::Format::Rgba8Unorm,
                                                 .clear_color = TRIANGLE_CLEAR_COLOR});
                        builder.Write(a);
                    },
                    [heap_pointer, root_pointer, triangle_pointer, &a](RenderGraph::RenderGraphContext& context) {
                        Rhi::CommandList& list = context.GetCommandList();
                        Rhi::Texture& target = context.GetTexture(a);
                        list.ClearRenderTarget(target, TRIANGLE_CLEAR_COLOR);
                        list.SetDescriptorHeaps(*heap_pointer);
                        list.SetPipeline(*root_pointer, *triangle_pointer, target);
                        list.SetRootConstants(TRIANGLE_VERTICES);
                        list.SetViewportAndScissor(TRIANGLE_SIZE, TRIANGLE_SIZE);
                        list.Draw(3);
                    });
                if (invert)
                {
                    graph.AddPass(
                        "Invert",
                        [&a, &b](RenderGraph::RenderGraphBuilder& builder) {
                            builder.Read(a);
                            b = builder.Create(
                                "B",
                                {.width = TRIANGLE_SIZE, .height = TRIANGLE_SIZE, .format = Rhi::Format::Rgba8Unorm});
                            builder.Write(b);
                        },
                        [&draw_full_screen, invert_pointer, &a, &b](RenderGraph::RenderGraphContext& context) {
                            draw_full_screen(context, *invert_pointer, a, b, DEFAULT_CLEAR_COLOR);
                        });
                }
                const RenderGraph::TextureHandle& copied = invert ? b : a;
                graph.AddPass(
                    "CopyToOutput",
                    [&copied, imported_output](RenderGraph::RenderGraphBuilder& builder) {
                        builder.Read(copied);
                        builder.Write(imported_output);
                    },
                    [&draw_full_screen, quad_pointer, &copied,
                     imported_output](RenderGraph::RenderGraphContext& context) {
                        draw_full_screen(context, *quad_pointer, copied, imported_output, TRIANGLE_CLEAR_COLOR);
                    });

                graph.Compile();
                auto recorded = resources.commands->Begin();
                if (recorded)
                {
                    markers.ClearRecords();
                    recorded = resources.timer->BeginFrame(*resources.commands);
                }
                if (recorded)
                {
                    recorded = graph.Execute(*resources.pool, *resources.commands, markers, *resources.timer);
                }
                if (recorded)
                {
                    resources.commands->CopyTextureToReadback(*resources.output, *resources.readback);
                    resources.timer->EndFrame(*resources.commands);
                    recorded = resources.commands->End();
                }
                if (recorded)
                {
                    recorded = device.ExecuteAndWait(*resources.commands);
                }
                if (!recorded)
                {
                    LogError(std::format("フレーム {} を描けない: 0x{:08X}", frame,
                                         static_cast<uint32_t>(recorded.error())));
                    return std::unexpected(recorded.error());
                }
                resources.pool->Collect(UINT64_MAX);
                resources.heap->ReclaimResourceIndices(UINT64_MAX);
            }

            auto pixels = Report(resources.readback->Read(), "描いた画像を読み戻せない");
            if (!pixels)
            {
                return std::unexpected(pixels.error());
            }
            return TestSceneImage{.width = TRIANGLE_SIZE, .height = TRIANGLE_SIZE, .pixels = std::move(*pixels)};
        }

        // 3 パス（描く → 反転 → 出力へ写す）を Render Graph で組んで描く。出力先は ImportTexture で宣言し、
        // ヘッドレスの描画先を SetImportedTexture で結ぶ。invert が false なら、反転のパスを外した 2 パスにする。
        Result<TestSceneImage> RenderRenderGraphWith(Rhi::Device& device, const TestSceneRequest& request, bool invert)
        {
            auto resources = CreateRenderGraphSceneResources(device);
            if (!resources)
            {
                return std::unexpected(resources.error());
            }
            return DrawRenderGraphScene(device, request, invert, *resources);
        }
    } // namespace

    Result<TestSceneImage> RenderRenderGraph(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderRenderGraphWith(device, request, true);
    }

    Result<TestSceneImage> RenderRenderGraphOff(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderRenderGraphWith(device, request, false);
    }
} // namespace SDEngine::TestScenes
