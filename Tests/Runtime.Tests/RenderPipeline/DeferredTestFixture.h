#pragma once

// Deferred 描画（FR-RND-01）の GPU のテストが共有する準備。1 フレームを描いて、Scene Color（R16G16B16A16_FLOAT）と
// Motion Vectors（R16G16_FLOAT）を読み戻す（D-TST-11）。Debug Layer と GPU-Based Validation を有効にし、描いたあとの
// メッセージの数（GetDebugMessageCount）を見られる。

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <DirectXPackedVector.h>
#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Common/AllocationCounter.h"
#include "Common/TestData.h"
#include "Core/Math.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "RenderPipeline/Debug/DrawMode.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/TextureUploader.h"

namespace SDEngine::Tests
{
    namespace DeferredTestDetail
    {
        namespace Rhi = RenderHardwareInterface;

        [[nodiscard]] inline float HalfToFloat(uint16_t half) noexcept
        {
            const uint32_t sign = (half >> 15) & 1u;
            const uint32_t exponent = (half >> 10) & 0x1Fu;
            const uint32_t mantissa = half & 0x3FFu;
            float value = 0.0f;
            if (exponent == 0)
            {
                value = std::ldexp(static_cast<float>(mantissa), -24);
            }
            else if (exponent == 31)
            {
                value = mantissa == 0 ? INFINITY : NAN;
            }
            else
            {
                value = std::ldexp(static_cast<float>(mantissa | 0x400u), static_cast<int>(exponent) - 25);
            }
            return sign != 0 ? -value : value;
        }
    }

    // 読み戻した画像（チャンネル数 channels の float）。
    struct FloatImage
    {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t channels = 0;
        std::vector<float> values;

        [[nodiscard]] float At(uint32_t x, uint32_t y, uint32_t channel) const
        {
            return this->values[(static_cast<size_t>(y) * this->width + x) * this->channels + channel];
        }
    };

    struct DeferredFrame
    {
        FloatImage scene_color;
        FloatImage motion_vectors;
        // デバッグ表示（DebugViewMode が None 以外）の描画先（R16G16B16A16_FLOAT）。それ以外は空。
        FloatImage debug_view;
        // 出力（Rgba8Unorm。0〜1 に直した値）。
        FloatImage output;
    };

    // 後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。
    class DeferredFixture
    {
      public:
        DeferredFixture(uint32_t width_in, uint32_t height_in) : width(width_in), height(height_in)
        {
            namespace Rhi = RenderHardwareInterface;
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
            // .mat の GUID の表（Tests/Data/Material の下）。
            const std::filesystem::path data_directory = std::filesystem::path(TestDataPath("Material")).parent_path();
            this->registry.Scan(data_directory, "Material");
            auto created_materials =
                RenderPipeline::MaterialCache::Create(*this->textures, this->registry, data_directory);
            REQUIRE(created_materials.has_value());
            this->materials = std::move(*created_materials);
            auto created_renderer = RenderPipeline::DeferredRenderer::Create(*this->device, *this->heap, *this->frames,
                                                                             Rhi::Format::Rgba8Unorm);
            REQUIRE(created_renderer.has_value());
            this->renderer = std::move(*created_renderer);

            constexpr std::array<float, 4> CLEAR = {0.0f, 0.0f, 0.0f, 1.0f};
            auto created_output =
                Rhi::Texture::CreateRenderTarget(*this->device, width_in, height_in, Rhi::Format::Rgba8Unorm, CLEAR);
            REQUIRE(created_output.has_value());
            this->output = std::move(*created_output);
            auto created_depth = Rhi::Texture::CreateDepthStencil(*this->device, width_in, height_in);
            REQUIRE(created_depth.has_value());
            this->depth = std::move(*created_depth);
            auto created_pool = RenderGraph::TransientResourcePool::Create(*this->device, *this->heap);
            REQUIRE(created_pool.has_value());
            this->pool = std::move(*created_pool);
            auto created_timer = RenderGraph::GpuTimer::Create(*this->device, this->frames->GetFrameCount());
            REQUIRE(created_timer.has_value());
            this->timer = std::move(*created_timer);
            auto created_color_readback =
                Rhi::ReadbackBuffer::Create(*this->device, width_in, height_in, Rhi::Format::Rgba16Float);
            REQUIRE(created_color_readback.has_value());
            this->color_readback = std::move(*created_color_readback);
            auto created_motion_readback =
                Rhi::ReadbackBuffer::Create(*this->device, width_in, height_in, Rhi::Format::Rg16Float);
            REQUIRE(created_motion_readback.has_value());
            this->motion_readback = std::move(*created_motion_readback);
            auto created_debug_readback =
                Rhi::ReadbackBuffer::Create(*this->device, width_in, height_in, Rhi::Format::Rgba16Float);
            REQUIRE(created_debug_readback.has_value());
            this->debug_readback = std::move(*created_debug_readback);
            auto created_output_readback =
                Rhi::ReadbackBuffer::Create(*this->device, width_in, height_in, Rhi::Format::Rgba8Unorm);
            REQUIRE(created_output_readback.has_value());
            this->output_readback = std::move(*created_output_readback);
        }

