#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <span>
#include <string_view>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/Font/FontFace.h"
#include "Asset/Font/GlyphSdf.h"
#include "Asset/Font/TextLayout.h"
#include "Common/AllocationCounter.h"
#include "Common/TexturedQuadRenderer.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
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
#include "RenderPipeline/UI/GlyphAtlas.h"
#include "RenderPipeline/UI/GlyphAtlasCache.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using SDEngine::Asset::FontFace;
    using SDEngine::Asset::GlyphKey;
    using SDEngine::Asset::GlyphSdf;
    using SDEngine::RenderPipeline::GlyphAtlas;
    using SDEngine::RenderPipeline::GlyphAtlasCache;
    using SDEngine::RenderPipeline::GlyphAtlasEntry;
    using SDEngine::RenderPipeline::GlyphAtlasOptions;
    using SDEngine::RenderPipeline::GlyphWait;

    constexpr GlyphKey KEY_A = {.font_id = 1, .glyph_index = 10};
    constexpr GlyphKey KEY_B = {.font_id = 1, .glyph_index = 11};
    constexpr GlyphKey KEY_C = {.font_id = 1, .glyph_index = 12};
    constexpr GlyphKey KEY_D = {.font_id = 1, .glyph_index = 13};
    constexpr GlyphKey KEY_E = {.font_id = 2, .glyph_index = 10};

    // Noto Sans JP の字の番号。
    constexpr uint32_t GLYPH_LATIN_L = 45;
    constexpr uint32_t INVALID_GLYPH = 60000;
    constexpr uint32_t MANY_GLYPH_COUNT = 300;
    constexpr uint32_t FRAME_RESULT_LIMIT = 256;
    // マスが 4 つだけのアトラス。
    constexpr GlyphAtlasOptions SMALL_ATLAS = {.page_size = 2 * GlyphSdf::MAX_SIZE, .max_pages = 1};

    // 1 フレーム分。字を Request し、割り当てて、全部を完成させる。新しく割り当てた数を返す。
    size_t RunCacheFrame(GlyphAtlasCache& cache, std::span<const GlyphKey> keys)
    {
        for (const GlyphKey& key : keys)
        {
            cache.Request(key);
        }
        const auto assigned = cache.Assign();
        const size_t count = assigned.size();
        for (const auto& assignment : assigned)
        {
            CHECK(cache.Complete(assignment, true));
        }
        cache.EndFrame();
        return count;
    }

    size_t RunCacheFrame(GlyphAtlasCache& cache, const GlyphKey& key)
    {
        return RunCacheFrame(cache, std::span<const GlyphKey>(&key, 1));
    }

    const std::shared_ptr<const FontFace>& Noto()
    {
        static const std::shared_ptr<const FontFace> face = [] {
            std::ifstream stream(std::filesystem::path(SDENGINE_TESTS_DIR) / ".." /
                                     "Runtime/Resources/Fonts/NotoSansJP-Regular.ttf",
                                 std::ios::binary);
            REQUIRE(stream.is_open());
            const std::vector<char> text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
            auto created = FontFace::Create({text.begin(), text.end()});
            REQUIRE(created.has_value());
            return *created;
        }();
        return face;
    }

    GlyphKey NotoKey(uint32_t glyph_index)
    {
        return {.font_id = Noto()->GetId(), .glyph_index = glyph_index};
    }

    uint32_t NotoGlyph(char32_t code_point)
    {
        const uint32_t glyph_index = Noto()->GetGlyphIndex(code_point);
        REQUIRE(glyph_index != 0);
        return glyph_index;
    }

    // U+4E00 から順に、フォントにある字を選ぶ。どれも形がある。
    std::vector<uint32_t> ManyGlyphs()
    {
        std::vector<uint32_t> glyphs;
        for (char32_t code_point = U'\u4E00'; glyphs.size() < MANY_GLYPH_COUNT; ++code_point)
        {
            const uint32_t glyph_index = Noto()->GetGlyphIndex(code_point);
            if (glyph_index != 0 && std::ranges::find(glyphs, glyph_index) == glyphs.end())
            {
                glyphs.push_back(glyph_index);
            }
        }
        return glyphs;
    }

    // カテゴリ UI の警告を数える。
    class UiWarningCounter
    {
      public:
        UiWarningCounter()
            : handle(SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                  if (entry.level == SDEngine::LogLevel::Warning && entry.category == "UI")
                  {
                      ++this->count;
                  }
              }))
        {
        }

        ~UiWarningCounter()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        UiWarningCounter(const UiWarningCounter&) = delete;
        UiWarningCounter& operator=(const UiWarningCounter&) = delete;

        [[nodiscard]] int GetCount() const noexcept
        {
            return this->count.load();
        }

      private:
        std::atomic<int> count = 0;
        SDEngine::LogSinkHandle handle;
    };

    // 後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。
    struct AtlasFixture
    {
        explicit AtlasFixture(const GlyphAtlasOptions& options = {})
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
            auto created_atlas = GlyphAtlas::Create(*this->device, *this->heap, *this->frames, options);
            REQUIRE(created_atlas.has_value());
            this->atlas = std::move(*created_atlas);
        }

        ~AtlasFixture()
        {
            // 記録済みのコマンドを GPU が終えてから、リソースを壊す。
            (void)this->frames->WaitIdle();
        }

        // 1 フレーム分。字を Request して Update し、body を呼んでから、フレームを閉じる。
        SDEngine::Result<void> Frame(std::span<const uint32_t> glyphs, GlyphWait wait,
                                     const std::function<void()>& body = {})
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            for (const uint32_t glyph_index : glyphs)
            {
                this->atlas->Request(Noto(), glyph_index);
            }
            const auto updated = this->atlas->Update(wait);
            if (body)
            {
                body();
            }
            REQUIRE(this->frames->EndFrame().has_value());
            return updated;
        }

        // 待たないフレームを、condition が真になるまでくり返す。時間切れなら偽。
        bool FrameUntil(std::span<const uint32_t> glyphs, std::chrono::seconds limit,
                        const std::function<bool()>& condition)
        {
            const auto deadline = std::chrono::steady_clock::now() + limit;
            while (std::chrono::steady_clock::now() < deadline)
            {
                bool is_done = false;
                REQUIRE(this->Frame(glyphs, GlyphWait::None, [&] { is_done = condition(); }).has_value());
                if (is_done)
                {
                    return true;
                }
                std::this_thread::yield();
            }
            return false;
        }

        [[nodiscard]] uint32_t CountFound(std::span<const uint32_t> glyphs) const
        {
            uint32_t found = 0;
            for (const uint32_t glyph_index : glyphs)
            {
                found += this->atlas->Find(NotoKey(glyph_index)) != nullptr ? 1 : 0;
            }
            return found;
        }

        SDEngine::TaskScheduler scheduler;
        std::unique_ptr<Rhi::Device> device;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::FrameResources> frames;
        std::unique_ptr<GlyphAtlas> atlas;
    };

    // GlyphSample.hlsl（本番と同じシェーダ）で、1 字を描いて読み戻す。ブレンドはしない。
    class GlyphQuadRenderer
    {
      public:
        GlyphQuadRenderer(Rhi::Device& device, uint32_t size_in) : size(size_in)
        {
            const auto directory = Rhi::GetShaderDirectory();
            REQUIRE(directory.has_value());
            Rhi::ShaderCompiler compiler;
            const auto path = *directory / "UI" / "GlyphSample.hlsl";
            const auto vertex = compiler.Compile(path, "VSMain", Rhi::ShaderStage::Vertex);
            const auto pixel = compiler.Compile(path, "PSMain", Rhi::ShaderStage::Pixel);
            if (!vertex)
            {
                MESSAGE(vertex.error().message);
            }
            if (!pixel)
            {
                MESSAGE(pixel.error().message);
            }
            REQUIRE(vertex.has_value());
            REQUIRE(pixel.has_value());
            auto created_root = Rhi::RootSignature::Create(device);
            REQUIRE(created_root.has_value());
            this->root = std::move(*created_root);
            auto created_pipeline =
                Rhi::GraphicsPipelineState::Create(device, *this->root, *vertex, *pixel, Rhi::Format::Rgba8Unorm);
            REQUIRE(created_pipeline.has_value());
            this->pipeline = std::move(*created_pipeline);
            auto created_target =
                Rhi::Texture::CreateRenderTarget(device, size_in, size_in, Rhi::Format::Rgba8Unorm, CLEAR_COLOR);
            REQUIRE(created_target.has_value());
            this->target = std::move(*created_target);
            auto created_readback = Rhi::ReadbackBuffer::Create(device, *this->target);
            REQUIRE(created_readback.has_value());
            this->readback = std::move(*created_readback);
        }

        // 字の基準点を (x, y)（画素。Y は下）に置いて、白で描く。
        void Record(Rhi::CommandList& commands, const Rhi::DescriptorHeap& heap, const GlyphAtlasEntry& entry, float x,
                    float y, float font_size)
        {
            const float pixels_per_texel = font_size / entry.texels_per_em;
            std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
            constants[0] = entry.srv_index;
            constants[2] = entry.x;
            constants[3] = entry.y;
            constants[4] = entry.width;
            constants[5] = entry.height;
            constants[6] = std::bit_cast<uint32_t>(x + entry.top_left.x * font_size);
            constants[7] = std::bit_cast<uint32_t>(y - entry.top_left.y * font_size);
            constants[8] = std::bit_cast<uint32_t>(static_cast<float>(entry.width) * pixels_per_texel);
            constants[9] = std::bit_cast<uint32_t>(static_cast<float>(entry.height) * pixels_per_texel);
            constants[10] = std::bit_cast<uint32_t>(static_cast<float>(this->size));
            constants[11] = std::bit_cast<uint32_t>(static_cast<float>(this->size));
            for (size_t i = 12; i < 16; ++i)
            {
                constants[i] = std::bit_cast<uint32_t>(1.0f);
            }
            commands.ClearRenderTarget(*this->target, CLEAR_COLOR);
            commands.SetDescriptorHeaps(heap);
            commands.SetPipeline(*this->root, *this->pipeline, *this->target);
            commands.SetRootConstants(std::span<const uint32_t>(constants));
            commands.SetViewportAndScissor(this->size, this->size);
            commands.Draw(6);
            commands.CopyTextureToReadback(*this->target, *this->readback);
        }

        // 実行を GPU が終えてから呼ぶ。
        [[nodiscard]] std::vector<uint8_t> Read() const
        {
            auto pixels = this->readback->Read();
            REQUIRE(pixels.has_value());
            return std::move(*pixels);
        }

      private:
        static constexpr std::array<float, 4> CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 0.0f};

        uint32_t size = 0;
        std::unique_ptr<Rhi::RootSignature> root;
        std::unique_ptr<Rhi::GraphicsPipelineState> pipeline;
        std::unique_ptr<Rhi::Texture> target;
        std::unique_ptr<Rhi::ReadbackBuffer> readback;
    };
}

