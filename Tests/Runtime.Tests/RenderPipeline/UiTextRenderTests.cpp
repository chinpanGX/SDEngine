#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <numbers>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/Font/FontFace.h"
#include "Asset/Font/FontLibrary.h"
#include "Asset/Font/TextLayout.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"
#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/UI/GlyphAtlas.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "RenderPipeline/UI/UiRenderer.h"

// Text の描画。字は、アトラスの距離の画像から、カメラの無い経路（RenderUiOnly）で描いて読み戻す。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using Image = Tests::FloatImage;

    constexpr uint32_t OUTPUT_SIZE = 256;
    constexpr Float4 WHITE = {1.0f, 1.0f, 1.0f, 1.0f};
    // sRGB の (128, 64, 191) になるリニアの色。
    constexpr Float4 UI_COLOR = {0.214041f, 0.050876f, 0.522522f, 1.0f};
    // 図形のフォントの「■」と「●」の中心（em の値。基準点から）。■ は x 0.2〜0.8、y 0〜0.6 の正方形。
    constexpr Float2 SHAPE_CENTER = {0.5f, 0.3f};

    // UI のカテゴリの警告を数える。
    class UiWarningCounter
    {
      public:
        UiWarningCounter()
            : handle(AddLogSink([this](const LogEntry& entry) {
                  if (entry.level == LogLevel::Warning && entry.category == "UI")
                  {
                      ++this->count;
                  }
              }))
        {
        }
        ~UiWarningCounter()
        {
            RemoveLogSink(this->handle);
        }
        UiWarningCounter(const UiWarningCounter&) = delete;
        UiWarningCounter& operator=(const UiWarningCounter&) = delete;

        uint32_t count = 0;

      private:
        LogSinkHandle handle;
    };

    // 後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。字の生成が TaskScheduler を使うので、最初に置く。
    class TextFixture
    {
      public:
        TextFixture()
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
            auto created_materials =
                MaterialCache::Create(*this->textures, this->registry, Tests::FindRepositoryRoot());
            REQUIRE(created_materials.has_value());
            this->materials = std::move(*created_materials);
            auto created_renderer =
                DeferredRenderer::Create(*this->device, *this->heap, *this->frames, Rhi::Format::Rgba8Unorm);
            REQUIRE(created_renderer.has_value());
            this->renderer = std::move(*created_renderer);
            constexpr std::array<float, 4> CLEAR = {0.0f, 0.0f, 0.0f, 1.0f};
            auto created_output = Rhi::Texture::CreateRenderTarget(*this->device, OUTPUT_SIZE, OUTPUT_SIZE,
                                                                   Rhi::Format::Rgba8Unorm, CLEAR);
            REQUIRE(created_output.has_value());
            this->output = std::move(*created_output);
            auto created_pool = RenderGraph::TransientResourcePool::Create(*this->device, *this->heap);
            REQUIRE(created_pool.has_value());
            this->pool = std::move(*created_pool);
            auto created_timer = RenderGraph::GpuTimer::Create(*this->device, this->frames->GetFrameCount());
            REQUIRE(created_timer.has_value());
            this->timer = std::move(*created_timer);
            auto created_readback = Rhi::ReadbackBuffer::Create(*this->device, *this->output);
            REQUIRE(created_readback.has_value());
            this->readback = std::move(*created_readback);

            std::ifstream stream(std::filesystem::path(Tests::TestDataPath("Font/Shapes.otf")), std::ios::binary);
            REQUIRE(stream.is_open());
            const std::vector<char> bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
            auto created_shapes = Asset::FontFace::Create(std::vector<uint8_t>(bytes.begin(), bytes.end()));
            REQUIRE(created_shapes.has_value());
            this->shapes = std::move(*created_shapes);
            this->builtin = this->fonts.Resolve(AssetRef{});
            REQUIRE(this->builtin != nullptr);
        }

        ~TextFixture()
        {
            // 記録済みのコマンドを GPU が終えてから、リソースを壊す。
            (void)this->frames->WaitIdle();
            this->materials.reset();
        }

        // text を、枠の左上から 1 行で並べる。
        [[nodiscard]] std::shared_ptr<const Asset::TextLayoutResult> Layout(
            std::string_view text, const std::shared_ptr<const Asset::FontFace>& font, float font_size, Float2 size)
        {
            auto result = this->layouter.Layout(text, {.font = font,
                                                       .fallback_font = this->builtin,
                                                       .font_size = font_size,
                                                       .width = size.x,
                                                       .height = size.y,
                                                       .wrap = false});
            REQUIRE(result.has_value());
            return std::make_shared<const Asset::TextLayoutResult>(std::move(*result));
        }

        // 本番と同じ順（BeginFrame、字の準備、描画）で描いて、読み戻す。clear_glyphs が真なら、先に字を全部捨てる。
        Image Render(const UiDrawList& ui, GlyphWait wait = GlyphWait::All, bool clear_glyphs = false)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            Rhi::CommandList& commands = this->frames->GetCommandList();
            commands.ClearRenderTarget(*this->output, {0.0f, 0.0f, 0.0f, 1.0f});
            if (clear_glyphs)
            {
                this->renderer->ClearUiGlyphs();
            }
            REQUIRE(this->renderer->PrepareUiGlyphs(ui, wait).has_value());
            this->graph.Reset();
            const RenderGraph::TextureHandle output_handle =
                this->graph.ImportTexture("Output", {.width = OUTPUT_SIZE,
                                                     .height = OUTPUT_SIZE,
                                                     .format = Rhi::Format::Rgba8Unorm,
                                                     .initial_state = Rhi::ResourceState::RenderTarget,
                                                     .final_state = Rhi::ResourceState::RenderTarget});
            this->graph.SetImportedTexture(output_handle, *this->output);
            RenderView view;
            view.width = OUTPUT_SIZE;
            view.height = OUTPUT_SIZE;
            view.ui = &ui;
            this->renderer->RenderUiOnly(this->graph, view, *this->materials, output_handle);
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
            REQUIRE(this->timer->BeginFrame(commands).has_value());
            this->markers.ClearRecords();
            REQUIRE(this->graph.Execute(*this->pool, commands, this->markers, *this->timer).has_value());
            this->timer->EndFrame(commands);
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());

            auto bytes = this->readback->Read();
            REQUIRE(bytes.has_value());
            Image image;
            image.width = OUTPUT_SIZE;
            image.height = OUTPUT_SIZE;
            image.channels = 4;
            image.values.assign(bytes->begin(), bytes->begin() + static_cast<size_t>(OUTPUT_SIZE) * OUTPUT_SIZE * 4);
            return image;
        }

        [[nodiscard]] uint32_t GetDebugMessageCount() const
        {
            return this->device->GetDebugMessageCount();
        }

        TaskScheduler scheduler;
        std::unique_ptr<Rhi::Device> device;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::FrameResources> frames;
        std::unique_ptr<TextureUploader> textures;
        Asset::AssetRegistry registry;
        std::unique_ptr<MaterialCache> materials;
        std::unique_ptr<DeferredRenderer> renderer;
        std::unique_ptr<Rhi::Texture> output;
        std::unique_ptr<RenderGraph::TransientResourcePool> pool;
        std::unique_ptr<RenderGraph::GpuTimer> timer;
        Rhi::GpuMarkers markers;
        std::unique_ptr<Rhi::ReadbackBuffer> readback;
        RenderGraph::RenderGraph graph;
        // プロジェクトの無い FontLibrary。空の参照と、無い GUID で、内蔵のフォントを引く。
        Asset::FontLibrary fonts{this->registry, std::filesystem::path(),
                                 Tests::FindRepositoryRoot() / "Runtime" / "Resources"};
        std::shared_ptr<const Asset::FontFace> builtin;
        std::shared_ptr<const Asset::FontFace> shapes;
        Asset::TextLayouter layouter;
    };

    // 枠の左下が、画像の (x, bottom) px に来る Text。UI の 1 単位は 1 px。
    UiTextItem MakeText(std::shared_ptr<const Asset::TextLayoutResult> layout, float x, float bottom,
                        Float4 color = WHITE)
    {
        UiTextItem item;
        item.to_pixel = {.x_axis = {1.0f, 0.0f}, .y_axis = {0.0f, -1.0f}, .origin = {x, bottom}};
        item.color = color;
        item.layout = std::move(layout);
        return item;
    }

    void AddText(UiDrawList& ui, UiTextItem item)
    {
        ui.order.push_back({.kind = UiDrawKind::Text, .index = static_cast<uint32_t>(ui.texts.size())});
        ui.texts.push_back(std::move(item));
    }

    // item の glyph_index 番目の図形の中心の px。
    Float2 ShapeCenter(const UiTextItem& item, size_t glyph_index)
    {
        const Asset::PositionedGlyph& glyph = item.layout->glyphs[glyph_index];
        const float x = glyph.position.x + SHAPE_CENTER.x * item.layout->font_size;
        const float y = glyph.position.y + SHAPE_CENTER.y * item.layout->font_size;
        return {x * item.to_pixel.x_axis.x + y * item.to_pixel.y_axis.x + item.to_pixel.origin.x,
                x * item.to_pixel.x_axis.y + y * item.to_pixel.y_axis.y + item.to_pixel.origin.y};
    }

    float Red(const Image& image, Float2 pixel)
    {
        return image.At(static_cast<uint32_t>(pixel.x), static_cast<uint32_t>(pixel.y), 0);
    }

    uint32_t CountLitPixels(const Image& image)
    {
        uint32_t count = 0;
        for (uint32_t y = 0; y < image.height; ++y)
        {
            for (uint32_t x = 0; x < image.width; ++x)
            {
                count += image.At(x, y, 0) > 0.0f ? 1 : 0;
            }
        }
        return count;
    }
}

