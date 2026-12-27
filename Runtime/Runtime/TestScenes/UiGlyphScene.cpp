#include "Runtime/TestScenes/UiGlyphScene.h"

#include <array>
#include <bit>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "Asset/Font/FontFace.h"
#include "Asset/Font/GlyphSdf.h"
#include "Asset/Font/TextLayout.h"
#include "Core/ResourceDirectory.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/UI/GlyphAtlas.h"

namespace SDEngine::TestScenes
{
    namespace
    {
        constexpr uint32_t SAMPLE_WIDTH = 960;
        constexpr uint32_t SAMPLE_HEIGHT = 540;
        constexpr float HALF_WIDTH = 480.0f;
        constexpr float MARGIN = 20.0f;
        constexpr float TEXT_WIDTH = 440.0f;
        constexpr std::array<float, 4> WHITE = {1.0f, 1.0f, 1.0f, 1.0f};
        constexpr std::array<float, 4> BLACK = {0.0f, 0.0f, 0.0f, 1.0f};
        constexpr std::array<float, 3> FONT_SIZES = {12.0f, 16.0f, 32.0f};
        constexpr std::array<std::string_view, 3> LINES = {"吾輩は猫である。名前はまだ無い。",
                                                           "設定　音量　画面の明るさ　難易度　保存して終了",
                                                           "鬱蒼とした森、龍の鱗、ガギグゲゴ、ABC abc 0123"};

        // 1 つの字。位置は、字の基準点（画素。Y は下）。
        struct SampleGlyph
        {
            std::shared_ptr<const Asset::FontFace> font;
            uint32_t glyph_index = 0;
            float x = 0.0f;
            float y = 0.0f;
            float font_size = 0.0f;
        };

        struct UiGlyphSceneResources
        {
            std::unique_ptr<Rhi::DescriptorHeap> heap;
            std::unique_ptr<Rhi::FrameResources> frames;
            std::unique_ptr<Rhi::RootSignature> root;
            std::unique_ptr<Rhi::GraphicsPipelineState> pipeline;
            std::unique_ptr<Rhi::Texture> target;
            std::unique_ptr<Rhi::ReadbackBuffer> readback;
            std::unique_ptr<RenderPipeline::GlyphAtlas> atlas;
        };

        Result<Rhi::ShaderBinary> CompileSampleShader(std::string_view entry, Rhi::ShaderStage stage)
        {
            const auto directory = Report(Rhi::GetShaderDirectory(), "シェーダのフォルダが無い");
            if (!directory)
            {
                return std::unexpected(directory.error());
            }
            Rhi::ShaderCompiler compiler;
            auto binary = compiler.Compile(*directory / "UI" / "GlyphSample.hlsl", entry, stage);
            if (!binary)
            {
                LogError(std::format("GlyphSample.hlsl をコンパイルできない: {}", binary.error().message));
                return std::unexpected(binary.error().hr);
            }
            return std::move(*binary);
        }

        Result<UiGlyphSceneResources> CreateUiGlyphSceneResources(Rhi::Device& device)
        {
            UiGlyphSceneResources resources;
            auto heap = Report(Rhi::DescriptorHeap::Create(device), "ディスクリプタヒープを作れない");
            if (!heap)
            {
                return std::unexpected(heap.error());
            }
            resources.heap = std::move(*heap);
            auto frames = Report(Rhi::FrameResources::Create(device), "フレームのリソースを作れない");
            if (!frames)
            {
                return std::unexpected(frames.error());
            }
            resources.frames = std::move(*frames);
            const auto vertex = CompileSampleShader("VSMain", Rhi::ShaderStage::Vertex);
            const auto pixel = CompileSampleShader("PSMain", Rhi::ShaderStage::Pixel);
            if (!vertex || !pixel)
            {
                return std::unexpected(!vertex ? vertex.error() : pixel.error());
            }
            auto root = Report(Rhi::RootSignature::Create(device), "ルートシグネチャを作れない");
            if (!root)
            {
                return std::unexpected(root.error());
            }
            resources.root = std::move(*root);
            // 半透明の合成をリニアで行うため、描画先は sRGB にする。
            auto pipeline =
                Report(Rhi::GraphicsPipelineState::Create(device, *resources.root, *vertex, *pixel,
                                                          Rhi::Format::Rgba8UnormSrgb, {.alpha_blend = true}),
                       "PSO を作れない");
            if (!pipeline)
            {
                return std::unexpected(pipeline.error());
            }
            resources.pipeline = std::move(*pipeline);
            auto target = Report(Rhi::Texture::CreateRenderTarget(device, SAMPLE_WIDTH, SAMPLE_HEIGHT,
                                                                  Rhi::Format::Rgba8UnormSrgb, WHITE),
                                 "描画先を作れない");
            if (!target)
            {
                return std::unexpected(target.error());
            }
            resources.target = std::move(*target);
            auto readback = Report(Rhi::ReadbackBuffer::Create(device, *resources.target), "読み戻しを作れない");
            if (!readback)
            {
                return std::unexpected(readback.error());
            }
            resources.readback = std::move(*readback);
            auto atlas = Report(RenderPipeline::GlyphAtlas::Create(device, *resources.heap, *resources.frames),
                                "字のアトラスを作れない");
            if (!atlas)
            {
                return std::unexpected(atlas.error());
            }
            resources.atlas = std::move(*atlas);
            return resources;
        }