TEST_SUITE("GlyphAtlasCache")
{
    TEST_CASE("a glyph is assigned once")
    {
        GlyphAtlasCache cache(4);
        const std::array<GlyphKey, 2> twice = {KEY_A, KEY_A};
        size_t assigned = RunCacheFrame(cache, twice);
        assigned += RunCacheFrame(cache, KEY_A);
        CHECK(assigned == 1);
        CHECK(cache.Find(KEY_A).has_value());
    }

    TEST_CASE("the oldest glyph is evicted first")
    {
        GlyphAtlasCache cache(4);
        for (const GlyphKey& key : {KEY_A, KEY_B, KEY_C, KEY_D, KEY_A})
        {
            RunCacheFrame(cache, key);
        }
        CHECK(RunCacheFrame(cache, KEY_E) == 1);
        CHECK(cache.Find(KEY_A).has_value());
        CHECK_FALSE(cache.Find(KEY_B).has_value());
        CHECK(cache.Find(KEY_C).has_value());
        CHECK(cache.Find(KEY_D).has_value());
        CHECK(cache.Find(KEY_E).has_value());
        CHECK_FALSE(cache.HasOverflow());
    }

    TEST_CASE("glyphs of the current frame are kept")
    {
        GlyphAtlasCache cache(4);
        const std::array<GlyphKey, 4> first = {KEY_A, KEY_B, KEY_C, KEY_D};
        CHECK(RunCacheFrame(cache, first) == 4);
        const std::array<GlyphKey, 5> all = {KEY_E, KEY_A, KEY_B, KEY_C, KEY_D};
        for (int frame = 0; frame < 3; ++frame)
        {
            for (const GlyphKey& key : all)
            {
                cache.Request(key);
            }
            CHECK(cache.Assign().empty());
            CHECK(cache.HasOverflow());
            for (const GlyphKey& key : first)
            {
                CHECK(cache.Find(key).has_value());
            }
            CHECK_FALSE(cache.Find(KEY_E).has_value());
            cache.EndFrame();
        }
    }

    TEST_CASE("a pending glyph is not evicted")
    {
        GlyphAtlasCache cache(1);
        cache.Request(KEY_A);
        CHECK(cache.Assign().size() == 1);
        cache.EndFrame();
        cache.Request(KEY_B);
        CHECK(cache.Assign().empty());
        CHECK(cache.HasOverflow());
        cache.EndFrame();
    }

    TEST_CASE("a glyph without a shape is remembered")
    {
        GlyphAtlasCache cache(1);
        cache.Request(KEY_A);
        const auto assigned = cache.Assign();
        REQUIRE(assigned.size() == 1);
        CHECK(cache.Complete(assigned[0], false));
        CHECK_FALSE(cache.Find(KEY_A).has_value());
        cache.EndFrame();
        for (int frame = 0; frame < 3; ++frame)
        {
            cache.Request(KEY_A);
            CHECK(cache.Assign().empty());
            CHECK_FALSE(cache.Find(KEY_A).has_value());
            cache.EndFrame();
        }
        CHECK(RunCacheFrame(cache, KEY_B) == 1);
        CHECK(cache.Find(KEY_B).has_value());
    }

    TEST_CASE("a result from before clear is ignored")
    {
        GlyphAtlasCache cache(1);
        cache.Request(KEY_A);
        const auto assigned = cache.Assign();
        REQUIRE(assigned.size() == 1);
        const GlyphAtlasCache::Assignment before = assigned[0];
        cache.Clear();
        CHECK_FALSE(cache.Complete(before, true));
        CHECK_FALSE(cache.Find(KEY_A).has_value());
        cache.EndFrame();

        cache.Request(KEY_A);
        const auto again = cache.Assign();
        REQUIRE(again.size() == 1);
        CHECK(cache.Complete(again[0], true));
        CHECK(cache.Find(KEY_A).has_value());
        cache.EndFrame();
    }
}

