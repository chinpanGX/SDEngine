#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/BuiltinAssets.h"
#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/PostProcess/FinalPass.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/TemporalAA/TemporalHistory.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "RenderPipeline/UI/UiRenderer.h"
#include "RenderPipeline/ViewRenderState.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// ゲーム内 UI の描画。UI は、トーンマップと FXAA のあとの絵に、リニアで重ねる。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    namespace Rhi = SDEngine::RenderHardwareInterface;

    // sRGB の (128, 64, 191) になるリニアの色。
    constexpr Float4 UI_COLOR = {0.214041f, 0.050876f, 0.522522f, 1.0f};
    constexpr Float4 WHITE = {1.0f, 1.0f, 1.0f, 1.0f};
    // テストの画像（64 x 64。sRGB で読む）。
    constexpr const char* QUAD_TEXTURE_GUID = "7b0200000000000000000000000001a1";

    // 左上が (x, y) px、大きさが width x height px の Image。
    // 描くのは order から指された項目だけなので、images と一緒に足す。
    void AddImage(UiDrawList& ui, const UiImageItem& item)
    {
        ui.order.push_back(
            {.kind = SDEngine::RenderPipeline::UiDrawKind::Image, .index = static_cast<uint32_t>(ui.images.size())});
        ui.images.push_back(item);
    }

    UiImageItem MakeRect(float x, float y, float width, float height, Float4 color)
    {
        UiImageItem item;
        item.rect_size = {width, height};
        // UI の Y は上向き、px の Y は下向き。四角の左下が (x, y + height) px に来る。
        item.to_pixel = {.x_axis = {1.0f, 0.0f}, .y_axis = {0.0f, -1.0f}, .origin = {x, y + height}};
        item.color = color;
        return item;
    }

    RenderScene MakeCameraScene(Float3 background, AntiAliasingMode anti_aliasing = AntiAliasingMode::None)
    {
        RenderScene scene;
        scene.camera = RenderCamera{.camera = Camera::LookAt({0, 0, -8}, {0, 0, 0}, {0, 1, 0}),
                                    .anti_aliasing = anti_aliasing,
                                    .solid_background = true,
                                    .background_color = background};
        return scene;
    }

    // 1 回の描画の入力。scene が nullptr なら、カメラなしの経路（RenderUiOnly）で描く。
    struct Request
    {
        const RenderScene* scene = nullptr;
        const UiDrawList* ui = nullptr;
        // ui の px からクリップ空間への行列。nullptr なら、画面に重ねる。
        const Matrix4x4* ui_pixel_to_clip = nullptr;
        // 真なら、同じフレームの先に、行列の有無を逆にした UI だけの描画を足す。
        bool other_matrix_first = false;
        DebugViewMode debug_view_mode = DebugViewMode::None;
        // 真なら、深度の大きさを内部解像度、出力の大きさを出力解像度として描く。
        bool upscale = false;
        const VolumeStack* stack = nullptr;
        ViewRenderState* state = nullptr;
        TemporalHistory* history = nullptr;
    };

    // 読み戻した画素。8 ビットの形式は 0〜255、10 ビットは 0〜1023、Rgba16Float はそのままの値。
    using Image = Tests::FloatImage;

    // メッシュを置かない描画だけを行う。後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。
    class UiFixture
    {
      public:
        UiFixture(uint32_t output_width_in, uint32_t output_height_in, Rhi::Format format_in = Rhi::Format::Rgba8Unorm,
                  uint32_t depth_width_in = 0, uint32_t depth_height_in = 0)
            : output_width(output_width_in), output_height(output_height_in), format(format_in),
              depth_width(depth_width_in != 0 ? depth_width_in : output_width_in),
              depth_height(depth_height_in != 0 ? depth_height_in : output_height_in)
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
            this->textures = std::make_unique<TextureUploader>(*this->device, *this->heap, *this->frames);
            const std::filesystem::path root = Tests::FindRepositoryRoot();
            this->registry.Scan(root, "Samples/Demo/Assets/VisualTests/Data/Material");
            auto created_materials = MaterialCache::Create(*this->textures, this->registry, root);
            REQUIRE(created_materials.has_value());
            this->materials = std::move(*created_materials);
            auto created_renderer = DeferredRenderer::Create(*this->device, *this->heap, *this->frames, format_in);
            REQUIRE(created_renderer.has_value());
            this->renderer = std::move(*created_renderer);
            constexpr std::array<float, 4> CLEAR = {0.0f, 0.0f, 0.0f, 1.0f};
            auto created_output =
                Rhi::Texture::CreateRenderTarget(*this->device, output_width_in, output_height_in, format_in, CLEAR);
            REQUIRE(created_output.has_value());
            this->output = std::move(*created_output);
            auto created_depth = Rhi::Texture::CreateDepthStencil(*this->device, this->depth_width, this->depth_height);
            REQUIRE(created_depth.has_value());
            this->depth = std::move(*created_depth);
            auto created_pool = RenderGraph::TransientResourcePool::Create(*this->device, *this->heap);
            REQUIRE(created_pool.has_value());
            this->pool = std::move(*created_pool);
            auto created_timer = RenderGraph::GpuTimer::Create(*this->device, this->frames->GetFrameCount());
            REQUIRE(created_timer.has_value());
            this->timer = std::move(*created_timer);
            auto created_readback = Rhi::ReadbackBuffer::Create(*this->device, *this->output);
            REQUIRE(created_readback.has_value());
            this->readback = std::move(*created_readback);
        }

        ~UiFixture()
        {
            // 記録済みのコマンドを GPU が終えてから、リソースを壊す。
            (void)this->frames->WaitIdle();
            this->materials.reset();
        }

        [[nodiscard]] std::unique_ptr<ViewRenderState> CreateViewState()
        {
            auto created = this->renderer->CreateViewRenderState(this->format);
            REQUIRE(created.has_value());
            return std::move(*created);
        }

        Image Render(const Request& request)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            Rhi::CommandList& commands = this->frames->GetCommandList();
            // 作ったままの描画先は、使う前にクリアで中身を決める（Debug Layer のエラーになる）。
            commands.ClearRenderTarget(*this->output, {0.0f, 0.0f, 0.0f, 1.0f});
            if (request.scene != nullptr)
            {
                REQUIRE(this->renderer->CaptureReflectionProbes(commands, *request.scene, {}, *this->materials)
                            .has_value());
            }
            this->graph.Reset();
            const RenderGraph::TextureHandle output_handle =
                this->graph.ImportTexture("Output", {.width = this->output_width,
                                                     .height = this->output_height,
                                                     .format = this->format,
                                                     .initial_state = Rhi::ResourceState::RenderTarget,
                                                     .final_state = Rhi::ResourceState::RenderTarget});
            this->graph.SetImportedTexture(output_handle, *this->output);
            const uint64_t allocations_before = Tests::GetThreadAllocationCount();
            if (request.other_matrix_first)
            {
                RenderView first;
                first.width = this->depth_width;
                first.height = this->depth_height;
                first.ui = request.ui;
                first.ui_pixel_to_clip = request.ui_pixel_to_clip == nullptr ? &this->other_matrix : nullptr;
                this->renderer->RenderUiOnly(this->graph, first, *this->materials, output_handle, request.stack,
                                             nullptr);
            }
            if (request.scene != nullptr)
            {
                RenderView view =
                    MakeRenderView(*request.scene, this->depth_width, this->depth_height, this->depth.get());
                this->FillView(view, request);
                this->renderer->Render(this->graph, *request.scene, view, {}, *this->materials, output_handle,
                                       request.stack, request.state);
            }
            else
            {
                RenderView view;
                view.width = this->depth_width;
                view.height = this->depth_height;
                this->FillView(view, request);
                this->renderer->RenderUiOnly(this->graph, view, *this->materials, output_handle, request.stack,
                                             request.state);
            }
            const Rhi::ReadbackBuffer* target = this->readback.get();
            this->graph.AddPass(
                "Readback Output",
                [output_handle](RenderGraph::RenderGraphBuilder& builder) {
                    builder.Read(output_handle, RenderGraph::Access::CopySource);
                    builder.AllowPassCulling(false);
                },
                [output_handle, target](RenderGraph::RenderGraphContext& context) {
                    context.GetCommandList().CopyTextureRegionToReadback(context.GetTexture(output_handle), 0, 0,
                                                                         *target);
                });
            this->graph.Compile();
            this->register_allocations = Tests::GetThreadAllocationCount() - allocations_before;
            REQUIRE(this->timer->BeginFrame(commands).has_value());
            this->markers.ClearRecords();
            REQUIRE(this->graph.Execute(*this->pool, commands, this->markers, *this->timer).has_value());
            this->timer->EndFrame(commands);
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
            this->pass_names.clear();
            for (uint32_t index = 0; index < this->graph.GetPassCount(); ++index)
            {
                if (!this->graph.GetCompiledGraph().IsCulled(index))
                {
                    this->pass_names.push_back(this->graph.GetPass(index).name);
                }
            }
            return this->ReadOutput();
        }

        // フレームの中で f を呼ぶ（テクスチャを送る関数を、単体で確かめるとき）。
        template <typename Function> void InFrame(Function f)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            f(*this->materials);
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
        }

        [[nodiscard]] const std::vector<std::string>& GetPassNames() const noexcept
        {
            return this->pass_names;
        }
        [[nodiscard]] bool HasPass(std::string_view name) const
        {
            return std::ranges::find(this->pass_names, name) != this->pass_names.end();
        }
        [[nodiscard]] uint32_t GetDebugMessageCount() const
        {
            return this->device->GetDebugMessageCount();
        }
        // 直近の Render の、パスの登録とコンパイルでヒープを確保した回数。
        [[nodiscard]] uint64_t GetRegisterAllocationCount() const noexcept
        {
            return this->register_allocations;
        }

        // other_matrix_first のときに、行列なしの描画の前に使う行列。
        Matrix4x4 other_matrix;

      private:
        void FillView(RenderView& view, const Request& request) const
        {
            view.ui = request.ui;
            view.ui_pixel_to_clip = request.ui_pixel_to_clip;
            view.debug_view_mode = request.debug_view_mode;
            view.temporal_history = request.history;
            if (request.upscale)
            {
                view.output_width = this->output_width;
                view.output_height = this->output_height;
            }
        }

        [[nodiscard]] Image ReadOutput() const
        {
            auto bytes = this->readback->Read();
            REQUIRE(bytes.has_value());
            Image image;
            image.width = this->output_width;
            image.height = this->output_height;
            image.channels = 4;
            const size_t pixels = static_cast<size_t>(this->output_width) * this->output_height;
            image.values.resize(pixels * 4);
            for (size_t pixel = 0; pixel < pixels; ++pixel)
            {
                for (size_t channel = 0; channel < 4; ++channel)
                {
                    float value = 0.0f;
                    if (this->format == Rhi::Format::Rgba16Float)
                    {
                        uint16_t half = 0;
                        std::memcpy(&half, bytes->data() + (pixel * 4 + channel) * 2, sizeof(half));
                        value = Tests::DeferredTestDetail::HalfToFloat(half);
                    }
                    else if (this->format == Rhi::Format::Rgb10A2Unorm)
                    {
                        uint32_t packed = 0;
                        std::memcpy(&packed, bytes->data() + pixel * 4, sizeof(packed));
                        value = static_cast<float>(channel < 3 ? (packed >> (channel * 10)) & 0x3FFu : packed >> 30);
                    }
                    else
                    {
                        value = static_cast<float>((*bytes)[pixel * 4 + channel]);
                    }
                    image.values[pixel * 4 + channel] = value;
                }
            }
            return image;
        }

        uint32_t output_width = 0;
        uint32_t output_height = 0;
        Rhi::Format format = Rhi::Format::Rgba8Unorm;
        uint32_t depth_width = 0;
        uint32_t depth_height = 0;
        uint64_t register_allocations = 0;
        std::unique_ptr<Rhi::Device> device;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::FrameResources> frames;
        std::unique_ptr<TextureUploader> textures;
        Asset::AssetRegistry registry;
        std::unique_ptr<MaterialCache> materials;
        std::unique_ptr<DeferredRenderer> renderer;
        std::unique_ptr<Rhi::Texture> output;
        std::unique_ptr<Rhi::Texture> depth;
        std::unique_ptr<RenderGraph::TransientResourcePool> pool;
        std::unique_ptr<RenderGraph::GpuTimer> timer;
        Rhi::GpuMarkers markers;
        std::unique_ptr<Rhi::ReadbackBuffer> readback;
        std::vector<std::string> pass_names;
        RenderGraph::RenderGraph graph;
    };

    // (x, y) の RGB が expected と tolerance 以内か。
    void CheckPixel(const Image& image, uint32_t x, uint32_t y, Float3 expected, float tolerance = 1.0f)
    {
        CAPTURE(x);
        CAPTURE(y);
        CAPTURE(image.At(x, y, 0));
        CAPTURE(image.At(x, y, 1));
        CAPTURE(image.At(x, y, 2));
        CHECK(std::abs(image.At(x, y, 0) - expected.x) <= tolerance);
        CHECK(std::abs(image.At(x, y, 1) - expected.y) <= tolerance);
        CHECK(std::abs(image.At(x, y, 2) - expected.z) <= tolerance);
    }

    // 内蔵アセットの GUID と fileID の参照。10905 は既定の画像、10202 は Cube のメッシュ。
    constexpr int64_t ROUNDED_RECT_FILE_ID = 10905;
    constexpr int64_t CUBE_FILE_ID = 10202;
    AssetRef MakeBuiltinRef(int64_t file_id)
    {
        return AssetRef{.guid = Asset::BuiltinAssets::GetGuid().GetGuid(), .file_id = file_id};
    }

    constexpr Float3 UI_COLOR_SRGB = {128.0f, 64.0f, 191.0f};
    constexpr Float3 BLACK = {0.0f, 0.0f, 0.0f};
    constexpr Float3 FULL = {255.0f, 255.0f, 255.0f};

    // 警告のログの数を数える。
    class WarningCounter
    {
      public:
        WarningCounter()
            : handle(AddLogSink([this](const LogEntry& entry) {
                  if (entry.level == LogLevel::Warning)
                  {
                      ++this->count;
                  }
              }))
        {
        }
        ~WarningCounter()
        {
            RemoveLogSink(this->handle);
        }
        WarningCounter(const WarningCounter&) = delete;
        WarningCounter& operator=(const WarningCounter&) = delete;

        uint32_t count = 0;

      private:
        LogSinkHandle handle;
    };

    // Global の Volume 1 つをブレンドした VolumeStack。profile は、stack を使い終わるまで生かす。
    void BlendGlobal(const VolumeProfile& profile, VolumeStack& stack)
    {
        VolumeInput input;
        input.mode = VolumeMode::Global;
        input.profile = &profile;
        VolumeManager manager;
        manager.Update(stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
    }

    // ST 2084 の符号化（0〜1）。nits は cd/m2。
    double EncodePq(double nits)
    {
        const double y = std::pow(nits / 10000.0, 0.1593017578125);
        return std::pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), 78.84375);
    }
}