TEST_CASE("ui text: missing glyph is skipped until it is ready")
{
    TextFixture fixture;
    UiDrawList square;
    AddText(square, MakeText(fixture.Layout("■", fixture.shapes, 100.0f, {256.0f, 128.0f}), 0.0f, 200.0f));
    (void)fixture.Render(square);

    // 「●」は、まだアトラスに無い。待たないフレームでは、間に合えば出て、間に合わなければ出ない。
    // どちらでも、落ちず、用意の済んだ「■」は出る。
    UiDrawList both;
    AddText(both, MakeText(fixture.Layout("■●", fixture.shapes, 100.0f, {256.0f, 128.0f}), 0.0f, 200.0f));
    REQUIRE(both.texts[0].layout->glyphs.size() == 2);
    Image image = fixture.Render(both, GlyphWait::None);
    CHECK(Red(image, ShapeCenter(both.texts[0], 0)) == 255.0f);

    image = fixture.Render(both);
    CHECK(Red(image, ShapeCenter(both.texts[0], 0)) == 255.0f);
    CHECK(Red(image, ShapeCenter(both.texts[0], 1)) == 255.0f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui text: two captures after clearing the atlas are identical")
{
    TextFixture fixture;
    UiDrawList ui;
    AddText(ui, MakeText(fixture.Layout("あ漢字Ag8", fixture.builtin, 32.0f, {256.0f, 64.0f}), 8.0f, 160.0f));
    const Image first = fixture.Render(ui, GlyphWait::All, true);
    const Image second = fixture.Render(ui, GlyphWait::All, true);
    // 待たずに撮ると、字の欠けた画像になる。
    CHECK(CountLitPixels(first) > 500);
    CHECK(first.values == second.values);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui text: solid area has the text color")
{
    TextFixture fixture;
    UiDrawList ui;
    AddText(ui, MakeText(fixture.Layout("■", fixture.shapes, 200.0f, {256.0f, 256.0f}), 0.0f, 256.0f, UI_COLOR));
    const Image image = fixture.Render(ui);
    const Float2 center = ShapeCenter(ui.texts[0], 0);
    const auto x = static_cast<uint32_t>(center.x);
    const auto y = static_cast<uint32_t>(center.y);
    // 塗る割合を色にも掛けると、縁でなくても暗くなる。
    CHECK(std::abs(image.At(x, y, 0) - 128.0f) <= 1.0f);
    CHECK(std::abs(image.At(x, y, 1) - 64.0f) <= 1.0f);
    CHECK(std::abs(image.At(x, y, 2) - 191.0f) <= 1.0f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui text: edge stays about one pixel wide when scaled and rotated")
{
    TextFixture fixture;
    // 正方形は、UI の単位で x、y とも 10〜40。中心は (25, 25)。
    const auto layout = fixture.Layout("■", fixture.shapes, 50.0f, {50.0f, 50.0f});
    REQUIRE(layout->glyphs.size() == 1);
    REQUIRE(std::abs(layout->glyphs[0].position.x) <= 0.01f);
    REQUIRE(std::abs(layout->glyphs[0].position.y - 10.0f) <= 0.01f);

    struct Case
    {
        float scale;
        float degrees;
        int32_t min_count;
        int32_t max_count;
        // 0 以上なら、中間の画素の x と値と許容を確かめる。
        int32_t edge_x;
        float tolerance;
    };
    // 左の縁は、順に x = 113.3、68.3、約 59.1。縁の画素は、塗る割合 0.7 の 218。
    // 倍率 4 では、距離の 8 ビットの丸めが 4 倍に広がるので、許容を広げる。
    for (const Case& c :
         {Case{1.0f, 0.0f, 1, 1, 113, 6.0f}, Case{4.0f, 0.0f, 1, 1, 68, 18.0f}, Case{4.0f, 30.0f, 1, 2, -1, 0.0f}})
    {
        CAPTURE(c.scale);
        CAPTURE(c.degrees);
        const float radians = c.degrees * std::numbers::pi_v<float> / 180.0f;
        UiTextItem item;
        // 反時計回り。px は Y が下なので、Y の成分の符号を返す。
        item.to_pixel.x_axis = {c.scale * std::cos(radians), -c.scale * std::sin(radians)};
        item.to_pixel.y_axis = {-c.scale * std::sin(radians), -c.scale * std::cos(radians)};
        item.to_pixel.origin = {128.3f - 25.0f * (item.to_pixel.x_axis.x + item.to_pixel.y_axis.x),
                                128.3f - 25.0f * (item.to_pixel.x_axis.y + item.to_pixel.y_axis.y)};
        item.layout = layout;
        UiDrawList ui;
        AddText(ui, item);
        const Image image = fixture.Render(ui);

        // 行 y = 128 の左半分は、左の縁だけを横切る。
        CHECK(image.At(0, 128, 0) == 0.0f);
        CHECK(image.At(127, 128, 0) == 255.0f);
        int32_t count = 0;
        int32_t last_x = -1;
        for (uint32_t x = 0; x < 128; ++x)
        {
            const float value = image.At(x, 128, 0);
            if (value >= 10.0f && value <= 245.0f)
            {
                ++count;
                last_x = static_cast<int32_t>(x);
            }
        }
        // 縁の幅をテクセルか UI の単位で固定すると、倍率 4 で中間の画素が 4 個になる。
        CHECK(count >= c.min_count);
        CHECK(count <= c.max_count);
        if (c.edge_x >= 0)
        {
            CHECK(last_x == c.edge_x);
            CHECK(std::abs(image.At(static_cast<uint32_t>(c.edge_x), 128, 0) - 218.0f) <= c.tolerance);
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui text: text is drawn over the image of the same entity")
{
    TextFixture fixture;
    UiDrawList ui;
    UiImageItem back;
    back.rect_size = {256.0f, 256.0f};
    back.to_pixel = {.x_axis = {1.0f, 0.0f}, .y_axis = {0.0f, -1.0f}, .origin = {0.0f, 256.0f}};
    ui.order.push_back({.kind = UiDrawKind::Image, .index = 0});
    ui.images.push_back(back);
    AddText(ui, MakeText(fixture.Layout("■", fixture.shapes, 200.0f, {256.0f, 256.0f}), 0.0f, 256.0f,
                         {0.0f, 0.0f, 0.0f, 1.0f}));
    const Image image = fixture.Render(ui);
    CHECK(Red(image, ShapeCenter(ui.texts[0], 0)) == 0.0f);
    // 字の外は、白の Image のまま。
    CHECK(image.At(250, 5, 0) == 255.0f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui text: very long text is clipped at the vertex limit")
{
    TextFixture fixture;
    // 並べる時間を省くため、並びを直接作る。1 字が 6 頂点なので、上限の 262,144 を超える。
    constexpr uint32_t GLYPH_COUNT = 100000;
    auto layout = std::make_shared<Asset::TextLayoutResult>();
    layout->fonts = {fixture.shapes, fixture.builtin};
    layout->font_size = 20.0f;
    const uint32_t square = fixture.shapes->GetGlyphIndex(U'■');
    for (uint32_t index = 0; index < GLYPH_COUNT; ++index)
    {
        layout->glyphs.push_back(
            {.font_index = 0,
             .glyph_index = square,
             .position = {static_cast<float>(index % 12) * 20.0f, static_cast<float>((index / 12) % 12) * 20.0f}});
    }
    UiDrawList ui;
    AddText(ui, MakeText(layout, 0.0f, 256.0f));

    const UiWarningCounter warnings;
    Image image = fixture.Render(ui);
    CHECK(Red(image, ShapeCenter(ui.texts[0], 0)) == 255.0f);
    image = fixture.Render(ui);
    CHECK(Red(image, ShapeCenter(ui.texts[0], 0)) == 255.0f);
    CHECK(warnings.count == 1);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui text: missing font falls back to the builtin font")
{
    TextFixture fixture;
    const auto missing = fixture.fonts.Resolve(AssetRef{.guid = Tests::TestGuid(99), .file_id = 0});
    REQUIRE(missing != nullptr);
    UiDrawList with_missing;
    AddText(with_missing, MakeText(fixture.Layout("あAg", missing, 48.0f, {256.0f, 64.0f}), 8.0f, 160.0f));
    UiDrawList with_builtin;
    AddText(with_builtin, MakeText(fixture.Layout("あAg", fixture.builtin, 48.0f, {256.0f, 64.0f}), 8.0f, 160.0f));

    const Image expected = fixture.Render(with_builtin);
    const Image actual = fixture.Render(with_missing);
    CHECK(CountLitPixels(actual) > 500);
    CHECK(actual.values == expected.values);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui text: no debug message")
{
    TextFixture fixture;
    // 字のあるフレーム、字を捨てたフレーム、UI の無いフレームを続けても、リソースの状態が崩れない。
    UiDrawList ui;
    AddText(ui, MakeText(fixture.Layout("あ漢字Ag8", fixture.builtin, 32.0f, {256.0f, 64.0f}), 8.0f, 160.0f));
    const UiDrawList empty;
    (void)fixture.Render(ui);
    (void)fixture.Render(empty);
    (void)fixture.Render(ui, GlyphWait::None, true);
    (void)fixture.Render(ui);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui text: outside pixels are untouched")
{
    TextFixture fixture;
    UiDrawList background;
    UiImageItem back;
    back.rect_size = {256.0f, 256.0f};
    back.to_pixel = {.x_axis = {1.0f, 0.0f}, .y_axis = {0.0f, -1.0f}, .origin = {0.0f, 256.0f}};
    back.color = {0.2f, 0.2f, 0.2f, 1.0f};
    background.order.push_back({.kind = UiDrawKind::Image, .index = 0});
    background.images.push_back(back);
    const Image base = fixture.Render(background);

    // 「■」の形は、px で x も y も 40〜160。切り取る四角は、その中にある。
    UiDrawList ui = background;
    UiTextItem text = MakeText(fixture.Layout("■", fixture.shapes, 200.0f, {256.0f, 256.0f}), 0.0f, 256.0f, UI_COLOR);
    text.clip = {.enabled = true, .min = {80.0f, 80.0f}, .max = {120.0f, 120.0f}};
    AddText(ui, std::move(text));
    const Image image = fixture.Render(ui);

    constexpr float EXPECTED[3] = {128.0f, 64.0f, 191.0f};
    uint32_t changed_outside = 0;
    uint32_t wrong_inside = 0;
    for (uint32_t y = 0; y < OUTPUT_SIZE; ++y)
    {
        for (uint32_t x = 0; x < OUTPUT_SIZE; ++x)
        {
            const bool is_inside = x >= 80 && x < 120 && y >= 80 && y < 120;
            for (uint32_t channel = 0; channel < 3; ++channel)
            {
                if (is_inside)
                {
                    wrong_inside += std::abs(image.At(x, y, channel) - EXPECTED[channel]) <= 1.0f ? 0 : 1;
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

TEST_CASE("ui text: clipped glyphs stay within the vertex limit")
{
    TextFixture fixture;
    const uint32_t square = fixture.shapes->GetGlyphIndex(U'■');
    // 切れる字は、四角の中央の X 128 で切れて、9 頂点になる。切れない 2 字は 6 頂点ずつ。
    // clipped_count が 29,125 なら 12 + 29,125 x 9 = 262,137 頂点で、上限の 262,144 に収まる。
    // 29,126 なら 262,146 で超える。最後の字を足す前は 262,137 で、6 を足しても 262,143 なので、
    // 足す前に比べる実装では止まらない。
    const auto make_list = [&](uint32_t clipped_count) {
        auto layout = std::make_shared<Asset::TextLayoutResult>();
        layout->fonts = {fixture.shapes, fixture.builtin};
        layout->font_size = 20.0f;
        const auto add = [&](float x, float y) {
            layout->glyphs.push_back({.font_index = 0, .glyph_index = square, .position = {x, y}});
        };
        add(40.0f, 40.0f);
        add(70.0f, 40.0f);
        for (uint32_t index = 0; index + 1 < clipped_count; ++index)
        {
            add(118.0f, 40.0f);
        }
        // 最後の字だけ、別の高さに置く。形は px で X 122〜128、Y 44〜56。
        add(118.0f, 200.0f);
        UiDrawList ui;
        UiTextItem text = MakeText(layout, 0.0f, 256.0f);
        text.clip = {.enabled = true, .min = {0.0f, 0.0f}, .max = {128.0f, 256.0f}};
        AddText(ui, std::move(text));
        return ui;
    };

    const UiWarningCounter warnings;
    const UiDrawList fits = make_list(29125);
    Image image = fixture.Render(fits);
    CHECK(warnings.count == 0);
    CHECK(image.At(125, 50, 0) == 255.0f);

    const UiDrawList overflows = make_list(29126);
    image = fixture.Render(overflows);
    CHECK(warnings.count == 1);
    // 上限を超える最後の字は出ない。先の字は残る。
    CHECK(image.At(125, 50, 0) == 0.0f);
    CHECK(image.At(125, 210, 0) == 255.0f);
    CHECK(fixture.GetDebugMessageCount() == 0);
}