TEST_SUITE("GlyphAtlas")
{
    TEST_CASE("different font sizes share one sdf")
    {
        AtlasFixture fixture;
        SDEngine::Asset::TextLayouter layouter;
        std::vector<uint32_t> glyphs;
        for (const float font_size : {12.0f, 96.0f})
        {
            const auto layout =
                layouter.Layout("あ", {.font = Noto(), .fallback_font = Noto(), .font_size = font_size});
            REQUIRE(layout.has_value());
            REQUIRE(layout->glyphs.size() == 1);
            glyphs.push_back(layout->glyphs[0].glyph_index);
        }
        REQUIRE(fixture.Frame(glyphs, GlyphWait::All).has_value());
        CHECK(fixture.atlas->GetGeneratedCount() == 1);
        CHECK(fixture.atlas->Find(NotoKey(glyphs[0])) != nullptr);
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }

    TEST_CASE("a glyph appears after it is ready")
    {
        AtlasFixture fixture;
        const std::array<uint32_t, 1> glyphs = {NotoGlyph(U'あ')};
        REQUIRE(fixture.Frame(glyphs, GlyphWait::None).has_value());
        CHECK(fixture.atlas->GetGeneratedCount() == 1);
        CHECK(fixture.FrameUntil(glyphs, std::chrono::seconds(5),
                                 [&] { return fixture.atlas->Find(NotoKey(glyphs[0])) != nullptr; }));
        CHECK(fixture.atlas->GetGeneratedCount() == 1);
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }

    TEST_CASE("waiting returns every requested glyph")
    {
        AtlasFixture fixture;
        const std::vector<uint32_t> glyphs = ManyGlyphs();
        uint32_t found = 0;
        REQUIRE(fixture.Frame(glyphs, GlyphWait::All, [&] { found = fixture.CountFound(glyphs); }).has_value());
        CHECK(found == MANY_GLYPH_COUNT);
        CHECK(fixture.atlas->GetReadyCount() == 0);
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }

    TEST_CASE("a full atlas warns once")
    {
        AtlasFixture fixture(SMALL_ATLAS);
        const UiWarningCounter warnings;
        const std::array<uint32_t, 5> glyphs = {NotoGlyph(U'一'), NotoGlyph(U'二'), NotoGlyph(U'三'), NotoGlyph(U'四'),
                                                NotoGlyph(U'五')};
        for (int frame = 0; frame < 3; ++frame)
        {
            REQUIRE(fixture.Frame(glyphs, GlyphWait::All).has_value());
        }
        CHECK(warnings.GetCount() == 1);
        CHECK(fixture.atlas->GetGeneratedCount() == 4);
        for (size_t i = 0; i < 4; ++i)
        {
            CHECK(fixture.atlas->Find(NotoKey(glyphs[i])) != nullptr);
        }
        CHECK(fixture.atlas->Find(NotoKey(glyphs[4])) == nullptr);

        fixture.atlas->Clear();
        REQUIRE(fixture.Frame(glyphs, GlyphWait::All).has_value());
        CHECK(warnings.GetCount() == 2);
        CHECK(fixture.atlas->GetGeneratedCount() == 8);
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }

    TEST_CASE("a failed glyph is not made again")
    {
        AtlasFixture fixture;
        const UiWarningCounter warnings;
        const std::array<uint32_t, 2> glyphs = {INVALID_GLYPH, INVALID_GLYPH + 1};
        for (int frame = 0; frame < 3; ++frame)
        {
            REQUIRE(fixture.Frame(glyphs, GlyphWait::All).has_value());
        }
        CHECK(warnings.GetCount() == 2);
        CHECK(fixture.atlas->GetGeneratedCount() == 2);
        CHECK(fixture.atlas->Find(NotoKey(glyphs[0])) == nullptr);
        CHECK(fixture.atlas->Find(NotoKey(glyphs[1])) == nullptr);
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }

    TEST_CASE("results over the frame limit go to the next frame")
    {
        AtlasFixture fixture;
        const std::vector<uint32_t> glyphs = ManyGlyphs();
        REQUIRE(fixture.Frame(glyphs, GlyphWait::None).has_value());
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (fixture.atlas->GetReadyCount() < MANY_GLYPH_COUNT && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::yield();
        }
        REQUIRE(fixture.atlas->GetReadyCount() == MANY_GLYPH_COUNT);

        uint32_t found = 0;
        REQUIRE(fixture.Frame(glyphs, GlyphWait::None, [&] { found = fixture.CountFound(glyphs); }).has_value());
        CHECK(found == FRAME_RESULT_LIMIT);
        CHECK(fixture.atlas->GetReadyCount() == MANY_GLYPH_COUNT - FRAME_RESULT_LIMIT);
        REQUIRE(fixture.Frame(glyphs, GlyphWait::None, [&] { found = fixture.CountFound(glyphs); }).has_value());
        CHECK(found == MANY_GLYPH_COUNT);
        CHECK(fixture.atlas->GetReadyCount() == 0);
        CHECK(fixture.atlas->GetGeneratedCount() == MANY_GLYPH_COUNT);
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }

    TEST_CASE("a glyph is drawn at the expected pixels")
    {
        constexpr uint32_t TARGET_SIZE = 48;
        constexpr int TOLERANCE = 6;
        struct Expected
        {
            uint32_t x;
            uint32_t y;
            int alpha;
        };
        // 期待値は saturate(縁までの画素の距離 + 0.5) * 255。「L」の輪郭から手で求めた。
        constexpr std::array<Expected, 14> EXPECTED = {{{8, 28, 0},
                                                        {9, 28, 77},
                                                        {10, 28, 255},
                                                        {12, 28, 164},
                                                        {13, 28, 0},
                                                        {11, 16, 40},
                                                        {11, 17, 255},
                                                        {18, 36, 0},
                                                        {18, 37, 58},
                                                        {18, 38, 255},
                                                        {18, 39, 255},
                                                        {18, 40, 77},
                                                        {18, 41, 0},
                                                        {18, 20, 0}}};

        AtlasFixture fixture;
        GlyphQuadRenderer renderer(*fixture.device, TARGET_SIZE);
        const std::array<uint32_t, 1> glyphs = {GLYPH_LATIN_L};
        REQUIRE(fixture
                    .Frame(glyphs, GlyphWait::All,
                           [&] {
                               const GlyphAtlasEntry* entry = fixture.atlas->Find(NotoKey(GLYPH_LATIN_L));
                               REQUIRE(entry != nullptr);
                               renderer.Record(fixture.frames->GetCommandList(), *fixture.heap, *entry, 6.468f, 40.3f,
                                               32.0f);
                           })
                    .has_value());
        REQUIRE(fixture.frames->WaitIdle().has_value());
        const std::vector<uint8_t> pixels = renderer.Read();
        for (const Expected& expected : EXPECTED)
        {
            CAPTURE(expected.x);
            CAPTURE(expected.y);
            const int alpha = pixels[(static_cast<size_t>(expected.y) * TARGET_SIZE + expected.x) * 4 + 3];
            CAPTURE(alpha);
            CHECK(std::abs(alpha - expected.alpha) <= TOLERANCE);
        }
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }

    TEST_CASE("the atlas texels match the sdf")
    {
        AtlasFixture fixture(SMALL_ATLAS);
        SDEngine::Tests::TexturedQuadRenderer renderer(*fixture.device, SMALL_ATLAS.page_size);
        const uint32_t glyph_index = NotoGlyph(U'回');
        const std::array<uint32_t, 2> glyphs = {NotoGlyph(U'一'), glyph_index};
        GlyphAtlasEntry entry;
        REQUIRE(fixture
                    .Frame(glyphs, GlyphWait::All,
                           [&] {
                               const GlyphAtlasEntry* found = fixture.atlas->Find(NotoKey(glyph_index));
                               REQUIRE(found != nullptr);
                               entry = *found;
                               renderer.Record(fixture.frames->GetCommandList(), *fixture.heap, entry.srv_index,
                                               Rhi::POINT_SAMPLER_INDEX);
                           })
                    .has_value());
        REQUIRE(fixture.frames->WaitIdle().has_value());

        const auto outline = SDEngine::Asset::LoadGlyphOutline(*Noto(), glyph_index);
        REQUIRE(outline.has_value());
        const GlyphSdf sdf = SDEngine::Asset::CreateGlyphSdf(*outline);
        REQUIRE(entry.width == sdf.width);
        REQUIRE(entry.height == sdf.height);
        // 2 つ目の字なので、ページの左上ではない。
        CHECK(entry.x + entry.y > 0);
        const std::vector<uint8_t> pixels = renderer.Read();
        std::vector<uint8_t> texels;
        for (uint32_t y = 0; y < entry.height; ++y)
        {
            for (uint32_t x = 0; x < entry.width; ++x)
            {
                texels.push_back(pixels[(static_cast<size_t>(entry.y + y) * SMALL_ATLAS.page_size + entry.x + x) * 4]);
            }
        }
        CHECK(texels == sdf.pixels);
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }

    TEST_CASE("a failed update does not lose the glyph")
    {
        AtlasFixture fixture;
        // SRV の番号を使い切って、ページを作れなくする。
        Rhi::DescriptorIndex last = 0;
        for (;;)
        {
            const auto index = fixture.heap->AllocateResourceIndex();
            if (!index)
            {
                break;
            }
            last = *index;
        }
        const std::array<uint32_t, 1> glyphs = {NotoGlyph(U'あ')};
        const auto failed = fixture.Frame(glyphs, GlyphWait::None);
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error() == E_OUTOFMEMORY);
        CHECK(fixture.atlas->Find(NotoKey(glyphs[0])) == nullptr);
        CHECK(fixture.atlas->GetGeneratedCount() == 0);

        REQUIRE(fixture.frames->WaitIdle().has_value());
        const uint64_t completed = fixture.frames->GetCompletedFenceValue();
        fixture.heap->FreeResourceIndex(last, completed);
        fixture.heap->ReclaimResourceIndices(completed);

        CHECK(fixture.FrameUntil(glyphs, std::chrono::seconds(5),
                                 [&] { return fixture.atlas->Find(NotoKey(glyphs[0])) != nullptr; }));
        CHECK(fixture.atlas->GetGeneratedCount() == 1);
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }

    TEST_CASE("clear makes the glyphs again")
    {
        AtlasFixture fixture;
        const std::array<uint32_t, 1> glyphs = {NotoGlyph(U'あ')};
        REQUIRE(fixture.Frame(glyphs, GlyphWait::All).has_value());
        CHECK(fixture.atlas->GetGeneratedCount() == 1);
        fixture.atlas->Clear();
        CHECK(fixture.atlas->Find(NotoKey(glyphs[0])) == nullptr);
        REQUIRE(fixture.Frame(glyphs, GlyphWait::All).has_value());
        CHECK(fixture.atlas->GetGeneratedCount() == 2);
        CHECK(fixture.atlas->Find(NotoKey(glyphs[0])) != nullptr);
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }

    TEST_CASE("an unchanged frame does not allocate")
    {
        AtlasFixture fixture;
        const std::vector<uint32_t> glyphs = ManyGlyphs();
        REQUIRE(fixture.Frame(glyphs, GlyphWait::All).has_value());
        REQUIRE(fixture.Frame(glyphs, GlyphWait::None).has_value());
        for (int frame = 0; frame < 3; ++frame)
        {
            REQUIRE(fixture.frames->BeginFrame().has_value());
            const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
            for (const uint32_t glyph_index : glyphs)
            {
                fixture.atlas->Request(Noto(), glyph_index);
            }
            const auto updated = fixture.atlas->Update(GlyphWait::None);
            const uint32_t found = fixture.CountFound(glyphs);
            const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
            REQUIRE(fixture.frames->EndFrame().has_value());
            REQUIRE(updated.has_value());
            CHECK(found == MANY_GLYPH_COUNT);
            CHECK(after - before == 0);
        }
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }
}