        Result<std::shared_ptr<const Asset::FontFace>> LoadBuiltInFont()
        {
            std::ifstream stream(GetResourceDirectory() / "Fonts" / "NotoSansJP-Regular.ttf", std::ios::binary);
            if (!stream.is_open())
            {
                LogError("内蔵のフォントを開けない");
                return std::unexpected(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
            }
            const std::vector<char> bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
            return Report(Asset::FontFace::Create({bytes.begin(), bytes.end()}), "内蔵のフォントを読めない");
        }

        // 3 行を 3 つの大きさで、上から並べる。字の位置は、画素に丸めない。
        Result<std::vector<SampleGlyph>> LayoutSample(const std::shared_ptr<const Asset::FontFace>& font)
        {
            std::vector<SampleGlyph> glyphs;
            Asset::TextLayouter layouter;
            float top = MARGIN;
            for (const float font_size : FONT_SIZES)
            {
                for (const std::string_view line : LINES)
                {
                    const auto layout = Report(
                        layouter.Layout(
                            line, {.font = font, .fallback_font = font, .font_size = font_size, .width = TEXT_WIDTH}),
                        "見本の字を並べられない");
                    if (!layout)
                    {
                        return std::unexpected(layout.error());
                    }
                    // 高さが 0 の枠なので、枠の左下は 1 行目の上の端にある。字は、そこから下に並ぶ。
                    for (const Asset::PositionedGlyph& glyph : layout->glyphs)
                    {
                        glyphs.push_back({.font = layout->fonts[glyph.font_index],
                                          .glyph_index = glyph.glyph_index,
                                          .x = glyph.position.x,
                                          .y = top - glyph.position.y,
                                          .font_size = layout->font_size});
                    }
                    top += layout->preferred_size.y + font_size * 0.5f;
                }
            }
            return glyphs;
        }

        void DrawRectangle(Rhi::CommandList& commands, const RenderPipeline::GlyphAtlasEntry& entry, Float2 position,
                           Float2 size, std::span<const float, 4> color)
        {
            std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
            constants[0] = entry.srv_index;
            constants[2] = entry.x;
            constants[3] = entry.y;
            constants[4] = entry.width;
            constants[5] = entry.height;
            constants[6] = std::bit_cast<uint32_t>(position.x);
            constants[7] = std::bit_cast<uint32_t>(position.y);
            constants[8] = std::bit_cast<uint32_t>(size.x);
            constants[9] = std::bit_cast<uint32_t>(size.y);
            constants[10] = std::bit_cast<uint32_t>(static_cast<float>(SAMPLE_WIDTH));
            constants[11] = std::bit_cast<uint32_t>(static_cast<float>(SAMPLE_HEIGHT));
            for (uint32_t i = 0; i < static_cast<uint32_t>(color.size()); ++i)
            {
                constants[12 + i] = std::bit_cast<uint32_t>(color[i]);
            }
            commands.SetRootConstants(std::span<const uint32_t>(constants));
            commands.Draw(6);
        }

        // 左の半分は白地に黒、右の半分は黒地に白で、同じ字を描く。
        void DrawSample(UiGlyphSceneResources& resources, std::span<const SampleGlyph> glyphs)
        {
            Rhi::CommandList& commands = resources.frames->GetCommandList();
            commands.ClearRenderTarget(*resources.target, WHITE);
            commands.SetDescriptorHeaps(*resources.heap);
            commands.SetPipeline(*resources.root, *resources.pipeline, *resources.target);
            commands.SetViewportAndScissor(SAMPLE_WIDTH, SAMPLE_HEIGHT);
            bool has_background = false;
            for (const float left : {0.0f, HALF_WIDTH})
            {
                for (const SampleGlyph& glyph : glyphs)
                {
                    const RenderPipeline::GlyphAtlasEntry* entry =
                        resources.atlas->Find({.font_id = glyph.font->GetId(), .glyph_index = glyph.glyph_index});
                    if (entry == nullptr)
                    {
                        continue;
                    }
                    if (left > 0.0f && !has_background)
                    {
                        // 黒地は、塗りつぶした四角で作る。画像の大きさを 0 にすると、字を読まない。
                        RenderPipeline::GlyphAtlasEntry solid = *entry;
                        solid.width = 0;
                        solid.height = 0;
                        DrawRectangle(commands, solid, {HALF_WIDTH, 0.0f},
                                      {HALF_WIDTH, static_cast<float>(SAMPLE_HEIGHT)}, BLACK);
                        has_background = true;
                    }
                    const float pixels_per_texel = glyph.font_size / entry->texels_per_em;
                    DrawRectangle(commands, *entry,
                                  {left + MARGIN + glyph.x + entry->top_left.x * glyph.font_size,
                                   glyph.y - entry->top_left.y * glyph.font_size},
                                  {static_cast<float>(entry->width) * pixels_per_texel,
                                   static_cast<float>(entry->height) * pixels_per_texel},
                                  left > 0.0f ? WHITE : BLACK);
                }
            }
            commands.CopyTextureToReadback(*resources.target, *resources.readback);
        }
    }

