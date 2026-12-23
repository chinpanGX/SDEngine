#include "Runtime/TestScenes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <vector>

#include "Asset/AssetRegistry.h"
#include "Asset/GltfImporter.h"
#include "Asset/PrefabExpander.h"
#include "Asset/RenderPipelineAssetLoader.h"
#include "Asset/TextureImage.h"
#include "Core/AllocationCounting.h"
#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/RenderGraphSnapshotJson.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/PixCapture.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "RenderPipeline/Exposure.h"
#include "RenderPipeline/FrameStatistics.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/PathTracer/PathTracer.h"
#include "RenderPipeline/PathTracer/PathTracerEnvironment.h"
#include "RenderPipeline/RaytracingScene.h"
#include "RenderPipeline/RenderPipelineAsset.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/EditorMeshRenderer.h"
#include "RenderPipeline/TemporalAA/TemporalHistory.h"
#include "RenderPipeline/TextureUploader.h"
#include "RenderPipeline/Upscale/UpscaleSettings.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "Runtime/AnimationLibrary.h"
#include "Runtime/DemoRunStats.h"
#include "Runtime/HeadlessAssetScan.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/ScriptTimeOfDayFields.h"
#include "Scene/Animator.h"
#include "Scene/AnimatorPlaybackState.h"
#include "Scene/AnimatorSystem.h"
#include "Scene/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/MainCamera.h"
#include "Scene/NamedFieldAccess.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"

