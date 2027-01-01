#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/BuiltinPrimitives.h"
#include "Asset/ModelData.h"
#include "Core/DebugPanel.h"
#include "Core/FrameStats.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/Debug/DisplayStatsPanel.h"
#include "RenderPipeline/EditorOverlay/ColliderGizmoRenderer.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"
#include "RenderPipeline/EditorOverlay/EditorOverlayColors.h"
#include "RenderPipeline/EditorOverlay/GridRenderer.h"
#include "RenderPipeline/EditorOverlay/IconRenderer.h"
#include "RenderPipeline/EditorOverlay/SelectionOutlinePass.h"
#include "RenderPipeline/EditorOverlay/VolumeGizmoRenderer.h"
#include "RenderPipeline/ImGui/ImGuiRenderer.h"
#include "RenderPipeline/ImGui/StatsOverlay.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/EditorMeshRenderer.h"
#include "RenderPipeline/TextureUploader.h"
#include "Common/TestGuid.h"
#include "Runtime/App/GameViewRecord.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/Audio/AudioListener.h"
#include "Scene/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"

// ビューポート内オーバーレイ表示。グリッド、選択アウトライン、アイコン、Stats。
namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using namespace SDEngine;

    constexpr std::array<float, 4> CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};

    struct Pixel
    {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        uint8_t a = 0;
        [[nodiscard]] friend bool operator==(const Pixel&, const Pixel&) = default;
    };

    // 後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。
    struct OverlayFixture
    {
        // clear_color_ は、描く先を作る色と、Frame でクリアする色。2 つが違うと、Debug Layer が警告を出す。
        explicit OverlayFixture(uint32_t size_ = 64, const std::array<float, 4>& clear_color_ = CLEAR_COLOR)
            : size(size_), clear_color(clear_color_)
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
            this->textures =
                std::make_unique<RenderPipeline::TextureUploader>(*this->device, *this->heap, *this->frames);
            this->models = std::make_unique<RenderPipeline::ModelUploader>(*this->device, *this->heap, *this->frames,
                                                                           *this->textures);
            auto created_renderer =
                RenderPipeline::EditorMeshRenderer::Create(*this->device, *this->heap, *this->frames);
            REQUIRE(created_renderer.has_value());
            this->renderer = std::move(*created_renderer);
            auto created_overlay = RenderPipeline::EditorOverlay::Create(*this->device, *this->heap, *this->frames,
                                                                         *this->textures, Rhi::Format::Rgba8Unorm);
            REQUIRE(created_overlay.has_value());
            this->overlay = std::move(*created_overlay);
            auto created_target =
                Rhi::Texture::CreateRenderTarget(*this->device, size_, size_, Rhi::Format::Rgba8Unorm, clear_color_);
            REQUIRE(created_target.has_value());
            this->target = std::move(*created_target);
            auto created_depth = Rhi::Texture::CreateDepthStencil(*this->device, size_, size_);
            REQUIRE(created_depth.has_value());
            this->depth = std::move(*created_depth);
            auto created_readback = Rhi::ReadbackBuffer::Create(*this->device, *this->target);
            REQUIRE(created_readback.has_value());
            this->readback = std::move(*created_readback);
            auto created_second_readback = Rhi::ReadbackBuffer::Create(*this->device, *this->target);
            REQUIRE(created_second_readback.has_value());
            this->second_readback = std::move(*created_second_readback);
        }

        ~OverlayFixture()
        {
            // 記録済みのコマンドを GPU が終えてから、リソースを壊す。
            (void)this->frames->WaitIdle();
        }

        // 1 フレームの記録を開いて、draw を呼び、target を読み戻した画素（RGBA8）を返す。target は clear_color で
        // クリアし、深度も 0 でクリアしてから draw を呼ぶ。
        template <typename Draw> std::vector<uint8_t> Frame(Draw&& draw)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            this->models->Collect();
            Rhi::CommandList& commands = this->frames->GetCommandList();
            commands.ClearRenderTarget(*this->target, this->clear_color);
            commands.ClearDepthStencil(*this->depth);
            draw(commands);
            commands.CopyTextureToReadback(*this->target, *this->readback);
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
            auto pixels = this->readback->Read();
            REQUIRE(pixels.has_value());
            return std::move(*pixels);
        }

        [[nodiscard]] Pixel At(const std::vector<uint8_t>& pixels, uint32_t x, uint32_t y) const
        {
            const size_t offset = (static_cast<size_t>(y) * this->size + x) * 4;
            return {pixels[offset], pixels[offset + 1], pixels[offset + 2], pixels[offset + 3]};
        }

        uint32_t size;
        std::array<float, 4> clear_color;
        std::unique_ptr<Rhi::Device> device;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::FrameResources> frames;
        std::unique_ptr<RenderPipeline::TextureUploader> textures;
        std::unique_ptr<RenderPipeline::ModelUploader> models;
        std::unique_ptr<RenderPipeline::EditorMeshRenderer> renderer;
        std::unique_ptr<RenderPipeline::EditorOverlay> overlay;
        std::unique_ptr<Rhi::Texture> target;
        std::unique_ptr<Rhi::Texture> depth;
        std::unique_ptr<Rhi::ReadbackBuffer> readback;
        std::unique_ptr<Rhi::ReadbackBuffer> second_readback;
    };

    // 2 x 2 の平面（y = 0、法線は +Y）。
    Asset::MeshPrimitive MakePlane()
    {
        Asset::MeshPrimitive plane;
        plane.vertices = {{{-1, 0, -1}, {0, 1, 0}, {0, 1}},
                          {{-1, 0, 1}, {0, 1, 0}, {0, 0}},
                          {{1, 0, 1}, {0, 1, 0}, {1, 0}},
                          {{1, 0, -1}, {0, 1, 0}, {1, 1}}};
        plane.indices = {0, 1, 2, 0, 2, 3};
        plane.material = 0;
        return plane;
    }

    // 斜めの辺を持つ三角形（y = 0）。
    Asset::MeshPrimitive MakeTriangle()
    {
        Asset::MeshPrimitive triangle;
        triangle.vertices = {
            {{-1, 0, -1}, {0, 1, 0}, {0, 1}}, {{-1, 0, 1}, {0, 1, 0}, {0, 0}}, {{1, 0, -1}, {0, 1, 0}, {1, 1}}};
        triangle.indices = {0, 1, 2};
        triangle.material = 0;
        return triangle;
    }

    // 真上から見るカメラ。y = 0 の面の、幅 2 * half_width（m）が画面の幅になる。
    RenderPipeline::Camera MakeTopDownCamera(float height, float half_width)
    {
        RenderPipeline::Camera camera = RenderPipeline::Camera::LookAt({0, height, 0}, {0, 0, 0}, {0, 0, 1});
        camera.fov_y = 2 * std::atan(half_width / height);
        return camera;
    }

    bool IsInside(const std::vector<uint8_t>& mask, uint32_t size, int32_t x, int32_t y)
    {
        if (x < 0 || y < 0 || x >= static_cast<int32_t>(size) || y >= static_cast<int32_t>(size))
        {
            return false;
        }
        return mask[(static_cast<size_t>(y) * size + static_cast<size_t>(x)) * 4 + 3] > 127;
    }

    // 少なくとも 1 画素が閾値より明るい画素の数を、[x0, x1) x [y0, y1) で数える。
    uint32_t CountBright(const OverlayFixture& fixture, const std::vector<uint8_t>& pixels, uint32_t x0, uint32_t y0,
                         uint32_t x1, uint32_t y1, uint8_t threshold)
    {
        uint32_t count = 0;
        for (uint32_t y = y0; y < y1; ++y)
        {
            for (uint32_t x = x0; x < x1; ++x)
            {
                const Pixel pixel = fixture.At(pixels, x, y);
                if (std::max({pixel.r, pixel.g, pixel.b}) > threshold)
                {
                    ++count;
                }
            }
        }
        return count;
    }
}

TEST_CASE("the editor overlay colors are kept as sRGB 8 bit values and converted to the target format")
{
    // 選択アウトラインの色: sRGB (255, 102, 0)、不透明。
    CHECK(RenderPipeline::SELECTION_OUTLINE_COLOR.r == 255);
    CHECK(RenderPipeline::SELECTION_OUTLINE_COLOR.g == 102);
    CHECK(RenderPipeline::SELECTION_OUTLINE_COLOR.b == 0);
    CHECK(RenderPipeline::SELECTION_OUTLINE_COLOR.a == 255);

    // UNORM は、値をそのまま 255 で割る。
    const auto unorm = RenderPipeline::ToTargetColor(RenderPipeline::SELECTION_OUTLINE_COLOR, Rhi::Format::Rgba8Unorm);
    CHECK(unorm[0] == doctest::Approx(1.0f));
    CHECK(unorm[1] == doctest::Approx(102.0f / 255.0f));
    CHECK(unorm[2] == doctest::Approx(0.0f));
    CHECK(unorm[3] == doctest::Approx(1.0f));
    // _SRGB は、書くときに線形から sRGB へ変換されるので、sRGB を線形にした値を渡す。
    const auto srgb =
        RenderPipeline::ToTargetColor(RenderPipeline::SELECTION_OUTLINE_COLOR, Rhi::Format::Rgba8UnormSrgb);
    CHECK(srgb[0] == doctest::Approx(1.0f));
    CHECK(srgb[1] == doctest::Approx(std::pow((102.0f / 255.0f + 0.055f) / 1.055f, 2.4f)));
    CHECK(srgb[3] == doctest::Approx(1.0f));
}