    Result<TestSceneImage> RenderUiGlyphs(Rhi::Device& device, const TestSceneRequest& request)
    {
        auto resources = CreateUiGlyphSceneResources(device);
        if (!resources)
        {
            return std::unexpected(resources.error());
        }
        const auto font = LoadBuiltInFont();
        if (!font)
        {
            return std::unexpected(font.error());
        }
        const auto glyphs = LayoutSample(*font);
        if (!glyphs)
        {
            return std::unexpected(glyphs.error());
        }

        for (uint32_t frame = 0; frame < request.frame_count; ++frame)
        {
            const PixFrameScope pix(request.pix_capture, frame == request.pix_capture_frame);
            if (const auto begun = Report(resources->frames->BeginFrame(), "フレームを始められない"); !begun)
            {
                return std::unexpected(begun.error());
            }
            for (const SampleGlyph& glyph : *glyphs)
            {
                resources->atlas->Request(glyph.font, glyph.glyph_index);
            }
            // 画像を撮るので、字がそろうまで待つ。
            const auto updated =
                Report(resources->atlas->Update(RenderPipeline::GlyphWait::All), "字のアトラスを更新できない");
            if (updated)
            {
                DrawSample(*resources, *glyphs);
            }
            const auto ended = Report(resources->frames->EndFrame(), "フレームを終えられない");
            if (!updated || !ended)
            {
                return std::unexpected(!updated ? updated.error() : ended.error());
            }
        }
        // 記録済みのコマンドを GPU が終えてから、読み戻してリソースを壊す。
        if (const auto idle = Report(resources->frames->WaitIdle(), "GPU の完了を待てない"); !idle)
        {
            return std::unexpected(idle.error());
        }
        auto pixels = Report(resources->readback->Read(), "描いた画像を読み戻せない");
        if (!pixels)
        {
            return std::unexpected(pixels.error());
        }
        return TestSceneImage{.width = SAMPLE_WIDTH, .height = SAMPLE_HEIGHT, .pixels = std::move(*pixels)};
    }
}