TEST_CASE("material cache: srgb and linear copies are separate")
{
    UiFixture fixture(16, 16);
    const AssetRef quad{.guid = *Guid::Parse(QUAD_TEXTURE_GUID)};
    fixture.InFrame([&](MaterialCache& materials) {
        const uint32_t linear = materials.LoadTexture(quad, false);
        const uint32_t srgb = materials.LoadTexture(quad, true);
        CHECK(linear != materials.GetWhiteTextureIndex());
        CHECK(srgb != materials.GetWhiteTextureIndex());
        // 先に線形で読んだ画像を、sRGB の読み手に渡さない（色が変わる）。
        CHECK(linear != srgb);
        const auto linear_info = materials.GetTextureInfo(quad, false);
        const auto srgb_info = materials.GetTextureInfo(quad, true);
        REQUIRE(linear_info.has_value());
        REQUIRE(srgb_info.has_value());
        CHECK_FALSE(linear_info->srgb);
        CHECK(srgb_info->srgb);
        CHECK(srgb_info->width == 64);
        CHECK(srgb_info->height == 64);
        // 同じ組は、同じ番号を返す。
        CHECK(materials.LoadTexture(quad, false) == linear);
        CHECK(materials.LoadTexture(quad, true) == srgb);

        const AssetRef frame{.guid = *Guid::Parse("7b0200000000000000000000000001a2")};
        (void)materials.LoadTexture(frame, true);
        CHECK(materials.GetTextureInfo(frame, true).has_value());
        CHECK_FALSE(materials.GetTextureInfo(frame, false).has_value());
    });
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("builtin assets: ui sprite can be loaded")
{
    UiFixture fixture(128, 128);
    const AssetRef sprite = MakeBuiltinRef(ROUNDED_RECT_FILE_ID);
    UiDrawList ui;
    // 等倍で描くので、画素 (64 + x, 64 + y) がテクセル (x, y) になる。
    UiImageItem item = MakeRect(64.0f, 64.0f, 32.0f, 32.0f, WHITE);
    item.texture = sprite;
    AddImage(ui, item);
    const Image image = fixture.Render({.ui = &ui});
    fixture.InFrame([&](MaterialCache& materials) {
        const auto info = materials.GetTextureInfo(sprite, true);
        REQUIRE(info.has_value());
        CHECK(info->width == 32);
        CHECK(info->height == 32);
    });
    // 角の外は透明なので、背景の黒が見える。
    CheckPixel(image, 64, 64, {0.0f, 0.0f, 0.0f});
    CheckPixel(image, 80, 80, {255.0f, 255.0f, 255.0f});
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("builtin assets: unknown builtin texture falls back")
{
    UiFixture fixture(16, 16);
    fixture.InFrame([&](MaterialCache& materials) {
        CHECK(materials.LoadTexture(MakeBuiltinRef(CUBE_FILE_ID), true) == materials.GetWhiteTextureIndex());
    });
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("builtin assets: file ids do not share the texture cache")
{
    const AssetRef sprite = MakeBuiltinRef(ROUNDED_RECT_FILE_ID);
    const AssetRef cube = MakeBuiltinRef(CUBE_FILE_ID);
    // 内蔵アセットは GUID が同じなので、読む順を入れ替えても、先に読んだほうの控えを返さないこと。
    for (const bool sprite_first : {false, true})
    {
        CAPTURE(sprite_first);
        UiFixture fixture(16, 16);
        fixture.InFrame([&](MaterialCache& materials) {
            const uint32_t first = materials.LoadTexture(sprite_first ? sprite : cube, true);
            const uint32_t second = materials.LoadTexture(sprite_first ? cube : sprite, true);
            const uint32_t white = materials.GetWhiteTextureIndex();
            CHECK((sprite_first ? second : first) == white);
            CHECK((sprite_first ? first : second) != white);
            CHECK_FALSE(materials.GetTextureInfo(cube, true).has_value());
            const auto info = materials.GetTextureInfo(sprite, true);
            REQUIRE(info.has_value());
            CHECK(info->width == 32);
            CHECK(info->height == 32);
        });
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

TEST_CASE("ui renderer: opaque color ignores bloom and exposure")
{
    UiFixture fixture(64, 64);
    const RenderScene scene = MakeCameraScene({0.0f, 0.0f, 0.0f});
    UiDrawList ui;
    AddImage(ui, MakeRect(16.0f, 16.0f, 32.0f, 32.0f, UI_COLOR));
    std::vector<Image> images;
    for (const float compensation : {0.0f, 3.0f})
    {
        for (const float bloom_intensity : {0.0f, 1.0f})
        {
            VolumeProfile profile;
            auto& exposure = profile.Add<Exposure>();
            exposure.mode.value = ExposureMode::Fixed;
            exposure.mode.override_state = true;
            exposure.adaptation_mode.value = ExposureAdaptationMode::Fixed;
            exposure.adaptation_mode.override_state = true;
            exposure.compensation.value = compensation;
            exposure.compensation.override_state = true;
            auto& bloom = profile.Add<Bloom>();
            bloom.intensity.value = bloom_intensity;
            bloom.intensity.override_state = true;
            bloom.threshold.value = 0.0f;
            bloom.threshold.override_state = true;
            VolumeStack stack;
            BlendGlobal(profile, stack);
            Image image;
            for (int frame = 0; frame < 2; ++frame)
            {
                image = fixture.Render({.scene = &scene, .ui = &ui, .stack = &stack});
            }
            CAPTURE(compensation);
            CAPTURE(bloom_intensity);
            CHECK(fixture.HasPass("UI"));
            CheckPixel(image, 32, 32, UI_COLOR_SRGB);
            CheckPixel(image, 17, 17, UI_COLOR_SRGB);
            images.push_back(std::move(image));
        }
    }
    for (const Image& image : images)
    {
        for (uint32_t channel = 0; channel < 3; ++channel)
        {
            CHECK(image.At(32, 32, channel) == images.front().At(32, 32, channel));
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: translucent color blends in linear")
{
    UiFixture fixture(64, 64);
    const RenderScene scene = MakeCameraScene({0.0f, 0.0f, 0.0f});
    UiDrawList ui;
    // 黒の上の白 50%: リニアの 0.5 は sRGB の 188。sRGB の値で混ぜると 128 になる。
    AddImage(ui, MakeRect(4.0f, 4.0f, 24.0f, 24.0f, {1.0f, 1.0f, 1.0f, 0.5f}));
    // リニア 0.8 の上の 0.2 を 25%: 0.8 * 0.75 + 0.2 * 0.25 = 0.65 は sRGB の 211。
    AddImage(ui, MakeRect(36.0f, 36.0f, 24.0f, 24.0f, {0.8f, 0.8f, 0.8f, 1.0f}));
    AddImage(ui, MakeRect(36.0f, 36.0f, 24.0f, 24.0f, {0.2f, 0.2f, 0.2f, 0.25f}));
    const Image image = fixture.Render({.scene = &scene, .ui = &ui});
    CheckPixel(image, 16, 16, {188.0f, 188.0f, 188.0f});
    CheckPixel(image, 48, 48, {211.0f, 211.0f, 211.0f});
    CheckPixel(image, 48, 16, BLACK);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: no camera shows ui on black")
{
    UiFixture fixture(64, 64);
    UiDrawList ui;
    AddImage(ui, MakeRect(16.0f, 16.0f, 32.0f, 32.0f, UI_COLOR));
    const auto state = fixture.CreateViewState();

    Image image = fixture.Render({.ui = &ui, .state = state.get()});
    CheckPixel(image, 32, 32, UI_COLOR_SRGB);
    CheckPixel(image, 4, 4, BLACK);
    CheckPixel(image, 14, 32, BLACK);
    CHECK(fixture.HasPass("UI Clear"));
    CHECK(fixture.HasPass("UI Output"));

    // 同じ state でカメラのあるフレーム（背景の塗りと FXAA）を描いたあとも、その設定を引きずらない。
    const RenderScene scene = MakeCameraScene({0.5f, 0.5f, 0.5f}, AntiAliasingMode::FastApproximateAntiAliasing);
    const Image with_camera = fixture.Render({.scene = &scene, .ui = &ui, .state = state.get()});
    CHECK(with_camera.At(4, 4, 0) > 100.0f);
    image = fixture.Render({.ui = &ui, .state = state.get()});
    CheckPixel(image, 32, 32, UI_COLOR_SRGB);
    CheckPixel(image, 4, 4, BLACK);
    CheckPixel(image, 14, 32, BLACK);

    // UI が無くても、黒で塗る。
    image = fixture.Render({.state = state.get()});
    CheckPixel(image, 32, 32, BLACK);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: no camera scales to the output range")
{
    UiFixture fixture(256, 256);
    UiDrawList ui;
    AddImage(ui, MakeRect(64.0f, 64.0f, 128.0f, 128.0f, WHITE));
    const auto state = fixture.CreateViewState();
    // 256 x 256 で描いた絵を、出力の (64, 0) から 128 x 128 に縮める。
    state->post_state->output_x = 64;
    state->post_state->output_y = 0;
    state->post_state->output_width = 128;
    state->post_state->output_height = 128;
    const Image image = fixture.Render({.ui = &ui, .state = state.get()});
    CheckPixel(image, 96, 32, FULL);
    CheckPixel(image, 159, 95, FULL);
    CheckPixel(image, 128, 64, FULL);
    CheckPixel(image, 94, 64, BLACK);
    CheckPixel(image, 161, 64, BLACK);
    CheckPixel(image, 128, 30, BLACK);
    CheckPixel(image, 128, 97, BLACK);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: no camera drops the temporal history")
{
    UiFixture fixture(32, 32);
    UiDrawList ui;
    AddImage(ui, MakeRect(8.0f, 8.0f, 16.0f, 16.0f, WHITE));
    TemporalHistory history;
    history.valid = true;
    (void)fixture.Render({.ui = &ui, .history = &history});
    CHECK_FALSE(history.valid);
    // 履歴を持たないビューでも描ける。
    const Image image = fixture.Render({.ui = &ui});
    CheckPixel(image, 16, 16, FULL);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: upscaling keeps ui at the output size")
{
    // 内部解像度は 128 x 128、出力は 256 x 256。UI の位置は、出力の px。
    UiFixture fixture(256, 256, Rhi::Format::Rgba8Unorm, 128, 128);
    UiDrawList ui;
    AddImage(ui, MakeRect(64.0f, 64.0f, 128.0f, 128.0f, UI_COLOR));
    AddImage(ui, MakeRect(32.0f, 64.0f, 1.0f, 128.0f, WHITE));
    const RenderScene scene = MakeCameraScene({0.0f, 0.0f, 0.0f});
    TemporalHistory history;
    for (const bool with_camera : {true, false})
    {
        CAPTURE(with_camera);
        const Image image =
            fixture.Render({.scene = with_camera ? &scene : nullptr, .ui = &ui, .upscale = true, .history = &history});
        CheckPixel(image, 64, 64, UI_COLOR_SRGB);
        CheckPixel(image, 191, 191, UI_COLOR_SRGB);
        CheckPixel(image, 128, 128, UI_COLOR_SRGB);
        CheckPixel(image, 62, 128, BLACK);
        CheckPixel(image, 193, 128, BLACK);
        CheckPixel(image, 128, 62, BLACK);
        CheckPixel(image, 128, 193, BLACK);
        // 内部解像度で重ねて引き伸ばすと、幅 1 px の線が 2 px に太る。
        CheckPixel(image, 32, 128, FULL);
        CheckPixel(image, 31, 128, BLACK);
        CheckPixel(image, 33, 128, BLACK);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: no camera uses the given volume stack")
{
    // scRGB は 1.0 が 80 nit。UI の白は基準白（paper_white）になる。
    UiFixture fixture(32, 32, Rhi::Format::Rgba16Float);
    UiDrawList ui;
    AddImage(ui, MakeRect(8.0f, 8.0f, 16.0f, 16.0f, WHITE));
    VolumeProfile profile;
    auto& tonemapping = profile.Add<Tonemapping>();
    tonemapping.paper_white.value = 200.0f;
    tonemapping.paper_white.override_state = true;
    VolumeStack stack;
    BlendGlobal(profile, stack);
    Image image = fixture.Render({.ui = &ui, .stack = &stack});
    CheckPixel(image, 16, 16, {2.5f, 2.5f, 2.5f}, 0.02f);
    // 渡さなければ、既定の Volume の基準白（300 nit）。
    image = fixture.Render({.ui = &ui});
    CheckPixel(image, 16, 16, {3.75f, 3.75f, 3.75f}, 0.02f);
    CheckPixel(image, 2, 2, BLACK, 0.001f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: debug views and wireframe draw no ui")
{
    UiDrawList ui;
    AddImage(ui, MakeRect(8.0f, 8.0f, 16.0f, 16.0f, WHITE));
    RenderView view;
    view.ui = &ui;
    CHECK(SelectFinalPassFeatures(view).ui);
    // None のほかの、全部のデバッグ表示。
    for (int32_t mode = 1; mode <= static_cast<int32_t>(DebugViewMode::TaaHistoryRejection); ++mode)
    {
        CAPTURE(mode);
        RenderView debug = view;
        debug.debug_view_mode = static_cast<DebugViewMode>(mode);
        CHECK_FALSE(SelectFinalPassFeatures(debug).ui);
    }
    for (const DrawMode mode : {DrawMode::Wireframe, DrawMode::ShadedWireframe})
    {
        RenderView wireframe = view;
        wireframe.draw_mode = mode;
        CHECK_FALSE(SelectFinalPassFeatures(wireframe).ui);
    }
    RenderView probe = view;
    probe.skip_exposure_and_post = true;
    CHECK_FALSE(SelectFinalPassFeatures(probe).ui);
    RenderView without = view;
    without.ui = nullptr;
    CHECK_FALSE(SelectFinalPassFeatures(without).ui);
    const UiDrawList empty;
    without.ui = &empty;
    CHECK_FALSE(SelectFinalPassFeatures(without).ui);

    // ライティングのみは後処理を通るが、UI のパスを足さない。
    UiFixture fixture(32, 32);
    const RenderScene scene = MakeCameraScene({0.0f, 0.0f, 0.0f});
    (void)fixture.Render({.scene = &scene, .ui = &ui, .debug_view_mode = DebugViewMode::LightingOnly});
    CHECK(fixture.HasPass("Final"));
    CHECK_FALSE(fixture.HasPass("UI"));
    CHECK_FALSE(fixture.HasPass("UI Output"));
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: empty list keeps the pass list and pixels")
{
    for (const AntiAliasingMode mode : {AntiAliasingMode::None, AntiAliasingMode::FastApproximateAntiAliasing})
    {
        CAPTURE(static_cast<int>(mode));
        UiFixture fixture(64, 64);
        const RenderScene scene = MakeCameraScene({0.3f, 0.5f, 0.7f}, mode);
        const UiDrawList empty;
        // 最初のフレームだけのパス（LUT の焼きなど）を済ませてから比べる。
        (void)fixture.Render({.scene = &scene});
        const Image without = fixture.Render({.scene = &scene});
        const std::vector<std::string> names_without = fixture.GetPassNames();
        const Image with_empty = fixture.Render({.scene = &scene, .ui = &empty});
        CHECK(fixture.GetPassNames() == names_without);
        CHECK_FALSE(fixture.HasPass("UI"));
        CHECK_FALSE(fixture.HasPass("UI Output"));
        CHECK(with_empty.values == without.values);
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

TEST_CASE("ui renderer: fxaa does not touch ui")
{
    UiFixture fixture(64, 64);
    const RenderScene scene = MakeCameraScene({0.2f, 0.2f, 0.2f}, AntiAliasingMode::FastApproximateAntiAliasing);
    UiDrawList ui;
    AddImage(ui, MakeRect(16.0f, 16.0f, 32.0f, 32.0f, UI_COLOR));
    const Image image = fixture.Render({.scene = &scene, .ui = &ui});
    CHECK(fixture.HasPass("FXAA"));
    CHECK(fixture.HasPass("UI"));
    CheckPixel(image, 16, 32, UI_COLOR_SRGB);
    CheckPixel(image, 47, 32, UI_COLOR_SRGB);
    // FXAA の前に重ねると、縁の外の 1 画素に UI の色がにじむ。
    for (uint32_t channel = 0; channel < 3; ++channel)
    {
        CHECK(image.At(15, 32, channel) == image.At(2, 2, channel));
        CHECK(image.At(48, 32, channel) == image.At(2, 2, channel));
        CHECK(image.At(32, 15, channel) == image.At(2, 2, channel));
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: ui is composed before downscaling")
{
    UiFixture fixture(256, 256);
    const RenderScene scene = MakeCameraScene({0.0f, 0.0f, 0.0f});
    UiDrawList ui;
    AddImage(ui, MakeRect(100.0f, 0.0f, 1.0f, 256.0f, WHITE));
    const auto state = fixture.CreateViewState();
    state->post_state->output_width = 128;
    state->post_state->output_height = 128;
    const Image image = fixture.Render({.scene = &scene, .ui = &ui, .state = state.get()});
    // 白と黒の 2 画素が 1 画素になる。リニアの 0.5 は 188。縮めたあとに重ねると 255 になる。
    CheckPixel(image, 50, 64, {188.0f, 188.0f, 188.0f});
    CheckPixel(image, 49, 64, BLACK);
    CheckPixel(image, 51, 64, BLACK);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: hdr white is paper white")
{
    UiDrawList ui;
    AddImage(ui, MakeRect(8.0f, 8.0f, 16.0f, 16.0f, WHITE));
    for (const AntiAliasingMode mode : {AntiAliasingMode::None, AntiAliasingMode::FastApproximateAntiAliasing})
    {
        CAPTURE(static_cast<int>(mode));
        const RenderScene scene = MakeCameraScene({0.0f, 0.0f, 0.0f}, mode);
        {
            // scRGB は 1.0 が 80 nit。既定の基準白は 300 nit。
            UiFixture fixture(32, 32, Rhi::Format::Rgba16Float);
            const Image image = fixture.Render({.scene = &scene, .ui = &ui});
            CheckPixel(image, 16, 16, {3.75f, 3.75f, 3.75f}, 0.02f);
            CHECK(fixture.GetDebugMessageCount() == 0);
        }
        {
            UiFixture fixture(32, 32, Rhi::Format::Rgb10A2Unorm);
            const Image image = fixture.Render({.scene = &scene, .ui = &ui});
            const auto code = static_cast<float>(std::round(EncodePq(300.0) * 1023.0));
            CheckPixel(image, 16, 16, {code, code, code});
            CHECK(fixture.GetDebugMessageCount() == 0);
        }
    }
}

TEST_CASE("ui renderer: missing texture uses color and warns once")
{
    UiFixture fixture(32, 32);
    UiDrawList ui;
    UiImageItem item = MakeRect(8.0f, 8.0f, 16.0f, 16.0f, UI_COLOR);
    item.texture = AssetRef{.guid = Tests::TestGuid(0x7701)};
    AddImage(ui, item);
    const WarningCounter warnings;
    for (int frame = 0; frame < 2; ++frame)
    {
        const Image image = fixture.Render({.ui = &ui});
        CheckPixel(image, 16, 16, UI_COLOR_SRGB);
    }
    CHECK(warnings.count == 1);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: vertex limit warns and does not crash")
{
    UiFixture fixture(32, 32);
    UiDrawList ui;
    // 300,000 頂点。上限（262,144）を超える。
    for (int index = 0; index < 50000; ++index)
    {
        AddImage(ui, MakeRect(8.0f, 8.0f, 16.0f, 16.0f, WHITE));
    }
    const WarningCounter warnings;
    for (int frame = 0; frame < 2; ++frame)
    {
        const Image image = fixture.Render({.ui = &ui});
        CheckPixel(image, 16, 16, FULL);
    }
    CHECK(warnings.count == 1);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: steady frame has no allocation or debug message")
{
    UiFixture fixture(64, 64);
    UiDrawList ui;
    AddImage(ui, MakeRect(4.0f, 4.0f, 24.0f, 24.0f, UI_COLOR));
    UiImageItem textured = MakeRect(32.0f, 4.0f, 24.0f, 24.0f, WHITE);
    textured.texture = AssetRef{.guid = *Guid::Parse(QUAD_TEXTURE_GUID)};
    AddImage(ui, textured);
    UiImageItem sliced = MakeRect(4.0f, 32.0f, 48.0f, 24.0f, {1.0f, 1.0f, 1.0f, 0.5f});
    sliced.texture = AssetRef{.guid = *Guid::Parse("7b0200000000000000000000000001a2")};
    sliced.type = UiImageType::Sliced;
    sliced.border = {8.0f, 12.0f, 16.0f, 20.0f};
    AddImage(ui, sliced);
    const RenderScene scene = MakeCameraScene({0.0f, 0.0f, 0.0f});
    for (const bool with_camera : {true, false})
    {
        CAPTURE(with_camera);
        Image image;
        for (int frame = 0; frame < 4; ++frame)
        {
            image = fixture.Render({.scene = with_camera ? &scene : nullptr, .ui = &ui});
        }
        CHECK(fixture.GetRegisterAllocationCount() == 0);
        // 画像の左上は赤、右上は緑。
        CheckPixel(image, 36, 8, {255.0f, 0.0f, 0.0f});
        CheckPixel(image, 52, 8, {0.0f, 255.0f, 0.0f});
        CheckPixel(image, 36, 24, {0.0f, 0.0f, 255.0f});
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui: board matrix maps pixels to the plane")
{
    // 縦の画角 90 度、800×800 のビューで、(400, 400, −400) から +Z を見る。このとき、板の px と画面の px が重なる。
    constexpr uint32_t SIZE = 800;
    UiFixture fixture(SIZE, SIZE);
    const RenderScene scene = MakeCameraScene({0.0f, 0.0f, 0.0f});
    Camera camera;
    camera.position = {400.0f, 400.0f, -400.0f};
    camera.fov_y = 1.57079633f;
    const Matrix4x4 board = MakeUiBoardMatrix(camera, SIZE, SIZE, SIZE);
    fixture.other_matrix = board;
    UiDrawList ui;
    AddImage(ui, MakeRect(300.0f, 350.0f, 200.0f, 100.0f, UI_COLOR));

    const auto check = [](const Image& image) {
        CheckPixel(image, 400, 400, UI_COLOR_SRGB);
        CheckPixel(image, 303, 353, UI_COLOR_SRGB);
        CheckPixel(image, 496, 446, UI_COLOR_SRGB);
        CheckPixel(image, 290, 400, BLACK);
        CheckPixel(image, 400, 460, BLACK);
    };
    (void)fixture.Render({.scene = &scene, .ui = &ui});
    const Image on_screen = fixture.Render({.scene = &scene, .ui = &ui});
    const Image on_board = fixture.Render({.scene = &scene, .ui = &ui, .ui_pixel_to_clip = &board});
    check(on_screen);
    check(on_board);
    for (uint32_t channel = 0; channel < 3; ++channel)
    {
        CHECK(on_board.At(400, 400, channel) == on_screen.At(400, 400, channel));
    }

    SUBCASE("far plane does not cut the board")
    {
        // 板までの距離が、カメラの遠い面より遠い。
        Camera near_sighted = camera;
        near_sighted.far_plane = 100.0f;
        const Matrix4x4 far_board = MakeUiBoardMatrix(near_sighted, SIZE, SIZE, SIZE);
        check(fixture.Render({.scene = &scene, .ui = &ui, .ui_pixel_to_clip = &far_board}));
    }
    SUBCASE("two passes in one frame keep their own matrix")
    {
        // 板の行列は、同じ四角を画面の外へ出す。先のパスの行列が後のパスに残れば、四角が消える。
        Camera away = camera;
        away.position.x = 4000.0f;
        const Matrix4x4 away_board = MakeUiBoardMatrix(away, SIZE, SIZE, SIZE);
        fixture.other_matrix = away_board;
        check(fixture.Render({.scene = &scene, .ui = &ui, .other_matrix_first = true}));
        const Image moved =
            fixture.Render({.scene = &scene, .ui = &ui, .ui_pixel_to_clip = &away_board, .other_matrix_first = true});
        CheckPixel(moved, 400, 400, BLACK);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui renderer: outside pixels are untouched")
{
    UiFixture fixture(256, 256);
    UiDrawList background;
    AddImage(background, MakeRect(0.0f, 0.0f, 256.0f, 256.0f, {0.2f, 0.2f, 0.2f, 1.0f}));
    const Image base = fixture.Render({.ui = &background});

    UiDrawList ui = background;
    UiImageItem item = MakeRect(64.0f, 64.0f, 128.0f, 128.0f, UI_COLOR);
    item.clip = {.enabled = true, .min = {96.0f, 80.0f}, .max = {160.0f, 176.0f}};
    AddImage(ui, item);
    const Image image = fixture.Render({.ui = &ui});

    // 切り取りの辺を 1 画素外に出す実装では、外の画素が変わる。全部を消す実装では、中の画素が背景のまま残る。
    uint32_t changed_outside = 0;
    uint32_t wrong_inside = 0;
    for (uint32_t y = 0; y < 256; ++y)
    {
        for (uint32_t x = 0; x < 256; ++x)
        {
            const bool is_inside = x >= 96 && x < 160 && y >= 80 && y < 176;
            for (uint32_t channel = 0; channel < 3; ++channel)
            {
                const float expected = channel == 0   ? UI_COLOR_SRGB.x
                                       : channel == 1 ? UI_COLOR_SRGB.y
                                                      : UI_COLOR_SRGB.z;
                if (is_inside)
                {
                    wrong_inside += std::abs(image.At(x, y, channel) - expected) <= 1.0f ? 0 : 1;
                }
                else
                {
                    changed_outside += image.At(x, y, channel) == base.At(x, y, channel) ? 0 : 1;
                }
            }
        }
    }
    CHECK(changed_outside == 0);
    CHECK(wrong_inside == 0);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: main camera is required")
{
    // このビューは draw_world_ui を入れない（Main Camera のビューではない）。
    UiFixture fixture(64, 64);
    const UiDrawList empty;
    UiDrawList ui;
    ui.world_order.push_back({.kind = UiDrawKind::Image, .index = 0});
    ui.world_images.push_back(MakeRect(0.0f, 0.0f, 100.0f, 100.0f, UI_COLOR));
    UiWorldCanvasItem canvas;
    // 描けば、画面の 16〜48 px に出る。
    canvas.pixel_to_world = Multiply(MakeTranslation({-50.0f, -50.0f, 0.0f}), MakeScaling({0.08f, -0.08f, 0.08f}));
    canvas.count = 1;
    ui.world_canvases.push_back(canvas);
    const RenderScene scene = MakeCameraScene({0.0f, 0.0f, 0.0f});
    for (const bool with_camera : {true, false})
    {
        CAPTURE(with_camera);
        const RenderScene* scene_pointer = with_camera ? &scene : nullptr;
        // Color Grading の LUT を作るパスは最初のフレームだけにあるので、1 フレーム先に描く。
        (void)fixture.Render({.scene = scene_pointer, .ui = &empty});
        const Image base = fixture.Render({.scene = scene_pointer, .ui = &empty});
        const std::vector<std::string> base_names = fixture.GetPassNames();
        const Image image = fixture.Render({.scene = scene_pointer, .ui = &ui});
        CheckPixel(image, 32, 32, BLACK);
        CHECK(image.values == base.values);
        CHECK(fixture.GetPassNames() == base_names);
        CHECK_FALSE(fixture.HasPass("Transparent"));
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}
