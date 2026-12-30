#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <numbers>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/Font/FontFace.h"
#include "Asset/Font/FontLibrary.h"
#include "Asset/Font/TextLayout.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "Core/TaskScheduler.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/ParticleMaterialTestFixture.h"
#include "RenderPipeline/Particles/ParticleDraw.h"
#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/Passes/TransparentPass.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"
#include "RenderPipeline/PostProcess/Overrides/LensDistortion.h"
#include "RenderPipeline/PostProcess/Overrides/PaniniProjection.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "RenderPipeline/UI/UiRenderer.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// World Space の Canvas を、半透明の物と一緒に並べる順。GPU を使わない。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    using SDEngine::Tests::DeferredFixture;
    using SDEngine::Tests::DeferredFrame;
    using SDEngine::Tests::FloatImage;
    using SDEngine::Tests::MaterialFileRef;

    constexpr Float3 CAMERA_POSITION{0.0f, 0.0f, 0.0f};

    // ui_canvas と order は index。
    TransparentDrawItem MakeCanvas(uint32_t index, const Float3& center, int32_t sorting_order)
    {
        UiWorldCanvasItem canvas;
        canvas.center = center;
        canvas.sorting_order = sorting_order;
        return MakeUiCanvasDrawItem(canvas, index, CAMERA_POSITION, index);
    }

    template <size_t N>
    void CheckCanvasOrder(std::array<TransparentDrawItem, N>& items, std::array<uint32_t, N> expected)
    {
        SortTransparentBackToFront(items);
        for (size_t index = 0; index < N; ++index)
        {
            CAPTURE(index);
            CHECK(items[index].ui_canvas == expected[index]);
        }
    }
}

TEST_CASE("ui world renderer: sort order comes first")
{
    std::array items{MakeCanvas(0, {0.0f, 0.0f, 4.0f}, 5), MakeCanvas(1, {6.0f, 0.0f, 4.0f}, 0),
                     MakeCanvas(2, {0.0f, 0.0f, 10.0f}, 3)};
    CheckCanvasOrder(items, {1, 2, 0});
}

TEST_CASE("ui world renderer: far canvases come first")
{
    std::array items{MakeCanvas(0, {0.0f, 0.0f, 4.0f}, 0), MakeCanvas(1, {6.0f, 0.0f, 4.0f}, 0),
                     MakeCanvas(2, {0.0f, 0.0f, 10.0f}, 0)};
    // カメラからの直線の距離。視点の奥行きでは、0 番と 1 番が同じになる。
    CHECK(items[0].sort_distance == doctest::Approx(4.0f));
    CHECK(items[1].sort_distance == doctest::Approx(7.2111f).epsilon(0.0001));
    CHECK(items[2].sort_distance == doctest::Approx(10.0f));
    CheckCanvasOrder(items, {2, 1, 0});
}

TEST_CASE("ui world renderer: equal distance keeps the list order")
{
    std::array items{MakeCanvas(2, {0.0f, 0.0f, 4.0f}, 1), MakeCanvas(0, {0.0f, 0.0f, 4.0f}, 1),
                     MakeCanvas(1, {0.0f, 0.0f, 4.0f}, 1)};
    CheckCanvasOrder(items, {0, 1, 2});
}

TEST_CASE("ui world renderer: meshes and canvases share one order")
{
    const auto make_mesh = [](uint32_t order, float distance, int32_t queue_offset) {
        TransparentDrawItem item;
        item.sort_distance = distance;
        item.order = order;
        item.queue_offset = queue_offset;
        return item;
    };
    // 登録の順は、メッシュ M、メッシュ Q、粒 P、Canvas の A、B、C、D。
    TransparentDrawItem particle = make_mesh(2, 7.0f, 0);
    particle.particle_blend.emplace();
    std::array items{make_mesh(0, 5.0f, 0),
                     make_mesh(1, 9.0f, 1),
                     particle,
                     MakeCanvas(3, {0.0f, 0.0f, 7.0f}, 0),
                     MakeCanvas(4, {0.0f, 0.0f, 3.0f}, 0),
                     MakeCanvas(5, {0.0f, 0.0f, 1.0f}, -1),
                     MakeCanvas(6, {0.0f, 0.0f, 20.0f}, 1)};
    SortTransparentBackToFront(items);

    // C、P、A、M、B、Q、D。Sort Order が先、次に queue_offset、距離、登録の順。
    const std::array<uint32_t, 7> expected{5, 2, 3, 0, 4, 1, 6};
    for (size_t index = 0; index < items.size(); ++index)
    {
        CAPTURE(index);
        CHECK(items[index].order == expected[index]);
    }
    // メッシュと粒は Canvas ではない。
    CHECK(items[1].ui_canvas == TransparentDrawItem::NO_UI_CANVAS);
    CHECK(items[1].sorting_order == 0);
    CHECK(items[3].ui_canvas == TransparentDrawItem::NO_UI_CANVAS);
}