namespace SDEngine
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // --frame-stats でボーンの変化を測るエンティティ。ClipKeyInput を持つ Animator、無ければ最初の Animator。
        std::optional<Scene::Entity> FindDemoCharacter(Scene::Scene& scene)
        {
            std::optional<Scene::Entity> found;
            // ClipKeyInput はプロジェクトのスクリプトの型なので、C++ の型ではなく名前で引く。
            std::vector<Scene::Entity> key_input_entities;
            Scene::CollectWithComponent(scene, "ClipKeyInput", key_input_entities);
            for (const Scene::Entity& entity : key_input_entities)
            {
                if (entity.Has<Scene::Animator>())
                {
                    found = entity;
                    break;
                }
            }
            if (!found)
            {
                scene.ForEach<Scene::Animator>([&found](Scene::Entity entity) {
                    if (!found)
                    {
                        found = entity;
                    }
                });
            }
            return found;
        }

        // character の Animator が動かすボーンのローカル回転の、first と比べた最大の角度（度）。
        // first が空なら今の回転を入れて 0 を返す（ボーンを結び付けた最初のフレームが基準になる）。
        // first は先に確保しておき、容量を超えて足さない（フレームの途中で確保しない）。
        float MeasureBoneChange(Scene::Scene& scene, Scene::Entity character, std::vector<Quaternion>& first)
        {
            if (!character.Has<Scene::AnimatorPlaybackState>())
            {
                return 0.0f;
            }
            const auto& targets = character.Read<Scene::AnimatorPlaybackState>().targets;
            const bool capture = first.empty();
            float max_degrees = 0.0f;
            for (size_t index = 0; index < targets.size(); ++index)
            {
                const auto bone = scene.FindEntity(targets[index].entity);
                const Quaternion rotation = bone && bone->Has<Scene::Transform>()
                                                ? bone->Read<Scene::Transform>().local_rotation
                                                : Quaternion{};
                if (capture)
                {
                    if (first.size() < first.capacity())
                    {
                        first.push_back(rotation);
                    }
                }
                else if (index < first.size())
                {
                    max_degrees = std::max(max_degrees, RotationChangeDegrees(first[index], rotation));
                }
            }
            return max_degrees;
        }

        // Tests/Runtime.Tests の TriangleTests と同じ大きさ、頂点、色、クリア色。
        constexpr uint32_t TRIANGLE_SIZE = 256;
        constexpr std::array<float, 4> TRIANGLE_CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
        // RenderGraph::TextureDesc の既定のクリア色。
        constexpr std::array<float, 4> DEFAULT_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};
        // 各頂点は位置と RGBA の順。上から下へ増える画素座標をクリップ座標へ変換した値。
        constexpr std::array<float, 24> TRIANGLE_VERTICES = {-0.75f, 0.75f, 0, 1, 1, 0,      0, 1, 0.75f, 0.5f, 0, 1,
                                                             0,      1,     0, 1, 0, -0.75f, 0, 1, 0,     0,    1, 1};
        // 同じ位置で、色だけを 1 色（橙）にした頂点。色の補間が効いているかを、元の三角形との色の比の違いで見る。
        constexpr std::array<float, 24> TRIANGLE_SINGLE_COLOR_VERTICES = {
            -0.75f, 0.75f, 0, 1, 1, 0.5f, 0, 1, 0.75f, 0.5f, 0, 1, 1, 0.5f, 0, 1, 0, -0.75f, 0, 1, 1, 0.5f, 0, 1};

        // フレームの前後で PIX のキャプチャを始めて終える。途中で戻っても、終える。
        class PixFrameScope
        {
          public:
            explicit PixFrameScope(Rhi::PixCapture* target, bool is_target_frame)
                : capture(is_target_frame ? target : nullptr)
            {
                if (this->capture != nullptr)
                {
                    this->capture->OnFrameBegin();
                }
            }

            ~PixFrameScope()
            {
                if (this->capture != nullptr)
                {
                    this->capture->OnFrameEnd();
                }
            }

            PixFrameScope(const PixFrameScope&) = delete;
            PixFrameScope& operator=(const PixFrameScope&) = delete;

          private:
            Rhi::PixCapture* capture;
        };

        // 数える区間の初めのフレームの始めから、終わりのフレームの終わりまで、ヒープ確保を数える（NFR-11）。
        // 途中で戻っても、数えるのをやめる。
        class AllocationCountingFrameScope
        {
          public:
            AllocationCountingFrameScope(bool enabled, uint32_t frame)
                : ends_region(enabled && frame + 1 == ALLOCATION_COUNT_DISCARD_FRAMES + ALLOCATION_COUNTED_FRAMES)
            {
                if (enabled && frame == ALLOCATION_COUNT_DISCARD_FRAMES)
                {
                    AllocationCounting::BeginRegion();
                }
            }

            ~AllocationCountingFrameScope()
            {
                if (this->ends_region)
                {
                    AllocationCounting::EndRegion();
                }
            }

            AllocationCountingFrameScope(const AllocationCountingFrameScope&) = delete;
            AllocationCountingFrameScope& operator=(const AllocationCountingFrameScope&) = delete;

          private:
            bool ends_region;
        };

        template <typename T> Result<T> Report(Result<T> result, std::string_view what)
        {
            if (!result)
            {
                LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
            }
            return result;
        }

        // vertices が nullptr なら、クリアだけで三角形を描かない（描いた画像と比べる基準にする）。
        Result<TestSceneImage> RenderTriangleWith(Rhi::Device& device, const TestSceneRequest& request,
                                                  const std::array<float, 24>* vertices)
        {
            const uint32_t frame_count = request.frame_count;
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
                PixFrameScope pix_frame(request.pix_capture, frame == request.pix_capture_frame);
                AllocationCountingFrameScope allocation_counting(request.count_allocations, frame);
                auto recorded = (*commands)->Begin();
                if (recorded)
                {
                    (*commands)->ClearRenderTarget(**target, TRIANGLE_CLEAR_COLOR);
                    if (vertices != nullptr)
                    {
                        (*commands)->SetDescriptorHeaps(**heap);
                        (*commands)->SetPipeline(**root, **pipeline, **target);
                        (*commands)->SetRootConstants(*vertices);
                        (*commands)->SetViewportAndScissor(TRIANGLE_SIZE, TRIANGLE_SIZE);
                        (*commands)->Draw(3);
                    }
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

        Result<TestSceneImage> RenderTriangle(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderTriangleWith(device, request, &TRIANGLE_VERTICES);
        }

        Result<TestSceneImage> RenderTriangleOff(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderTriangleWith(device, request, nullptr);
        }

        Result<TestSceneImage> RenderTriangleAdjust(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderTriangleWith(device, request, &TRIANGLE_SINGLE_COLOR_VERTICES);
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

        // コードで作った既知の模様のテクスチャを TextureUploader で載せ、
        // bindless で引いて、sampler_index のサンプラで描く。値が無ければ、クリアだけで板を描かない。
        Result<TestSceneImage> RenderTexturedQuadWith(Rhi::Device& device, const TestSceneRequest& request,
                                                      std::optional<uint32_t> sampler_index)
        {
            const uint32_t frame_count = request.frame_count;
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
                PixFrameScope pix_frame(request.pix_capture, frame == request.pix_capture_frame);
                AllocationCountingFrameScope allocation_counting(request.count_allocations, frame);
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
                    commands.ClearRenderTarget(**target, CLEAR_COLOR);
                    if (sampler_index)
                    {
                        constants[1] = *sampler_index;
                        commands.SetDescriptorHeaps(**heap);
                        commands.SetPipeline(**root, **pipeline, **target);
                        commands.SetRootConstants(std::span<const uint32_t>(constants));
                        commands.SetViewportAndScissor(SIZE, SIZE);
                        commands.Draw(6);
                    }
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

        Result<TestSceneImage> RenderTexturedQuad(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderTexturedQuadWith(device, request, Rhi::LINEAR_SAMPLER_INDEX);
        }

        Result<TestSceneImage> RenderTexturedQuadOff(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderTexturedQuadWith(device, request, std::nullopt);
        }

        Result<TestSceneImage> RenderTexturedQuadAdjust(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderTexturedQuadWith(device, request, Rhi::POINT_SAMPLER_INDEX);
        }

        // 3 パス（描く → 反転 → 出力へ写す）を Render Graph で組んで描く。出力先は ImportTexture で宣言し、
        // ヘッドレスの描画先を SetImportedTexture で結ぶ。invert が false なら、反転のパスを外した 2 パスにする。
        Result<TestSceneImage> RenderRenderGraphWith(Rhi::Device& device, const TestSceneRequest& request, bool invert)
        {
            const uint32_t frame_count = request.frame_count;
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
            Rhi::GpuMarkers markers;
            auto timer = Report(RenderGraph::GpuTimer::Create(device, 1), "GPU のタイマを作れない");
            if (!timer)
            {
                return std::unexpected(timer.error());
            }

            const Rhi::DescriptorHeap* heap_pointer = heap->get();
            const Rhi::RootSignature* root_pointer = root->get();
            const Rhi::GraphicsPipelineState* triangle_pointer = triangle_pipeline->get();
            const Rhi::GraphicsPipelineState* invert_pointer = invert_pipeline->get();
            const Rhi::GraphicsPipelineState* quad_pointer = quad_pipeline->get();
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
                graph.SetImportedTexture(imported_output, **output);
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
                auto recorded = (*commands)->Begin();
                if (recorded)
                {
                    markers.ClearRecords();
                    recorded = (*timer)->BeginFrame(**commands);
                }
                if (recorded)
                {
                    recorded = graph.Execute(**pool, **commands, markers, **timer);
                }
                if (recorded)
                {
                    (*commands)->CopyTextureToReadback(**output, **readback);
                    (*timer)->EndFrame(**commands);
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
                (*pool)->Collect(UINT64_MAX);
                (*heap)->ReclaimResourceIndices(UINT64_MAX);
            }

            auto pixels = Report((*readback)->Read(), "描いた画像を読み戻せない");
            if (!pixels)
            {
                return std::unexpected(pixels.error());
            }
            return TestSceneImage{.width = TRIANGLE_SIZE, .height = TRIANGLE_SIZE, .pixels = std::move(*pixels)};
        }

        Result<TestSceneImage> RenderRenderGraph(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderRenderGraphWith(device, request, true);
        }

        Result<TestSceneImage> RenderRenderGraphOff(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderRenderGraphWith(device, request, false);
        }

        std::optional<std::filesystem::path>& DataDirectoryOverride()
        {
            static std::optional<std::filesystem::path> directory;
            return directory;
        }

        // 差し替えがあればそれを、無ければ exe の場所から上へたどって SDEngine.slnx のあるフォルダの Tests/Data
        // を返す。
        std::filesystem::path FindTestDataDirectory()
        {
            if (DataDirectoryOverride())
            {
                return *DataDirectoryOverride();
            }
            std::wstring buffer(MAX_PATH, L'\0');
            const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
            buffer.resize(length);
            std::error_code error;
            for (std::filesystem::path directory = std::filesystem::path(buffer).parent_path(); !directory.empty();
                 directory = directory.parent_path())
            {
                if (std::filesystem::exists(directory / "SDEngine.slnx", error))
                {
                    return directory / "Tests" / "Data";
                }
                if (directory == directory.root_path())
                {
                    break;
                }
            }
            return std::filesystem::path("Tests") / "Data";
        }

        // Sponza（Tools/GetSponza.ps1 が取得する。Git に入れない）を、簡易ライティングで描く。
        // シーンは Tests/Scenes/test_sponza.scene（YAML）を読んで ECS に作り、システムの実行（Transform、描画データの
        // 取り出し）で RenderScene にして、EditorMeshRenderer に渡す。メッシュとマテリアルは、シーンの
        // GUID と fileID を GUID の表（Tests/Data/Sponza の .meta）で引く。
        // 光は Directional 1 灯の Lambert + 定数の環境光（Deferred 描画の骨格ができるまでの仮のもの）。
        // 線形の値を、そのまま R8G8B8A8_UNORM に書く（sRGB への変換はポストプロセスで作る）ので、画は暗めに出る。
        // ECS のテストシーン（Tests/Scenes/<名前>.scene）を描くときの違い。
        struct EcsSceneOptions
        {
            std::string_view scene_file;
            uint32_t width = 0;
            uint32_t height = 0;
            Float3 ambient;
            // 値があれば一様な環境（RenderScene::uniform_environment。ホワイトファーネス用）。
            std::optional<Float3> uniform_environment;
            // GUID の表を作るフォルダ（Tests/Data の下）。内蔵アセットだけを使うシーンは、空のまま。
            std::string_view asset_folder;
            // リポジトリ直下からの相対の走査先（同梱の資材。例: Assets/Characters/...）。空でなければ、表の根を
            // リポジトリ直下にし、asset_folder と --asset-root は Tests/Data の下として足す。
            std::string_view repo_asset_folder;
            // repo_asset_folder に足す、もう 1 つのリポジトリ直下からの走査先（モーションなど）。空なら足さない。
            std::string_view extra_repo_asset_folder;
            // true なら、--editor-overlay が無くても、エディタ用の表示を描く。
            bool always_editor_overlay = false;
            // 選択アウトラインを描くエンティティの GUID（--editor-overlay の値が無いときの既定）。
            std::string_view default_selection;
            // false なら、Local Volume のギズモを描かない（test_overlay の画像は、Volume
            // のギズモを含めない）。
            bool draw_volume_gizmos = true;
            // 空でなければ、Tests/Data/VolumeProfile/ のこの .volumeprofile を Default Profile にして、ポストプロセスの
            // VolumeStack を作る（test_pp_*）。空なら Deferred 描画の内部の既定（PBR Neutral）を使う。
            std::string_view default_volume_profile;
            // true なら、default_volume_profile をリポジトリ直下からの相対で読む（Assets/Settings/ の Default
            // Profile）。
            bool default_volume_profile_from_repo = false;
            // true なら、最後のフレームの空の環境光の SH9 の L0 の係数を読み戻してログに出す（夜の環境光の記録）。
            bool log_ambient_sh9 = false;
            // シーンの Volume が指す Volume Profile（リポジトリ直下からの相対。Volume の m_Profile と同じ文字列）。
            // 空なら、Volume は Profile 無しで描く（今までの画像を変えない）。
            std::string_view volume_profile;
            // true なら、シーンの Volume をカメラの位置と Volume Mask でブレンドして、ポストプロセスの VolumeStack
            // を作る（test_pp_* の Global Volume）。false なら、シーンの Volume
            // はポストプロセスに使わない。
            bool post_process_from_scene_volumes = false;
            // true なら Stopped で回す（Play のシステムを動かさず、Time Of Day
            // の時刻を進めない）。
            bool is_stopped = false;
        };

        // --capture-texture MotionVectors の書き出し。値は UV の単位で小さいので、この倍率で 0.5 を中心に広げる。
        constexpr float kMotionVectorCaptureScale = 32.0f;

        float HalfToFloat(uint16_t half) noexcept
        {
            const int exponent = (half >> 10) & 0x1F;
            const float mantissa = static_cast<float>(half & 0x3FF);
            float value = 0.0f;
            if (exponent == 0)
            {
                value = std::ldexp(mantissa, -24);
            }
            else if (exponent == 31)
            {
                value = mantissa == 0.0f ? INFINITY : NAN;
            }
            else
            {
                value = std::ldexp(mantissa + 1024.0f, exponent - 25);
            }
            return (half & 0x8000) != 0 ? -value : value;
        }

        uint8_t ToUnorm8(float value) noexcept
        {
            // NaN は 0 に落とす。
            if (!(value > 0.0f))
            {
                return 0;
            }
            return static_cast<uint8_t>(std::lround(std::min(value, 1.0f) * 255.0f));
        }

        // Scene Color（Rgba16Float）を、掛けてあった露出係数で割って、露出前の線形の RGB（float 3 つ）に戻す。
        // 露出の状態が無い（ポストプロセスを通らない）ときは割らない。バイト数が足りないときは空を返す。
        std::vector<float> DecodeSceneColor(const std::vector<uint8_t>& state, const std::vector<uint8_t>& color,
                                            uint32_t width, uint32_t height, bool has_exposure)
        {
            const size_t count = static_cast<size_t>(width) * height;
            if (color.size() < count * 4 * sizeof(uint16_t))
            {
                return {};
            }
            float used = 1.0f;
            if (has_exposure && state.size() >= RenderPipeline::EXPOSURE_BUFFER_SIZE)
            {
                std::memcpy(&used, state.data() + RenderPipeline::EXPOSURE_OFFSET_USED, sizeof(float));
                used = used > 0.0f ? used : 1.0f;
            }
            std::vector<float> rgb(count * 3);
            for (size_t pixel = 0; pixel < count; ++pixel)
            {
                uint16_t half[4] = {};
                std::memcpy(half, color.data() + pixel * sizeof(half), sizeof(half));
                for (size_t channel = 0; channel < 3; ++channel)
                {
                    rgb[pixel * 3 + channel] = HalfToFloat(half[channel]) / used;
                }
            }
            return rgb;
        }
        // 露出のバッファと最後のフレームの Scene Color（Rgba16Float）から、自動露出の報告を作る。
        // 度数は Shaders/PostProcess/ExposureHistogram.hlsl
        // と同じ式で数える（掛けてあった露出係数で割って放射輝度に戻す）。 バイト数が足りないときは、is_valid
        // が偽のまま返す。
        ExposureReport MakeExposureReport(const std::vector<uint8_t>& state, const std::vector<uint8_t>& color,
                                          uint32_t width, uint32_t height,
                                          const RenderPipeline::ExposureSettings& settings)
        {
            ExposureReport report;
            const size_t count = static_cast<size_t>(width) * height;
            if (state.size() < RenderPipeline::EXPOSURE_BUFFER_SIZE || color.size() < count * 4 * sizeof(uint16_t))
            {
                return report;
            }
            float used = 1.0f;
            std::memcpy(&used, state.data() + RenderPipeline::EXPOSURE_OFFSET_USED, sizeof(float));
            std::memcpy(&report.ev, state.data() + RenderPipeline::EXPOSURE_OFFSET_EV, sizeof(float));
            used = used > 0.0f ? used : 1.0f;
            report.histogram.assign(RenderPipeline::EXPOSURE_HISTOGRAM_BIN_COUNT, 0);
            for (uint32_t y = 0; y < height; ++y)
            {
                for (uint32_t x = 0; x < width; ++x)
                {
                    uint16_t half[4] = {};
                    std::memcpy(half, color.data() + (static_cast<size_t>(y) * width + x) * sizeof(half), sizeof(half));
                    const float luminance = (0.2126f * HalfToFloat(half[0]) + 0.7152f * HalfToFloat(half[1]) +
                                             0.0722f * HalfToFloat(half[2])) /
                                            used;
                    const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(width);
                    const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(height);
                    const uint32_t weight =
                        RenderPipeline::ComputeMeteringWeight(static_cast<int32_t>(settings.metering_mode), u, v);
                    if (weight > 0)
                    {
                        report.histogram[RenderPipeline::ComputeHistogramBin(
                            luminance, RenderPipeline::EXPOSURE_HISTOGRAM_EV_MIN,
                            RenderPipeline::EXPOSURE_HISTOGRAM_EV_MAX)] += weight;
                    }
                }
            }
            report.histogram_ev_min = RenderPipeline::EXPOSURE_HISTOGRAM_EV_MIN;
            report.histogram_ev_max = RenderPipeline::EXPOSURE_HISTOGRAM_EV_MAX;
            report.mode = static_cast<int32_t>(settings.mode);
            report.limit_min = settings.limit_min;
            report.limit_max = settings.limit_max;
            report.low_percent = settings.low_percent;
            report.high_percent = settings.high_percent;
            report.compensation = settings.compensation;
            report.is_valid = true;
            return report;
        }

        // --camera-motion。描くカメラ（RenderExtractSystem と同じ選び方: Tag が MainCamera のカメラ、
        // 無ければ最初の有効でアクティブなカメラ）の位置に motion を足す。
        // shortcut: ローカルの位置に足すので、親の無いカメラでだけ世界の移動量と一致する。親付きのカメラを動かす
        // テストシーンができたら、親の行列で戻して足す。
        void MoveDrawnCamera(Scene::Scene& scene, const std::array<float, 3>& motion)
        {
            const auto is_drawable = [](Scene::Entity entity) {
                return entity.Read<Scene::Camera>().enabled &&
                       (!entity.Has<Scene::EntityInfo>() || entity.Read<Scene::EntityInfo>().is_active);
            };
            std::optional<Scene::Entity> target = Scene::FindMainCamera(scene);
            if (!target)
            {
                scene.ForEach<Scene::Camera>([&](Scene::Entity entity) {
                    if (!target && is_drawable(entity))
                    {
                        target = entity;
                    }
                });
            }
            if (!target || !target->Has<Scene::Transform>())
            {
                return;
            }
            Scene::Transform& transform = target->Get<Scene::Transform>();
            transform.local_position.x += motion[0];
            transform.local_position.y += motion[1];
            transform.local_position.z += motion[2];
        }

        // Rg16Float のモーションベクトルを Rgba8（R = 0.5 + 倍率 * x、G = 0.5 + 倍率 * y、B = 0、A = 1）にする。
        std::vector<uint8_t> EncodeMotionVectors(const std::vector<uint8_t>& source, uint32_t width, uint32_t height)
        {
            const size_t count = static_cast<size_t>(width) * height;
            std::vector<uint8_t> pixels(count * 4, 0);
            for (size_t index = 0; index < count && (index + 1) * 4 <= source.size(); ++index)
            {
                uint16_t half[2] = {};
                std::memcpy(half, source.data() + index * sizeof(half), sizeof(half));
                pixels[index * 4 + 0] = ToUnorm8(0.5f + kMotionVectorCaptureScale * HalfToFloat(half[0]));
                pixels[index * 4 + 1] = ToUnorm8(0.5f + kMotionVectorCaptureScale * HalfToFloat(half[1]));
                pixels[index * 4 + 3] = 255;
            }
            return pixels;
        }

        // 描画は Render Graph のパス（Clear、Scene）で行い、GpuTimer を通す。出力先は ImportTexture で
        // 宣言し、ヘッドレスの描画先を SetImportedTexture で結ぶ。後のまとまりの描画のパスは、この組み立てに足す。
        // request.pass_timings があれば、毎フレームの GPU の完了を待って読み、捨てたあとの窓の平均を返す。
        // リファレンス・パストレーサで、目標の spp まで蓄積して float の RGBA（RGB が平均、A が
        // spp）を返す。
        Result<std::vector<float>> RenderPathTraced(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                    Rhi::FrameResources& frames,
                                                    const RenderPipeline::RenderScene& scene,
                                                    std::span<const RenderPipeline::GpuModel> models,
                                                    RenderPipeline::MaterialCache& materials,
                                                    const TestSceneRequest& request, uint32_t width, uint32_t height)
        {
            // TLAS の行（メッシュの数）の上限。Sponza（約 100）が入る大きさ。
            constexpr uint32_t MAX_ROWS = 1024;
            RenderPipeline::PathTracerSettings settings;
            if (*request.path_tracer == "indirect-diffuse")
            {
                settings.mode = RenderPipeline::PathTracerMode::IndirectDiffuse;
            }
            else if (*request.path_tracer != "all")
            {
                LogError(std::format("--path-tracer の値が正しくない: {}", *request.path_tracer));
                return std::unexpected(E_INVALIDARG);
            }
            settings.spp = request.path_tracer_spp;
            settings.seed = request.path_tracer_seed;

            auto root = Rhi::RootSignature::Create(device);
            if (!root)
            {
                return std::unexpected(root.error());
            }
            const auto shader_directory = Rhi::GetShaderDirectory();
            if (!shader_directory)
            {
                return std::unexpected(shader_directory.error());
            }
            Rhi::ShaderCompiler compiler;
            const RenderPipeline::PathTracerEnvironment environment = RenderPipeline::MakePathTracerEnvironment(scene);
            auto tracer = RenderPipeline::PathTracer::Create(
                device, heap, **root, compiler, *shader_directory / "PathTracer" / "PathTracer.hlsl", width, height,
                MAX_ROWS, std::max<uint32_t>(16, static_cast<uint32_t>(scene.lights.size())));
            if (!tracer)
            {
                return std::unexpected(tracer.error());
            }
            auto raytracing = RenderPipeline::RaytracingScene::Create(device, heap, 1, MAX_ROWS);
            if (!raytracing)
            {
                return std::unexpected(raytracing.error());
            }
            const uint64_t bytes = static_cast<uint64_t>(width) * height * 4 * sizeof(float);
            auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, bytes);
            if (!readback)
            {
                return std::unexpected(readback.error());
            }
            bool first = true;
            while (!(*tracer)->IsConverged())
            {
                if (const auto begun = frames.BeginFrame(); !begun)
                {
                    return std::unexpected(begun.error());
                }
                Rhi::CommandList& commands = frames.GetCommandList();
                Result<void> recorded;
                if (first)
                {
                    recorded = (*raytracing)->Update(commands, scene, models, &materials, 0);
                    first = false;
                }
                if (recorded)
                {
                    recorded =
                        (*tracer)->Render(commands, scene, environment, **raytracing, 0, models, materials, settings);
                }
                if (recorded && (*tracer)->IsConverged())
                {
                    commands.CopyBufferToReadback((*tracer)->GetAccumulation(), **readback);
                }
                // 記録に失敗しても、フレームは閉じる。
                const auto ended = frames.EndFrame();
                if (!recorded)
                {
                    return std::unexpected(recorded.error());
                }
                if (!ended)
                {
                    return std::unexpected(ended.error());
                }
            }
            if (const auto idle = frames.WaitIdle(); !idle)
            {
                return std::unexpected(idle.error());
            }
            const auto data = (*readback)->Read();
            if (!data)
            {
                return std::unexpected(data.error());
            }
            if (data->size() < bytes)
            {
                return std::unexpected(E_FAIL);
            }
            std::vector<float> pixels(static_cast<size_t>(width) * height * 4);
            std::memcpy(pixels.data(), data->data(), bytes);
            LogInfo(std::format("パストレーサ: {} x {}、{} spp、seed {}、モード {}", width, height, settings.spp,
                                settings.seed, *request.path_tracer));
            return pixels;
        }

        Result<TestSceneImage> RenderEcsScene(Rhi::Device& device, const TestSceneRequest& request,
                                              const EcsSceneOptions& options)
        {
            const uint32_t frame_count = request.frame_count;
            const uint32_t WIDTH = request.width != 0 ? request.width : options.width;
            const uint32_t HEIGHT = request.height != 0 ? request.height : options.height;
            // Render Scale が 1 未満なら、GBuffer から TAA の手前までを内部解像度で描き、TAAU で WIDTH x HEIGHT
            // にする（FR-RND-08）。
            const bool upscaling = request.render_scale && RenderPipeline::IsUpscaling(*request.render_scale);
            const RenderPipeline::Uint2 internal_size =
                upscaling ? RenderPipeline::ComputeInternalResolution({WIDTH, HEIGHT}, *request.render_scale)
                          : RenderPipeline::Uint2{WIDTH, HEIGHT};
            constexpr std::array<float, 4> CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};

            const std::filesystem::path data_directory = FindTestDataDirectory();
            const std::filesystem::path scene_path = request.scene_file ? *request.scene_file
                                                                        : data_directory.parent_path() / "Scenes" /
                                                                              std::filesystem::path(options.scene_file);
            std::ifstream scene_stream(scene_path, std::ios::binary);
            if (!scene_stream)
            {
                LogError(std::format("シーンのファイルを開けない: {}", ToUtf8(scene_path.wstring())));
                return std::unexpected(E_FAIL);
            }
            const std::string scene_text((std::istreambuf_iterator<char>(scene_stream)),
                                         std::istreambuf_iterator<char>());

            // GUID の表（Sponza の .meta）と、シーンの ECS。表のパスは project_root からの相対。
            // 走査のフォルダ: --project-dir があれば <根>/Assets、無ければシーンごとの既定。どちらも --asset-root
            // （根の中のものだけ）を足す。
            const HeadlessAssetScan asset_scan =
                ResolveHeadlessAssetScan({.project_dir = request.project_dir,
                                          .data_directory = data_directory,
                                          .repo_asset_folder = options.repo_asset_folder,
                                          .extra_repo_asset_folder = options.extra_repo_asset_folder,
                                          .asset_folder = options.asset_folder,
                                          .asset_roots = request.asset_roots});
            const std::filesystem::path& project_root = asset_scan.root;
            // 相対のパス（Volume Profile、Render Pipeline Asset）を引く根。
            const std::filesystem::path repo_root =
                request.project_dir ? *request.project_dir : data_directory.parent_path().parent_path();
            Asset::AssetRegistry registry;
            for (const std::filesystem::path& root : asset_scan.ignored_roots)
            {
                LogWarning(std::format("--asset-root が{}の外（無視する）: {}",
                                       request.project_dir ? "プロジェクト" : "テストデータ", root.generic_string()));
            }
            if (!asset_scan.folders.empty())
            {
                registry.Scan(project_root, asset_scan.folders);
            }
            Scene::Scene scene;
            const Asset::PrefabTextSource prefabs = Asset::MakePrefabTextSource(registry, project_root);
            // スクリプトの DLL は、シーンごとの走査先に関係なく、起動のときにリポジトリの根から読む。そのため、
            // スクリプトの .h の GUID も、シーンごとの表に無ければ、同じ根のスクリプトのフォルダから引く。
            // テストデータだけを走査するシーンでも、プロジェクトのスクリプトのコンポーネントを読めるようにする。
            Asset::AssetRegistry script_registry;
            script_registry.Scan(repo_root, "Assets/Scripts");
            const Asset::ScriptTypeSource scene_scripts = Asset::MakeScriptTypeSource(registry);
            const Asset::ScriptTypeSource project_scripts = Asset::MakeScriptTypeSource(script_registry);
            const Asset::ScriptTypeSource scripts = [&](std::string_view guid_text) {
                auto type_name = scene_scripts(guid_text);
                return type_name ? type_name : project_scripts(guid_text);
            };
            if (const auto loaded = Scene::LoadSceneYaml(scene, scene_text, prefabs, scripts); !loaded)
            {
                LogError(std::format("シーンのファイルを読めない（{} 行目）: {}", loaded.error().line,
                                     loaded.error().message));
                return std::unexpected(E_FAIL);
            }
            if (request.fixed_time_of_day)
            {
                Scene::SetFixedFloatField(scene, TimeOfDayFields::COMPONENT, TimeOfDayFields::TIME,
                                          *request.fixed_time_of_day);
            }
            const auto schedule = Scene::BuildSchedule(Scene::SystemRegistry::Get().GetSystems());
            if (!schedule)
            {
                LogError(std::format("システムの順番を決められない: {}", schedule.error().message));
                return std::unexpected(E_FAIL);
            }
            Scene::SystemRunner system_runner(*schedule);
            RenderExtractContext& extract = GetRenderExtractContext();
            extract.volume_profiles = nullptr;
            if (!options.volume_profile.empty())
            {
                auto profile =
                    RenderPipeline::LoadVolumeProfile(repo_root / std::filesystem::path(options.volume_profile));
                if (!profile)
                {
                    LogError(std::format("Volume Profile を読めない（{} 行目）: {}", profile.error().line,
                                         profile.error().message));
                    return std::unexpected(E_FAIL);
                }
                // Volume の m_Profile はパスか GUID（エディタで保存したシーンは GUID）。表にあれば GUID でも引く。
                const std::optional<Asset::AssetGuid> guid = registry.FindGuid(options.volume_profile);
                // extract はこの関数より長く残るので、Profile は関数に持たせる。
                extract.volume_profiles = [reference = std::string(options.volume_profile),
                                           guid_text = guid ? guid->ToString() : std::string(),
                                           loaded = std::make_shared<const RenderPipeline::VolumeProfile>(
                                               std::move(*profile))](std::string_view asked) {
                    return asked == reference || (!guid_text.empty() && asked == guid_text) ? loaded.get() : nullptr;
                };
            }
            // 環境光は、環境光の設定が ECS に入るまでの仮の値（基準の画像を作ったときの値）。
            extract.scene.ambient = options.ambient;
            std::optional<RenderPipeline::VolumeProfile> volume_profile;
            RenderPipeline::VolumeStack volume_stack;
            RenderPipeline::VolumeManager volume_manager;
            // --volume-profile があれば、シーンごとの既定の代わりに、その Profile
            // を敷く（相対ならリポジトリの根から）。
            if (request.volume_profile || !options.default_volume_profile.empty())
            {
                const std::filesystem::path profile_path =
                    request.volume_profile
                        ? repo_root / *request.volume_profile
                        : (options.default_volume_profile_from_repo ? repo_root : data_directory / "VolumeProfile") /
                              std::filesystem::path(options.default_volume_profile);
                auto loaded = RenderPipeline::LoadVolumeProfile(profile_path, &registry);
                if (!loaded)
                {
                    LogError(std::format("Volume Profile を読めない（{} 行目）: {}", loaded.error().line,
                                         loaded.error().message));
                    return std::unexpected(E_FAIL);
                }
                volume_profile.emplace(std::move(*loaded));
                volume_manager.SetDefaultProfile(&*volume_profile);
            }
            extract.scene.uniform_environment = options.uniform_environment;
            // エディタ用の表示。選択アウトラインを描くエンティティは、引数があればそれ、無ければ既定。
            const bool overlay_enabled = request.editor_overlay || options.always_editor_overlay;
            extract.selection.clear();
            if (overlay_enabled)
            {
                if (!request.selection.empty())
                {
                    extract.selection = request.selection;
                }
                else if (const auto guid = Guid::Parse(options.default_selection))
                {
                    extract.selection.push_back(*guid);
                }
            }
            auto heap = Report(Rhi::DescriptorHeap::Create(device), "ディスクリプタヒープを作れない");
            if (!heap)
            {
                return std::unexpected(heap.error());
            }
            Rhi::CreateDefaultSamplers(device, **heap);
            auto frames = Report(Rhi::FrameResources::Create(device), "フレームの資源を作れない");
            if (!frames)
            {
                return std::unexpected(frames.error());
            }
            Rhi::BarrierMode barrier_mode = request.barrier_mode;
            if (barrier_mode == Rhi::BarrierMode::Enhanced && !device.SupportsEnhancedBarriers())
            {
                LogWarning("この GPU は Enhanced Barriers を使えないので、従来のバリアで描く");
                barrier_mode = Rhi::BarrierMode::Legacy;
            }
            (*frames)->GetCommandList().SetBarrierMode(barrier_mode);
            RenderPipeline::TextureUploader textures(device, **heap, **frames);
            RenderPipeline::ModelUploader uploader(device, **heap, **frames, textures);
            // GPU に載せたモデルは uploader などより先に壊す（宣言をあとにする）。
            ModelLibrary library(registry, project_root);
            extract.models = &library;
            // Animator が引くレストの姿勢とクリップ。
            AnimationLibrary animation_library(registry, project_root);
            Scene::SetAnimationProvider(&animation_library);
            // 呼び出し元に残さないよう、どの終わり方でも外す。
            struct ExtractContextReset
            {
                RenderExtractContext& context;
                ~ExtractContextReset()
                {
                    this->context.models = nullptr;
                    Scene::SetAnimationProvider(nullptr);
                    this->context.selection.clear();
                    this->context.scene = {};
                }
            } extract_reset{extract};
            // Deferred 描画。出力は、仮の出力のパスが sRGB にして Rgba8Unorm へ書く。
            auto deferred =
                Report(RenderPipeline::DeferredRenderer::Create(device, **heap, **frames, Rhi::Format::Rgba8Unorm),
                       "Deferred 描画を作れない");
            if (!deferred)
            {
                return std::unexpected(deferred.error());
            }
            (*deferred)->SetSurfaceCacheTraceMode(request.surface_cache_trace);
            // volume_manager に敷いた Default Profile を、renderer の Volume のブレンドにも渡す（D-PH-63）。
            (*deferred)->SetDefaultVolumeProfileProvider([&volume_profile]() -> const RenderPipeline::VolumeProfile* {
                return volume_profile ? &*volume_profile : nullptr;
            });
            // --render-pipeline-asset、無ければ --project-dir のときだけ、ふつうのシーンの読み込みと同じく
            // <根>/Assets/Settings から選ぶ。
            const std::optional<std::filesystem::path> pipeline_asset_file =
                request.render_pipeline_asset
                    ? std::optional<std::filesystem::path>(request.render_pipeline_asset->is_absolute()
                                                               ? *request.render_pipeline_asset
                                                               : repo_root / *request.render_pipeline_asset)
                    : (request.project_dir
                           ? Asset::SelectRenderPipelineAssetFile(*request.project_dir / "Assets" / "Settings")
                           : std::nullopt);
            if (pipeline_asset_file)
            {
                // 影の設定と拡散項だけを当てる（FR-RND-09。PCSS と Burley の画像）。
                const std::filesystem::path& asset_path = *pipeline_asset_file;
                auto loaded = Asset::LoadRenderPipelineAssetFile(asset_path);
                if (!loaded)
                {
                    LogError(std::format("Render Pipeline Asset を読めない: {} {}", asset_path.generic_string(),
                                         loaded.error().message));
                    return std::unexpected(E_INVALIDARG);
                }
                RenderPipeline::RenderPipelineAsset pipeline_asset;
                pipeline_asset.SetDesc(std::move(*loaded));
                if (!Report((*deferred)->SetShadowSettings(device, pipeline_asset.GetShadowSettings()),
                            "影の設定を当てられない") ||
                    !Report((*deferred)->SetDiffuseModel(device, pipeline_asset.GetDiffuseModel()),
                            "拡散項を当てられない"))
                {
                    return std::unexpected(E_FAIL);
                }
            }
            auto material_cache = Report(RenderPipeline::MaterialCache::Create(textures, registry, project_root),
                                         "マテリアルの表を作れない");
            if (!material_cache)
            {
                return std::unexpected(material_cache.error());
            }
            // エディタ用の表示の選択マスクと ID バッファは、EditorMeshRenderer が描く（Editor Overlay のときだけ）。
            std::unique_ptr<RenderPipeline::EditorMeshRenderer> renderer;
            if (request.editor_overlay || options.always_editor_overlay)
            {
                auto simple = Report(RenderPipeline::EditorMeshRenderer::Create(device, **heap, **frames),
                                     "エディタ用メッシュ描画を作れない");
                if (!simple)
                {
                    return std::unexpected(simple.error());
                }
                renderer = std::move(*simple);
            }
            // エディタ用の表示（Editor Overlay と ImGui）。Stats は描かない（値が毎回変わり、画像で比べられない）。
            std::unique_ptr<RenderPipeline::EditorOverlay> overlay;
            if (overlay_enabled)
            {
                auto created = Report(
                    RenderPipeline::EditorOverlay::Create(device, **heap, **frames, textures, Rhi::Format::Rgba8Unorm),
                    "エディタ用の表示を作れない");
                if (!created)
                {
                    return std::unexpected(created.error());
                }
                overlay = std::move(*created);
            }
            auto target =
                Report(Rhi::Texture::CreateRenderTarget(device, WIDTH, HEIGHT, Rhi::Format::Rgba8Unorm, CLEAR_COLOR),
                       "描画先のテクスチャを作れない");
            if (!target)
            {
                return std::unexpected(target.error());
            }
            auto depth =
                Report(Rhi::Texture::CreateDepthStencil(device, internal_size.x, internal_size.y), "深度を作れない");
            if (!depth)
            {
                return std::unexpected(depth.error());
            }
            auto readback = Report(Rhi::ReadbackBuffer::Create(device, **target), "読み戻しのバッファを作れない");
            if (!readback)
            {
                return std::unexpected(readback.error());
            }
            // SH9 の先頭の float4（L0 の係数）だけを受ける。
            std::unique_ptr<Rhi::ReadbackBuffer> sh9_readback;
            if (options.log_ambient_sh9)
            {
                auto created = Report(Rhi::ReadbackBuffer::CreateForBuffer(device, sizeof(float) * 4),
                                      "SH9 の読み戻しのバッファを作れない");
                if (!created)
                {
                    return std::unexpected(created.error());
                }
                sh9_readback = std::move(*created);
            }
            auto pool = Report(RenderGraph::TransientResourcePool::Create(device, **heap), "プールを作れない");
            if (!pool)
            {
                return std::unexpected(pool.error());
            }
            auto timer =
                Report(RenderGraph::GpuTimer::Create(device, (*frames)->GetFrameCount()), "GPU のタイマを作れない");
            if (!timer)
            {
                return std::unexpected(timer.error());
            }
            Rhi::GpuMarkers markers;
            PassTimingCapture* capture = request.pass_timings;
            std::optional<RenderGraph::PassTimingAverager> averager;
            if (capture != nullptr)
            {
                // 捨てたあとの残りをすべて平均する。残りが無い呼び出しでも窓を 0 にしない。
                averager.emplace(std::max<uint32_t>(
                    1, RenderGraph::GetAveragedFrameCount(request.frame_count, capture->discard_frames)));
            }
            RenderPipeline::EditorMeshRenderer* renderer_pointer = renderer.get();
            RenderPipeline::DeferredRenderer* deferred_pointer = deferred->get();
            if (request.indirect_diffuse_frames > 0)
            {
                deferred_pointer->SetLightingMode(RenderPipeline::DeferredLightingMode::IndirectDiffuseOnly);
            }
            RenderPipeline::MaterialCache* material_pointer = material_cache->get();
            Rhi::Texture* depth_pointer = depth->get();
            // このビューの履歴。アップスケールでは出力の大きさ、それ以外では SSR が拾う前のフレームの色。
            // 最後の WaitIdle まで生きる。
            RenderPipeline::TemporalHistory view_history;
            ModelLibrary* library_pointer = &library;
            const RenderPipeline::RenderScene* scene_pointer = &extract.scene;
            const RenderPipeline::VolumeStack* volume_pointer =
                volume_profile || options.post_process_from_scene_volumes ? &volume_stack : nullptr;

            RenderGraph::RenderGraph graph;
            graph.SetBarrierMode(barrier_mode);
            graph.SetAsyncComputeEnabled(request.async_compute);
            if (barrier_mode == Rhi::BarrierMode::Enhanced)
            {
                // 従来の API で作った出力先の、Enhanced への移し替え（1 回だけ）は、計測するフレームの外で、
                // 別の記録として出して待つ。フレームの中で出したバリアは全部数える。
                auto prepared = (*frames)->BeginFrame();
                if (prepared)
                {
                    (*frames)->GetCommandList().PrepareForEnhancedBarriers(**target);
                    prepared = (*frames)->EndFrame();
                }
                if (prepared)
                {
                    prepared = (*frames)->WaitIdle();
                }
                if (!prepared)
                {
                    LogError(std::format("出力先の Enhanced への移し替えができない: 0x{:08X}",
                                         static_cast<uint32_t>(prepared.error())));
                    return std::unexpected(prepared.error());
                }
            }
            // --animation-time: 全 Animator をこの秒の姿勢にして、時間を進めない（--play が無ければ Stopped で回す）。
            if (request.animation_time)
            {
                Scene::ApplyAnimatorPoses(scene, *request.animation_time);
            }
            const bool is_playing = !options.is_stopped && (request.play || !request.animation_time);
            // --animation-time と --frames 2 以上: 1 フレーム目は姿勢のまま止め、2 フレーム目から Play で進める
            // （「その秒」と「1 フレーム後」を並べて撮る）。
            const bool play_after_pose = request.animation_time && frame_count >= 2;
            std::unique_ptr<Rhi::ReadbackBuffer> motion_readback;
            if (request.capture_motion_vectors)
            {
                auto created = Report(Rhi::ReadbackBuffer::Create(device, WIDTH, HEIGHT, Rhi::Format::Rg16Float),
                                      "モーションベクトルの読み戻しのバッファを作れない");
                if (!created)
                {
                    return std::unexpected(created.error());
                }
                motion_readback = std::move(*created);
            }
            // --report-exposure: 最後のフレームの Scene Color と露出のバッファを読み戻す。
            std::unique_ptr<Rhi::ReadbackBuffer> exposure_color_readback;
            std::unique_ptr<Rhi::ReadbackBuffer> exposure_state_readback;
            // --indirect-diffuse-frames: 同じ読み戻しで、最後の N フレームの露出前の線形の色を集める。
            std::vector<std::vector<float>> linear_frames;
            const auto keeps_linear_frame = [&request, frame_count](uint32_t frame) {
                return request.indirect_diffuse_frames > 0 && frame + request.indirect_diffuse_frames >= frame_count;
            };
            if (request.exposure_report || request.indirect_diffuse_frames > 0)
            {
                auto color = Report(Rhi::ReadbackBuffer::Create(device, WIDTH, HEIGHT, Rhi::Format::Rgba16Float),
                                    "Scene Color の読み戻しのバッファを作れない");
                if (!color)
                {
                    return std::unexpected(color.error());
                }
                exposure_color_readback = std::move(*color);
                auto state = Report(Rhi::ReadbackBuffer::CreateForBuffer(device, RenderPipeline::EXPOSURE_BUFFER_SIZE),
                                    "露出のバッファの読み戻しのバッファを作れない");
                if (!state)
                {
                    return std::unexpected(state.error());
                }
                exposure_state_readback = std::move(*state);
            }
            // --day-length と --fixed-delta: 時刻をフレーム番号から数え直す。フレーム 0 は始めの時刻（経過時間 0）、
            // フレーム k は始めから k 回進めた時刻。float を毎フレーム足すと誤差が溜まり、1 日の終わりで 0 に戻る。
            const bool counts_time_of_day = request.day_length > 0.0f && request.fixed_delta.has_value();
            std::vector<float> day_start_times;
            // Time Of Day を持つエンティティの置き場。フレームごとに集め直すので、確保を使い回す。
            std::vector<Scene::Entity> clocks;
            if (request.day_length > 0.0f)
            {
                Scene::CollectWithComponent(scene, TimeOfDayFields::COMPONENT, clocks);
                for (const Scene::Entity& clock : clocks)
                {
                    Scene::WriteFloatField(clock, TimeOfDayFields::COMPONENT, TimeOfDayFields::DAY_LENGTH,
                                           request.day_length);
                    day_start_times.push_back(
                        Scene::ReadFloatField(clock, TimeOfDayFields::COMPONENT, TimeOfDayFields::TIME).value_or(0.0f));
                }
            }
            // --frame-stats: フレームごとに Final の入力を数え、GPU の完了を待って読む。記録は先に確保する。
            std::unique_ptr<RenderPipeline::FrameStatistics> frame_statistics;
            std::unique_ptr<Rhi::RootSignature> statistics_root;
            std::optional<Scene::Entity> demo_character;
            std::vector<Quaternion> first_bone_rotations;
            if (request.demo_run_stats != nullptr)
            {
                auto root = Report(Rhi::RootSignature::Create(device), "ルートシグネチャを作れない");
                if (!root)
                {
                    return std::unexpected(root.error());
                }
                statistics_root = std::move(*root);
                auto statistics = Report(RenderPipeline::FrameStatistics::Create(device, **heap, *statistics_root),
                                         "フレームの統計を作れない");
                if (!statistics)
                {
                    return std::unexpected(statistics.error());
                }
                frame_statistics = std::move(*statistics);
                request.demo_run_stats->frames.clear();
                request.demo_run_stats->frames.reserve(frame_count);
                demo_character = FindDemoCharacter(scene);
                // Humanoid のボーンは 55 個まで。余裕を持って確保する。
                first_bone_rotations.reserve(128);
            }
            // Transform System より前に動くシステム（Orbit
            // Camera）が、最初のフレームでもワールドの行列を読めるようにする。
            Scene::UpdateTransforms(scene);
            for (uint32_t frame = 0; frame < frame_count; ++frame)
            {
                PixFrameScope pix_frame(request.pix_capture, frame == request.pix_capture_frame);
                AllocationCountingFrameScope allocation_counting(request.count_allocations, frame);
                // システムの実行: Transform の計算（Simulation）のあと、描画データの取り出し（Presentation）。
                const bool playing = is_playing || (play_after_pose && frame >= 1);
                // 最初のフレームは保存したシーンの位置で描き、2 フレーム目から動かす（前のフレームとの差が motion
                // になる）。
                if (request.camera_motion && frame >= 1)
                {
                    auto motion = *request.camera_motion;
                    // 長時間の確保計測でも被写体を視野に保つため、画像テストの最初の2位置を往復する。
                    if (request.count_allocations && frame % 2 == 0)
                    {
                        for (float& component : motion)
                        {
                            component = -component;
                        }
                    }
                    MoveDrawnCamera(scene, motion);
                }
                if (request.fixed_delta)
                {
                    float delta = static_cast<float>(*request.fixed_delta);
                    if (counts_time_of_day && frame == 0)
                    {
                        delta = 0.0f;
                    }
                    else if (counts_time_of_day)
                    {
                        // 1 つ前のフレームの時刻に戻してから、システムに 1 回分だけ進めさせる。
                        Scene::CollectWithComponent(scene, TimeOfDayFields::COMPONENT, clocks);
                        for (size_t index = 0; index < clocks.size(); ++index)
                        {
                            const float previous = DemoRunFrameTime(day_start_times[index], frame - 1,
                                                                    *request.fixed_delta, request.day_length);
                            Scene::WriteFloatField(clocks[index], TimeOfDayFields::COMPONENT, TimeOfDayFields::TIME,
                                                   previous >= 1.0f ? 0.0f : previous);
                        }
                    }
                    system_runner.Run(scene, Scene::FrameAdvance{.run_play_only = playing}, delta);
                }
                else
                {
                    system_runner.Run(scene, playing);
                }
                if (extract.scene.meshes.empty() || !extract.scene.camera)
                {
                    LogError("シーンから描くものを取り出せなかった（メッシュかカメラが無い）");
                    return std::unexpected(E_FAIL);
                }
                auto recorded = (*frames)->BeginFrame();
                if (recorded)
                {
                    textures.Collect();
                    uploader.Collect();
                    if (const auto uploaded = library.UploadPending(uploader); !uploaded)
                    {
                        return std::unexpected(uploaded.error());
                    }
                    Rhi::CommandList& commands = (*frames)->GetCommandList();
                    // Reflection Probe は、変わったときだけ、メインの描画の前に 6 面を撮る。
                    if (const auto captured = deferred_pointer->CaptureReflectionProbes(
                            commands, *scene_pointer, library.GetGpuModels(), *material_pointer);
                        !captured)
                    {
                        LogError(std::format("Reflection Probe を撮れない: 0x{:08X}",
                                             static_cast<uint32_t>(captured.error())));
                        return std::unexpected(captured.error());
                    }
                    graph.Reset();
                    // 出力は、グラフのあとで読み戻すので CopySource で終える。次のフレームは、その状態から始まる。
                    const RenderGraph::TextureHandle output =
                        graph.ImportTexture("Output", {.width = WIDTH,
                                                       .height = HEIGHT,
                                                       .format = Rhi::Format::Rgba8Unorm,
                                                       .initial_state = frame == 0 ? Rhi::ResourceState::RenderTarget
                                                                                   : Rhi::ResourceState::CopySource,
                                                       .final_state = Rhi::ResourceState::CopySource});
                    graph.SetImportedTexture(output, **target);
                    graph.AddPass(
                        "Clear", [output](RenderGraph::RenderGraphBuilder& builder) { builder.Write(output); },
                        [output](RenderGraph::RenderGraphContext& context) {
                            context.GetCommandList().ClearRenderTarget(context.GetTexture(output), DEFAULT_CLEAR_COLOR);
                        });
                    // 描画のパス（Depth Prepass、GBuffer、Deferred Lighting、仮の出力）。
                    RenderPipeline::RenderView render_view =
                        RenderPipeline::MakeRenderView(*scene_pointer, internal_size.x, internal_size.y, depth_pointer);
                    if (upscaling)
                    {
                        render_view.output_width = WIDTH;
                        render_view.output_height = HEIGHT;
                        render_view.temporal_history = &view_history;
                    }
                    else if (request.render_scale ||
                             render_view.anti_aliasing != RenderPipeline::AntiAliasingMode::TemporalAntiAliasing)
                    {
                        // 履歴が無いと SSR のパスが足されない。倍率を指定しない TAA のカメラには渡さない（渡すと
                        // TAA が掛かり、ヘッドレスの今までの絵が変わるため）。倍率を指定したときは 1 倍でも渡す
                        // （アップスケールした絵と比べる 1 倍の絵に、同じく TAA を掛けるため）。
                        render_view.temporal_history = &view_history;
                    }
                    render_view.draw_mode = request.draw_mode;
                    render_view.debug_view_mode = request.debug_view_mode;
                    render_view.overlay_exposure_histogram = true; // ヘッドレスの最終出力にも重ねる
                    if (options.post_process_from_scene_volumes && render_view.camera && scene_pointer->camera)
                    {
                        const auto& eye = render_view.camera->position;
                        volume_manager.Update(volume_stack, scene_pointer->volumes, Vector3{eye.x, eye.y, eye.z},
                                              LayerMask{scene_pointer->camera->volume_mask});
                    }
                    else if (volume_pointer)
                    {
                        volume_manager.Update(volume_stack, {}, Vector3{}, LayerMask{});
                    }
                    deferred_pointer->Render(graph, *scene_pointer, render_view, library.GetGpuModels(),
                                             *material_pointer, output, volume_pointer);
                    // shortcut: アップスケール中は深度が内部解像度で出力と大きさが合わないため、Editor Overlay
                    // を描かない。
                    // オーバーレイ付きのアップスケールの絵が要るようになったら、出力の大きさの深度を別に持つ。
                    if (overlay && !upscaling)
                    {
                        // 描画の最後の Editor Overlay（グリッド、選択アウトライン）と ImGui（アイコン）のパス。
                        RenderPipeline::EditorOverlay* overlay_pointer = overlay.get();
                        const bool draw_volumes = options.draw_volume_gizmos;
                        graph.AddPass(
                            "Editor Overlay",
                            [output](RenderGraph::RenderGraphBuilder& builder) { builder.Write(output); },
                            [output, overlay_pointer, renderer_pointer, depth_pointer, library_pointer, scene_pointer,
                             draw_volumes](RenderGraph::RenderGraphContext& context) {
                                const RenderPipeline::EditorOverlayOptions overlay_options{.draw_volumes =
                                                                                               draw_volumes};
                                overlay_pointer->RenderOverlay(*scene_pointer, library_pointer->GetGpuModels(),
                                                               *renderer_pointer, context.GetTexture(output),
                                                               *depth_pointer, overlay_options);
                            });
                        graph.AddPass(
                            "ImGui", [output](RenderGraph::RenderGraphBuilder& builder) { builder.Write(output); },
                            [output, overlay_pointer, scene_pointer](RenderGraph::RenderGraphContext& context) {
                                overlay_pointer->RenderImGui(*scene_pointer, context.GetTexture(output), {});
                            });
                    }
                    if (motion_readback)
                    {
                        const RenderGraph::TextureHandle motion = deferred_pointer->GetGBufferTargets().motion_vectors;
                        const Rhi::ReadbackBuffer* motion_target = motion_readback.get();
                        graph.AddPass(
                            "Readback Motion Vectors",
                            [motion](RenderGraph::RenderGraphBuilder& builder) {
                                builder.Read(motion, RenderGraph::Access::CopySource);
                                builder.AllowPassCulling(false);
                            },
                            [motion, motion_target](RenderGraph::RenderGraphContext& context) {
                                context.GetCommandList().CopyTextureRegionToReadback(context.GetTexture(motion), 0, 0,
                                                                                     *motion_target);
                            });
                    }
                    if (exposure_color_readback)
                    {
                        const RenderGraph::TextureHandle scene_color = deferred_pointer->GetSceneColor();
                        const Rhi::ReadbackBuffer* color_target = exposure_color_readback.get();
                        graph.AddPass(
                            "Readback Scene Color",
                            [scene_color](RenderGraph::RenderGraphBuilder& builder) {
                                builder.Read(scene_color, RenderGraph::Access::CopySource);
                                builder.AllowPassCulling(false);
                            },
                            [scene_color, color_target](RenderGraph::RenderGraphContext& context) {
                                context.GetCommandList().CopyTextureRegionToReadback(context.GetTexture(scene_color), 0,
                                                                                     0, *color_target);
                            });
                    }
                    if (frame_statistics)
                    {
                        const RenderGraph::TextureHandle final_input = deferred_pointer->GetFinalInput();
                        if (!final_input.IsValid())
                        {
                            LogError("後処理を通らないシーンなので、フレームの統計を数えられない");
                            return std::unexpected(E_FAIL);
                        }
                        RenderPipeline::AddFrameStatisticsPass(graph, *frame_statistics, **heap, *statistics_root,
                                                               final_input, WIDTH, HEIGHT);
                    }
                    const RenderGraph::CompiledGraph& compiled = graph.Compile();
                    // パスの一覧は、平均する初めのフレームで取る。フレーム 0 は前のフレームの履歴が
                    // 無く、履歴を読むパス（SSR など）がグラフに入らないため。
                    if (averager && frame == std::min(capture->discard_frames, request.frame_count - 1))
                    {
                        std::vector<std::string> names;
                        std::vector<std::string> culled_names;
                        for (uint32_t pass = 0; pass < graph.GetPassCount(); ++pass)
                        {
                            (compiled.IsCulled(pass) ? culled_names : names).push_back(graph.GetPass(pass).name);
                        }
                        averager->SetPasses(std::move(names), std::move(culled_names));
                    }
                    recorded = (*timer)->BeginFrame(commands);
                    if (recorded)
                    {
                        markers.ClearRecords();
                        // Compute のパスは compute のキューへ出す（graphics の list は同じ commands のまま出し直す）。
                        recorded = graph.Execute(**pool, **frames, markers, **timer);
                    }
                    if (recorded && request.render_graph_dump != nullptr && frame + 1 == frame_count)
                    {
                        *request.render_graph_dump = RenderGraph::ToJson(graph.CaptureSnapshot()).dump(2);
                    }
                    if (recorded && request.barrier_report != nullptr)
                    {
                        // Execute のあとの値は、CommandList が実際に出した本数。
                        request.barrier_report->mode = compiled.barrier_mode;
                        request.barrier_report->count = compiled.emitted_barrier_count;
                        request.barrier_report->is_valid = true;
                    }
                    if (recorded)
                    {
                        // 読み戻しの複写はヘッドレスだけの作業なので、フレームの最後のタイムスタンプのあとに置く。
                        (*timer)->EndFrame(commands);
                        commands.CopyTextureToReadback(**target, **readback);
                        if (sh9_readback)
                        {
                            commands.CopyBufferToReadback(deferred_pointer->GetAmbientSh9(), *sh9_readback);
                        }
                        if (exposure_state_readback && (frame + 1 == frame_count || keeps_linear_frame(frame)))
                        {
                            if (RenderPipeline::ExposureState* state = deferred_pointer->GetExposureState())
                            {
                                state->RecordCopyToReadback(commands, *exposure_state_readback);
                            }
                        }
                        recorded = (*frames)->EndFrame();
                    }
                }
                if (recorded && averager)
                {
                    // 測るときは、フレームごとに GPU
                    // の完了を待ち、そのフレームの結果を読む（平均するフレームがそろう）。
                    recorded = (*frames)->WaitIdle();
                    if (recorded)
                    {
                        recorded = (*timer)->CollectLatest();
                    }
                    if (recorded && frame >= capture->discard_frames)
                    {
                        averager->AddFrame((*timer)->GetTimingsFrame(), (*timer)->GetPassTimings(),
                                           (*timer)->GetFrameMilliseconds());
                        capture->queue_overlap_us += RenderGraph::MeasureQueueOverlap((*timer)->GetPassTimings());
                        capture->clock_calibrated = (*timer)->IsClockCalibrated();
                    }
                }
                if (recorded && frame_statistics)
                {
                    recorded = (*frames)->WaitIdle();
                    if (recorded)
                    {
                        const auto counted = Report(frame_statistics->Read(), "フレームの統計を読み戻せない");
                        if (!counted)
                        {
                            return std::unexpected(counted.error());
                        }
                        DemoFrameRecord record{.frame = frame,
                                               .nan_count = counted->nan_count,
                                               .inf_count = counted->inf_count,
                                               .mean_luminance = counted->mean_luminance};
                        if (counts_time_of_day && !day_start_times.empty())
                        {
                            // シーンの値は 1 日の終わりで 0 に戻るので、数え直した時刻を書く。
                            record.time = DemoRunFrameTime(day_start_times.front(), frame, *request.fixed_delta,
                                                           request.day_length);
                        }
                        else
                        {
                            Scene::CollectWithComponent(scene, TimeOfDayFields::COMPONENT, clocks);
                            if (!clocks.empty())
                            {
                                record.time = Scene::ReadFloatField(clocks.front(), TimeOfDayFields::COMPONENT,
                                                                    TimeOfDayFields::TIME)
                                                  .value_or(record.time);
                            }
                        }
                        if (demo_character)
                        {
                            record.bone_change_degrees =
                                MeasureBoneChange(scene, *demo_character, first_bone_rotations);
                        }
                        request.demo_run_stats->frames.push_back(record);
                    }
                }
                if (recorded && keeps_linear_frame(frame))
                {
                    recorded = (*frames)->WaitIdle();
                    if (recorded)
                    {
                        const auto state_bytes =
                            Report(exposure_state_readback->Read(), "露出のバッファを読み戻せない");
                        if (!state_bytes)
                        {
                            return std::unexpected(state_bytes.error());
                        }
                        const auto color_bytes = Report(exposure_color_readback->Read(), "Scene Color を読み戻せない");
                        if (!color_bytes)
                        {
                            return std::unexpected(color_bytes.error());
                        }
                        const bool has_exposure = deferred_pointer->GetExposureState() != nullptr;
                        linear_frames.push_back(
                            DecodeSceneColor(*state_bytes, *color_bytes, WIDTH, HEIGHT, has_exposure));
                    }
                }
                if (!recorded)
                {
                    LogError(std::format("フレーム {} を描けない: 0x{:08X}", frame,
                                         static_cast<uint32_t>(recorded.error())));
                    return std::unexpected(recorded.error());
                }
            }
            if (averager)
            {
                const auto averages = averager->GetAverages();
                capture->result.passes.assign(averages.begin(), averages.end());
                capture->result.frame_milliseconds = averager->GetFrameMilliseconds();
                // Reflection Probe の撮影は、最初のフレームだけ。パスの合計と比べないので、別に持つ。
                capture->capture_passes = deferred_pointer->CollectCaptureTimings();
                capture->sample_count = averager->GetSampleCount();
                // 足した重なりを、平均したフレームの数で割る。
                capture->queue_overlap_us /= std::max(capture->sample_count, 1u);
                capture->width = WIDTH;
                capture->height = HEIGHT;
            }
            if (const auto idle = (*frames)->WaitIdle(); !idle)
            {
                LogError(std::format("GPU の完了を待てない: 0x{:08X}", static_cast<uint32_t>(idle.error())));
                return std::unexpected(idle.error());
            }
            if (const RenderPipeline::LightingStats stats = deferred_pointer->CollectLightingStats(); stats.is_valid)
            {
                LogInfo(std::format("クラスタードライト: 上限を超えて捨てた数 = {}", stats.dropped_light_count));
            }
            if (sh9_readback)
            {
                const auto bytes = Report(sh9_readback->Read(), "SH9 を読み戻せない");
                if (!bytes)
                {
                    return std::unexpected(bytes.error());
                }
                std::array<float, 3> l0{};
                std::memcpy(l0.data(), bytes->data(), sizeof(l0));
                LogInfo(std::format("環境光の SH9 の L0 の係数（放射輝度。{}）= ({:.6g}, {:.6g}, {:.6g})",
                                    options.scene_file, l0[0], l0[1], l0[2]));
            }
            if (request.exposure_report)
            {
                // 露出の状態が無い（ポストプロセスを通らない）シーンは、報告を無効のままにする。
                if (const RenderPipeline::ExposureState* state = deferred_pointer->GetExposureState())
                {
                    const auto state_bytes = Report(exposure_state_readback->Read(), "露出のバッファを読み戻せない");
                    if (!state_bytes)
                    {
                        return std::unexpected(state_bytes.error());
                    }
                    const auto color_bytes = Report(exposure_color_readback->Read(), "Scene Color を読み戻せない");
                    if (!color_bytes)
                    {
                        return std::unexpected(color_bytes.error());
                    }
                    *request.exposure_report =
                        MakeExposureReport(*state_bytes, *color_bytes, WIDTH, HEIGHT, state->GetSettings());
                }
            }
            auto pixels = Report((*readback)->Read(), "描いた画像を読み戻せない");
            if (!pixels)
            {
                return std::unexpected(pixels.error());
            }
            if (motion_readback)
            {
                auto motion_bytes = Report(motion_readback->Read(), "モーションベクトルを読み戻せない");
                if (!motion_bytes)
                {
                    return std::unexpected(motion_bytes.error());
                }
                *pixels = EncodeMotionVectors(*motion_bytes, WIDTH, HEIGHT);
            }
            std::vector<float> linear_rgb;
            if (request.path_tracer)
            {
                // 上のループが取り出した最後のフレームのシーンを、パストレーサで目標の spp まで描く。
                auto traced = Report(RenderPathTraced(device, **heap, **frames, extract.scene, library.GetGpuModels(),
                                                      **material_cache, request, WIDTH, HEIGHT),
                                     "パストレーサで描けない");
                if (!traced)
                {
                    return std::unexpected(traced.error());
                }
                linear_rgb.resize(static_cast<size_t>(WIDTH) * HEIGHT * 3);
                // --path-tracer-display: Game View の既定の表示と同じく、カメラの物理露出を掛けて sRGB にする。
                // Volume の Exposure と Tonemapping は見ない（既定の Physical Camera と None のシーンだけに使える）。
                const bool display = request.path_tracer_display && extract.scene.camera.has_value();
                const float exposure = display ? RenderPipeline::ComputeExposureFromEv100(RenderPipeline::ComputeEv100(
                                                     extract.scene.camera->aperture,
                                                     extract.scene.camera->shutter_speed, extract.scene.camera->iso))
                                               : 1.0f;
                for (size_t pixel = 0; pixel < static_cast<size_t>(WIDTH) * HEIGHT; ++pixel)
                {
                    for (size_t channel = 0; channel < 3; ++channel)
                    {
                        const float value = (*traced)[pixel * 4 + channel];
                        linear_rgb[pixel * 3 + channel] = value;
                        // 既定の PNG は線形の値を 0〜1 に切って 8bit にするだけ（トーンマップなし）。
                        // 正解の値は .pfm。
                        float shown = std::clamp(value * exposure, 0.0f, 1.0f);
                        if (display)
                        {
                            // sRGB の OETF（IEC 61966-2-1）。
                            shown =
                                shown <= 0.0031308f ? shown * 12.92f : 1.055f * std::pow(shown, 1.0f / 2.4f) - 0.055f;
                        }
                        (*pixels)[pixel * 4 + channel] = static_cast<uint8_t>(shown * 255.0f + 0.5f);
                    }
                    (*pixels)[pixel * 4 + 3] = 255;
                }
            }
            library.ReleaseAll(uploader);
            uploader.Collect();
            textures.Collect();
            if (linear_rgb.empty() && !linear_frames.empty())
            {
                linear_rgb = linear_frames.back();
            }
            return TestSceneImage{.width = WIDTH,
                                  .height = HEIGHT,
                                  .pixels = std::move(*pixels),
                                  .linear_rgb = std::move(linear_rgb),
                                  .linear_frames = std::move(linear_frames)};
        }

        Result<TestSceneImage> RenderSponza(Rhi::Device& device, const TestSceneRequest& request)
        {
            const std::filesystem::path gltf_path = FindTestDataDirectory() / "Sponza" / "glTF" / "Sponza.gltf";
            std::error_code error;
            if (!std::filesystem::exists(gltf_path, error))
            {
                LogError(
                    std::format("Sponza が無い: {}（Tools\\GetSponza.ps1 で取得する）", ToUtf8(gltf_path.wstring())));
                return std::unexpected(TEST_SCENE_DATA_MISSING);
            }
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_sponza.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .asset_folder = "Sponza",
                                   // 性能の設定が Volume で足す、Bloom の汚れと Color Lookup のテクスチャを引くため。
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material",
                                   .extra_repo_asset_folder = "Assets/VisualTests/Data/PostProcess"});
        }

        // 内蔵のプリミティブ（Cube、Sphere、Plane）を並べたシーン。固定の GUID を BuiltinAssets
        // の表で解決して描く ので、データのフォルダは要らない。既定のマテリアルは白の基底色（Lit の既定のマテリアルへは
        // Deferred 描画で替える）。
        // エディタ用の表示の画像テスト。ライト、カメラ、Volume、選んだ物（Cube）を 1
        // つずつ置き、カメラは固定。 Editor Overlay（グリッド、選択アウトライン）と ImGui（アイコン）を常に描く。
        Result<TestSceneImage> RenderOverlayScene(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_overlay.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .always_editor_overlay = true,
                                   .default_selection = "a7000000000000000000000000000006",
                                   .draw_volume_gizmos = false});
        }

        Result<TestSceneImage> RenderVolumeGizmoScene(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_volume_gizmo.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .always_editor_overlay = true,
                                   .default_selection = "a8000000000000000000000000000004"});
        }

        // 配置の統合テスト用シーン。床（Plane）と箱（Cube）、固定のカメラ。
        Result<TestSceneImage> RenderPlacementScene(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(
                device, request,
                {.scene_file = "test_placement.scene", .width = 640, .height = 360, .ambient = {0.25f, 0.27f, 0.32f}});
        }

        Result<TestSceneImage> RenderPrimitives(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(
                device, request,
                {.scene_file = "test_primitives.scene", .width = 640, .height = 360, .ambient = {0.25f, 0.27f, 0.32f}});
        }

        // 描画モードとデバッグ表示の画像テスト。既知の基底色の平面、箱、球を固定のカメラで描く。
        // モードは --draw-mode、--debug-view で選ぶ（画像の名前は test_debug_view_<モード名>）。
        Result<TestSceneImage> RenderDebugView(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_debug_view.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material"});
        }

        // ホワイトファーネステスト。Base Color 白、Metallic 0 と 1、Smoothness 0 / 0.5 / 1
        // の 6 つの球（Assets/VisualTests/Data/Material/Furnace/ の .mat）。ライトは置かない（環境は一様な白、L = 1）。
        Result<TestSceneImage> RenderFurnace(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_furnace.scene",
                                   .width = 512,
                                   .height = 256,
                                   .ambient = {1.0f, 1.0f, 1.0f},
                                   .uniform_environment = Float3{1.0f, 1.0f, 1.0f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material"});
        }

        // Cornell Box。内寸 5.5 m の箱、左の壁が赤、右の壁が緑、白い箱が 2 つ、
        // 天井の下に真下を向いた Spot が 1 つ（Assets/VisualTests/Data/Material/CornellBox/ の
        // .mat）。パストレーサの正解 （--path-tracer）と、SCGI の比較が使う。
        Result<TestSceneImage> RenderCornellBox(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_cornell_box.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.0f, 0.0f, 0.0f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material"});
        }

        // Cornell Box を SCGI 入で描く（GI パネルの画像。FR-DBG-11）。test_cornell_box の画を変えないため、SCGI は
        // 別の名前のシーンで、Default Profile（test_cornell_box_gi.volumeprofile）から入にする。
        Result<TestSceneImage> RenderCornellBoxGi(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_cornell_box.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.0f, 0.0f, 0.0f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material",
                                   .default_volume_profile = "test_cornell_box_gi.volumeprofile"});
        }

        // 1024 灯のクラスタードライトと透明物。Point と Spot を合わせて 1024 灯と、
        // Premultiplied Alpha の透明の板 4 枚（Assets/VisualTests/Data/Material/ClusteredLights の .mat）。シーンは
        // Tools/MakeClusteredLightsScene.ps1 が作る。Directional は置かない。
        Result<TestSceneImage> RenderClusteredLights(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_clustered_lights.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material"});
        }

        // 影。Directional のカスケードの影と、Spot と Point のアトラスの影。シーンは
        // Tests/Scenes/test_shadows.scene（マテリアルは Assets/VisualTests/Data/Material/Furnace の白、Metallic 0）。
        Result<TestSceneImage> RenderShadows(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_shadows.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material"});
        }

        // RT の影。地面、箱、球と、斜めの Directional Light。真上のカメラ。RT の影のマスクは
        // Deferred の影（CSM）を置き換えないので、画像は CSM の影のまま（比べる値は RayTracedShadowTests が測る）。
        Result<TestSceneImage> RenderRtShadow(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_rt_shadow.scene",
                                   .width = 512,
                                   .height = 512,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material"});
        }

        // PCSS（FR-RND-09）。平面に高さ 5 m の柱を立て、Directional を斜め 45° から当て、真上から影を描く。
        // PCSS は --render-pipeline-asset の Asset で選ぶ（既定は PCF 5×5）。
        Result<TestSceneImage> RenderPcss(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_pcss.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material"});
        }

        // Contact Shadows（FR-RND-09）。平面に箱を 3 つ置き、低く斜めのカメラで接地部を描く。Contact Shadows は
        // シーンの Global Volume（test_contact_shadows.volumeprofile）で入にする。Profile は Contact Shadows
        // だけを持つので、Profile を外すと、ほかを変えずに切の画が描ける（ContactShadowsMaskTests）。
        Result<TestSceneImage> RenderContactShadows(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_contact_shadows.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material",
                                   .volume_profile = "Tests/Scenes/test_contact_shadows.volumeprofile",
                                   .post_process_from_scene_volumes = true});
        }

        // Burley 拡散（FR-RND-09）。Smoothness 0、0.5、1 の白い球を並べ、Directional 1 灯で縁を描く。
        // Burley は --render-pipeline-asset の Asset で選ぶ（既定は Lambert）。
        Result<TestSceneImage> RenderBurley(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_burley.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material"});
        }

        // ポストプロセスの画像テスト（
        // test_pp_<effect>）。全効果で同じ中身のシーン（既知の基底色の 床、箱、球と Directional Light）で、Default
        // Profile だけを替える。
        Result<TestSceneImage> RenderPostProcessScene(Rhi::Device& device, const TestSceneRequest& request,
                                                      std::string_view scene_file, std::string_view profile)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = scene_file,
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material",
                                   .default_volume_profile = profile});
        }

        // ポストプロセスの画像テストの共通のシーン（色の帯と明るさの段階の面、球、床、Directional
        // Light、固定露出）。効果の Profile は、シーンの Global Volume の m_Profile（volume_profile
        // と同じ文字列）から決まる。その下に、 ランタイムと同じ Default Profile（PBR Neutral と Physical Camera
        // 露出）を敷く。
        Result<TestSceneImage> RenderPostProcessChartScene(Rhi::Device& device, const TestSceneRequest& request,
                                                           std::string_view scene_file, std::string_view volume_profile)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = scene_file,
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material",
                                   .default_volume_profile = "Assets/Settings/DefaultVolumeProfile.volumeprofile",
                                   .default_volume_profile_from_repo = true,
                                   .volume_profile = volume_profile,
                                   .post_process_from_scene_volumes = true});
        }

        Result<TestSceneImage> RenderTaa(Rhi::Device& device, const TestSceneRequest& request)
        {
            // TAA の画像テスト（test_taa）。細い棒と高いコントラストの縁を、カメラの
            // Anti-aliasing を TAA にして描く。露出は test_pp_tonemapping と同じ Default Profile で固定する。
            return RenderPostProcessScene(device, request, "test_taa.scene", "test_pp_tonemapping.volumeprofile");
        }

        Result<TestSceneImage> RenderFxaa(Rhi::Device& device, const TestSceneRequest& request)
        {
            // FXAA の画像テスト（test_fxaa）。test_taa と同じ配置で、カメラの Anti-aliasing だけを FXAA にする。
            return RenderPostProcessScene(device, request, "test_fxaa.scene", "test_pp_tonemapping.volumeprofile");
        }

        Result<TestSceneImage> RenderPpTonemapping(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessChartScene(device, request, "test_pp_tonemapping.scene",
                                               "Tests/Data/VolumeProfile/test_pp_tonemapping.volumeprofile");
        }

        Result<TestSceneImage> RenderGameView(Rhi::Device& device, const TestSceneRequest& request)
        {
            // Game View はメインカメラ（Tag=MainCamera）の絵を、ポストプロセス込みで描く。シーンは
            // test_pp_tonemapping のチャートに Tag の無いカメラを足したもの。
            return RenderPostProcessChartScene(device, request, "test_game_view.scene",
                                               "Tests/Data/VolumeProfile/test_pp_tonemapping.volumeprofile");
        }

        Result<TestSceneImage> RenderPpColorAdjustments(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessChartScene(device, request, "test_pp_color_adjustments.scene",
                                               "Tests/Data/VolumeProfile/test_pp_color_adjustments.volumeprofile");
        }

        Result<TestSceneImage> RenderPpWhiteBalance(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessChartScene(device, request, "test_pp_white_balance.scene",
                                               "Tests/Data/VolumeProfile/test_pp_white_balance.volumeprofile");
        }

        Result<TestSceneImage> RenderPpScreenSpaceLensFlare(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_screen_space_lens_flare.scene",
                                          "test_pp_screen_space_lens_flare.volumeprofile");
        }

        Result<TestSceneImage> RenderPpDepthOfFieldGaussian(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_depth_of_field_gaussian.scene",
                                          "test_pp_depth_of_field_gaussian.volumeprofile");
        }

        Result<TestSceneImage> RenderPpDepthOfFieldBokeh(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_depth_of_field_bokeh.scene",
                                          "test_pp_depth_of_field_bokeh.volumeprofile");
        }

        // カメラだけのモーションブラー。--camera-motion でカメラを動かす。
        Result<TestSceneImage> RenderPpMotionBlur(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_motion_blur.scene",
                                          "test_pp_motion_blur.volumeprofile");
        }

        Result<TestSceneImage> RenderPpPaniniProjection(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_panini_projection.scene",
                                          "test_pp_panini_projection.volumeprofile");
        }

        Result<TestSceneImage> RenderPpBloom(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_bloom.scene", "test_pp_bloom.volumeprofile");
        }

        // 自動露出（Automatic）の Profile で描く。
        // 露出のヒストグラムのデバッグ表示の画像テスト（test_pp_exposure_histogram）が使う。
        Result<TestSceneImage> RenderPpExposure(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_exposure.scene", "test_pp_exposure.volumeprofile");
        }

        Result<TestSceneImage> RenderPpVignette(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_vignette.scene", "test_pp_vignette.volumeprofile");
        }

        Result<TestSceneImage> RenderPpChromaticAberration(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_chromatic_aberration.scene",
                                          "test_pp_chromatic_aberration.volumeprofile");
        }

        Result<TestSceneImage> RenderPpLensDistortion(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_lens_distortion.scene",
                                          "test_pp_lens_distortion.volumeprofile");
        }

        Result<TestSceneImage> RenderPpFilmGrain(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_film_grain.scene",
                                          "test_pp_film_grain.volumeprofile");
        }

        Result<TestSceneImage> RenderPpChannelMixer(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_channel_mixer.scene",
                                          "test_pp_channel_mixer.volumeprofile");
        }

        Result<TestSceneImage> RenderPpLiftGammaGain(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_lift_gamma_gain.scene",
                                          "test_pp_lift_gamma_gain.volumeprofile");
        }

        Result<TestSceneImage> RenderPpShadowsMidtonesHighlights(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_shadows_midtones_highlights.scene",
                                          "test_pp_shadows_midtones_highlights.volumeprofile");
        }

        Result<TestSceneImage> RenderPpSplitToning(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_split_toning.scene",
                                          "test_pp_split_toning.volumeprofile");
        }

        Result<TestSceneImage> RenderPpColorCurves(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_color_curves.scene",
                                          "test_pp_color_curves.volumeprofile");
        }

        Result<TestSceneImage> RenderPpColorLookup(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderPostProcessScene(device, request, "test_pp_color_lookup.scene",
                                          "test_pp_color_lookup.volumeprofile");
        }

        // 空。水平な地面、地平線と天頂が入るカメラ、Directional Light（100000 lux）。
        // 太陽高度 60°、15°、2° をシーンファイルで分ける。空は Volume の解決が renderer に無いため、既定値のまま。
        Result<TestSceneImage> RenderSky(Rhi::Device& device, const TestSceneRequest& request, std::string_view file,
                                         bool log_ambient_sh9 = false)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = file,
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.0f, 0.0f, 0.0f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material",
                                   .log_ambient_sh9 = log_ambient_sh9});
        }
        // 昼夜の明るさへの自動露出の追従。test_time_of_day_000 / _050 の写しに、Automatic の Exposure を
        // Default Profile で入れる。Stopped で回して、時刻を進めない。
        Result<TestSceneImage> RenderTimeOfDayExposure(Rhi::Device& device, const TestSceneRequest& request,
                                                       std::string_view file)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = file,
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.0f, 0.0f, 0.0f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material",
                                   .default_volume_profile = "test_time_of_day_exposure.volumeprofile",
                                   .is_stopped = true});
        }

        Result<TestSceneImage> RenderTimeOfDayExposure000(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderTimeOfDayExposure(device, request, "test_time_of_day_exposure_000.scene");
        }

        Result<TestSceneImage> RenderTimeOfDayExposure050(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderTimeOfDayExposure(device, request, "test_time_of_day_exposure_050.scene");
        }
        Result<TestSceneImage> RenderSky60(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderSky(device, request, "test_sky_60.scene");
        }
        Result<TestSceneImage> RenderSky15(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderSky(device, request, "test_sky_15.scene");
        }
        Result<TestSceneImage> RenderSky2(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderSky(device, request, "test_sky_2.scene");
        }

        // 空気遠近。同じ見かけの大きさの箱を 10 m、100 m、1 km、5 km、10 km に置く。
        // Global Volume の Profile が Aerial Perspective を有効にする。空と露出は test_sky と同じ（空は既定値、
        // 露出はカメラの値）。
        Result<TestSceneImage> RenderAerialPerspective(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_aerial_perspective.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.0f, 0.0f, 0.0f},
                                   .repo_asset_folder = "Assets/VisualTests/Data/Material",
                                   .volume_profile = "Tests/Scenes/test_aerial_perspective.volumeprofile"});
        }

        // 時刻で太陽の向きが変わる空・影・環境光。停止中は Time Of Day が回転を書かないので、
        // シーンのライトの回転に、その時刻の向き（ComputeSunLightRotation(ComputeSunDirection(時刻,
        // 35))）を焼き込んである。
        Result<TestSceneImage> RenderTimeOfDay000(Rhi::Device& device, const TestSceneRequest& request)
        {
            // 真夜中の環境光の値を Build/test-log.txt に残す（決めたこと 4。最後の人の確認で見る）。
            return RenderSky(device, request, "test_time_of_day_000.scene", /*log_ambient_sh9=*/true);
        }
        Result<TestSceneImage> RenderTimeOfDay027(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderSky(device, request, "test_time_of_day_027.scene");
        }
        Result<TestSceneImage> RenderTimeOfDay050(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderSky(device, request, "test_time_of_day_050.scene");
        }
        Result<TestSceneImage> RenderTimeOfDay073(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderSky(device, request, "test_time_of_day_073.scene");
        }

        // MToon。同梱の VRM（Assets/Characters/VRM1_Constraint_Twist_Sample）を、リポジトリ直下からの
        // 走査先で引く（Tests/Data に VRM を二重に持たない）。
        Result<TestSceneImage> RenderToon(
            Rhi::Device& device, const TestSceneRequest& request, std::string_view scene_file,
            std::string_view repo_asset_folder = "Assets/Characters/VRM1_Constraint_Twist_Sample")
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = scene_file,
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = repo_asset_folder});
        }

        Result<TestSceneImage> RenderToonUpperBody(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderToon(device, request, "test_toon_upper_body.scene");
        }

        Result<TestSceneImage> RenderToonFullBody(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderToon(device, request, "test_toon_full_body.scene");
        }

        // GTAO と SSR。滑らかな床（smoothness 0.9）に映るトゥーンのキャラクターと、壁と箱の物陰を描く。
        // SSAO、SSR、固定の露出は場面の Global Volume（test_gtao_ssr.volumeprofile）から読む。
        Result<TestSceneImage> RenderGtaoSsr(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_gtao_ssr.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/Characters/VRM1_Constraint_Twist_Sample",
                                   .extra_repo_asset_folder = "Assets/VisualTests/Data/Material",
                                   .default_volume_profile = "Assets/Settings/DefaultVolumeProfile.volumeprofile",
                                   .default_volume_profile_from_repo = true,
                                   .volume_profile = "Tests/Scenes/test_gtao_ssr.volumeprofile",
                                   .post_process_from_scene_volumes = true});
        }

        // Toon のアウトライン。Tools/Make-ToonOutlineVariants.ps1 が Build/TestData/Toon
        // に作る派生のモデルを使う。
        constexpr std::string_view TOON_OUTLINE_FOLDER = "Build/TestData/Toon";

        Result<TestSceneImage> RenderToonOutlineNoneNear(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderToon(device, request, "test_toon_outline_none_near.scene", TOON_OUTLINE_FOLDER);
        }

        Result<TestSceneImage> RenderToonOutlineNoneFar(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderToon(device, request, "test_toon_outline_none_far.scene", TOON_OUTLINE_FOLDER);
        }

        Result<TestSceneImage> RenderToonOutlineWorldNear(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderToon(device, request, "test_toon_outline_world_near.scene", TOON_OUTLINE_FOLDER);
        }

        Result<TestSceneImage> RenderToonOutlineWorldFar(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderToon(device, request, "test_toon_outline_world_far.scene", TOON_OUTLINE_FOLDER);
        }

        Result<TestSceneImage> RenderToonOutlineScreenNear(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderToon(device, request, "test_toon_outline_screen_near.scene", TOON_OUTLINE_FOLDER);
        }

        Result<TestSceneImage> RenderToonOutlineScreenFar(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderToon(device, request, "test_toon_outline_screen_far.scene", TOON_OUTLINE_FOLDER);
        }

        // Toon の透明。Tests/Data/Toon/toon_alpha.vrm（Tools/Make-ToonTestVrm.ps1 で作る）の
        // OPAQUE、MASK、BLEND、 BLEND + ZWrite の四角形を並べる。
        Result<TestSceneImage> RenderToonAlpha(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_toon_alpha.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .asset_folder = "Toon"});
        }

        // スキニング。ポーズを付けた同梱 VRM。
        Result<TestSceneImage> RenderSkinningPose(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderToon(device, request, "test_skinning_pose.scene");
        }

        // アニメーション。同梱の VRM に、同梱の歩きの .vrma を --animation-time の秒で当てる。
        Result<TestSceneImage> RenderAnimationPose(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_animation_pose.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/Characters/VRM1_Constraint_Twist_Sample",
                                   .extra_repo_asset_folder = "Assets/Motions/Walk"});
        }

        // --scene に .scene のパスを渡したときに開く、テストシーンでないシーン（デモ。例:
        // Assets/Scenes/demo_outdoor.scene）。相対パスはリポジトリ直下から引き、資材は Assets/ の下を全部走査する。
        // Volume Profile は、シーンと同じ名前の .volumeprofile（あれば）だけを読み、m_Profile のパスか GUID がそれと
        // 合うときに使う。シーンが別の Profile を指すようになったら、m_Profile から資材の表で引いて読む。
        Result<TestSceneImage> RenderSceneFile(Rhi::Device& device, const TestSceneRequest& request)
        {
            if (!request.scene_file)
            {
                LogError("シーンのファイルが渡されていない");
                return std::unexpected(E_INVALIDARG);
            }
            // --project-dir があれば、リポジトリの代わりにそのフォルダを根にする。
            const std::filesystem::path repo_root =
                request.project_dir ? *request.project_dir : FindTestDataDirectory().parent_path().parent_path();
            const std::filesystem::path relative = request.scene_file->is_absolute()
                                                       ? request.scene_file->lexically_relative(repo_root)
                                                       : *request.scene_file;
            // 別のドライブなら lexically_relative は空を返す。リポジトリの外のシーンは、資材の GUID の表を引けない。
            if (relative.empty() || *relative.begin() == "..")
            {
                LogError(std::format("シーンのファイルがリポジトリの外: {}", request.scene_file->generic_string()));
                return std::unexpected(E_INVALIDARG);
            }
            TestSceneRequest file_request = request;
            file_request.scene_file = repo_root / relative;
            constexpr std::string_view DEFAULT_VOLUME_PROFILE = "Assets/Settings/DefaultVolumeProfile.volumeprofile";
            std::filesystem::path profile = relative;
            profile.replace_extension(".volumeprofile");
            const std::string profile_reference =
                std::filesystem::exists(repo_root / profile) ? profile.generic_string() : std::string();
            return RenderEcsScene(
                device, file_request,
                {.width = 640,
                 .height = 360,
                 .ambient = {0.0f, 0.0f, 0.0f},
                 .repo_asset_folder = "Assets",
                 // 窓の Runtime と同じく、DefaultPipeline の Default Profile をシーンの Volume の下に敷く。
                 // 利用者のプロジェクト（--project-dir）には無いことがある。無ければ敷かない。
                 .default_volume_profile = std::filesystem::exists(repo_root / DEFAULT_VOLUME_PROFILE)
                                               ? DEFAULT_VOLUME_PROFILE
                                               : std::string_view(),
                 .default_volume_profile_from_repo = true,
                 .volume_profile = profile_reference,
                 .post_process_from_scene_volumes = true});
        }

        // 物体のモーションブラー。歩く VRM の動きのベクトルでぼかす（静止カメラ）。
        Result<TestSceneImage> RenderPpMotionBlurObjects(Rhi::Device& device, const TestSceneRequest& request)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = "test_pp_motion_blur_objects.scene",
                                   .width = 640,
                                   .height = 360,
                                   .ambient = {0.25f, 0.27f, 0.32f},
                                   .repo_asset_folder = "Assets/Characters/VRM1_Constraint_Twist_Sample",
                                   .extra_repo_asset_folder = "Assets/Motions/Walk",
                                   .default_volume_profile = "test_pp_motion_blur_objects.volumeprofile"});
        }

        struct TestScene
        {
            std::string_view name;
            RenderTestSceneFunction render = nullptr;
        };

        constexpr std::array<TestScene, 69> TEST_SCENES = {
            {{"test_triangle", &RenderTriangle},
             {"test_triangle_off", &RenderTriangleOff},
             {"test_triangle_adjust", &RenderTriangleAdjust},
             {"test_textured_quad", &RenderTexturedQuad},
             {"test_textured_quad_off", &RenderTexturedQuadOff},
             {"test_textured_quad_adjust", &RenderTexturedQuadAdjust},
             {"test_sponza", &RenderSponza},
             {"test_primitives", &RenderPrimitives},
             {"test_furnace", &RenderFurnace},
             {"test_cornell_box", &RenderCornellBox},
             {"test_cornell_box_gi", &RenderCornellBoxGi},
             {"test_debug_view", &RenderDebugView},
             {"test_overlay", &RenderOverlayScene},
             {"test_volume_gizmo", &RenderVolumeGizmoScene},
             {"test_placement", &RenderPlacementScene},
             {"test_render_graph", &RenderRenderGraph},
             {"test_render_graph_off", &RenderRenderGraphOff},
             {"test_clustered_lights", &RenderClusteredLights},
             {"test_shadows", &RenderShadows},
             {"test_pcss", &RenderPcss},
             {"test_contact_shadows", &RenderContactShadows},
             {"test_burley", &RenderBurley},
             {"test_pp_tonemapping", &RenderPpTonemapping},
             {"test_game_view", &RenderGameView},
             {"test_taa", &RenderTaa},
             {"test_fxaa", &RenderFxaa},
             {"test_pp_color_adjustments", &RenderPpColorAdjustments},
             {"test_pp_white_balance", &RenderPpWhiteBalance},
             {"test_pp_bloom", &RenderPpBloom},
             {"test_pp_exposure", &RenderPpExposure},
             {"test_pp_screen_space_lens_flare", &RenderPpScreenSpaceLensFlare},
             {"test_pp_depth_of_field_gaussian", &RenderPpDepthOfFieldGaussian},
             {"test_pp_depth_of_field_bokeh", &RenderPpDepthOfFieldBokeh},
             {"test_pp_motion_blur", &RenderPpMotionBlur},
             {"test_pp_motion_blur_objects", &RenderPpMotionBlurObjects},
             {"test_pp_panini_projection", &RenderPpPaniniProjection},
             {"test_pp_vignette", &RenderPpVignette},
             {"test_pp_chromatic_aberration", &RenderPpChromaticAberration},
             {"test_pp_lens_distortion", &RenderPpLensDistortion},
             {"test_pp_film_grain", &RenderPpFilmGrain},
             {"test_pp_channel_mixer", &RenderPpChannelMixer},
             {"test_pp_lift_gamma_gain", &RenderPpLiftGammaGain},
             {"test_pp_shadows_midtones_highlights", &RenderPpShadowsMidtonesHighlights},
             {"test_pp_split_toning", &RenderPpSplitToning},
             {"test_pp_color_curves", &RenderPpColorCurves},
             {"test_pp_color_lookup", &RenderPpColorLookup},
             {"test_toon_alpha", &RenderToonAlpha},
             {"test_toon_upper_body", &RenderToonUpperBody},
             {"test_toon_full_body", &RenderToonFullBody},
             {"test_gtao_ssr", &RenderGtaoSsr},
             {"test_toon_outline_none_near", &RenderToonOutlineNoneNear},
             {"test_toon_outline_none_far", &RenderToonOutlineNoneFar},
             {"test_toon_outline_world_near", &RenderToonOutlineWorldNear},
             {"test_toon_outline_world_far", &RenderToonOutlineWorldFar},
             {"test_toon_outline_screen_near", &RenderToonOutlineScreenNear},
             {"test_toon_outline_screen_far", &RenderToonOutlineScreenFar},
             {"test_skinning_pose", &RenderSkinningPose},
             {"test_animation_pose", &RenderAnimationPose},
             {"test_rt_shadow", &RenderRtShadow},
             {"test_sky_60", &RenderSky60},
             {"test_sky_15", &RenderSky15},
             {"test_sky_2", &RenderSky2},
             {"test_time_of_day_000", &RenderTimeOfDay000},
             {"test_time_of_day_027", &RenderTimeOfDay027},
             {"test_time_of_day_050", &RenderTimeOfDay050},
             {"test_time_of_day_073", &RenderTimeOfDay073},
             {"test_aerial_perspective", &RenderAerialPerspective},
             {"test_time_of_day_exposure_000", &RenderTimeOfDayExposure000},
             {"test_time_of_day_exposure_050", &RenderTimeOfDayExposure050}}};
    }

    void SetTestDataDirectory(std::filesystem::path directory)
    {
        DataDirectoryOverride() = std::move(directory);
    }

    std::filesystem::path GetTestDataDirectory()
    {
        return FindTestDataDirectory();
    }

    std::optional<RenderTestSceneFunction> FindTestScene(std::string_view name)
    {
        if (name.ends_with(".scene"))
        {
            return &RenderSceneFile;
        }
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