        ~DeferredFixture()
        {
            // 記録済みのコマンドを GPU が終えてから、リソースを壊す。
            (void)this->frames->WaitIdle();
            this->materials.reset();
        }

        // 内蔵のモデル（Cube、Sphere、Plane の順のメッシュ）の、RenderScene の model の番号。
        static constexpr uint32_t BUILTIN_MODEL = 0;
        static constexpr uint32_t CUBE_MESH = 0;
        static constexpr uint32_t SPHERE_MESH = 1;

        // Reflection Probe のキューブの先頭から texels 画素（R16G16B16A16_FLOAT）を読み、float4 の並びに直して返す。
        std::vector<float> ReadProbeCube(uint32_t texels)
        {
            namespace Rhi = RenderHardwareInterface;
            auto readback = Rhi::ReadbackBuffer::CreateForBuffer(*this->device, size_t{texels} * 8);
            REQUIRE(readback.has_value());
            auto list = Rhi::CommandList::Create(*this->device);
            REQUIRE(list.has_value());
            REQUIRE((*list)->Begin().has_value());
            (*list)->CopyBufferToReadback(this->renderer->GetReflectionProbeCube(), **readback);
            REQUIRE((*list)->End().has_value());
            REQUIRE(this->device->ExecuteAndWait(**list).has_value());
            const auto bytes = (*readback)->Read();
            REQUIRE(bytes.has_value());
            std::vector<float> values(bytes->size() / sizeof(uint16_t));
            const auto* halves = reinterpret_cast<const DirectX::PackedVector::HALF*>(bytes->data());
            DirectX::PackedVector::XMConvertHalfToFloatStream(values.data(), sizeof(float), halves, sizeof(uint16_t),
                                                              values.size());
            return values;
        }