TEST_CASE("ProjectToScreen maps a world point to a pixel and rejects points behind the camera")
{
    RenderPipeline::RenderScene scene;
    // +Z を向く、縦の画角 90 度のカメラ。
    RenderPipeline::Camera camera;
    camera.fov_y = 1.5707963267948966f;
    scene.camera = RenderPipeline::RenderCamera{.camera = camera};

    float x = 0;
    float y = 0;
    // 真正面は、画面の中心。
    REQUIRE(RenderPipeline::IconRenderer::ProjectToScreen(scene, {0, 0, 5}, 200, 100, x, y));
    CHECK(x == doctest::Approx(100.0f));
    CHECK(y == doctest::Approx(50.0f));
    // 上へ（y = +z）は画面の上端（縦の画角 90 度）。
    REQUIRE(RenderPipeline::IconRenderer::ProjectToScreen(scene, {0, 5, 5}, 200, 100, x, y));
    CHECK(x == doctest::Approx(100.0f));
    CHECK(y == doctest::Approx(0.0f).epsilon(0.001));
    // 右へ。横の画角は、縦の画角とアスペクト比 2 で決まる（tan(45 度) / 2 = 0.5）。
    REQUIRE(RenderPipeline::IconRenderer::ProjectToScreen(scene, {5, 0, 5}, 200, 100, x, y));
    CHECK(x == doctest::Approx(150.0f));
    // 後ろ、視点の位置は描かない。
    CHECK_FALSE(RenderPipeline::IconRenderer::ProjectToScreen(scene, {0, 0, -5}, 200, 100, x, y));
    CHECK_FALSE(RenderPipeline::IconRenderer::ProjectToScreen(scene, {0, 0, 0}, 200, 100, x, y));
    // カメラが無いとき。
    scene.camera.reset();
    CHECK_FALSE(RenderPipeline::IconRenderer::ProjectToScreen(scene, {0, 0, 5}, 200, 100, x, y));
}

TEST_CASE("the selection outline paints exactly the one pixel ring outside the selected mask in the specified color")
{
    OverlayFixture fixture;
    Asset::ModelData model;
    model.materials.push_back({});
    // メッシュ 0: 選ぶ三角形（斜めの辺を持つ）。メッシュ 1: 選ばない平面。
    model.meshes.push_back({{MakeTriangle()}});
    model.meshes.push_back({{MakePlane()}});
    model.nodes.push_back({.parent = -1, .local = {}, .mesh = 0});

    // 三角形は画面の左、小さな平面は右に置く。平面は選ばないので、輪郭は付かない。
    RenderPipeline::RenderScene scene;
    scene.camera = RenderPipeline::RenderCamera{.camera = MakeTopDownCamera(5.0f, 2.5f)};
    scene.meshes.push_back({.world = MakeTranslation({-1.2f, 0, 0}), .model = 0, .mesh = 0, .selected = true});
    scene.meshes.push_back({.world = Multiply(MakeScaling({0.5f, 1, 0.5f}), MakeTranslation({1.5f, 0, 0})),
                            .model = 0,
                            .mesh = 1,
                            .selected = false});

    REQUIRE(fixture.frames->BeginFrame().has_value());
    fixture.textures->Collect();
    fixture.models->Collect();
    auto uploaded = fixture.models->Upload(model);
    REQUIRE(uploaded.has_value());
    // 同じフレームでモデルを載せるので、Frame は使わず、ここで記録する。
    Rhi::CommandList& commands = fixture.frames->GetCommandList();
    const std::span<const RenderPipeline::GpuModel> models(&*uploaded, 1);

    // 背景は、すべてのメッシュの形を白で塗ったもの（見た目の描画は Deferred 描画で、ここでは使わない）。
    RenderPipeline::RenderScene background = scene;
    for (auto& item : background.meshes)
    {
        item.selected = true;
    }
    auto draw_scene = [&]() {
        commands.ClearRenderTarget(*fixture.target, CLEAR_COLOR);
        REQUIRE(fixture.renderer->RenderSelectionMask(background, models, *fixture.target, false));
    };
    // 1 回目: シーンだけ。
    draw_scene();
    commands.CopyTextureToReadback(*fixture.target, *fixture.readback);
    // 2 回目: シーンに、選択アウトラインを足す。
    draw_scene();
    REQUIRE(fixture.overlay->GetSelectionOutline().Render(scene, models, *fixture.renderer, *fixture.target));
    commands.CopyTextureToReadback(*fixture.target, *fixture.second_readback);
    REQUIRE(fixture.overlay->GetSelectionOutline().GetMask() != nullptr);
    // マスク（選んだメッシュの画素が RGBA すべて 1）も読み戻す。
    auto mask_readback = Rhi::ReadbackBuffer::Create(*fixture.device, *fixture.target);
    REQUIRE(mask_readback.has_value());
    commands.CopyTextureToReadback(*fixture.overlay->GetSelectionOutline().GetMask(), **mask_readback);
    REQUIRE(fixture.frames->EndFrame().has_value());
    REQUIRE(fixture.frames->WaitIdle().has_value());
    auto scene_only = fixture.readback->Read();
    auto with_outline = fixture.second_readback->Read();
    auto mask = (*mask_readback)->Read();
    REQUIRE(scene_only.has_value());
    REQUIRE(with_outline.has_value());
    REQUIRE(mask.has_value());

    const auto expected_color =
        RenderPipeline::ToTargetColor(RenderPipeline::SELECTION_OUTLINE_COLOR, Rhi::Format::Rgba8Unorm);
    const Pixel outline_color = {static_cast<uint8_t>(std::lround(expected_color[0] * 255.0f)),
                                 static_cast<uint8_t>(std::lround(expected_color[1] * 255.0f)),
                                 static_cast<uint8_t>(std::lround(expected_color[2] * 255.0f)),
                                 static_cast<uint8_t>(std::lround(expected_color[3] * 255.0f))};
    CHECK(outline_color == Pixel{255, 102, 0, 255});

    uint32_t mask_count = 0;
    uint32_t ring_count = 0;
    for (int32_t y = 0; y < static_cast<int32_t>(fixture.size); ++y)
    {
        for (int32_t x = 0; x < static_cast<int32_t>(fixture.size); ++x)
        {
            const bool inside = IsInside(*mask, fixture.size, x, y);
            bool near_inside = false;
            for (int32_t dy = -1; dy <= 1; ++dy)
            {
                for (int32_t dx = -1; dx <= 1; ++dx)
                {
                    near_inside = near_inside || IsInside(*mask, fixture.size, x + dx, y + dy);
                }
            }
            const bool on_ring = !inside && near_inside;
            mask_count += inside ? 1 : 0;
            ring_count += on_ring ? 1 : 0;
            const Pixel actual = fixture.At(*with_outline, static_cast<uint32_t>(x), static_cast<uint32_t>(y));
            // 輪郭の外側 1 画素は、指定色。そのほかは、シーンだけを描いたときのまま。
            const Pixel expected =
                on_ring ? outline_color : fixture.At(*scene_only, static_cast<uint32_t>(x), static_cast<uint32_t>(y));
            if (actual != expected)
            {
                CHECK_MESSAGE(false, "pixel (", x, ",", y, ") is (", int(actual.r), ",", int(actual.g), ",",
                              int(actual.b), ",", int(actual.a), ") expected (", int(expected.r), ",", int(expected.g),
                              ",", int(expected.b), ",", int(expected.a), ")");
                break;
            }
        }
    }
    // 選んだ三角形（面積 2 m^2、1 m あたり 12.8 画素）の中が塗られ、輪郭の画素がある。
    CHECK(mask_count > 200);
    CHECK(ring_count > 40);
    // 選ばない平面（画面の右）には、輪郭が付かない。
    for (uint32_t y = 0; y < fixture.size; ++y)
    {
        for (uint32_t x = fixture.size * 3 / 4; x < fixture.size; ++x)
        {
            CHECK(fixture.At(*with_outline, x, y) == fixture.At(*scene_only, x, y));
        }
    }
    CHECK(fixture.device->GetDebugMessageCount() == 0);
    fixture.models->Release(std::move(*uploaded));
}

TEST_CASE("the selection outline draws nothing when no mesh is selected")
{
    OverlayFixture fixture;
    Asset::ModelData model;
    model.materials.push_back({});
    model.meshes.push_back({{MakePlane()}});
    model.nodes.push_back({.parent = -1, .local = {}, .mesh = 0});
    RenderPipeline::RenderScene scene;
    scene.camera = RenderPipeline::RenderCamera{.camera = MakeTopDownCamera(5.0f, 2.5f)};
    scene.meshes.push_back({.world = {}, .model = 0, .mesh = 0, .selected = false});

    REQUIRE(fixture.frames->BeginFrame().has_value());
    fixture.textures->Collect();
    auto uploaded = fixture.models->Upload(model);
    REQUIRE(uploaded.has_value());
    const std::span<const RenderPipeline::GpuModel> models(&*uploaded, 1);
    Rhi::CommandList& commands = fixture.frames->GetCommandList();
    commands.ClearRenderTarget(*fixture.target, CLEAR_COLOR);
    CHECK_FALSE(fixture.overlay->GetSelectionOutline().Render(scene, models, *fixture.renderer, *fixture.target));
    // カメラが無いときも、何もしない。
    scene.meshes[0].selected = true;
    scene.camera.reset();
    CHECK_FALSE(fixture.overlay->GetSelectionOutline().Render(scene, models, *fixture.renderer, *fixture.target));
    REQUIRE(fixture.frames->EndFrame().has_value());
    REQUIRE(fixture.frames->WaitIdle().has_value());
    CHECK(fixture.device->GetDebugMessageCount() == 0);
    fixture.models->Release(std::move(*uploaded));
}