// ここから下は GPU で描く。カメラは (0, 0, -8) から +Z を向き、画角は 90 度。64 x 64 では、z = 0 の 1 単位が 4 px。
namespace
{
    // sRGB の (128, 64, 191) になるリニアの色。
    constexpr Float3 UI_COLOR = {0.214041f, 0.050876f, 0.522522f};
    constexpr Float4 UI_COLOR_OPAQUE = {UI_COLOR.x, UI_COLOR.y, UI_COLOR.z, 1.0f};
    constexpr Float4 RED = {1.0f, 0.0f, 0.0f, 1.0f};
    constexpr Float4 GREEN = {0.0f, 1.0f, 0.0f, 1.0f};
    constexpr Float4 BLUE = {0.0f, 0.0f, 1.0f, 1.0f};
    constexpr Float4 WHITE = {1.0f, 1.0f, 1.0f, 1.0f};
    constexpr Float4 NO_ROTATION = {0.0f, 0.0f, 0.0f, 1.0f};
    constexpr const char* EMISSION_GUID = "7b02000000000000000000000000000c";
    constexpr const char* GRAY_GUID = "7b02000000000000000000000000000a";
    constexpr const char* GLASS_GUID = "6a000000000000000000000000000c01";
    constexpr const char* PARTICLE_GUID = "7b0200000000000000000000000002a5";
    constexpr float CANVAS_SCALE = 0.08f;