        // scene を 1 フレーム描いて、Scene Color と Motion Vectors を読み戻す。
        DeferredFrame Render(const RenderPipeline::RenderScene& scene,
                             RenderPipeline::DrawMode draw_mode = RenderPipeline::DrawMode::Shaded,
                             RenderPipeline::DebugViewMode debug_view_mode = RenderPipeline::DebugViewMode::None)
        {
            namespace Rhi = RenderHardwareInterface;
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            this->models->Collect();
            if (!this->builtin_model)
            {
                auto uploaded = this->models->Upload(Asset::BuiltinAssets::CreateModelData());
                REQUIRE(uploaded.has_value());
                this->builtin_model = std::move(*uploaded);
            }
            Rhi::CommandList& commands = this->frames->GetCommandList();
            // 作ったままの描画先は、使う前にクリアで中身を決める（D3D12 の約束。Debug Layer のエラーになる）。
            commands.ClearRenderTarget(*this->output, {0.0f, 0.0f, 0.0f, 1.0f});
            const RenderPipeline::GpuModel* model_pointer = &*this->builtin_model;
            REQUIRE(this->renderer
                        ->CaptureReflectionProbes(commands, scene,
                                                  std::span<const RenderPipeline::GpuModel>(model_pointer, 1),
                                                  *this->materials)
                        .has_value());
            this->graph.Reset();
            const RenderGraph::TextureHandle output_handle =
                this->graph.ImportTexture("Output", {.width = this->width,
                                                     .height = this->height,
                                                     .format = Rhi::Format::Rgba8Unorm,
                                                     .initial_state = Rhi::ResourceState::RenderTarget,
                                                     .final_state = Rhi::ResourceState::RenderTarget});
            this->graph.SetImportedTexture(output_handle, *this->output);
            const uint64_t allocations_before = GetThreadAllocationCount();
            RenderPipeline::RenderView view =
                RenderPipeline::MakeRenderView(scene, this->width, this->height, this->depth.get());
            view.draw_mode = draw_mode;
            view.debug_view_mode = debug_view_mode;
            this->renderer->Render(this->graph, scene, view,
                                   std::span<const RenderPipeline::GpuModel>(model_pointer, 1), *this->materials,
                                   output_handle);
            const RenderGraph::TextureHandle scene_color = this->renderer->GetSceneColor();
            const RenderGraph::TextureHandle motion = this->renderer->GetGBufferTargets().motion_vectors;
            const RenderGraph::TextureHandle debug_view_handle = this->renderer->GetDebugView();
            const bool plain =
                draw_mode == RenderPipeline::DrawMode::Shaded && debug_view_mode == RenderPipeline::DebugViewMode::None;
            if (plain)
            {
                REQUIRE(scene_color.IsValid());
            }
            if (scene_color.IsValid())
            {
                this->AddReadbackPass("Readback Scene Color", scene_color, *this->color_readback);
            }
            if (motion.IsValid())
            {
                this->AddReadbackPass("Readback Motion Vectors", motion, *this->motion_readback);
            }
            if (debug_view_handle.IsValid())
            {
                this->AddReadbackPass("Readback Debug View", debug_view_handle, *this->debug_readback);
            }
            this->AddReadbackPass("Readback Output", output_handle, *this->output_readback);
            this->graph.Compile();
            this->register_allocations = GetThreadAllocationCount() - allocations_before;
            REQUIRE(this->timer->BeginFrame(commands).has_value());
            this->markers.ClearRecords();
            REQUIRE(this->graph.Execute(*this->pool, commands, this->markers, *this->timer).has_value());
            this->timer->EndFrame(commands);
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());

            DeferredFrame frame;
            if (scene_color.IsValid())
            {
                frame.scene_color = this->ReadHalfImage(*this->color_readback, 4);
            }
            if (motion.IsValid())
            {
                frame.motion_vectors = this->ReadHalfImage(*this->motion_readback, 2);
            }
            if (debug_view_handle.IsValid())
            {
                frame.debug_view = this->ReadHalfImage(*this->debug_readback, 4);
            }
            frame.output = this->ReadByteImage(*this->output_readback);
            this->last_pass_names.clear();
            for (uint32_t index = 0; index < this->graph.GetPassCount(); ++index)
            {
                if (!this->graph.GetCompiledGraph().IsCulled(index))
                {
                    this->last_pass_names.push_back(this->graph.GetPass(index).name);
                }
            }
            return frame;
        }

        // 直近の Render で実行した（カリングされなかった）パスの名前（登録した順）。
        [[nodiscard]] const std::vector<std::string>& GetExecutedPassNames() const noexcept
        {
            return this->last_pass_names;
        }

        // 描いたあとの Debug Layer のエラーと警告の数。
        [[nodiscard]] RenderHardwareInterface::Format GetDepthFormat() const
        {
            return this->depth->GetFormat();
        }