TEST_CASE("the grid draws 1 m lines on the y = 0 plane and fades with the distance from the camera")
{
    OverlayFixture fixture;
    RenderPipeline::RenderScene scene;
    // 画面の幅が 5 m（1 m が 12.8 画素）になる、真上からのカメラ。x = 0 の線が画面の真ん中を通る。
    scene.camera = RenderPipeline::RenderCamera{.camera = MakeTopDownCamera(5.0f, 2.5f)};
    const std::vector<uint8_t> near_pixels = fixture.Frame(
        [&](Rhi::CommandList&) { fixture.overlay->GetGrid().Render(scene, *fixture.target, *fixture.depth); });

    // x = 0 の線（真ん中の 2 画素）は、グリッドの色が混ざって明るくなる。
    const Pixel line = fixture.At(near_pixels, 31, 20);
    CHECK(line.r > 20);
    CHECK(line.r == line.g);
    CHECK(line.a == 255);
    // 線と線の間（x = -1.2 m ごろ）は、何も描かない（クリア色のまま）。
    CHECK(fixture.At(near_pixels, 16, 20) == Pixel{0, 0, 0, 255});
    // 1 m ごとの線: x = -1 m は 32 - 12.8 = 19.2 画素のあたり。
    uint32_t bright = 0;
    for (uint32_t x = 17; x <= 21; ++x)
    {
        bright += fixture.At(near_pixels, x, 20).r > 5 ? 1 : 0;
    }
    CHECK(bright >= 1);

    // 同じ画面の大きさで、カメラを 95 m の高さに上げると、薄くなる（100 m で消える）。
    scene.camera = RenderPipeline::RenderCamera{.camera = MakeTopDownCamera(95.0f, 2.5f)};
    const std::vector<uint8_t> far_pixels = fixture.Frame(
        [&](Rhi::CommandList&) { fixture.overlay->GetGrid().Render(scene, *fixture.target, *fixture.depth); });
    const Pixel far_line = fixture.At(far_pixels, 31, 20);
    CHECK(far_line.r < line.r / 2);

    // カメラが無いときは、何も描かない。
    scene.camera.reset();
    const std::vector<uint8_t> none = fixture.Frame(
        [&](Rhi::CommandList&) { fixture.overlay->GetGrid().Render(scene, *fixture.target, *fixture.depth); });
    CHECK(CountBright(fixture, none, 0, 0, fixture.size, fixture.size, 0) == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("the icon font is the Material Symbols set and has the glyphs for lights, cameras and volumes")
{
    OverlayFixture fixture;
    RenderPipeline::IconRenderer& icons = fixture.overlay->GetIcons();
    REQUIRE(icons.HasFont());
    CHECK(icons.HasGlyph(RenderPipeline::OverlayIconKind::Light));
    CHECK(icons.HasGlyph(RenderPipeline::OverlayIconKind::Camera));
    CHECK(icons.HasGlyph(RenderPipeline::OverlayIconKind::Volume));
    CHECK(RenderPipeline::IconRenderer::GetCodepoint(RenderPipeline::OverlayIconKind::Light) == 0xE0F0);
    // UTF-8 の字形は、コードポイントと同じ。
    const auto glyph = RenderPipeline::IconRenderer::GetGlyph(RenderPipeline::OverlayIconKind::Camera);
    REQUIRE(glyph.size() == 3);
    const uint32_t decoded = ((static_cast<uint32_t>(static_cast<uint8_t>(glyph[0])) & 0x0F) << 12) |
                             ((static_cast<uint32_t>(static_cast<uint8_t>(glyph[1])) & 0x3F) << 6) |
                             (static_cast<uint32_t>(static_cast<uint8_t>(glyph[2])) & 0x3F);
    CHECK(decoded == RenderPipeline::IconRenderer::GetCodepoint(RenderPipeline::OverlayIconKind::Camera));
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("icons are drawn at a constant screen size at the projected position of lights, cameras and volumes")
{
    OverlayFixture fixture(128);
    RenderPipeline::RenderScene scene;
    // 原点から +Z を向く、縦の画角 90 度のカメラ。
    RenderPipeline::Camera camera;
    camera.fov_y = 1.5707963267948966f;
    scene.camera = RenderPipeline::RenderCamera{.camera = camera};
    // ライトは、正面 5 m（画面の中心）。
    scene.lights.push_back({.type = RenderPipeline::RenderLightType::Point, .position = {0, 0, 5}});

    float near_x = 0;
    float near_y = 0;
    REQUIRE(RenderPipeline::IconRenderer::ProjectToScreen(scene, {0, 0, 5}, 128, 128, near_x, near_y));

    const auto draw_with = [&](const RenderPipeline::EditorOverlayOptions& options) {
        return fixture.Frame([&](Rhi::CommandList&) { fixture.overlay->RenderImGui(scene, *fixture.target, options); });
    };
    const std::vector<uint8_t> with_icons = draw_with({});
    const uint32_t half = static_cast<uint32_t>(RenderPipeline::IconRenderer::ICON_SIZE);
    const uint32_t cx = static_cast<uint32_t>(near_x);
    const uint32_t cy = static_cast<uint32_t>(near_y);
    const uint32_t near_count = CountBright(fixture, with_icons, cx - half, cy - half, cx + half, cy + half, 100);
    CHECK(near_count > 20);

    // ライトを 4 倍遠くへ置いても（画面上の位置は同じ）、アイコンの大きさは変わらない。
    scene.lights[0].position = {0, 0, 20};
    const std::vector<uint8_t> far_icons = draw_with({});
    const uint32_t far_count = CountBright(fixture, far_icons, cx - half, cy - half, cx + half, cy + half, 100);
    CHECK(far_count == near_count);

    // アイコンの表示を切ると、何も描かない。
    RenderPipeline::EditorOverlayOptions no_icons;
    no_icons.draw_icons = false;
    const std::vector<uint8_t> hidden = draw_with(no_icons);
    CHECK(CountBright(fixture, hidden, 0, 0, fixture.size, fixture.size, 0) == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("Stats text is drawn in the top left corner only when a FrameStats is given")
{
    OverlayFixture fixture(128);
    RenderPipeline::RenderScene scene;
    FrameStats stats(8);
    for (uint32_t frame = 0; frame < 8; ++frame)
    {
        stats.AddFrame({.cpu_milliseconds = 10.0f, .gpu_milliseconds = 8.0f});
    }

    RenderPipeline::EditorOverlayOptions with_stats;
    with_stats.stats = &stats;
    const std::vector<uint8_t> drawn =
        fixture.Frame([&](Rhi::CommandList&) { fixture.overlay->RenderImGui(scene, *fixture.target, with_stats); });
    CHECK(CountBright(fixture, drawn, 0, 0, 128, 64, 100) > 30);

    const std::vector<uint8_t> hidden =
        fixture.Frame([&](Rhi::CommandList&) { fixture.overlay->RenderImGui(scene, *fixture.target, {}); });
    CHECK(CountBright(fixture, hidden, 0, 0, 128, 128, 0) == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

// Stats の文字は画像で見ず、値の取得を確かめる。ビューポートの Stats は、Display Stats の
// パネルと同じ FrameStats から読む。
TEST_CASE("the viewport Stats reads the same FrameStats values as the Display Stats panel, finite and above 0")
{
    FrameStats stats(FrameStats::kDefaultHistoryLength);
    for (uint32_t frame = 0; frame < 10; ++frame)
    {
        stats.AddFrame({.cpu_milliseconds = 8.0f + static_cast<float>(frame % 2), .gpu_milliseconds = 5.0f});
    }
    RenderPipeline::SetDisplayStatsPanelSource(&stats);
    DebugPanels panels;
    IDebugPanel* panel = panels.Find("Display Stats");
    REQUIRE(panel != nullptr);
    DebugValueWriter writer;
    panel->WriteValues(writer);
    RenderPipeline::SetDisplayStatsPanelSource(nullptr);
    const nlohmann::json& values = writer.GetValues();

    const RenderPipeline::StatsValues overlay = RenderPipeline::StatsOverlay::ReadValues(stats);
    for (const float value : {overlay.fps, overlay.cpu_milliseconds, overlay.gpu_milliseconds})
    {
        CHECK(std::isfinite(value));
        CHECK(value > 0.0f);
    }
    CHECK(overlay.fps == doctest::Approx(values["FPS"].get<float>()));
    CHECK(overlay.cpu_milliseconds == doctest::Approx(values["CPU"].get<float>()));
    CHECK(overlay.gpu_milliseconds == doctest::Approx(values["GPU"].get<float>()));
    CHECK(RenderPipeline::StatsOverlay::FormatCpu(
              {.fps = 100.0f, .cpu_milliseconds = 8.5f, .gpu_milliseconds = 5.0f}) == "CPU 8.50 ms");
    CHECK(RenderPipeline::StatsOverlay::FormatGpu(
              {.fps = 100.0f, .cpu_milliseconds = 8.5f, .gpu_milliseconds = 5.0f}) == "GPU 5.00 ms");
    CHECK(RenderPipeline::StatsOverlay::FormatFps(
              {.fps = 100.0f, .cpu_milliseconds = 8.5f, .gpu_milliseconds = 5.0f}) == "FPS 100.0");
}

namespace
{
    // 原点を向く、縦の画角 60 度のカメラ（z = -6）。大きさ 2 の箱（原点中心）の手前の面の縁は、画面の中心から
    // 約 11 画素（64 x 64 のとき）。
    RenderPipeline::RenderScene MakeVolumeScene(RenderPipeline::VolumeShape shape, bool selected, float blend)
    {
        RenderPipeline::RenderScene scene;
        RenderPipeline::Camera camera = RenderPipeline::Camera::LookAt({0, 0, -6}, {0, 0, 0}, {0, 1, 0});
        camera.fov_y = 1.0471975511965976f;
        scene.camera = RenderPipeline::RenderCamera{.camera = camera};
        RenderPipeline::VolumeInput volume;
        volume.mode = RenderPipeline::VolumeMode::Local;
        volume.shape = shape;
        volume.size = {2.0f, 2.0f, 2.0f};
        volume.radius = 1.0f;
        volume.blend_distance = blend;
        volume.selected = selected;
        scene.volumes.push_back(volume);
        return scene;
    }

    // [x0, x1) x [y0, y1) の緑の最大値（ギズモの色は緑が強い）。
    uint32_t MaxGreen(const OverlayFixture& fixture, const std::vector<uint8_t>& pixels, uint32_t x0, uint32_t y0,
                      uint32_t x1, uint32_t y1)
    {
        uint32_t best = 0;
        for (uint32_t y = y0; y < y1; ++y)
        {
            for (uint32_t x = x0; x < x1; ++x)
            {
                best = std::max<uint32_t>(best, fixture.At(pixels, x, y).g);
            }
        }
        return best;
    }

    std::vector<uint8_t> RenderVolumeGizmo(OverlayFixture& fixture, const RenderPipeline::RenderScene& scene)
    {
        return fixture.Frame([&](Rhi::CommandList&) {
            fixture.overlay->GetVolumeGizmo().Render(scene, *fixture.target, *fixture.depth);
        });
    }
}

TEST_CASE("the volume gizmo color is sRGB (51, 204, 26) with the specified opacities")
{
    CHECK(RenderPipeline::VOLUME_GIZMO_COLOR.r == 51);
    CHECK(RenderPipeline::VOLUME_GIZMO_COLOR.g == 204);
    CHECK(RenderPipeline::VOLUME_GIZMO_COLOR.b == 26);
    CHECK(RenderPipeline::VOLUME_GIZMO_SHAPE_ALPHA == doctest::Approx(0.5f));
    CHECK(RenderPipeline::VOLUME_GIZMO_BLEND_ALPHA == doctest::Approx(0.25f));
    CHECK(RenderPipeline::VOLUME_GIZMO_SELECTED_SHAPE_ALPHA == doctest::Approx(1.0f));
    CHECK(RenderPipeline::VOLUME_GIZMO_SELECTED_BLEND_ALPHA == doctest::Approx(0.5f));
    CHECK(RenderPipeline::VOLUME_GIZMO_SELECTED_FILL_ALPHA == doctest::Approx(0.1f));
}

TEST_CASE("the volume gizmo draws a box outline, brighter and filled when selected")
{
    OverlayFixture fixture;
    // 手前の面の左の縁は、x = 21 画素のあたり。真ん中（面の中）には、選んでいなければ何も描かない。
    const auto normal = RenderVolumeGizmo(fixture, MakeVolumeScene(RenderPipeline::VolumeShape::Box, false, 0.0f));
    const uint32_t normal_edge = MaxGreen(fixture, normal, 18, 28, 25, 36);
    // 実線の不透明度 0.5: 緑 204 の約半分（sRGB の値を UNORM に書くので、そのまま）。
    CHECK(normal_edge > 40);
    CHECK(normal_edge < 140);
    CHECK(fixture.At(normal, 32, 32) == Pixel{0, 0, 0, 255});
    // 色は緑（赤と青より強い）。
    uint32_t red_over_green = 0;
    for (uint32_t x = 0; x < fixture.size; ++x)
    {
        for (uint32_t y = 0; y < fixture.size; ++y)
        {
            const Pixel pixel = fixture.At(normal, x, y);
            red_over_green += (pixel.r > pixel.g || pixel.b > pixel.g) ? 1 : 0;
        }
    }
    CHECK(red_over_green == 0);

    const auto selected = RenderVolumeGizmo(fixture, MakeVolumeScene(RenderPipeline::VolumeShape::Box, true, 0.0f));
    // 選んだものは実線が濃い（不透明度 1.0）。
    CHECK(MaxGreen(fixture, selected, 18, 28, 25, 36) > normal_edge + 40);
    // 面を不透明度 0.1 で塗る: 204 * 0.1 = 約 20。
    const Pixel inside = fixture.At(selected, 32, 32);
    CHECK(inside.g >= 12);
    CHECK(inside.g <= 40);
    CHECK(inside.g > inside.r);
    CHECK(inside.a == 255);
    // 箱の外は塗らない。
    CHECK(fixture.At(selected, 4, 4) == Pixel{0, 0, 0, 255});
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("the selected volume fill is drawn once on the outward facing sides of a box and a sphere")
{
    OverlayFixture fixture;
    // 外から見る: 奥の面は裏面なので塗られず、手前の面だけが 1 回塗られる（不透明度 0.1 で 1 回は約 20、
    // 2 回重なると約 38）。
    for (const auto shape : {RenderPipeline::VolumeShape::Box, RenderPipeline::VolumeShape::Sphere})
    {
        const auto outside = RenderVolumeGizmo(fixture, MakeVolumeScene(shape, true, 0.0f));
        // 球の中心の列と行には、軸の平面の円の線が通るので、外した点を見る。
        const Pixel inside = fixture.At(outside, 26, 26);
        CHECK(inside.g >= 14);
        CHECK(inside.g <= 28);
    }
    // 外から見て斜めの向き（上から見下ろす）でも、1 回だけ塗る。
    {
        auto scene = MakeVolumeScene(RenderPipeline::VolumeShape::Box, true, 0.0f);
        RenderPipeline::Camera camera = RenderPipeline::Camera::LookAt({3, 4, -6}, {0, 0, 0}, {0, 1, 0});
        camera.fov_y = 1.0471975511965976f;
        scene.camera = RenderPipeline::RenderCamera{.camera = camera};
        const auto tilted = RenderVolumeGizmo(fixture, scene);
        const Pixel center = fixture.At(tilted, 32, 32);
        CHECK(center.g >= 14);
        CHECK(center.g <= 28);
    }
    // 中から見る（カメラが箱の中）: 6 面とも外向きなので、内側から見ると全部が裏面で、何も塗らない。
    {
        auto scene = MakeVolumeScene(RenderPipeline::VolumeShape::Box, true, 0.0f);
        scene.volumes[0].size = {20.0f, 20.0f, 20.0f};
        RenderPipeline::Camera camera = RenderPipeline::Camera::LookAt({0, 0, 0}, {0, 0, 1}, {0, 1, 0});
        camera.fov_y = 1.0471975511965976f;
        scene.camera = RenderPipeline::RenderCamera{.camera = camera};
        const auto from_inside = RenderVolumeGizmo(fixture, scene);
        CHECK(fixture.At(from_inside, 32, 32).g == 0);
        CHECK(fixture.At(from_inside, 10, 50).g == 0);
    }
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("the volume gizmo blend range extends by the blend distance in world units under a non uniform scale")
{
    using RenderPipeline::VolumeGizmoRenderer;
    RenderPipeline::VolumeInput box;
    box.shape = RenderPipeline::VolumeShape::Box;
    box.size = {2.0f, 4.0f, 6.0f};
    box.local_to_world = {2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 4.0f, 0.0f, 0.0f,
                          0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    // ワールドの半サイズ: x = 1 * 2 + 1、y = 2 * 4 + 1、z = 3 * 0.5 + 1。
    const auto half = VolumeGizmoRenderer::ComputeLocalHalfExtent(box, 1.0f);
    CHECK(half.x * 2.0f == doctest::Approx(3.0f));
    CHECK(half.y * 4.0f == doctest::Approx(9.0f));
    CHECK(half.z * 0.5f == doctest::Approx(2.5f));
    // 拡大率 0 の軸は、距離に入れない（有限の値を返す）。
    box.local_to_world.m[1][1] = 0.0f;
    CHECK(std::isfinite(VolumeGizmoRenderer::ComputeLocalHalfExtent(box, 1.0f).y));

    RenderPipeline::VolumeInput sphere;
    sphere.shape = RenderPipeline::VolumeShape::Sphere;
    sphere.radius = 2.0f;
    sphere.local_to_world = {3.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                             0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    // ワールドの半径は 最大拡大率 3 * 半径 2 + ブレンド 1 = 7 になる。
    const auto sphere_half = VolumeGizmoRenderer::ComputeLocalHalfExtent(sphere, 1.0f);
    CHECK(sphere_half.x * 3.0f == doctest::Approx(7.0f));
    CHECK(sphere_half.y == doctest::Approx(sphere_half.x));
    CHECK(sphere_half.z == doctest::Approx(sphere_half.x));
    // ブレンド距離 0 は、形状そのまま。
    CHECK(VolumeGizmoRenderer::ComputeLocalHalfExtent(sphere, 0.0f).x == doctest::Approx(2.0f));
}

TEST_CASE("the volume gizmo draws the blend distance range as a dashed outline, fainter than the shape")
{
    OverlayFixture fixture;
    const auto without_blend =
        RenderVolumeGizmo(fixture, MakeVolumeScene(RenderPipeline::VolumeShape::Box, false, 0.0f));
    const auto with_blend = RenderVolumeGizmo(fixture, MakeVolumeScene(RenderPipeline::VolumeShape::Box, false, 1.0f));
    // 範囲は、各面を 1 m 外へ出した箱（手前の面の縁は、中心から約 28 画素 = x が 4 のあたり）。形状の外側に線が出る。
    const uint32_t count_without = CountBright(fixture, without_blend, 0, 0, 16, 64, 0);
    const uint32_t count_with = CountBright(fixture, with_blend, 0, 0, 16, 64, 0);
    CHECK(count_without == 0);
    CHECK(count_with > 0);
    // 破線の不透明度 0.25 は、実線の 0.5 より薄い。
    CHECK(MaxGreen(fixture, with_blend, 2, 20, 8, 44) < MaxGreen(fixture, with_blend, 18, 28, 25, 36));
    // 破線なので、同じ長さの実線より少ない画素になる（途切れる）。左の縁の列（x
    // の範囲）を縦に見て、線のある行が全部ではない。
    uint32_t rows_with_line = 0;
    for (uint32_t y = 16; y < 48; ++y)
    {
        uint32_t row = 0;
        for (uint32_t x = 2; x < 8; ++x)
        {
            row = std::max<uint32_t>(row, fixture.At(with_blend, x, y).g);
        }
        rows_with_line += row > 0 ? 1 : 0;
    }
    CHECK(rows_with_line > 0);
    CHECK(rows_with_line < 32);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("the volume gizmo draws a sphere, and skips Global, disabled and no-camera cases")
{
    OverlayFixture fixture;
    // 半径 1 の球の輪郭（中心から約 11 画素）。
    auto scene = MakeVolumeScene(RenderPipeline::VolumeShape::Sphere, false, 0.0f);
    const auto sphere = RenderVolumeGizmo(fixture, scene);
    CHECK(MaxGreen(fixture, sphere, 18, 28, 25, 36) > 30);
    CHECK(fixture.At(sphere, 26, 26).g == 0);
    // 選ぶと、面を塗る。
    scene.volumes[0].selected = true;
    const auto selected = RenderVolumeGizmo(fixture, scene);
    CHECK(fixture.At(selected, 26, 26).g >= 12);

    // Global の Volume は、形が無いので描かない。
    scene.volumes[0].mode = RenderPipeline::VolumeMode::Global;
    CHECK(CountBright(fixture, RenderVolumeGizmo(fixture, scene), 0, 0, 64, 64, 0) == 0);
    // 無効な Volume は描かない。
    scene.volumes[0].mode = RenderPipeline::VolumeMode::Local;
    scene.volumes[0].enabled = false;
    CHECK(CountBright(fixture, RenderVolumeGizmo(fixture, scene), 0, 0, 64, 64, 0) == 0);
    // カメラが無いときは描かない。
    scene.volumes[0].enabled = true;
    scene.camera.reset();
    CHECK(CountBright(fixture, RenderVolumeGizmo(fixture, scene), 0, 0, 64, 64, 0) == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("the volume gizmo is drawn by the editor overlay only when the Gizmos Volume option is on")
{
    OverlayFixture fixture;
    const auto scene = MakeVolumeScene(RenderPipeline::VolumeShape::Box, true, 0.0f);
    // Gizmos の Volume の項目が無効なら、EditorOverlay は描かない。
    const RenderPipeline::EditorOverlayOptions hidden{
        .draw_grid = false, .draw_selection_outline = false, .draw_volumes = false};
    const auto none = fixture.Frame([&](Rhi::CommandList&) {
        fixture.overlay->RenderOverlay(scene, {}, *fixture.renderer, *fixture.target, *fixture.depth, hidden);
    });
    CHECK(CountBright(fixture, none, 0, 0, 64, 64, 0) == 0);
    const RenderPipeline::EditorOverlayOptions shown{
        .draw_grid = false, .draw_selection_outline = false, .draw_volumes = true};
    const auto drawn = fixture.Frame([&](Rhi::CommandList&) {
        fixture.overlay->RenderOverlay(scene, {}, *fixture.renderer, *fixture.target, *fixture.depth, shown);
    });
    CHECK(CountBright(fixture, drawn, 0, 0, 64, 64, 0) > 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

// 選んだ Collider の線。
namespace
{
    constexpr uint32_t COLLIDER_TARGET_SIZE = 128;
    constexpr std::array<float, 4> ID_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 0.0f};

    RenderPipeline::Camera MakeColliderCamera()
    {
        RenderPipeline::Camera camera = RenderPipeline::Camera::LookAt({0, 0, -4}, {0, 0, 0}, {0, 1, 0});
        camera.fov_y = 1.0471975511965976f;
        return camera;
    }

    // 原点の、1 辺 1 の箱。
    RenderPipeline::ColliderGizmoInput MakeColliderBox(const Float3& position = {0, 0, 0})
    {
        RenderPipeline::ColliderGizmoInput box;
        box.shape = RenderPipeline::ColliderGizmoShape::Box;
        box.position = position;
        box.half_extents = {0.5f, 0.5f, 0.5f};
        return box;
    }

    RenderPipeline::RenderScene MakeColliderScene(bool has_box,
                                                  const RenderPipeline::Camera& camera = MakeColliderCamera())
    {
        RenderPipeline::RenderScene scene;
        scene.camera = RenderPipeline::RenderCamera{.camera = camera};
        if (has_box)
        {
            scene.colliders.push_back(MakeColliderBox());
        }
        return scene;
    }

    RenderPipeline::EditorOverlayOptions MakeColliderOptions(bool draw_colliders)
    {
        return {.draw_grid = false,
                .draw_icons = false,
                .draw_selection_outline = false,
                .draw_volumes = false,
                .draw_colliders = draw_colliders};
    }

    // before は、オーバーレイの前に（深度を描くために）呼ぶ。
    template <typename Before>
    std::vector<uint8_t> RenderColliderOverlay(OverlayFixture& fixture, const RenderPipeline::RenderScene& scene,
                                               const RenderPipeline::EditorOverlayOptions& options, Before&& before)
    {
        return fixture.Frame([&](Rhi::CommandList& commands) {
            before(commands);
            fixture.overlay->RenderOverlay(scene, {}, *fixture.renderer, *fixture.target, *fixture.depth, options);
        });
    }

    std::vector<uint8_t> RenderColliderOverlay(OverlayFixture& fixture, const RenderPipeline::RenderScene& scene,
                                               const RenderPipeline::EditorOverlayOptions& options)
    {
        return RenderColliderOverlay(fixture, scene, options, [](Rhi::CommandList&) {});
    }

    bool IsColliderLine(const Pixel& pixel)
    {
        return pixel.g >= 150 && pixel.g > pixel.r && pixel.g > pixel.b;
    }

    uint32_t CountColliderLinePixels(const OverlayFixture& fixture, const std::vector<uint8_t>& pixels)
    {
        uint32_t count = 0;
        for (uint32_t y = 0; y < fixture.size; ++y)
        {
            for (uint32_t x = 0; x < fixture.size; ++x)
            {
                count += IsColliderLine(fixture.At(pixels, x, y)) ? 1 : 0;
            }
        }
        return count;
    }

    // Cube のメッシュ 1 つを、fixture の深度に描く。本番の ID バッファと同じ描き方を使う。
    struct DepthCube
    {
        DepthCube(OverlayFixture& fixture, const RenderPipeline::Camera& camera, const Float3& position,
                  const Float3& scale)
        {
            Asset::ModelData data;
            data.materials.push_back({});
            data.meshes.push_back(Asset::CreateCubeMesh());
            data.nodes.push_back({.parent = -1, .local = {}, .mesh = 0});
            REQUIRE(fixture.frames->BeginFrame().has_value());
            fixture.textures->Collect();
            fixture.models->Collect();
            auto uploaded = fixture.models->Upload(data);
            REQUIRE(uploaded.has_value());
            this->model.emplace(std::move(*uploaded));
            REQUIRE(fixture.frames->EndFrame().has_value());
            REQUIRE(fixture.frames->WaitIdle().has_value());
            auto created = Rhi::Texture::CreateRenderTarget(*fixture.device, fixture.size, fixture.size,
                                                            Rhi::Format::R32Uint, ID_CLEAR_COLOR);
            REQUIRE(created.has_value());
            this->id_target = std::move(*created);
            this->scene.camera = RenderPipeline::RenderCamera{.camera = camera};
            RenderPipeline::RenderMeshItem item;
            item.world = Multiply(MakeScaling(scale), MakeTranslation(position));
            item.previous_world = item.world;
            // 0 は ID バッファに描かれない。
            item.entity_index = 1;
            this->scene.meshes.push_back(item);
        }

        void Draw(OverlayFixture& fixture, Rhi::CommandList& commands)
        {
            commands.ClearRenderTarget(*this->id_target, ID_CLEAR_COLOR);
            CHECK(fixture.renderer->RenderIds(this->scene, std::span<const RenderPipeline::GpuModel>(&*this->model, 1),
                                              *this->id_target, *fixture.depth));
        }

        std::optional<RenderPipeline::GpuModel> model;
        std::unique_ptr<Rhi::Texture> id_target;
        RenderPipeline::RenderScene scene;
    };
}

TEST_CASE("collider gizmo draw: collider lines are not drawn without a selection")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    // 先に箱のある絵を描く。前のフレームの点が、次のフレームに残らないことを見る。
    const auto with_box = RenderColliderOverlay(fixture, MakeColliderScene(true), MakeColliderOptions(true));
    CHECK(CountColliderLinePixels(fixture, with_box) > 0);

    const auto empty = RenderColliderOverlay(fixture, MakeColliderScene(false), MakeColliderOptions(true));
    const auto option_off = RenderColliderOverlay(fixture, MakeColliderScene(true), MakeColliderOptions(false));

    CHECK(empty == option_off);
    CHECK(CountColliderLinePixels(fixture, empty) == 0);
    CHECK(CountColliderLinePixels(fixture, option_off) == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("collider gizmo draw: collider option off hides the lines")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    const auto empty = RenderColliderOverlay(fixture, MakeColliderScene(false), MakeColliderOptions(true));

    const auto on = RenderColliderOverlay(fixture, MakeColliderScene(true), MakeColliderOptions(true));
    const auto off = RenderColliderOverlay(fixture, MakeColliderScene(true), MakeColliderOptions(false));

    CHECK(CountColliderLinePixels(fixture, on) >= 100);
    CHECK(off == empty);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("collider gizmo draw: hidden collider lines are faint")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    // 画面の x が 66 以上の全部を、箱より手前で隠す板。
    DepthCube wall(fixture, MakeColliderCamera(), {1.05f, 0.0f, -1.5f}, {2.0f, 4.0f, 0.1f});

    const auto pixels = RenderColliderOverlay(fixture, MakeColliderScene(true), MakeColliderOptions(true),
                                              [&](Rhi::CommandList& commands) { wall.Draw(fixture, commands); });

    // 手前の面の左の縦の辺は見え、右の縦の辺は板に隠れる。
    for (uint32_t y = 54; y < 74; ++y)
    {
        CAPTURE(y);
        const uint32_t left = MaxGreen(fixture, pixels, 46, y, 50, y + 1);
        const uint32_t right = MaxGreen(fixture, pixels, 78, y, 82, y + 1);
        CHECK(left >= 150);
        CHECK(static_cast<float>(right) >= static_cast<float>(left) * 0.1f);
        CHECK(static_cast<float>(right) <= static_cast<float>(left) * 0.3f);
    }
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("collider gizmo draw: collider lines on a surface stay solid")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    const RenderPipeline::Camera camera = RenderPipeline::Camera::LookAt({2, 2, -3}, {0, 0, 0}, {0, 1, 0});
    // 箱と同じ大きさの Cube。線は、Cube の辺の上に重なる。
    DepthCube cube(fixture, camera, {0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f});
    const RenderPipeline::RenderScene scene = MakeColliderScene(true, camera);

    const auto lines_only = RenderColliderOverlay(fixture, scene, MakeColliderOptions(true));
    const auto on_surface = RenderColliderOverlay(fixture, scene, MakeColliderOptions(true),
                                                  [&](Rhi::CommandList& commands) { cube.Draw(fixture, commands); });

    const Matrix4x4 view_projection = camera.GetViewProjectionMatrix(1.0f);
    const auto& m = view_projection.m;
    const Float3 corner = {-0.5f, -0.5f, -0.5f};
    // 手前の面の下の辺と、左の辺。
    for (const Float3& end : {Float3{0.5f, -0.5f, -0.5f}, Float3{-0.5f, 0.5f, -0.5f}})
    {
        for (uint32_t index = 0; index < 10; ++index)
        {
            const float t = 0.1f + 0.8f * static_cast<float>(index) / 9.0f;
            const Float3 point = {corner.x + (end.x - corner.x) * t, corner.y + (end.y - corner.y) * t,
                                  corner.z + (end.z - corner.z) * t};
            const float clip_x = point.x * m[0][0] + point.y * m[1][0] + point.z * m[2][0] + m[3][0];
            const float clip_y = point.x * m[0][1] + point.y * m[1][1] + point.z * m[2][1] + m[3][1];
            const float clip_w = point.x * m[0][3] + point.y * m[1][3] + point.z * m[2][3] + m[3][3];
            const auto size = static_cast<float>(fixture.size);
            const auto x = static_cast<uint32_t>((clip_x / clip_w * 0.5f + 0.5f) * size);
            const auto y = static_cast<uint32_t>((0.5f - clip_y / clip_w * 0.5f) * size);
            CAPTURE(x);
            CAPTURE(y);
            const uint32_t visible = fixture.At(lines_only, x, y).g;
            CHECK(visible >= 150);
            CHECK(static_cast<float>(fixture.At(on_surface, x, y).g) >= static_cast<float>(visible) * 0.9f);
        }
    }
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("collider gizmo draw: too many colliders stop at the limit")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    const auto empty = RenderColliderOverlay(fixture, MakeColliderScene(false), MakeColliderOptions(true));
    RenderPipeline::RenderScene scene = MakeColliderScene(false);
    // カメラの後ろの箱で、上限の手前（65532 本）まで埋める。最後の 1 個（原点の箱）で上限を超える。
    for (uint32_t index = 0; index < 5461; ++index)
    {
        scene.colliders.push_back(MakeColliderBox({0, 0, -10}));
    }
    scene.colliders.push_back(MakeColliderBox());
    uint32_t warning_count = 0;
    const LogSinkHandle sink = AddLogSink([&](const LogEntry& entry) {
        if (entry.level == LogLevel::Warning && entry.message.find("Collider") != std::string::npos)
        {
            ++warning_count;
        }
    });

    const auto first = RenderColliderOverlay(fixture, scene, MakeColliderOptions(true));
    const auto second = RenderColliderOverlay(fixture, scene, MakeColliderOptions(true));
    RemoveLogSink(sink);

    CHECK(first == empty);
    CHECK(second == empty);
    CHECK(warning_count == 1);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("collider gizmo draw: game view options draw no colliders")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    const auto empty = RenderColliderOverlay(fixture, MakeColliderScene(false), MakeColliderOptions(true));
    RenderPipeline::EditorOverlayOptions options = App::MakeGameOverlayOptions(nullptr, nullptr, true);

    const auto game = RenderColliderOverlay(fixture, MakeColliderScene(true), options);
    options.draw_colliders = true;
    const auto with_colliders = RenderColliderOverlay(fixture, MakeColliderScene(true), options);

    CHECK(game == empty);
    CHECK(CountColliderLinePixels(fixture, with_colliders) >= 100);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

// 選んだ Audio Source の距離の球の線と、音の部品のアイコン。
namespace
{
    struct PixelPoint
    {
        uint32_t x = 0;
        uint32_t y = 0;
    };

    // 線が 1 回だけ重なる画素。XY の円の、+X から 47.8125 度の線分の中央と、その左右を返した点。
    // 45 度ちょうどは線分のつなぎ目で、2 回塗られることがある。
    constexpr PixelPoint MAX_RIGHT = {82, 43};
    constexpr PixelPoint MAX_LEFT = {45, 43};
    constexpr PixelPoint MIN_RIGHT = {73, 53};
    constexpr PixelPoint MIN_LEFT = {54, 53};
    constexpr std::array<float, 4> WHITE_CLEAR_COLOR = {1.0f, 1.0f, 1.0f, 1.0f};

    RenderPipeline::ColliderGizmoInput MakeAudioSphere(float radius, const Float3& position = {0, 0, 0})
    {
        RenderPipeline::ColliderGizmoInput sphere;
        sphere.shape = RenderPipeline::ColliderGizmoShape::Sphere;
        sphere.position = position;
        sphere.radius = radius;
        return sphere;
    }

    // 原点の、半径 0.5 と 1 の球。
    RenderPipeline::RenderScene MakeAudioScene(bool has_ranges)
    {
        RenderPipeline::RenderScene scene;
        scene.camera = RenderPipeline::RenderCamera{.camera = MakeColliderCamera()};
        if (has_ranges)
        {
            scene.audio_ranges.push_back(MakeAudioSphere(0.5f));
            scene.audio_ranges.push_back(MakeAudioSphere(1.0f));
        }
        return scene;
    }

    RenderPipeline::EditorOverlayOptions MakeAudioOptions(bool draw_audio_ranges)
    {
        return {.draw_grid = false,
                .draw_icons = false,
                .draw_selection_outline = false,
                .draw_volumes = false,
                .draw_colliders = true,
                .draw_audio_ranges = draw_audio_ranges};
    }

    std::vector<uint8_t> RenderNothing(OverlayFixture& fixture)
    {
        return fixture.Frame([](Rhi::CommandList&) {});
    }

    Pixel At(const OverlayFixture& fixture, const std::vector<uint8_t>& pixels, const PixelPoint& point)
    {
        return fixture.At(pixels, point.x, point.y);
    }

    bool IsNearColor(const Pixel& pixel, int32_t r, int32_t g, int32_t b)
    {
        return std::abs(pixel.r - r) <= 3 && std::abs(pixel.g - g) <= 3 && std::abs(pixel.b - b) <= 3;
    }

    uint32_t DecodeGlyph(RenderPipeline::OverlayIconKind kind)
    {
        const auto glyph = RenderPipeline::IconRenderer::GetGlyph(kind);
        REQUIRE(glyph.size() == 3);
        return ((static_cast<uint32_t>(static_cast<uint8_t>(glyph[0])) & 0x0F) << 12) |
               ((static_cast<uint32_t>(static_cast<uint8_t>(glyph[1])) & 0x3F) << 6) |
               (static_cast<uint32_t>(static_cast<uint8_t>(glyph[2])) & 0x3F);
    }

    struct CameraListenerScenes
    {
        RenderPipeline::RenderScene camera_only;
        RenderPipeline::RenderScene with_listener;
    };

    // 1 つのエンティティに Camera を付けて集めた RenderScene と、Audio Listener を足して集めた RenderScene。
    CameraListenerScenes MakeCameraListenerScenes()
    {
        auto& context = GetRenderExtractContext();
        context.models = nullptr;
        context.volume_profiles = nullptr;
        context.selection.clear();
        Scene::Scene scene;
        const Scene::Entity entity = *scene.CreateEntity(SDEngine::Tests::TestGuid(1));
        entity.Add(Scene::EntityInfo{});
        entity.Add(Scene::Transform{});
        entity.Add(Scene::Camera{});
        RenderExtractSystem system;
        // 集めたままだと、シーンの Camera が視点になる。視点と同じ位置のアイコンは描かれないので、視点を差し替える。
        RenderPipeline::Camera view = RenderPipeline::Camera::LookAt({0, 0, -5}, {0, 0, 0}, {0, 1, 0});
        view.fov_y = 1.0471975511965976f;
        const auto collect = [&]() {
            Scene::UpdateTransforms(scene);
            Scene::SystemContext system_context{scene, {}};
            system.Update(system_context);
            RenderPipeline::RenderScene copy = context.scene;
            copy.camera = RenderPipeline::RenderCamera{.camera = view};
            return copy;
        };
        CameraListenerScenes scenes;
        scenes.camera_only = collect();
        entity.Add(Scene::AudioListener{});
        scenes.with_listener = collect();
        // ほかのテストに値を残さない。
        context.scene = {};
        return scenes;
    }
}

TEST_CASE("audio gizmo draw: ranges are not drawn without a selection")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    const auto nothing = RenderNothing(fixture);
    // 先に球のある絵を描く。前のフレームの点が、次のフレームに残らないことを見る。
    const auto with_ranges = RenderColliderOverlay(fixture, MakeAudioScene(true), MakeAudioOptions(true));
    CHECK(with_ranges != nothing);

    const auto empty = RenderColliderOverlay(fixture, MakeAudioScene(false), MakeAudioOptions(true));
    const auto option_off = RenderColliderOverlay(fixture, MakeAudioScene(true), MakeAudioOptions(false));

    CHECK(empty == nothing);
    CHECK(option_off == nothing);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("audio gizmo draw: ranges use the audio color")
{
    RenderPipeline::ColliderGizmoInput box = MakeColliderBox({1.6f, 1.6f, 0.0f});
    box.half_extents = {0.3f, 0.3f, 0.3f};
    {
        OverlayFixture fixture(COLLIDER_TARGET_SIZE);
        RenderPipeline::RenderScene both = MakeAudioScene(true);
        both.colliders.push_back(box);
        RenderPipeline::RenderScene box_only = MakeAudioScene(false);
        box_only.colliders.push_back(box);

        const auto drawn = RenderColliderOverlay(fixture, both, MakeAudioOptions(true));
        const auto drawn_box = RenderColliderOverlay(fixture, box_only, MakeAudioOptions(true));

        // 不透明度 0.5 で、黒に重ねた色。
        CHECK(IsNearColor(At(fixture, drawn, MAX_RIGHT), 64, 90, 128));
        CHECK(IsNearColor(At(fixture, drawn, MIN_RIGHT), 64, 90, 128));
        // Collider の線は、Collider の色のまま。
        CHECK(IsNearColor(fixture.At(drawn, 102, 20), 119, 201, 114));
        // 音の線を足しても、Collider の線の画素は変わらない。
        for (uint32_t y = 0; y <= 33; ++y)
        {
            for (uint32_t x = 95; x < fixture.size; ++x)
            {
                CAPTURE(x);
                CAPTURE(y);
                CHECK(fixture.At(drawn, x, y) == fixture.At(drawn_box, x, y));
            }
        }
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }
    {
        OverlayFixture fixture(COLLIDER_TARGET_SIZE, WHITE_CLEAR_COLOR);
        const auto on_white = RenderColliderOverlay(fixture, MakeAudioScene(true), MakeAudioOptions(true));

        // 不透明度が 1 なら、白の上でも線の色そのものになる。
        CHECK(IsNearColor(At(fixture, on_white, MAX_RIGHT), 191, 217, 255));
        CHECK(IsNearColor(At(fixture, on_white, MIN_RIGHT), 191, 217, 255));
        CHECK(fixture.device->GetDebugMessageCount() == 0);
    }
}

TEST_CASE("audio gizmo draw: hidden ranges are faint")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    // 画面の x が 66 以上の全部を、球より手前で隠す板。
    DepthCube wall(fixture, MakeColliderCamera(), {1.05f, 0.0f, -1.5f}, {2.0f, 4.0f, 0.1f});

    const auto pixels = RenderColliderOverlay(fixture, MakeAudioScene(true), MakeAudioOptions(true),
                                              [&](Rhi::CommandList& commands) { wall.Draw(fixture, commands); });

    for (const auto& [left, right] : {std::pair{MAX_LEFT, MAX_RIGHT}, std::pair{MIN_LEFT, MIN_RIGHT}})
    {
        CAPTURE(left.x);
        const float visible = static_cast<float>(At(fixture, pixels, left).b);
        const float hidden = static_cast<float>(At(fixture, pixels, right).b);
        CHECK(std::abs(visible - 128.0f) <= 3.0f);
        CHECK(hidden >= visible * 0.1f);
        CHECK(hidden <= visible * 0.3f);
    }
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("audio gizmo draw: too many ranges stop at the limit")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    const auto nothing = RenderNothing(fixture);
    // カメラの後ろの球を behind_count 個並べ、最後に原点の球を 1 つ足す。球は 1 つ 192 本なので、341 個まで描ける。
    const auto make_scene = [](uint32_t behind_count, bool has_colliders) {
        RenderPipeline::RenderScene scene = MakeAudioScene(false);
        for (uint32_t index = 0; index < behind_count; ++index)
        {
            scene.audio_ranges.push_back(MakeAudioSphere(1.0f, {0, 0, -10}));
        }
        scene.audio_ranges.push_back(MakeAudioSphere(1.0f));
        if (has_colliders)
        {
            // 箱は 1 つ 12 本。最後の 1 個（原点の箱）で上限を超える。
            for (uint32_t index = 0; index < 5461; ++index)
            {
                scene.colliders.push_back(MakeColliderBox({0, 0, -10}));
            }
            scene.colliders.push_back(MakeColliderBox());
        }
        return scene;
    };
    uint32_t collider_warnings = 0;
    uint32_t audio_warnings = 0;
    const LogSinkHandle sink = AddLogSink([&](const LogEntry& entry) {
        if (entry.level != LogLevel::Warning)
        {
            return;
        }
        collider_warnings += entry.message.starts_with("Collider の線") ? 1 : 0;
        audio_warnings += entry.message.starts_with("音の範囲の線") ? 1 : 0;
    });

    const auto at_limit = RenderColliderOverlay(fixture, make_scene(340, false), MakeAudioOptions(true));
    const uint32_t warnings_at_limit = collider_warnings + audio_warnings;
    const auto both_over_first = RenderColliderOverlay(fixture, make_scene(341, true), MakeAudioOptions(true));
    const auto both_over_second = RenderColliderOverlay(fixture, make_scene(341, true), MakeAudioOptions(true));
    const auto audio_over = RenderColliderOverlay(fixture, make_scene(341, false), MakeAudioOptions(true));
    // Collider が上限を超えていても、音の線は別に数えるので描く。
    const auto colliders_over = RenderColliderOverlay(fixture, make_scene(0, true), MakeAudioOptions(true));
    RemoveLogSink(sink);

    CHECK(IsNearColor(At(fixture, at_limit, MAX_RIGHT), 64, 90, 128));
    CHECK(warnings_at_limit == 0);
    CHECK(both_over_first == nothing);
    CHECK(both_over_second == nothing);
    CHECK(audio_over == nothing);
    CHECK(IsNearColor(At(fixture, colliders_over, MAX_RIGHT), 64, 90, 128));
    CHECK(collider_warnings == 1);
    CHECK(audio_warnings == 1);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("audio gizmo draw: game view options draw no ranges")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    RenderPipeline::RenderScene scene = MakeAudioScene(true);
    scene.audio_icons.push_back({.kind = RenderPipeline::RenderAudioIconKind::Source, .entity_index = 1});
    const auto render = [&](const RenderPipeline::RenderScene& drawn,
                            const RenderPipeline::EditorOverlayOptions& options) {
        return fixture.Frame([&](Rhi::CommandList&) {
            fixture.overlay->RenderOverlay(drawn, {}, *fixture.renderer, *fixture.target, *fixture.depth, options);
            fixture.overlay->RenderImGui(drawn, *fixture.target, options);
        });
    };
    RenderPipeline::EditorOverlayOptions options = App::MakeGameOverlayOptions(nullptr, nullptr, true);

    const auto empty = render(MakeAudioScene(false), options);
    const auto game = render(scene, options);
    options.draw_audio_ranges = true;
    const auto with_ranges = render(scene, options);

    CHECK(game == empty);
    CHECK(with_ranges != empty);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

// 選んだ Particle System の、粒の出る形の線。
namespace
{
    // 原点の箱の 12 本の線の前に、カメラの後ろの線を behind_count 本だけ置く。
    RenderPipeline::RenderScene MakeParticleShapeScene(bool has_lines, uint32_t behind_count = 0)
    {
        RenderPipeline::RenderScene scene = MakeColliderScene(false);
        const auto add = [&scene](std::vector<Float3> points) {
            RenderPipeline::ColliderGizmoInput input;
            input.shape = RenderPipeline::ColliderGizmoShape::Mesh;
            input.line_points = std::make_shared<const std::vector<Float3>>(std::move(points));
            scene.particle_shapes.push_back(std::move(input));
        };
        if (behind_count > 0)
        {
            add(std::vector<Float3>(static_cast<size_t>(behind_count) * 2, Float3{0, 0, -10}));
        }
        if (has_lines)
        {
            std::vector<Float3> box;
            RenderPipeline::AppendColliderLines(MakeColliderBox(), box);
            add(std::move(box));
        }
        return scene;
    }

    uint32_t CountParticleShapePixels(const OverlayFixture& fixture, const std::vector<uint8_t>& pixels)
    {
        uint32_t count = 0;
        for (uint32_t y = 0; y < fixture.size; ++y)
        {
            for (uint32_t x = 0; x < fixture.size; ++x)
            {
                count += IsNearColor(fixture.At(pixels, x, y), 157, 208, 222) ? 1 : 0;
            }
        }
        return count;
    }
}

TEST_CASE("particle shape draw: not drawn without a selection")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    const auto nothing = RenderNothing(fixture);
    RenderPipeline::EditorOverlayOptions options = MakeColliderOptions(true);

    const auto drawn = RenderColliderOverlay(fixture, MakeParticleShapeScene(true), options);
    const auto without_lines = RenderColliderOverlay(fixture, MakeParticleShapeScene(false), options);
    options.draw_particle_shapes = false;
    const auto turned_off = RenderColliderOverlay(fixture, MakeParticleShapeScene(true), options);

    CHECK(drawn != nothing);
    CHECK(without_lines == nothing);
    CHECK(turned_off == nothing);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("particle shape draw: the color")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    const auto lines = RenderColliderOverlay(fixture, MakeParticleShapeScene(true), MakeColliderOptions(true));
    const auto collider = RenderColliderOverlay(fixture, MakeColliderScene(true), MakeColliderOptions(true));

    CHECK(CountParticleShapePixels(fixture, lines) >= 100);
    CHECK(CountParticleShapePixels(fixture, collider) == 0);
    // 同じ位置の箱なので、線の画素の位置も同じ。色だけが違う。
    for (uint32_t y = 0; y < fixture.size; ++y)
    {
        for (uint32_t x = 0; x < fixture.size; ++x)
        {
            CAPTURE(x);
            CAPTURE(y);
            const bool is_line = IsNearColor(fixture.At(lines, x, y), 157, 208, 222);
            CHECK((is_line || IsNearColor(fixture.At(lines, x, y), 0, 0, 0)));
            CHECK(IsColliderLine(fixture.At(collider, x, y)) == is_line);
        }
    }
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("particle shape draw: too many lines stop at the limit")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    const auto nothing = RenderNothing(fixture);
    uint32_t collider_warnings = 0;
    uint32_t particle_warnings = 0;
    const LogSinkHandle sink = AddLogSink([&](const LogEntry& entry) {
        if (entry.level != LogLevel::Warning)
        {
            return;
        }
        collider_warnings += entry.message.starts_with("Collider の線") ? 1 : 0;
        particle_warnings += entry.message.starts_with("粒の出る形の線") ? 1 : 0;
    });
    RenderPipeline::RenderScene over = MakeParticleShapeScene(true, 65525);
    // 箱は 1 つ 12 本。最後の 1 個（原点の箱）で上限を超える。
    over.colliders.assign(5461, MakeColliderBox({0, 0, -10}));
    over.colliders.push_back(MakeColliderBox());

    const auto at_limit =
        RenderColliderOverlay(fixture, MakeParticleShapeScene(true, 65524), MakeColliderOptions(true));
    const uint32_t warnings_at_limit = collider_warnings + particle_warnings;
    const auto over_first = RenderColliderOverlay(fixture, over, MakeColliderOptions(true));
    const auto over_second = RenderColliderOverlay(fixture, over, MakeColliderOptions(true));
    RemoveLogSink(sink);

    CHECK(CountParticleShapePixels(fixture, at_limit) >= 100);
    CHECK(warnings_at_limit == 0);
    CHECK(over_first == nothing);
    CHECK(over_second == nothing);
    CHECK(collider_warnings == 1);
    CHECK(particle_warnings == 1);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("particle shape draw: game view options draw no lines")
{
    OverlayFixture fixture(COLLIDER_TARGET_SIZE);
    RenderPipeline::EditorOverlayOptions options = App::MakeGameOverlayOptions(nullptr, nullptr, true);

    const auto empty = RenderColliderOverlay(fixture, MakeParticleShapeScene(false), options);
    const auto game = RenderColliderOverlay(fixture, MakeParticleShapeScene(true), options);
    options.draw_particle_shapes = true;
    const auto with_lines = RenderColliderOverlay(fixture, MakeParticleShapeScene(true), options);

    CHECK(game == empty);
    CHECK(CountParticleShapePixels(fixture, with_lines) >= 100);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("audio icons: the font has the glyphs")
{
    using RenderPipeline::IconRenderer;
    using RenderPipeline::OverlayIconKind;
    OverlayFixture fixture;
    const IconRenderer& icons = fixture.overlay->GetIcons();
    REQUIRE(icons.HasFont());
    CHECK(icons.HasGlyph(OverlayIconKind::AudioSource));
    CHECK(icons.HasGlyph(OverlayIconKind::AudioListener));
    CHECK(IconRenderer::GetCodepoint(OverlayIconKind::AudioSource) == 0xE050);
    CHECK(IconRenderer::GetCodepoint(OverlayIconKind::AudioListener) == 0xE023);
    // UTF-8 の字形は、コードポイントと同じ。
    CHECK(DecodeGlyph(OverlayIconKind::AudioSource) == 0xE050);
    CHECK(DecodeGlyph(OverlayIconKind::AudioListener) == 0xE023);
    for (const OverlayIconKind other : {OverlayIconKind::Light, OverlayIconKind::Camera, OverlayIconKind::Volume})
    {
        CHECK(IconRenderer::GetCodepoint(other) != 0xE050);
        CHECK(IconRenderer::GetCodepoint(other) != 0xE023);
        CHECK(DecodeGlyph(other) == IconRenderer::GetCodepoint(other));
    }
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("audio icons: drawn at the projected position")
{
    OverlayFixture fixture(128);
    RenderPipeline::RenderScene scene;
    // 原点から +Z を向く、縦の画角 90 度のカメラ。
    RenderPipeline::Camera camera;
    camera.fov_y = 1.5707963267948966f;
    scene.camera = RenderPipeline::RenderCamera{.camera = camera};
    // Audio Source は正面、Audio Listener は左。
    scene.audio_icons.push_back({.kind = RenderPipeline::RenderAudioIconKind::Source, .position = {0, 0, 5}});
    scene.audio_icons.push_back({.kind = RenderPipeline::RenderAudioIconKind::Listener, .position = {-2.5f, 0, 5}});

    const uint32_t half = static_cast<uint32_t>(RenderPipeline::IconRenderer::ICON_SIZE);
    const auto count_at = [&](const std::vector<uint8_t>& pixels, const Float3& world) {
        float x = 0;
        float y = 0;
        REQUIRE(RenderPipeline::IconRenderer::ProjectToScreen(scene, world, 128, 128, x, y));
        const uint32_t cx = static_cast<uint32_t>(x);
        const uint32_t cy = static_cast<uint32_t>(y);
        return CountBright(fixture, pixels, cx - half, cy - half, cx + half, cy + half, 100);
    };
    const auto draw_with = [&](const RenderPipeline::EditorOverlayOptions& options) {
        return fixture.Frame([&](Rhi::CommandList&) { fixture.overlay->RenderImGui(scene, *fixture.target, options); });
    };
    const std::vector<uint8_t> near_icons = draw_with({});
    const uint32_t near_source = count_at(near_icons, {0, 0, 5});
    const uint32_t near_listener = count_at(near_icons, {-2.5f, 0, 5});
    CHECK(near_source > 20);
    CHECK(near_listener > 20);

    // 4 倍遠くへ置いても（画面上の位置は同じ）、アイコンの大きさは変わらない。
    scene.audio_icons[0].position = {0, 0, 20};
    scene.audio_icons[1].position = {-10, 0, 20};
    const std::vector<uint8_t> far_icons = draw_with({});
    CHECK(count_at(far_icons, {0, 0, 20}) == near_source);
    CHECK(count_at(far_icons, {-10, 0, 20}) == near_listener);

    RenderPipeline::EditorOverlayOptions no_icons;
    no_icons.draw_icons = false;
    const std::vector<uint8_t> hidden = draw_with(no_icons);
    CHECK(CountBright(fixture, hidden, 0, 0, fixture.size, fixture.size, 0) == 0);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("audio icons: camera and listener share a position")
{
    OverlayFixture fixture(128);
    const CameraListenerScenes scenes = MakeCameraListenerScenes();
    const uint32_t half = static_cast<uint32_t>(RenderPipeline::IconRenderer::ICON_SIZE);
    const auto draw = [&](const RenderPipeline::RenderScene& scene) {
        CHECK(scene.cameras.size() == 1);
        CHECK(scene.audio_icons.empty());
        float x = 0;
        float y = 0;
        REQUIRE(RenderPipeline::IconRenderer::ProjectToScreen(scene, {0, 0, 0}, 128, 128, x, y));
        const uint32_t cx = static_cast<uint32_t>(x);
        const uint32_t cy = static_cast<uint32_t>(y);
        std::vector<uint8_t> pixels =
            fixture.Frame([&](Rhi::CommandList&) { fixture.overlay->RenderImGui(scene, *fixture.target, {}); });
        CHECK(CountBright(fixture, pixels, cx - half, cy - half, cx + half, cy + half, 100) > 20);
        return pixels;
    };

    const std::vector<uint8_t> camera_only = draw(scenes.camera_only);
    const std::vector<uint8_t> with_listener = draw(scenes.with_listener);

    // Audio Listener を足しても、カメラの字形 1 つのまま。
    CHECK(camera_only == with_listener);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}