    RenderScene MakeScene(AntiAliasingMode anti_aliasing = AntiAliasingMode::None)
    {
        RenderScene scene;
        // UI の外の Scene Color を 0 にするため、環境の光を消す。
        scene.uniform_environment = Float3{0.0f, 0.0f, 0.0f};
        RenderCamera camera;
        camera.camera = Camera::LookAt({0.0f, 0.0f, -8.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
        camera.camera.fov_y = std::numbers::pi_v<float> / 2.0f;
        camera.anti_aliasing = anti_aliasing;
        scene.camera = camera;
        return scene;
    }

    void AddCube(RenderScene& scene, const char* material, const Float3& center, const Float3& scale)
    {
        scene.materials.push_back({.asset = MaterialFileRef(material)});
        RenderMeshItem item;
        item.world = Multiply(MakeScaling(scale), MakeTranslation(center));
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::CUBE_MESH;
        item.material_first = static_cast<uint32_t>(scene.materials.size() - 1);
        item.material_count = 1;
        scene.meshes.push_back(item);
    }

    // 100 x 100 の Canvas を足す。中身は、このあとの AddWorldImage が入れる。
    void AddCanvas(UiDrawList& ui, const Float3& center, float scale, int32_t sorting_order = 0,
                   const Float4& rotation = NO_ROTATION)
    {
        UiWorldCanvasItem canvas;
        // Canvas の px は Y が下向きなので、Y の拡大を負にする。
        const Matrix4x4 local = Multiply(MakeTranslation({-50.0f, -50.0f, 0.0f}), MakeScaling({scale, -scale, scale}));
        canvas.pixel_to_world = Multiply(Multiply(local, MakeRotation(rotation)), MakeTranslation(center));
        canvas.center = center;
        canvas.sorting_order = sorting_order;
        canvas.first = static_cast<uint32_t>(ui.world_order.size());
        ui.world_canvases.push_back(canvas);
    }

    // 最後に足した Canvas に、左上が (x, y) px の Image を足す。
    void AddWorldImage(UiDrawList& ui, float x, float y, float width, float height, const Float4& color)
    {
        UiImageItem item;
        item.rect_size = {width, height};
        item.to_pixel = {.x_axis = {1.0f, 0.0f}, .y_axis = {0.0f, -1.0f}, .origin = {x, y + height}};
        item.color = color;
        ui.world_order.push_back({.kind = UiDrawKind::Image, .index = static_cast<uint32_t>(ui.world_images.size())});
        ui.world_images.push_back(item);
        ++ui.world_canvases.back().count;
    }

    // 全面に Image を置いた Canvas。拡大 0.08 で z = 0 なら、画面の 16〜48 px に出る。
    void AddFilledCanvas(UiDrawList& ui, const Float3& center, const Float4& color, int32_t sorting_order = 0,
                         float scale = CANVAS_SCALE)
    {
        AddCanvas(ui, center, scale, sorting_order);
        AddWorldImage(ui, 0.0f, 0.0f, 100.0f, 100.0f, color);
    }

    template <typename Parameter, typename Value> void Override(Parameter& parameter, Value value)
    {
        parameter.value = value;
        parameter.override_state = true;
    }

    // 露出を固定し、トーンマップを止める（UI の明るさが、次のフレームの露出を変えないため）。
    // 描くあいだ生かしておく。
    struct Settings
    {
        VolumeProfile profile;
        VolumeStack stack;

        explicit Settings(float compensation = 0.0f)
        {
            Exposure& exposure = this->profile.Add<Exposure>();
            Override(exposure.mode, ExposureMode::Fixed);
            Override(exposure.adaptation_mode, ExposureAdaptationMode::Fixed);
            Override(exposure.compensation, compensation);
            Override(this->profile.Add<Tonemapping>().mode, TonemappingMode::None);
        }

        void Apply(DeferredFixture& fixture)
        {
            VolumeInput input;
            input.mode = VolumeMode::Global;
            input.profile = &this->profile;
            VolumeManager manager;
            manager.Update(this->stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f},
                           LayerMask{});
            fixture.volume_stack = &this->stack;
        }
    };

    DeferredFrame RenderFrames(DeferredFixture& fixture, const RenderScene& scene, int count = 3)
    {
        DeferredFrame frame;
        for (int index = 0; index < count; ++index)
        {
            frame = fixture.Render(scene);
        }
        return frame;
    }

    [[nodiscard]] bool IsColor(const FloatImage& image, uint32_t x, uint32_t y, const Float3& expected)
    {
        const std::array<float, 3> channels = {expected.x, expected.y, expected.z};
        for (uint32_t channel = 0; channel < 3; ++channel)
        {
            // 相対誤差 2%。期待値が 0 のチャンネルは相対誤差で比べられないので、half の丸めの分だけを許す。
            const float tolerance = channels[channel] == 0.0f ? 0.0005f : 0.02f * std::abs(channels[channel]);
            if (std::abs(image.At(x, y, channel) - channels[channel]) > tolerance)
            {
                return false;
            }
        }
        return true;
    }

    void CheckColor(const FloatImage& image, uint32_t x, uint32_t y, const Float3& expected)
    {
        CAPTURE(x);
        CAPTURE(y);
        CAPTURE(image.At(x, y, 0));
        CAPTURE(image.At(x, y, 1));
        CAPTURE(image.At(x, y, 2));
        CHECK(IsColor(image, x, y, expected));
    }

    void CheckSamePixel(const FloatImage& left, const FloatImage& right, uint32_t x, uint32_t y)
    {
        for (uint32_t channel = 0; channel < 3; ++channel)
        {
            CAPTURE(x);
            CAPTURE(channel);
            CHECK(left.At(x, y, channel) == right.At(x, y, channel));
        }
    }

    // y = 128 の行で、いちばん明るい画素の半分を超える、最初と最後の x。
    std::pair<int, int> FindRowEdges(const FloatImage& output)
    {
        float peak = 0.0f;
        for (uint32_t x = 0; x < output.width; ++x)
        {
            peak = std::max(peak, output.At(x, 128, 0));
        }
        std::pair<int, int> edges{-1, -1};
        for (uint32_t x = 0; x < output.width; ++x)
        {
            if (peak > 0.0f && output.At(x, 128, 0) > peak * 0.5f)
            {
                edges.first = edges.first < 0 ? static_cast<int>(x) : edges.first;
                edges.second = static_cast<int>(x);
            }
        }
        return edges;
    }

    // TAA で 8 フレーム描いて、フレームごとに、Scene Color が 0 でない画素の集まりを返す。
    std::vector<std::vector<uint8_t>> CollectJitterMasks(bool use_canvas)
    {
        DeferredFixture fixture(64, 64);
        Settings settings;
        settings.Apply(fixture);
        RenderScene scene = MakeScene(AntiAliasingMode::TemporalAntiAliasing);
        UiDrawList ui;
        if (use_canvas)
        {
            // 縁は 16.4 px と 47.6 px。ジッターで、縁の画素が入れ替わる。
            AddFilledCanvas(ui, {0.0f, 0.0f, 0.0f}, UI_COLOR_OPAQUE, 0, 0.078f);
            fixture.ui = &ui;
        }
        else
        {
            AddCube(scene, EMISSION_GUID, {0.0f, 0.0f, 0.005f}, {7.8f, 7.8f, 0.01f});
        }
        std::vector<std::vector<uint8_t>> masks;
        for (int index = 0; index < 8; ++index)
        {
            const FloatImage image = fixture.Render(scene).scene_color;
            std::vector<uint8_t>& mask = masks.emplace_back(size_t{64} * 64);
            for (uint32_t pixel = 0; pixel < 64 * 64; ++pixel)
            {
                const uint32_t x = pixel % 64;
                const uint32_t y = pixel / 64;
                mask[pixel] = image.At(x, y, 0) != 0.0f || image.At(x, y, 1) != 0.0f || image.At(x, y, 2) != 0.0f;
            }
        }
        CHECK(fixture.GetDebugMessageCount() == 0);
        return masks;
    }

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
}

TEST_CASE("ui world renderer: hidden by a nearer object")
{
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    RenderScene scene = MakeScene();
    // 手前の面は z = -4。画面の x は 0〜32 px。
    AddCube(scene, EMISSION_GUID, {-2.0f, 0.0f, -3.5f}, {4.0f, 8.0f, 1.0f});
    const FloatImage without = RenderFrames(fixture, scene).scene_color;
    UiDrawList ui;
    AddFilledCanvas(ui, {0.0f, 0.0f, 0.0f}, UI_COLOR_OPAQUE);
    fixture.ui = &ui;
    const FloatImage with = RenderFrames(fixture, scene).scene_color;
    REQUIRE(without.At(24, 32, 0) > 0.0f);
    CheckSamePixel(with, without, 24, 32);
    CheckColor(with, 40, 32, UI_COLOR);
    CheckSamePixel(with, without, 56, 32);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: exposure and bloom do not change scene color")
{
    DeferredFixture fixture(64, 64);
    RenderScene scene = MakeScene();
    AddCube(scene, EMISSION_GUID, {0.0f, 0.0f, 4.0f}, {20.0f, 20.0f, 1.0f});
    UiDrawList ui;
    AddFilledCanvas(ui, {0.0f, 0.0f, 0.0f}, UI_COLOR_OPAQUE);
    fixture.ui = &ui;
    // [露出][Bloom] の Cube の明るさ。
    std::array<std::array<float, 2>, 2> cube = {};
    for (int exposure = 0; exposure < 2; ++exposure)
    {
        for (int bloom = 0; bloom < 2; ++bloom)
        {
            CAPTURE(exposure);
            CAPTURE(bloom);
            Settings settings(exposure == 0 ? 0.0f : 2.0f);
            Override(settings.profile.Add<Bloom>().intensity, bloom == 0 ? 0.0f : 1.0f);
            settings.Apply(fixture);
            const FloatImage image = RenderFrames(fixture, scene).scene_color;
            CheckColor(image, 24, 32, UI_COLOR);
            CheckColor(image, 40, 32, UI_COLOR);
            cube[exposure][bloom] = image.At(56, 32, 0);
            fixture.volume_stack = nullptr;
        }
    }
    for (int bloom = 0; bloom < 2; ++bloom)
    {
        CAPTURE(bloom);
        REQUIRE(cube[0][bloom] > 0.0f);
        CHECK(cube[1][bloom] == doctest::Approx(cube[0][bloom] * 4.0f).epsilon(0.02));
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: translucent image blends in linear")
{
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    const RenderScene scene = MakeScene();
    UiDrawList ui;
    AddFilledCanvas(ui, {0.0f, 0.0f, 2.0f}, WHITE);
    AddFilledCanvas(ui, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.5f});
    fixture.ui = &ui;
    CheckColor(RenderFrames(fixture, scene).scene_color, 32, 32, {0.5f, 0.5f, 0.5f});
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: text uses the glyph atlas")
{
    // 字の生成が TaskScheduler を使うので、最初に置く。
    TaskScheduler scheduler;
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    std::ifstream stream(std::filesystem::path(Tests::TestDataPath("Font/Shapes.otf")), std::ios::binary);
    REQUIRE(stream.is_open());
    const std::vector<char> bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    auto shapes = Asset::FontFace::Create(std::vector<uint8_t>(bytes.begin(), bytes.end()));
    REQUIRE(shapes.has_value());
    Asset::AssetRegistry registry;
    Asset::FontLibrary fonts{registry, std::filesystem::path(), Tests::FindRepositoryRoot() / "Runtime" / "Resources"};
    Asset::TextLayouter layouter;
    auto layout = layouter.Layout("■", {.font = *shapes,
                                        .fallback_font = fonts.Resolve(AssetRef{}),
                                        .font_size = 100.0f,
                                        .width = 100.0f,
                                        .height = 100.0f,
                                        .wrap = false});
    REQUIRE(layout.has_value());

    const RenderScene scene = MakeScene();
    const FloatImage without = RenderFrames(fixture, scene).scene_color;
    UiDrawList ui;
    AddCanvas(ui, {0.0f, 0.0f, 0.0f}, CANVAS_SCALE);
    // 「■」は、Canvas の px の 20〜80、画面の約 22〜42 px に出る。
    UiTextItem text;
    text.to_pixel = {.x_axis = {1.0f, 0.0f}, .y_axis = {0.0f, -1.0f}, .origin = {0.0f, 100.0f}};
    text.color = UI_COLOR_OPAQUE;
    text.layout = std::make_shared<const Asset::TextLayoutResult>(std::move(*layout));
    ui.world_order.push_back({.kind = UiDrawKind::Text, .index = 0});
    ui.world_texts.push_back(std::move(text));
    ++ui.world_canvases.back().count;
    AddWorldImage(ui, 85.0f, 85.0f, 15.0f, 15.0f, GREEN);
    fixture.ui = &ui;
    const FloatImage with = RenderFrames(fixture, scene).scene_color;
    CheckColor(with, 32, 32, UI_COLOR);
    CheckSamePixel(with, without, 18, 18);
    CheckColor(with, 45, 45, {0.0f, 1.0f, 0.0f});
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: visible over the background color")
{
    constexpr Float3 BACKGROUND = {0.2f, 0.4f, 0.6f};
    for (const bool solid : {true, false})
    {
        CAPTURE(solid);
        DeferredFixture fixture(64, 64);
        Settings settings;
        settings.Apply(fixture);
        RenderScene scene = MakeScene();
        scene.camera->solid_background = solid;
        scene.camera->background_color = BACKGROUND;
        if (!solid)
        {
            // Skybox は、空が無いときだけ背景の色で塗る。
            scene.uniform_environment.reset();
        }
        UiDrawList ui;
        AddFilledCanvas(ui, {0.0f, 0.0f, 0.0f}, UI_COLOR_OPAQUE);
        fixture.ui = &ui;
        const DeferredFrame frame = RenderFrames(fixture, scene);
        CheckColor(frame.scene_color, 32, 32, UI_COLOR);
        CheckColor(frame.scene_color, 4, 32, BACKGROUND);
        CHECK(std::abs(frame.output.At(32, 32, 1) - frame.output.At(4, 32, 1)) >= 10.0f / 255.0f);
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}

TEST_CASE("ui world renderer: distortion moves ui like an object")
{
    DeferredFixture fixture(256, 256);
    // 効果なし、Lens Distortion、Panini Projection の順。
    constexpr std::array<std::pair<int, int>, 3> EXPECTED = {{{176, 239}, {184, 243}, {184, 243}}};
    for (int effect = 0; effect < 3; ++effect)
    {
        Settings settings;
        if (effect == 1)
        {
            Override(settings.profile.Add<LensDistortion>().intensity, 0.5f);
        }
        if (effect == 2)
        {
            PaniniProjection& panini = settings.profile.Add<PaniniProjection>();
            Override(panini.distance, 1.0f);
            Override(panini.crop_to_fit, 1.0f);
        }
        settings.Apply(fixture);
        std::array<std::pair<int, int>, 2> edges;
        for (int object = 0; object < 2; ++object)
        {
            CAPTURE(effect);
            CAPTURE(object);
            RenderScene scene = MakeScene();
            UiDrawList ui;
            if (object == 0)
            {
                AddFilledCanvas(ui, {5.0f, 0.0f, 0.0f}, WHITE, 0, 0.04f);
            }
            else
            {
                AddCube(scene, EMISSION_GUID, {5.0f, 0.0f, 0.005f}, {4.0f, 4.0f, 0.01f});
            }
            fixture.ui = object == 0 ? &ui : nullptr;
            edges[object] = FindRowEdges(RenderFrames(fixture, scene).output);
            fixture.ui = nullptr;
            const int tolerance = effect == 0 ? 0 : 1;
            CHECK(std::abs(edges[object].first - EXPECTED[effect].first) <= tolerance);
            CHECK(std::abs(edges[object].second - EXPECTED[effect].second) <= tolerance);
        }
        CHECK(std::abs(edges[0].first - edges[1].first) <= 1);
        CHECK(std::abs(edges[0].second - edges[1].second) <= 1);
        fixture.volume_stack = nullptr;
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: jitter matches an object")
{
    const std::vector<std::vector<uint8_t>> canvas = CollectJitterMasks(true);
    const std::vector<std::vector<uint8_t>> cube = CollectJitterMasks(false);
    bool is_any_different = false;
    for (size_t frame = 0; frame < canvas.size(); ++frame)
    {
        CAPTURE(frame);
        CHECK(canvas[frame] == cube[frame]);
        is_any_different = is_any_different || canvas[frame] != canvas[0];
    }
    // ジッターが効いていれば、縁の画素がフレームで変わる。
    CHECK(is_any_different);
}

TEST_CASE("ui world renderer: glass and ui are sorted by distance")
{
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    RenderScene scene = MakeScene();
    AddCube(scene, GLASS_GUID, {0.0f, 0.0f, 0.0f}, {8.0f, 8.0f, 0.1f});
    // ガラスだけの画素。光が無ければ 0。
    const FloatImage glass = RenderFrames(fixture, scene).scene_color;
    const Float3 behind = {UI_COLOR.x * 0.6f + glass.At(32, 32, 0), UI_COLOR.y * 0.6f + glass.At(32, 32, 1),
                           UI_COLOR.z * 0.6f + glass.At(32, 32, 2)};
    struct Case
    {
        float z;
        int32_t sorting_order;
        Float3 expected;
    };
    const std::array<Case, 3> cases = {{{2.0f, 0, behind}, {-2.0f, 0, UI_COLOR}, {2.0f, 1, UI_COLOR}}};
    for (size_t index = 0; index < cases.size(); ++index)
    {
        CAPTURE(index);
        UiDrawList ui;
        AddFilledCanvas(ui, {0.0f, 0.0f, cases[index].z}, UI_COLOR_OPAQUE, cases[index].sorting_order);
        fixture.ui = &ui;
        CheckColor(RenderFrames(fixture, scene).scene_color, 32, 32, cases[index].expected);
        fixture.ui = nullptr;
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: particle at the same distance is behind ui")
{
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    RenderScene scene = MakeScene();
    ParticleDrawData particle;
    particle.position = {0.0f, 0.0f, 0.0f};
    particle.width = 8.0f;
    particle.height = 8.0f;
    particle.color = {1.0f, 0.0f, 0.0f, 1.0f};
    ParticleBatch batch;
    batch.first_particle = 0;
    batch.particle_count = 1;
    batch.material = MaterialFileRef(PARTICLE_GUID);
    batch.max_screen_size = 1.0f;
    batch.center = particle.position;
    scene.particles.push_back(particle);
    scene.particle_batches.push_back(batch);

    CHECK_FALSE(IsColor(RenderFrames(fixture, scene).scene_color, 32, 32, UI_COLOR));
    UiDrawList ui;
    AddFilledCanvas(ui, {0.0f, 0.0f, 0.0f}, UI_COLOR_OPAQUE);
    fixture.ui = &ui;
    CheckColor(RenderFrames(fixture, scene).scene_color, 32, 32, UI_COLOR);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: screen ui is on top")
{
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    const RenderScene scene = MakeScene();
    UiDrawList ui;
    AddFilledCanvas(ui, {0.0f, 0.0f, -2.0f}, BLUE);
    AddFilledCanvas(ui, {0.0f, 0.0f, 2.0f}, RED);
    UiImageItem screen;
    screen.rect_size = {8.0f, 8.0f};
    screen.to_pixel = {.x_axis = {1.0f, 0.0f}, .y_axis = {0.0f, -1.0f}, .origin = {28.0f, 36.0f}};
    screen.color = GREEN;
    ui.order.push_back({.kind = UiDrawKind::Image, .index = 0});
    ui.images.push_back(screen);
    fixture.ui = &ui;
    const DeferredFrame frame = RenderFrames(fixture, scene);
    CHECK(frame.output.At(32, 32, 0) <= 1.0f / 255.0f);
    CHECK(frame.output.At(32, 32, 1) >= 254.0f / 255.0f);
    CHECK(frame.output.At(32, 32, 2) <= 1.0f / 255.0f);
    CheckColor(frame.scene_color, 42, 42, {0.0f, 0.0f, 1.0f});
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: sort order beats distance")
{
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    RenderScene scene = MakeScene();
    UiDrawList ui;
    AddFilledCanvas(ui, {0.0f, 0.0f, -2.0f}, BLUE);
    AddFilledCanvas(ui, {0.0f, 0.0f, 2.0f}, RED, 1);
    fixture.ui = &ui;
    CheckColor(RenderFrames(fixture, scene).scene_color, 42, 42, {1.0f, 0.0f, 0.0f});
    // 赤と青の間の物。Sort Order が大きくても、深度で隠れる。
    AddCube(scene, EMISSION_GUID, {0.0f, 0.0f, 0.0f}, {20.0f, 20.0f, 0.1f});
    CheckColor(RenderFrames(fixture, scene).scene_color, 42, 42, {0.0f, 0.0f, 1.0f});
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: behind the camera")
{
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    const RenderScene scene = MakeScene();
    const FloatImage without = RenderFrames(fixture, scene).scene_color;
    for (const float z : {-12.0f, -8.0f})
    {
        CAPTURE(z);
        UiDrawList ui;
        AddFilledCanvas(ui, {0.0f, 0.0f, z}, UI_COLOR_OPAQUE);
        fixture.ui = &ui;
        const FloatImage with = RenderFrames(fixture, scene).scene_color;
        fixture.ui = nullptr;
        CHECK(std::ranges::none_of(with.values, [](float value) { return std::isnan(value); }));
        CHECK(with.values == without.values);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: back side is mirrored")
{
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    const RenderScene scene = MakeScene();
    UiDrawList ui;
    // Y に 180 度。
    AddCanvas(ui, {0.0f, 0.0f, 0.0f}, CANVAS_SCALE, 0, {0.0f, 1.0f, 0.0f, 0.0f});
    AddWorldImage(ui, 0.0f, 0.0f, 50.0f, 100.0f, RED);
    AddWorldImage(ui, 50.0f, 0.0f, 50.0f, 100.0f, BLUE);
    fixture.ui = &ui;
    const FloatImage image = RenderFrames(fixture, scene).scene_color;
    CheckColor(image, 24, 32, {0.0f, 0.0f, 1.0f});
    CheckColor(image, 40, 32, {1.0f, 0.0f, 0.0f});
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: no world canvas adds no pass")
{
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    RenderScene scene = MakeScene();
    AddCube(scene, GRAY_GUID, {0.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 2.0f});
    const UiDrawList empty;
    UiDrawList hollow;
    AddCanvas(hollow, {0.0f, 0.0f, 0.0f}, CANVAS_SCALE);
    const FloatImage base = RenderFrames(fixture, scene).scene_color;
    const std::vector<std::string> base_names = fixture.GetExecutedPassNames();
    CHECK(std::ranges::find(base_names, "Transparent") == base_names.end());
    for (const UiDrawList* list : {&empty, const_cast<const UiDrawList*>(&hollow)})
    {
        CAPTURE(list == &empty);
        fixture.ui = list;
        const FloatImage image = RenderFrames(fixture, scene).scene_color;
        CHECK(fixture.GetExecutedPassNames() == base_names);
        CHECK(image.values == base.values);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: shadows and probes ignore it")
{
    // 反射プローブを撮るフレームをそろえるため、どちらも最初のフレームで比べる。
    std::array<std::vector<std::string>, 2> names;
    std::array<uint32_t, 2> draws = {};
    for (int with_ui = 0; with_ui < 2; ++with_ui)
    {
        DeferredFixture fixture(64, 64);
        Settings settings;
        settings.Apply(fixture);
        RenderScene scene = MakeScene();
        AddCube(scene, GRAY_GUID, {0.0f, -3.0f, 0.0f}, {8.0f, 1.0f, 8.0f});
        AddCube(scene, GRAY_GUID, {3.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f});
        RenderLight sun;
        sun.type = RenderLightType::Directional;
        sun.to_light = {0.0f, 0.8f, -0.6f};
        sun.cast_shadows = true;
        scene.lights.push_back(sun);
        scene.reflection_probes.push_back({});
        UiDrawList ui;
        AddFilledCanvas(ui, {0.0f, 0.0f, 0.0f}, UI_COLOR_OPAQUE);
        fixture.ui = with_ui != 0 ? &ui : nullptr;
        (void)fixture.Render(scene);
        names[with_ui] = fixture.GetExecutedPassNames();
        draws[with_ui] = fixture.GetDrawCount();
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
    REQUIRE(std::ranges::find(names[1], "Transparent") != names[1].end());
    std::erase(names[1], "Transparent");
    CHECK(names[1] == names[0]);
    // 増えるのは、Canvas の 1 回だけ。影と反射プローブのドローは増えない。
    CHECK(draws[1] == draws[0] + 1);
}

TEST_CASE("ui world renderer: vertex limit warns and does not crash")
{
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    const RenderScene scene = MakeScene();
    UiDrawList ui;
    AddCanvas(ui, {0.0f, 0.0f, 0.0f}, CANVAS_SCALE);
    // Image 1 つは 4 頂点以上。上限を必ず超える数にする。
    for (uint32_t index = 0; index < UiRenderer::MAX_WORLD_VERTEX_COUNT / 4 + 16; ++index)
    {
        AddWorldImage(ui, 0.0f, 0.0f, 100.0f, 100.0f, UI_COLOR_OPAQUE);
    }
    fixture.ui = &ui;
    const UiWarningCounter warnings;
    const FloatImage image = RenderFrames(fixture, scene, 2).scene_color;
    CHECK(warnings.count == 1);
    // 上限までの要素は描く。
    CheckColor(image, 32, 32, UI_COLOR);
    CHECK(fixture.GetDebugMessageCount() == 0);
}

TEST_CASE("ui world renderer: steady frame")
{
    DeferredFixture fixture(64, 64);
    Settings settings;
    settings.Apply(fixture);
    const RenderScene scene = MakeScene();
    UiDrawList ui;
    AddFilledCanvas(ui, {0.0f, 0.0f, 0.0f}, UI_COLOR_OPAQUE);
    fixture.ui = &ui;
    const FloatImage image = RenderFrames(fixture, scene, 5).scene_color;
    CHECK(fixture.GetRegisterAllocationCount() == 0);
    CheckColor(image, 32, 32, UI_COLOR);
    CHECK(fixture.GetDebugMessageCount() == 0);
}