        [[nodiscard]] uint32_t GetDebugMessageCount() const
        {
            return this->device->GetDebugMessageCount();
        }

        // 直近の Render の、パスの登録とコンパイルでヒープを確保した回数（読み戻しのパスの登録を含む。NFR-11）。
        [[nodiscard]] uint64_t GetRegisterAllocationCount() const noexcept
        {
            return this->register_allocations;
        }

        [[nodiscard]] uint32_t GetWidth() const noexcept
        {
            return this->width;
        }
        [[nodiscard]] uint32_t GetHeight() const noexcept
        {
            return this->height;
        }

      private:
        void AddReadbackPass(std::string_view name, RenderGraph::TextureHandle handle,
                             const RenderHardwareInterface::ReadbackBuffer& readback)
        {
            const RenderHardwareInterface::ReadbackBuffer* target = &readback;
            this->graph.AddPass(
                name,
                [handle](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(handle, RenderGraph::Access::CopySource);
                    builder.AllowPassCulling(false);
                },
                [handle, target](RenderGraph::RenderGraphContext& context) {
                    context.GetCommandList().CopyTextureRegionToReadback(context.GetTexture(handle), 0, 0, *target);
                });
        }

        [[nodiscard]] FloatImage ReadByteImage(const RenderHardwareInterface::ReadbackBuffer& readback) const
        {
            auto bytes = readback.Read();
            REQUIRE(bytes.has_value());
            FloatImage image;
            image.width = this->width;
            image.height = this->height;
            image.channels = 4;
            const size_t count = static_cast<size_t>(this->width) * this->height * 4;
            REQUIRE(bytes->size() == count);
            image.values.resize(count);
            for (size_t index = 0; index < count; ++index)
            {
                image.values[index] = static_cast<float>((*bytes)[index]) / 255.0f;
            }
            return image;
        }

        [[nodiscard]] FloatImage ReadHalfImage(const RenderHardwareInterface::ReadbackBuffer& readback,
                                               uint32_t channels) const
        {
            auto bytes = readback.Read();
            REQUIRE(bytes.has_value());
            FloatImage image;
            image.width = this->width;
            image.height = this->height;
            image.channels = channels;
            const size_t count = static_cast<size_t>(this->width) * this->height * channels;
            REQUIRE(bytes->size() == count * 2);
            image.values.resize(count);
            for (size_t index = 0; index < count; ++index)
            {
                uint16_t half = 0;
                std::memcpy(&half, bytes->data() + index * 2, sizeof(half));
                image.values[index] = DeferredTestDetail::HalfToFloat(half);
            }
            return image;
        }

        uint32_t width = 0;
        uint32_t height = 0;
        uint64_t register_allocations = 0;
        std::unique_ptr<RenderHardwareInterface::Device> device;
        std::unique_ptr<RenderHardwareInterface::DescriptorHeap> heap;
        std::unique_ptr<RenderHardwareInterface::FrameResources> frames;
        std::unique_ptr<RenderPipeline::TextureUploader> textures;
        std::unique_ptr<RenderPipeline::ModelUploader> models;
        Asset::AssetRegistry registry;
        std::unique_ptr<RenderPipeline::MaterialCache> materials;
        std::unique_ptr<RenderPipeline::DeferredRenderer> renderer;
        std::unique_ptr<RenderHardwareInterface::Texture> output;
        std::unique_ptr<RenderHardwareInterface::Texture> depth;
        std::unique_ptr<RenderGraph::TransientResourcePool> pool;
        std::unique_ptr<RenderGraph::GpuTimer> timer;
        RenderHardwareInterface::GpuMarkers markers;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> color_readback;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> motion_readback;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> debug_readback;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> output_readback;
        std::vector<std::string> last_pass_names;
        std::optional<RenderPipeline::GpuModel> builtin_model;
        RenderGraph::RenderGraph graph;
    };
}
