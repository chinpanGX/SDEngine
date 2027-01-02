#pragma once

// Deferred 描画の GPU のテストが共有する準備。1 フレームを描いて、Scene Color（R16G16B16A16_FLOAT）と
// Motion Vectors（R16G16_FLOAT）を読み戻す。Debug Layer と GPU-Based Validation を有効にし、描いたあとの
// メッセージの数（GetDebugMessageCount）を見られる。

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <DirectXPackedVector.h>
#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Common/AllocationCounter.h"
#include "Common/RaytracingSupport.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"
#include "Core/Math.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/RaytracingSupport.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "RenderPipeline/Debug/DrawMode.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/Particles/ParticleMaterialCache.h"
#include "RenderPipeline/RenderView.h"
#include "RenderPipeline/TemporalAA/TemporalHistory.h"
#include "RenderPipeline/TextureUploader.h"
#include "RenderPipeline/UI/GlyphAtlas.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "RenderPipeline/ViewRenderState.h"
#include "RenderPipeline/Volume/VolumeStack.h"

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
        // ProbeStencil で頼んだ画素のステンシルの値（頼んだ順）。
        std::vector<uint8_t> stencil;
        // ReadBackStencilPlane を頼んだとき、ステンシルの面全体（幅 x 高さ、行の順）。頼まなければ空。
        std::vector<uint8_t> stencil_plane;
        // ProbeDepth で頼んだ画素の深度（頼んだ順）。
        std::vector<float> depth;
        // 画面空間の AO（1 チャンネル）と SSR（RGB が反射の色、A が確からしさ）。作らなかったフレームは空。
        FloatImage ambient_occlusion;
        FloatImage screen_space_reflection;
    };

    // RenderViews に渡すビュー 1 つ。
    struct FixtureView
    {
        RenderPipeline::Camera camera;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // 後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。
    class DeferredFixture
    {
      public:
        // true なら、Toon Forward などの Render Feature を足さずに描く（Deferred Lighting 直後の Scene Color を見る）。
        bool skip_render_features = false;

        // enable_validation が偽なら、Debug Layer と GPU-Based Validation を有効にしない。時間を測るときだけ偽にする。
        DeferredFixture(uint32_t width_in, uint32_t height_in, bool enable_validation = true)
            : width(width_in), height(height_in)
        {
            namespace Rhi = RenderHardwareInterface;
            auto created_device = Rhi::Device::Create(
                {.enable_debug_layer = enable_validation, .enable_gpu_based_validation = enable_validation});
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
            // .mat の GUID の表（Samples/Demo/Assets/VisualTests/Data/Material の下）。
            const std::filesystem::path data_directory = Tests::FindRepositoryRoot();
            this->registry.Scan(data_directory, "Samples/Demo/Assets/VisualTests/Data/Material");
            auto created_materials =
                RenderPipeline::MaterialCache::Create(*this->textures, this->registry, data_directory);
            REQUIRE(created_materials.has_value());
            this->materials = std::move(*created_materials);
            this->particle_materials = std::make_unique<RenderPipeline::ParticleMaterialCache>(
                *this->materials, this->registry, data_directory);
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
            auto created_ao_readback =
                Rhi::ReadbackBuffer::Create(*this->device, width_in, height_in, Rhi::Format::R32Float);
            REQUIRE(created_ao_readback.has_value());
            this->ambient_occlusion_readback = std::move(*created_ao_readback);
            auto created_reflection_readback =
                Rhi::ReadbackBuffer::Create(*this->device, width_in, height_in, Rhi::Format::Rgba16Float);
            REQUIRE(created_reflection_readback.has_value());
            this->reflection_readback = std::move(*created_reflection_readback);
        }

        // トゥーンの画素に SSAO と SSR を掛けるか（Render Pipeline Asset の設定と同じ）。
        void SetToonScreenSpaceReceive(bool receive_ssao, bool receive_ssr)
        {
            this->renderer->SetToonScreenSpaceReceive(receive_ssao, receive_ssr);
        }

        // Render Pipeline Asset の Renderer Features（D-EDT-41。enabled が false の Feature はパスを足さない）。
        void SetRendererFeatures(std::span<const Asset::RendererFeatureDesc> features)
        {
            this->renderer->SetRendererFeatures(features);
        }

        // Deferred Lighting が出す項（FR-GI-04。GI だけの画像は IndirectDiffuseOnly）。
        void SetLightingMode(RenderPipeline::DeferredLightingMode mode)
        {
            this->renderer->SetLightingMode(mode);
        }

        // Render Pipeline Asset の Diffuse Model。
        void SetDiffuseModel(RenderPipeline::DiffuseModel model)
        {
            REQUIRE(this->renderer->SetDiffuseModel(*this->device, model).has_value());
        }

        // 直近の Render の、名前が pass_name のパスの GPU の時間（ms）。無ければテストを失敗にする。
        [[nodiscard]] double ReadPassMilliseconds(std::string_view pass_name)
        {
            REQUIRE(this->timer->CollectLatest().has_value());
            const auto timings = this->timer->GetPassTimings();
            const auto found = std::ranges::find(timings, pass_name, &RenderGraph::PassTiming::name);
            REQUIRE(found != timings.end());
            return found->milliseconds;
        }

        // DXR Tier 1.1（インラインのレイクエリ）が無いときは「RT-SKIP: <理由>」の行を出して true を返す
        // （SCGI のテストの SKIP の判定。テストはそこで終える）。
        [[nodiscard]] bool SkipWithoutRaytracing() const
        {
            return SDEngine::Tests::SkipWithoutRaytracing(*this->device);
        }

        // Render Pipeline Asset の Default Profile の引き先（DeferredRenderer に渡す）。
        void SetDefaultVolumeProfileProvider(std::function<const RenderPipeline::VolumeProfile*()> provider)
        {
            this->renderer->SetDefaultVolumeProfileProvider(std::move(provider));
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

        // 内蔵のモデルに MToon のマテリアルを足し、RenderMaterialRef::material に使う番号を返す（Toon の
        // テスト用）。 内蔵のモデルは MToon のマテリアルを持たないので、番号は 0 から。次の Render で GPU
        // のモデルへ入る。
        uint32_t AddToonMaterial(const RenderPipeline::MToonMaterialGpu& material)
        {
            this->pending_toon_materials.push_back(material);
            return static_cast<uint32_t>(this->pending_toon_materials.size() - 1);
        }

        // 次の Render の終わりに、(x, y) の深度を DeferredFrame::depth へ読み戻す（頼んだ順）。
        void ProbeDepth(uint32_t x, uint32_t y)
        {
            this->depth_probes.push_back({x, y});
        }

        // 次の Render の終わりに、(x, y) のステンシルの値を DeferredFrame::stencil へ読み戻す（頼んだ順）。
        void ProbeStencil(uint32_t x, uint32_t y)
        {
            this->stencil_probes.push_back({x, y});
        }

        // 次の Render の終わりに、ステンシルの面全体を DeferredFrame::stencil_plane へ 1 回で読み戻す。
        void ReadBackStencilPlane()
        {
            this->stencil_plane_requested = true;
        }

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

        // 露出のバッファの全体を、4 バイトの語の並びで読み戻す。[0] 現在、[2] EV（float のビット）、[8..]
        // ビン。
        std::vector<uint32_t> ReadExposureWords()
        {
            namespace Rhi = RenderHardwareInterface;
            RenderPipeline::ExposureState* exposure = this->renderer->GetExposureState();
            REQUIRE(exposure != nullptr);
            auto readback = Rhi::ReadbackBuffer::CreateForBuffer(*this->device, RenderPipeline::EXPOSURE_BUFFER_SIZE);
            REQUIRE(readback.has_value());
            auto list = Rhi::CommandList::Create(*this->device);
            REQUIRE(list.has_value());
            REQUIRE((*list)->Begin().has_value());
            exposure->RecordCopyToReadback(**list, **readback);
            REQUIRE((*list)->End().has_value());
            REQUIRE(this->device->ExecuteAndWait(**list).has_value());
            const auto bytes = (*readback)->Read();
            REQUIRE(bytes.has_value());
            std::vector<uint32_t> words(bytes->size() / sizeof(uint32_t));
            std::memcpy(words.data(), bytes->data(), words.size() * sizeof(uint32_t));
            return words;
        }

        // 画素 rgba8（RGBA8。width * height * 4 バイト）を Scene Color として、露出のヒストグラムを 1 回だけ回し、
        // 128 ビンの度数を読み戻す。ExposureState は新しく作る（Adapt は回さないので、ビンは 0 に戻らない）。
        std::vector<uint32_t> RunExposureHistogram(uint32_t texture_width, uint32_t texture_height,
                                                   const std::vector<uint8_t>& rgba8, int32_t metering_mode)
        {
            namespace Rhi = RenderHardwareInterface;
            REQUIRE(rgba8.size() == size_t{texture_width} * texture_height * 4);
            auto root = Rhi::RootSignature::Create(*this->device);
            REQUIRE(root.has_value());
            auto state = RenderPipeline::ExposureState::Create(*this->device, *this->heap, **root);
            REQUIRE(state.has_value());
            auto readback = Rhi::ReadbackBuffer::CreateForBuffer(*this->device, RenderPipeline::EXPOSURE_BUFFER_SIZE);
            REQUIRE(readback.has_value());

            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            Asset::TextureImage image;
            image.format = Asset::TextureFormat::Rgba8Unorm;
            image.width = texture_width;
            image.height = texture_height;
            image.mips.push_back({texture_width, texture_height, rgba8});
            auto uploaded = this->textures->Upload(image);
            REQUIRE(uploaded.has_value());
            Rhi::CommandList& commands = this->frames->GetCommandList();
            commands.SetDescriptorHeaps(*this->heap);
            RenderPipeline::ExposureSettings settings;
            settings.metering_mode = metering_mode;
            (*state)->RecordHistogram(commands, **root, uploaded->GetSrvIndex(), texture_width, texture_height,
                                      settings, std::nullopt);
            (*state)->RecordCopyToReadback(commands, **readback);
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
            this->textures->Release(std::move(*uploaded));

            const auto bytes = (*readback)->Read();
            REQUIRE(bytes.has_value());
            std::vector<uint32_t> words(bytes->size() / sizeof(uint32_t));
            std::memcpy(words.data(), bytes->data(), words.size() * sizeof(uint32_t));
            const size_t first = RenderPipeline::EXPOSURE_OFFSET_BINS / sizeof(uint32_t);
            return std::vector<uint32_t>(words.begin() + first, words.begin() + first + 128);
        }

        // シーンを切り替えたときと同じに、フレームをまたぐ描画の状態を捨てる。
        void DiscardHistory()
        {
            this->renderer->DiscardHistory(this->view_state);
            this->temporal_history.Discard();
        }

        // 追加のビュー（Game View に当たる）の状態を作る。view_state に入れると、Render がそのビューとして描く。
        [[nodiscard]] std::unique_ptr<RenderPipeline::ViewRenderState> CreateViewRenderState()
        {
            auto created = this->renderer->CreateViewRenderState(RenderHardwareInterface::Format::Rgba8Unorm);
            REQUIRE(created.has_value());
            return std::move(*created);
        }

        // Render が使う追加のビューの状態。nullptr なら、最初のビューとして描く。
        RenderPipeline::ViewRenderState* view_state = nullptr;
        // Render が使う Volume スタック。nullptr なら既定（Volume 無し）。
        const RenderPipeline::VolumeStack* volume_stack = nullptr;
        // 内蔵のモデルの末尾（内蔵のメッシュの次）に、メッシュ 1 つずつとして足すプリミティブ。最初の Render
        // の前に入れる。
        std::vector<Asset::MeshPrimitive> extra_meshes;

        // 直近の Render が組んだグラフ（パスの順と、読み書きの宣言）。次の Render までのあいだ読める。
        [[nodiscard]] RenderGraph::RenderGraphSnapshot CaptureGraphSnapshot() const
        {
            return this->graph.CaptureSnapshot();
        }

        // scene を 1 フレーム描いて、Scene Color と Motion Vectors を読み戻す。
        DeferredFrame Render(const RenderPipeline::RenderScene& scene,
                             RenderPipeline::DrawMode draw_mode = RenderPipeline::DrawMode::Shaded,
                             RenderPipeline::DebugViewMode debug_view_mode = RenderPipeline::DebugViewMode::None)
        {
            namespace Rhi = RenderHardwareInterface;
            REQUIRE(this->frames->BeginFrame().has_value());
            if (this->on_frame_begin)
            {
                this->on_frame_begin();
            }
            if (this->ui != nullptr)
            {
                // 字がそろうまで待つ（読み戻す絵に、字の欠けを残さないため）。
                REQUIRE(this->renderer->PrepareUiGlyphs(*this->ui, RenderPipeline::GlyphWait::All).has_value());
            }
            Rhi::CommandList& commands = this->PrepareFrame(scene);
            // 作ったままの描画先は、使う前にクリアで中身を決める（D3D12 の約束。Debug Layer のエラーになる）。
            commands.ClearRenderTarget(*this->output, {0.0f, 0.0f, 0.0f, 1.0f});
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
            view.skip_render_features = this->skip_render_features;
            view.temporal_history = &this->temporal_history;
            view.particle_materials = this->use_particle_materials ? this->particle_materials.get() : nullptr;
            view.ui = this->ui;
            view.draw_world_ui = this->ui != nullptr;
            this->renderer->Render(this->graph, scene, view, this->GetDrawnModels(), *this->materials, output_handle,
                                   this->volume_stack, this->view_state);
            const RenderGraph::TextureHandle scene_color = this->renderer->GetSceneColor();
            const RenderGraph::TextureHandle motion = this->renderer->GetGBufferTargets().motion_vectors;
            const RenderGraph::TextureHandle debug_view_handle = this->renderer->GetDebugView();
            const RenderGraph::TextureHandle ao_handle = this->renderer->GetAmbientOcclusion();
            const RenderGraph::TextureHandle reflection_handle = this->renderer->GetScreenSpaceReflection();
            if (ao_handle.IsValid())
            {
                this->AddReadbackPass("Readback Ambient Occlusion", ao_handle, *this->ambient_occlusion_readback);
            }
            if (reflection_handle.IsValid())
            {
                this->AddReadbackPass("Readback SSR", reflection_handle, *this->reflection_readback);
            }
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
            std::vector<std::unique_ptr<Rhi::ReadbackBuffer>> stencil_readbacks;
            for (const auto& [probe_x, probe_y] : this->stencil_probes)
            {
                auto created = Rhi::ReadbackBuffer::Create(*this->device, 1, 1, Rhi::Format::Rgba8Unorm);
                REQUIRE(created.has_value());
                commands.CopyStencilToReadback(*this->depth, probe_x, probe_y, **created);
                stencil_readbacks.push_back(std::move(*created));
            }
            std::unique_ptr<Rhi::ReadbackBuffer> stencil_plane_readback;
            if (this->stencil_plane_requested)
            {
                auto created =
                    Rhi::ReadbackBuffer::Create(*this->device, this->width, this->height, Rhi::Format::Rgba8Unorm);
                REQUIRE(created.has_value());
                commands.CopyStencilToReadback(*this->depth, 0, 0, **created);
                stencil_plane_readback = std::move(*created);
            }
            std::vector<std::unique_ptr<Rhi::ReadbackBuffer>> depth_readbacks;
            for (const auto& [probe_x, probe_y] : this->depth_probes)
            {
                auto created = Rhi::ReadbackBuffer::Create(*this->device, 1, 1, Rhi::Format::R32Uint);
                REQUIRE(created.has_value());
                commands.CopyDepthPixelToReadback(*this->depth, probe_x, probe_y, **created);
                depth_readbacks.push_back(std::move(*created));
            }
            this->draw_count = commands.GetDrawCount();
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
            if (ao_handle.IsValid())
            {
                auto bytes = this->ambient_occlusion_readback->Read();
                REQUIRE(bytes.has_value());
                frame.ambient_occlusion.width = this->width;
                frame.ambient_occlusion.height = this->height;
                frame.ambient_occlusion.channels = 1;
                frame.ambient_occlusion.values.resize(static_cast<size_t>(this->width) * this->height);
                REQUIRE(bytes->size() == frame.ambient_occlusion.values.size() * sizeof(float));
                std::memcpy(frame.ambient_occlusion.values.data(), bytes->data(), bytes->size());
            }
            if (reflection_handle.IsValid())
            {
                frame.screen_space_reflection = this->ReadHalfImage(*this->reflection_readback, 4);
            }
            for (const auto& readback : stencil_readbacks)
            {
                auto bytes = readback->Read();
                REQUIRE(bytes.has_value());
                frame.stencil.push_back((*bytes)[0]);
            }
            if (stencil_plane_readback)
            {
                // 各行は幅 x 4 バイトで、ステンシルは行の先頭から 1 画素 1 バイトで並ぶ。
                auto bytes = stencil_plane_readback->Read();
                REQUIRE(bytes.has_value());
                frame.stencil_plane.resize(static_cast<size_t>(this->width) * this->height);
                for (uint32_t y = 0; y < this->height; ++y)
                {
                    std::memcpy(frame.stencil_plane.data() + static_cast<size_t>(y) * this->width,
                                bytes->data() + static_cast<size_t>(y) * this->width * 4, this->width);
                }
            }
            for (const auto& readback : depth_readbacks)
            {
                auto bytes = readback->Read();
                REQUIRE(bytes.has_value());
                float value = 0.0f;
                std::memcpy(&value, bytes->data(), sizeof(float));
                frame.depth.push_back(value);
            }
            this->depth_probes.clear();
            this->stencil_probes.clear();
            this->stencil_plane_requested = false;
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

        // scene を、1 フレームの中で、views の順に描く。戻り値は views と同じ順で、入れるのは scene_color だけ。
        // 本番と同じく、ビューごとにグラフの実行を終えてから、次のビューへ進む。
        [[nodiscard]] std::vector<DeferredFrame> RenderViews(const RenderPipeline::RenderScene& scene,
                                                             std::span<const FixtureView> views)
        {
            namespace Rhi = RenderHardwareInterface;
            struct ViewResources
            {
                RenderGraph::RenderGraph graph;
                std::unique_ptr<RenderGraph::TransientResourcePool> pool;
                Rhi::GpuMarkers markers;
                std::unique_ptr<Rhi::Texture> output;
                std::unique_ptr<Rhi::Texture> depth;
                std::unique_ptr<Rhi::ReadbackBuffer> color_readback;
                std::unique_ptr<RenderPipeline::ViewRenderState> state;
            };
            // GPU が使い終わるまで生かす（WaitIdle のあとに放す）。
            std::vector<std::unique_ptr<ViewResources>> resources;
            REQUIRE(this->frames->BeginFrame().has_value());
            Rhi::CommandList& commands = this->PrepareFrame(scene);
            const RenderPipeline::GpuModel* model_pointer = &*this->builtin_model;
            REQUIRE(this->timer->BeginFrame(commands).has_value());
            for (size_t index = 0; index < views.size(); ++index)
            {
                const FixtureView& fixture_view = views[index];
                ViewResources& r = *resources.emplace_back(std::make_unique<ViewResources>());
                constexpr std::array<float, 4> CLEAR = {0.0f, 0.0f, 0.0f, 1.0f};
                auto created_output = Rhi::Texture::CreateRenderTarget(
                    *this->device, fixture_view.width, fixture_view.height, Rhi::Format::Rgba8Unorm, CLEAR);
                REQUIRE(created_output.has_value());
                r.output = std::move(*created_output);
                auto created_depth =
                    Rhi::Texture::CreateDepthStencil(*this->device, fixture_view.width, fixture_view.height);
                REQUIRE(created_depth.has_value());
                r.depth = std::move(*created_depth);
                auto created_pool = RenderGraph::TransientResourcePool::Create(*this->device, *this->heap);
                REQUIRE(created_pool.has_value());
                r.pool = std::move(*created_pool);
                auto created_readback = Rhi::ReadbackBuffer::Create(*this->device, fixture_view.width,
                                                                    fixture_view.height, Rhi::Format::Rgba16Float);
                REQUIRE(created_readback.has_value());
                r.color_readback = std::move(*created_readback);
                if (index > 0)
                {
                    r.state = this->CreateViewRenderState();
                }
                commands.ClearRenderTarget(*r.output, {0.0f, 0.0f, 0.0f, 1.0f});
                const RenderGraph::TextureHandle output_handle =
                    r.graph.ImportTexture("Output", {.width = fixture_view.width,
                                                     .height = fixture_view.height,
                                                     .format = Rhi::Format::Rgba8Unorm,
                                                     .initial_state = Rhi::ResourceState::RenderTarget,
                                                     .final_state = Rhi::ResourceState::RenderTarget});
                r.graph.SetImportedTexture(output_handle, *r.output);
                RenderPipeline::RenderView view =
                    RenderPipeline::MakeRenderView(scene, fixture_view.width, fixture_view.height, r.depth.get());
                view.camera = fixture_view.camera;
                view.previous_camera.reset();
                view.skip_render_features = this->skip_render_features;
                view.particle_materials = this->use_particle_materials ? this->particle_materials.get() : nullptr;
                this->renderer->Render(
                    r.graph, scene, view, std::span<const RenderPipeline::GpuModel>(model_pointer, 1), *this->materials,
                    output_handle, this->volume_stack, index == 0 ? this->view_state : r.state.get());
                const RenderGraph::TextureHandle scene_color = this->renderer->GetSceneColor();
                REQUIRE(scene_color.IsValid());
                AddReadbackPass(r.graph, "Readback Scene Color", scene_color, *r.color_readback);
                r.graph.Compile();
                r.markers.ClearRecords();
                REQUIRE(r.graph.Execute(*r.pool, commands, r.markers, *this->timer).has_value());
            }
            this->timer->EndFrame(commands);
            this->draw_count = commands.GetDrawCount();
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
            std::vector<DeferredFrame> result(views.size());
            for (size_t index = 0; index < views.size(); ++index)
            {
                result[index].scene_color =
                    ReadHalfImage(*resources[index]->color_readback, 4, views[index].width, views[index].height);
            }
            return result;
        }

        // 直近の Render か RenderViews の 1 フレームで、フレームのコマンドリストが Draw を呼んだ回数。
        [[nodiscard]] uint32_t GetDrawCount() const noexcept
        {
            return this->draw_count;
        }

        // 直近の Render の空気遠近の LUT を引く。入力は画面の UV（x、y）と距離（z。km）。戻り値は RGB が散乱光、
        // A が透過。
        [[nodiscard]] std::vector<Float4> ReadAerialPerspective(std::span<const Float3> samples)
        {
            namespace Rhi = RenderHardwareInterface;
            auto root = Rhi::RootSignature::Create(*this->device);
            REQUIRE(root.has_value());
            const auto directory = Rhi::GetShaderDirectory();
            REQUIRE(directory.has_value());
            Rhi::ShaderCompiler compiler;
            const auto shader =
                compiler.Compile(*directory / "AerialPerspectiveReadback.hlsl", "CSMain", Rhi::ShaderStage::Compute);
            if (!shader)
            {
                FAIL(shader.error().message);
            }
            const auto pipeline = Rhi::ComputePipelineState::Create(*this->device, **root, *shader);
            REQUIRE(pipeline.has_value());
            std::vector<std::array<float, 4>> inputs;
            for (const Float3& sample : samples)
            {
                inputs.push_back({sample.x, sample.y, sample.z, 0.0f});
            }
            const uint32_t count = static_cast<uint32_t>(inputs.size());
            const uint64_t bytes = uint64_t{count} * 16;
            const auto input_buffer = Rhi::Buffer::Create(
                *this->device, {.size_bytes = bytes, .heap = Rhi::BufferHeap::Upload, .stride = 16});
            REQUIRE(input_buffer.has_value());
            std::memcpy((*input_buffer)->Map().data(), inputs.data(), bytes);
            REQUIRE((*input_buffer)->CreateSrv(*this->heap).has_value());
            const auto output_buffer = Rhi::Buffer::Create(
                *this->device,
                {.size_bytes = bytes, .heap = Rhi::BufferHeap::Default, .stride = 16, .allow_unordered_access = true});
            REQUIRE(output_buffer.has_value());
            REQUIRE((*output_buffer)->CreateUav(*this->heap).has_value());
            const auto readback = Rhi::ReadbackBuffer::CreateForBuffer(*this->device, bytes);
            REQUIRE(readback.has_value());
            auto list = Rhi::CommandList::Create(*this->device);
            REQUIRE(list.has_value());
            REQUIRE((*list)->Begin().has_value());
            (*list)->SetDescriptorHeaps(*this->heap);
            (*list)->SetComputePipeline(**root, **pipeline);
            std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
            constants[0] = (*input_buffer)->GetSrvIndex();
            constants[1] = (*output_buffer)->GetUavIndex();
            constants[2] = this->renderer->GetAerialPerspectiveLut().GetUavIndex();
            constants[3] = count;
            (*list)->SetComputeRootConstants(constants);
            (*list)->Dispatch((count + 63) / 64, 1, 1);
            (*list)->CopyBufferToReadback(**output_buffer, **readback);
            REQUIRE((*list)->End().has_value());
            REQUIRE(this->device->ExecuteAndWait(**list).has_value());
            const auto data = (*readback)->Read();
            REQUIRE(data.has_value());
            REQUIRE(data->size() == bytes);
            std::vector<Float4> result(count);
            std::memcpy(result.data(), data->data(), bytes);
            return result;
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

        // 直近の Render の、パスの登録とコンパイルでヒープを確保した回数（読み戻しのパスの登録を含む）。
        [[nodiscard]] uint64_t GetRegisterAllocationCount() const noexcept
        {
            return this->register_allocations;
        }

        // Lit の材質の値を、テストの中で書き換えるために渡す。
        [[nodiscard]] RenderPipeline::MaterialCache& GetMaterials() noexcept
        {
            return *this->materials;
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
        // モデルを送り、Reflection Probe を撮る。BeginFrame のあとに呼ぶ。Render と RenderViews が使う。
        RenderHardwareInterface::CommandList& PrepareFrame(const RenderPipeline::RenderScene& scene)
        {
            namespace Rhi = RenderHardwareInterface;
            this->textures->Collect();
            this->models->Collect();
            if (!this->builtin_model)
            {
                Asset::ModelData source = Asset::BuiltinAssets::CreateModelData();
                for (const Asset::MeshPrimitive& primitive : this->extra_meshes)
                {
                    source.meshes.emplace_back().primitives.push_back(primitive);
                }
                auto uploaded = this->models->Upload(source);
                REQUIRE(uploaded.has_value());
                this->builtin_model = std::move(*uploaded);
            }
            for (const RenderPipeline::MToonMaterialGpu& toon : this->pending_toon_materials)
            {
                RenderPipeline::MToonMaterialGpu& added = this->builtin_model->mtoon_materials.emplace_back(toon);
                // テクスチャの欄は、すべて白の内蔵テクスチャを指す。
                const uint32_t white_index = this->materials->GetWhiteTextureIndex();
                for (RenderPipeline::MToonTextureGpu* texture :
                     {&added.base_texture, &added.shade_multiply_texture, &added.shading_shift_texture,
                      &added.emissive_texture, &added.matcap_texture, &added.rim_multiply_texture,
                      &added.normal_texture, &added.outline_width_texture})
                {
                    texture->index = white_index;
                }
            }
            this->pending_toon_materials.clear();
            Rhi::CommandList& commands = this->frames->GetCommandList();
            REQUIRE(this->renderer->CaptureReflectionProbes(commands, scene, this->GetDrawnModels(), *this->materials)
                        .has_value());
            return commands;
        }

        void AddReadbackPass(std::string_view name, RenderGraph::TextureHandle handle,
                             const RenderHardwareInterface::ReadbackBuffer& readback)
        {
            AddReadbackPass(this->graph, name, handle, readback);
        }

        static void AddReadbackPass(RenderGraph::RenderGraph& target_graph, std::string_view name,
                                    RenderGraph::TextureHandle handle,
                                    const RenderHardwareInterface::ReadbackBuffer& readback)
        {
            const RenderHardwareInterface::ReadbackBuffer* target = &readback;
            target_graph.AddPass(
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
            return ReadHalfImage(readback, channels, this->width, this->height);
        }

        [[nodiscard]] static FloatImage ReadHalfImage(const RenderHardwareInterface::ReadbackBuffer& readback,
                                                      uint32_t channels, uint32_t image_width, uint32_t image_height)
        {
            auto bytes = readback.Read();
            REQUIRE(bytes.has_value());
            FloatImage image;
            image.width = image_width;
            image.height = image_height;
            image.channels = channels;
            const size_t count = static_cast<size_t>(image_width) * image_height * channels;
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
        uint32_t draw_count = 0;
        std::unique_ptr<RenderHardwareInterface::Device> device;
        std::unique_ptr<RenderHardwareInterface::DescriptorHeap> heap;
        std::unique_ptr<RenderHardwareInterface::FrameResources> frames;
        std::unique_ptr<RenderPipeline::TextureUploader> textures;
        std::unique_ptr<RenderPipeline::ModelUploader> models;
        Asset::AssetRegistry registry;
        std::unique_ptr<RenderPipeline::MaterialCache> materials;

      public:
        // 裏で読む入口を、この土台の表につなぐための口。
        [[nodiscard]] RenderPipeline::TextureUploader& GetTextureUploader() noexcept
        {
            return *this->textures;
        }
        [[nodiscard]] RenderPipeline::ModelUploader& GetModelUploader() noexcept
        {
            return *this->models;
        }
        [[nodiscard]] RenderPipeline::MaterialCache& GetMaterialCache() noexcept
        {
            return *this->materials;
        }
        // GPU のメモリと、記述子の数を測るための口。
        [[nodiscard]] RenderHardwareInterface::Device& GetDevice() noexcept
        {
            return *this->device;
        }
        [[nodiscard]] RenderHardwareInterface::DescriptorHeap& GetHeap() noexcept
        {
            return *this->heap;
        }
        // GPU が終わるのを待って、解放の列を空にする（描かない。測る前に呼ぶ）。
        void CollectAll()
        {
            REQUIRE(this->frames->WaitIdle().has_value());
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            this->models->Collect();
            // 組み直しで外れた中間の描画先。Render は終わりに GPU を待つので、ここで捨ててよい。
            this->pool->Collect(this->frames->GetCompletedFenceValue());
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
        }
        // Render が、フレームを始めた直後に呼ぶ（転送を、描画の記録と同じフレームに入れるため）。
        std::function<void()> on_frame_begin;
        // 置くと、Render（最初のビュー）は内蔵のモデルの代わりに、これが返すモデルを描く。RenderScene の model の
        // 番号は、返した列の番号。on_frame_begin のあとに呼ぶ。
        std::function<std::span<const RenderPipeline::GpuModel>()> model_source;
        [[nodiscard]] std::span<const RenderPipeline::GpuModel> GetDrawnModels() const
        {
            return this->model_source ? this->model_source()
                                      : std::span<const RenderPipeline::GpuModel>(&*this->builtin_model, 1);
        }

        // 粒の材質。materials と registry を使うので、そのあとに宣言して先に壊す。
        std::unique_ptr<RenderPipeline::ParticleMaterialCache> particle_materials;
        // false なら、メインのビューの RenderView::particle_materials を nullptr にする。
        bool use_particle_materials = true;
        // Render のメインのビューの RenderView::ui に渡す一覧。nullptr でなければ、World Space の UI も描く
        // （draw_world_ui を真にする）。持ち主は呼ぶ側。
        const RenderPipeline::UiDrawList* ui = nullptr;

      private:
        std::unique_ptr<RenderPipeline::DeferredRenderer> renderer;
        std::unique_ptr<RenderHardwareInterface::Texture> output;
        std::unique_ptr<RenderHardwareInterface::Texture> depth;
        // TAA の履歴。RenderScene のカメラが TAA のときだけ使われる。
        RenderPipeline::TemporalHistory temporal_history;
        std::unique_ptr<RenderGraph::TransientResourcePool> pool;
        std::unique_ptr<RenderGraph::GpuTimer> timer;
        RenderHardwareInterface::GpuMarkers markers;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> color_readback;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> motion_readback;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> debug_readback;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> output_readback;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> ambient_occlusion_readback;
        std::unique_ptr<RenderHardwareInterface::ReadbackBuffer> reflection_readback;
        std::vector<std::string> last_pass_names;
        std::optional<RenderPipeline::GpuModel> builtin_model;
        std::vector<RenderPipeline::MToonMaterialGpu> pending_toon_materials;
        std::vector<std::pair<uint32_t, uint32_t>> stencil_probes;
        bool stencil_plane_requested = false;
        std::vector<std::pair<uint32_t, uint32_t>> depth_probes;
        RenderGraph::RenderGraph graph;
    };
}
